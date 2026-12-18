// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerHttp.h"

#include "Containers/Ticker.h"
#include "Http.h"
#include "Misc/Guid.h"
#include "SvConstants.h"
#include "SvServerErrors.h"

namespace
{
	constexpr double GMaxSeconds = 2147483.647; // 2^31 - 1 ms, Unity's and Node's longest timer
	constexpr int32 GMaxRetries = 20;           // Node MAX_RETRIES

	bool IsUnreserved(uint8 C)
	{
		return (C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') || C == '-' || C == '.' || C == '_' || C == '~';
	}

	/** Headers the SDK sets itself: a caller's extra header never replaces them (Node's MANAGED_HEADERS, plus User-Agent). */
	bool IsManagedHeader(const FString& Name)
	{
		static const TCHAR* Managed[] = {TEXT("x-api-key"), TEXT("idempotency-key"), TEXT("content-type"), TEXT("accept"), TEXT("user-agent")};
		for (const TCHAR* M : Managed)
		{
			if (Name.Equals(M, ESearchCase::IgnoreCase)) return true;
		}
		return false;
	}

	bool IsHeaderName(const FString& Name)
	{
		if (Name.IsEmpty()) return false;
		for (const TCHAR C : Name)
		{
			if (C < 0x21 || C > 0x7E || C == ':') return false;
		}
		return true;
	}

	bool IsHeaderValue(const FString& Value)
	{
		for (const TCHAR C : Value)
		{
			if ((C < 0x20 && C != '\t') || C > 0x7E) return false;
		}
		return true;
	}

	FSvError Refused(const FString& Message)
	{
		return FSvError(0, SvErrorCodes::InvalidArgument, Message);
	}
}

/** One-shot FTSTicker waits (the default Delay); the handles are kept so Kill removes the ones still waiting. */
struct FSvServerHttp::FTimers
{
	struct FWaiting
	{
		FTSTicker::FDelegateHandle Handle;
		TSharedPtr<TFunction<void()>> Then;
	};
	TMap<uint64, FWaiting> Waiting;
	uint64 Next = 0;
	bool bStopped = false;

	uint64 Add(TSharedRef<FTimers> Self, double Seconds, TFunction<void()> Then)
	{
		if (bStopped) return 0;
		// Next tick at the earliest, never re-entrantly.
		const float Wait = (float)FMath::Max(Seconds, 0.0001);
		const uint64 Id = ++Next;
		TSharedPtr<TFunction<void()>> Fn = MakeShared<TFunction<void()>>(MoveTemp(Then));
		FWaiting Entry;
		Entry.Then = Fn;
		TWeakPtr<FTimers> Weak = Self;
		Entry.Handle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Weak, Id, Fn](float)
		{
			if (const TSharedPtr<FTimers> Live = Weak.Pin()) Live->Waiting.Remove(Id);
			TFunction<void()> Run = MoveTemp(*Fn);
			*Fn = nullptr;
			if (Run) Run();
			return false;
		}), Wait);
		Waiting.Add(Id, MoveTemp(Entry));
		return Id;
	}

	void Remove(uint64 Id)
	{
		FWaiting Entry;
		if (Id == 0 || !Waiting.RemoveAndCopyValue(Id, Entry)) return;
		FTSTicker::GetCoreTicker().RemoveTicker(Entry.Handle);
		*Entry.Then = nullptr;
	}

	void RemoveAll()
	{
		bStopped = true;
		TMap<uint64, FWaiting> Stopped = MoveTemp(Waiting);
		Waiting.Reset();
		for (TPair<uint64, FWaiting>& W : Stopped)
		{
			FTSTicker::GetCoreTicker().RemoveTicker(W.Value.Handle);
			// The ticker frees a removed delegate only on its next tick: drop the continuation now.
			*W.Value.Then = nullptr;
		}
	}
};

/** One call: what it sends on every attempt, and where it stands. */
struct FSvServerHttp::FCallState
{
	FString OperationId;
	FString Method;
	ESvServerRetry Mode = ESvServerRetry::Never;
	bool bWrite = false;
	bool bConditional = false;
	int32 MaxAttempts = 1;
	double TimeoutSeconds = 30;
	FString Path;
	FString Url;
	TMap<FString, FString> Headers;
	FString Body;
	FString IdempotencyKey;
	TArray<int32> AllowedStatuses;
	TSharedPtr<FSvCancelHandle> UserCancel;
	/** Cancels the send that is out now (a timeout, an abort, Kill): the transport stops it. */
	TSharedPtr<FSvCancelHandle> SendCancel;

	/** The default timer's pending wait (the send's timeout or the retry wait), 0 for none. */
	uint64 TimerId = 0;

	int32 Attempt = 0;
	/** Which send an answer or a timer belongs to: anything for an older one is dropped. */
	uint32 AttemptId = 0;
	/** A send is out and unanswered. */
	bool bSendOut = false;
	/** A send of a write ended without telling whether it was applied (no answer, 500, 502, 504). */
	bool bUnknownSoFar = false;
	bool bDone = false;
	TFunction<void(const TSvResult<FSvHttpResponse>&)> Done;

	void Stamp(FSvError& E) const
	{
		E.OperationId = OperationId;
		E.Method = Method;
		E.Path = Path;
		E.Attempts = Attempt;
		E.IdempotencyKey = IdempotencyKey;
	}
};

FSvServerHttp::FSvServerHttp(const FSvServerClientOptions& Options)
	: Transport(Options.Transport.IsValid() ? Options.Transport.ToSharedRef() : StaticCastSharedRef<ISvHttpTransport>(MakeShared<FSvUnrealHttpTransport>()))
	, Timers(MakeShared<FTimers>())
{
	bConfigured = FSvServerClientOptions::Validate(Options, ConfigError);
	ApiKey = Options.ApiKey;
	BaseUrl = FSvServerClientOptions::NormalizedBaseUrl(Options);
	TimeoutSeconds = Options.TimeoutSeconds;
	Retry = Options.Retry;
	Clock = Options.Clock;
	DelayFn = Options.Delay;
	const FString Sdk = FString::Printf(TEXT("splattervault-unreal/%s"), SPLATTERVAULT_SDK_VERSION);
	const FString Prefix = Options.UserAgentPrefix.TrimStartAndEnd();
	UserAgent = Prefix.IsEmpty() ? Sdk : Prefix + TEXT(" ") + Sdk;
}

FSvServerHttp::~FSvServerHttp()
{
	Kill();
}

FDateTime FSvServerHttp::Now() const
{
	return Clock ? Clock() : FDateTime::UtcNow();
}

FString FSvServerHttp::ToString() const
{
	return FString::Printf(TEXT("FSvServerHttp { BaseUrl = %s }"), *BaseUrl);
}

bool FSvServerHttp::EscapeSegment(const FString& Value, FString& Out)
{
	Out.Reset();
	if (sizeof(TCHAR) == 2)
	{
		// A lone UTF-16 surrogate has no UTF-8: refused (encodeURIComponent and Uri.EscapeDataString throw too).
		for (int32 I = 0; I < Value.Len(); ++I)
		{
			const uint32 C = (uint32)Value[I];
			if (C >= 0xD800 && C <= 0xDBFF)
			{
				if (I + 1 >= Value.Len() || (uint32)Value[I + 1] < 0xDC00 || (uint32)Value[I + 1] > 0xDFFF) return false;
				++I;
			}
			else if (C >= 0xDC00 && C <= 0xDFFF)
			{
				return false;
			}
		}
	}
	const FTCHARToUTF8 Utf8(*Value, Value.Len());
	const uint8* Bytes = (const uint8*)Utf8.Get();
	static const TCHAR Hex[] = TEXT("0123456789ABCDEF");
	Out.Reserve(Utf8.Length() * 3);
	for (int32 I = 0; I < Utf8.Length(); ++I)
	{
		const uint8 B = Bytes[I];
		if (IsUnreserved(B))
		{
			Out.AppendChar((TCHAR)B);
		}
		else
		{
			Out.AppendChar(TEXT('%'));
			Out.AppendChar(Hex[B >> 4]);
			Out.AppendChar(Hex[B & 0xF]);
		}
	}
	return true;
}

bool FSvServerHttp::FillPath(const FString& Template, const TMap<FString, FString>& Values, FString& OutPath, FString& OutError)
{
	OutPath.Reset();
	int32 I = 0;
	while (I < Template.Len())
	{
		const TCHAR C = Template[I];
		if (C != TEXT('{'))
		{
			OutPath.AppendChar(C);
			++I;
			continue;
		}
		int32 Close = INDEX_NONE;
		for (int32 J = I + 1; J < Template.Len(); ++J)
		{
			if (Template[J] == TEXT('}'))
			{
				Close = J;
				break;
			}
		}
		if (Close == INDEX_NONE)
		{
			OutError = TEXT("The operation's path has an unclosed placeholder.");
			return false;
		}
		const FString Name = Template.Mid(I + 1, Close - I - 1);
		// Names are compared case-sensitively (a TMap<FString> key lookup ignores case).
		const FString* Value = nullptr;
		for (const TPair<FString, FString>& P : Values)
		{
			if (P.Key.Equals(Name, ESearchCase::CaseSensitive))
			{
				Value = &P.Value;
				break;
			}
		}
		if (!Value || Value->IsEmpty())
		{
			OutError = Name + TEXT(" is required.");
			return false;
		}
		// Escaping leaves dots alone, and a dot segment would turn the request into another route.
		if (*Value == TEXT(".") || *Value == TEXT(".."))
		{
			OutError = Name + TEXT(" must not be \".\" or \"..\".");
			return false;
		}
		FString Escaped;
		if (!EscapeSegment(*Value, Escaped))
		{
			OutError = Name + TEXT(" is not valid text (a lone UTF-16 surrogate).");
			return false;
		}
		OutPath += Escaped;
		I = Close + 1;
	}
	return true;
}

bool FSvServerHttp::QueryString(const TArray<TPair<FString, FString>>& Query, FString& OutQuery, FString& OutError)
{
	OutQuery.Reset();
	for (const TPair<FString, FString>& Entry : Query)
	{
		// An unset value (empty) is left out, as Node and Unity leave out undefined and null.
		if (Entry.Key.IsEmpty() || Entry.Value.IsEmpty()) continue;
		FString Key, Value;
		if (!EscapeSegment(Entry.Key, Key) || !EscapeSegment(Entry.Value, Value))
		{
			OutError = TEXT("A query value is not valid text (a lone UTF-16 surrogate).");
			return false;
		}
		OutQuery += OutQuery.IsEmpty() ? TEXT("?") : TEXT("&");
		OutQuery += Key + TEXT("=") + Value;
	}
	return true;
}

FString FSvServerHttp::NewIdempotencyKey()
{
	return FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
}

bool FSvServerHttp::IsValidIdempotencyKey(const FString& Key)
{
	if (Key.IsEmpty() || Key.Len() > 128) return false;
	for (const TCHAR C : Key)
	{
		if (C < 0x21 || C > 0x7E) return false;
	}
	return true;
}

void FSvServerHttp::Send(const FSvServerCall& Call, const FSvRequestOptions& Options, const FString& IdempotencyKey,
	TFunction<void(const TSvResult<FSvHttpResponse>&)> Done)
{
	const FSvOperationSpec* Op = SvFindOperation(Call.OperationId);
	if (!Op && !bKilled && bConfigured)
	{
		FSvError E = Refused(TEXT("Unknown operation."));
		E.OperationId = Call.OperationId;
		if (Done) Done(TSvResult<FSvHttpResponse>::Fail(E));
		return;
	}
	if (!Op)
	{
		// Killed or not configured: SendOperation answers that; the operation itself does not matter.
		static const FSvOperationSpec Unknown = {TEXT(""), TEXT(""), TEXT("/"), ESvServerRetry::Never, 0, false, false, false};
		SendOperation(Unknown, Call, Options, IdempotencyKey, MoveTemp(Done));
		return;
	}
	SendOperation(*Op, Call, Options, IdempotencyKey, MoveTemp(Done));
}

void FSvServerHttp::SendOperation(const FSvOperationSpec& Op, const FSvServerCall& Call, const FSvRequestOptions& Options, const FString& IdempotencyKey,
	TFunction<void(const TSvResult<FSvHttpResponse>&)> Done)
{
	TSharedRef<FCallState> State = MakeShared<FCallState>();
	State->OperationId = (Op.Id && *Op.Id) ? FString(Op.Id) : Call.OperationId;
	State->Method = Op.Method ? Op.Method : TEXT("");
	State->Mode = Op.Retry;
	State->bWrite = !Op.bRead;
	State->Done = MoveTemp(Done);

	auto Refuse = [&State](FSvError E)
	{
		State->Stamp(E);
		State->bDone = true;
		TFunction<void(const TSvResult<FSvHttpResponse>&)> Run = MoveTemp(State->Done);
		if (Run) Run(TSvResult<FSvHttpResponse>::Fail(E));
	};

	if (bKilled)
	{
		Refuse(FSvError(0, SvErrorCodes::Shutdown, TEXT("The SplatterVault client was shut down; nothing was sent.")));
		return;
	}
	if (!bConfigured)
	{
		// ConfigError is fixed text from Validate: it never holds the key or the address.
		Refuse(FSvError(0, SvErrorCodes::NotConfigured, ConfigError));
		return;
	}
	const FString Template = Op.Path ? Op.Path : TEXT("");
	if (!Template.StartsWith(TEXT("/")))
	{
		Refuse(Refused(TEXT("The operation's path must start with \"/\" (it is below the base URL).")));
		return;
	}
	FString Error, Query;
	if (!FillPath(Template, Call.PathParams, State->Path, Error))
	{
		State->Path.Reset();
		Refuse(Refused(Error));
		return;
	}
	if (!QueryString(Call.Query, Query, Error))
	{
		Refuse(Refused(Error));
		return;
	}
	State->Url = BaseUrl + State->Path + Query;

	// A caller's extra headers first: the SDK's own are set after them and cannot be replaced.
	for (const TPair<FString, FString>& H : Options.Headers)
	{
		if (!IsHeaderName(H.Key) || !IsHeaderValue(H.Value))
		{
			Refuse(Refused(TEXT("A request header has a name or value that is not plain ASCII text (no line breaks or control characters).")));
			return;
		}
		if (!IsManagedHeader(H.Key)) State->Headers.Add(H.Key, H.Value);
	}
	State->Headers.Add(TEXT("Accept"), TEXT("application/json"));
	State->Headers.Add(TEXT("User-Agent"), UserAgent);
	// A public route gets no key: it needs none, and the key goes nowhere it is not needed. A key-optional one gets it
	// only for a call that asks (one the key changes the answer of).
	if (!Op.bPublic || (Op.bKeyOptional && Call.bWithKey)) State->Headers.Add(TEXT("X-API-Key"), ApiKey);
	if (!Call.BodyJson.IsEmpty())
	{
		State->Headers.Add(TEXT("Content-Type"), TEXT("application/json"));
		State->Body = Call.BodyJson;
	}

	if (Op.Retry == ESvServerRetry::IdempotencyKey)
	{
		const FString Key = IdempotencyKey.IsEmpty() ? NewIdempotencyKey() : IdempotencyKey;
		if (!IsValidIdempotencyKey(Key))
		{
			Refuse(Refused(TEXT("The Idempotency-Key must be 1-128 visible ASCII characters.")));
			return;
		}
		State->IdempotencyKey = Key;
		State->Headers.Add(TEXT("Idempotency-Key"), Key);
	}
	else if (!IdempotencyKey.IsEmpty())
	{
		Refuse(Refused(State->OperationId + TEXT(" takes no Idempotency-Key.")));
		return;
	}

	if (Options.TimeoutSeconds.IsSet())
	{
		const double T = Options.TimeoutSeconds.GetValue();
		if (!FMath::IsFinite(T) || T < 0.001 || T > GMaxSeconds)
		{
			Refuse(Refused(TEXT("TimeoutSeconds must be a finite number above 0 and at most 2147483.647.")));
			return;
		}
		State->TimeoutSeconds = T;
	}
	else
	{
		// The operation's own timeout (60 s slow, 120 s import), or the client's when that is longer.
		State->TimeoutSeconds = Op.TimeoutSeconds > 0 ? FMath::Max(Op.TimeoutSeconds, TimeoutSeconds) : TimeoutSeconds;
	}
	int32 Attempts = Retry.MaxAttempts;
	if (Options.MaxRetries.IsSet())
	{
		const int32 R = Options.MaxRetries.GetValue();
		if (R < 0 || R > GMaxRetries)
		{
			Refuse(Refused(TEXT("MaxRetries must be from 0 to 20.")));
			return;
		}
		Attempts = R + 1;
	}
	State->bConditional = Op.Retry == ESvServerRetry::IfVersion && Call.bEveryOpHasIfVersion;
	const bool bRetryable = Op.Retry == ESvServerRetry::Safe || Op.Retry == ESvServerRetry::IdempotencyKey || State->bConditional;
	State->MaxAttempts = bRetryable ? FMath::Max(1, Attempts) : 1;
	State->AllowedStatuses = Call.AllowedStatuses;
	State->UserCancel = Options.Cancel;

	Start(State);
}

void FSvServerHttp::Start(TSharedRef<FCallState> State)
{
	if (State->UserCancel.IsValid() && State->UserCancel->IsCancelled())
	{
		// Cancelled before the first send: nothing left.
		Abort(State, SvErrorCodes::Aborted);
		return;
	}
	InFlight.Add(State);
	LastCall = State;
	if (State->UserCancel.IsValid())
	{
		// Held weakly: a handle kept by the game never keeps the sender or the call alive.
		const TWeakPtr<FSvServerHttp> WeakSelf = AsShared();
		const TWeakPtr<FCallState> WeakState = State;
		State->UserCancel->OnCancel([WeakSelf, WeakState]()
		{
			const TSharedPtr<FSvServerHttp> Self = WeakSelf.Pin();
			const TSharedPtr<FCallState> Call = WeakState.Pin();
			if (Self.IsValid() && Call.IsValid()) Self->Abort(Call.ToSharedRef(), SvErrorCodes::Aborted);
		});
	}
	SendAttempt(State);
}

void FSvServerHttp::SendAttempt(TSharedRef<FCallState> State)
{
	if (State->bDone || bKilled) return;
	// Held for this whole function: a synchronous answer may run the caller's Done, which may drop the last reference.
	const TSharedRef<FSvServerHttp> Keep = AsShared();
	State->Attempt++;
	const uint32 Id = ++State->AttemptId;
	State->bSendOut = true;

	// A new request for every send (a transport may change the one it gets); the same headers and body each time.
	FSvHttpRequest Request;
	Request.Method = State->Method;
	Request.Url = State->Url;
	Request.Headers = State->Headers;
	Request.Body = State->Body;
	Request.TimeoutSeconds = State->TimeoutSeconds;
	State->SendCancel = MakeShared<FSvCancelHandle>();
	Request.Cancel = State->SendCancel;
	if (Request.Headers.Contains(TEXT("X-API-Key"))) ClampHttpLogging();

	const TWeakPtr<FSvServerHttp> WeakSelf = Keep;
	Transport->Send(Request, [WeakSelf, State, Id](const FSvHttpResponse& Response)
	{
		// The sender is gone: its calls were completed with client_shutdown; the late answer is dropped.
		if (const TSharedPtr<FSvServerHttp> Self = WeakSelf.Pin()) Self->OnAnswer(State, Id, Response);
	});
	// The answer may have come inside Send (and the call may be finished, or on a later attempt). Otherwise the sender
	// holds the send to its timeout itself, even when the transport ignores the request's TimeoutSeconds.
	if (!State->bDone && State->AttemptId == Id && State->bSendOut && !bKilled)
	{
		// Weak: a finished call (its headers and body) is never kept alive by a timer still waiting.
		const TWeakPtr<FCallState> WeakState = State;
		State->TimerId = Wait(State->TimeoutSeconds, [WeakSelf, WeakState, Id]()
		{
			const TSharedPtr<FSvServerHttp> Self = WeakSelf.Pin();
			const TSharedPtr<FCallState> Call = WeakState.Pin();
			if (Self.IsValid() && Call.IsValid())
			{
				Call->TimerId = 0;
				Self->OnAttemptTimeout(Call.ToSharedRef(), Id);
			}
		});
	}
}

void FSvServerHttp::OnAttemptTimeout(TSharedRef<FCallState> State, uint32 AttemptId)
{
	if (State->bDone || bKilled || State->AttemptId != AttemptId || !State->bSendOut) return;
	const TSharedRef<FSvServerHttp> Keep = AsShared();
	State->bSendOut = false;
	// Stops the send; a transport that completes it now (bCancelled) is dropped by OnAnswer (no send is out).
	if (const TSharedPtr<FSvCancelHandle> Stop = State->SendCancel) Stop->Cancel();
	HandleFailure(State, SvServerErrors::NoAnswer(true, State->TimeoutSeconds));
}

void FSvServerHttp::OnAnswer(TSharedRef<FCallState> State, uint32 AttemptId, const FSvHttpResponse& Response)
{
	// A late answer: the call finished (abort, Kill, an earlier error) or this send timed out.
	if (State->bDone || bKilled || State->AttemptId != AttemptId || !State->bSendOut) return;
	const TSharedRef<FSvServerHttp> Keep = AsShared();
	State->bSendOut = false;
	CancelTimer(*State); // this send's timeout

	if (Response.Failure != ESvTransportFailure::None)
	{
		// bCancelled here was not the sender's own stop (that comes after bSendOut is cleared): no answer, like Node.
		HandleFailure(State, SvServerErrors::NoAnswer(Response.Failure == ESvTransportFailure::Timeout, State->TimeoutSeconds));
		return;
	}
	if (Response.bRedirected || (Response.Status >= 300 && Response.Status < 400 && Response.Status != 304))
	{
		// Never followed nor sent again: a redirect would carry X-API-Key to wherever it points, and a 301/302 turns a
		// POST into a GET of another route. Unreal's HTTP stack follows them itself: such an answer (bRedirected) is refused.
		FSvError E = SvServerErrors::Redirect(Response);
		State->Stamp(E);
		E.OutcomeUnknown = State->bWrite && State->bUnknownSoFar;
		Finish(State, TSvResult<FSvHttpResponse>::Fail(E));
		return;
	}
	if (State->AllowedStatuses.Contains(Response.Status))
	{
		Finish(State, TSvResult<FSvHttpResponse>::Ok(Response));
		return;
	}
	if (Response.IsSuccess())
	{
		if (Response.Status == 204 || Response.Body.TrimStartAndEnd().IsEmpty() || SvServerErrors::IsJson(Response.Body))
		{
			Finish(State, TSvResult<FSvHttpResponse>::Ok(Response));
			return;
		}
		// A 2xx that is not JSON (a captive portal, a proxy, a cut answer) settles nothing: on any write the change may
		// or may not have been applied, so the outcome is unknown (also on a first send). Unity preview.9.
		FSvError E = SvServerErrors::InvalidResponse(Response);
		State->Stamp(E);
		E.OutcomeUnknown = State->bWrite;
		Finish(State, TSvResult<FSvHttpResponse>::Fail(E));
		return;
	}
	HandleFailure(State, SvServerErrors::FromAnswer(Response, Now()));
}

void FSvServerHttp::HandleFailure(TSharedRef<FCallState> State, FSvError Error)
{
	State->Stamp(Error);
	if (State->bWrite && (Error.IsNetworkError() || SvServerErrors::IsOutcomeUnknownStatus(Error.Status))) State->bUnknownSoFar = true;

	// A resent change that meets a conflict with its own earlier send.
	const bool bResentConflict = State->Attempt > 1 && Error.Status == 409;
	if (State->bConditional && bResentConflict && Error.Is(TEXT("version_conflict")))
	{
		// The second send of an ifVersion write: the first may have been applied after all (its own new version).
		Finish(State, TSvResult<FSvHttpResponse>::Fail(SvServerErrors::OutcomeUnknownFrom(Error)));
		return;
	}
	// The same key with a byte-identical body can only conflict with its own send still in progress.
	const bool bInProgress = State->Mode == ESvServerRetry::IdempotencyKey && bResentConflict && Error.Is(TEXT("idempotency_conflict"));

	bool bTransient = Error.IsTransient() || bInProgress;
	// ifVersion writes: only an answer that proves nothing was applied may be sent again (unknown-outcome rule).
	if (State->bConditional && !SvServerErrors::ProvesNotApplied(Error.Status)) bTransient = false;

	// Node's retryDelay: a Retry-After is never shortened, and one longer than MaxRetryAfterSeconds is not waited out.
	bool bRetry = State->Attempt < State->MaxAttempts && bTransient;
	double WaitSeconds = 0;
	if (bRetry)
	{
		if (Error.HasRetryAfter)
		{
			bRetry = Error.RetryAfterSeconds <= Retry.MaxRetryAfterSeconds;
			WaitSeconds = FMath::Max(0.0, (double)Error.RetryAfterSeconds);
		}
		else
		{
			WaitSeconds = Retry.Backoff(State->Attempt);
		}
	}
	if (!bRetry)
	{
		Error.OutcomeUnknown = State->bWrite && (State->bUnknownSoFar || bInProgress);
		Finish(State, TSvResult<FSvHttpResponse>::Fail(Error));
		return;
	}
	const TWeakPtr<FSvServerHttp> WeakSelf = AsShared();
	// Weak: the call stays alive through InFlight while it waits; once finished (abort, Kill) the wait holds nothing.
	const TWeakPtr<FCallState> WeakState = State;
	State->TimerId = Wait(WaitSeconds, [WeakSelf, WeakState]()
	{
		const TSharedPtr<FSvServerHttp> Self = WeakSelf.Pin();
		const TSharedPtr<FCallState> Call = WeakState.Pin();
		if (!Self.IsValid() || !Call.IsValid()) return;
		Call->TimerId = 0;
		if (!Call->bDone) Self->SendAttempt(Call.ToSharedRef());
	});
}

void FSvServerHttp::Abort(TSharedRef<FCallState> State, const TCHAR* Code)
{
	if (State->bDone) return;
	const bool bShutdown = FCString::Strcmp(Code, SvErrorCodes::Shutdown) == 0;
	// A send that was out may have arrived; between sends, only an earlier unknown outcome counts.
	const bool bUnknown = State->bWrite && (State->bSendOut || State->bUnknownSoFar);
	FSvError E(0, Code,
		bShutdown ? (bUnknown ? TEXT("The SplatterVault client was shut down while a send was out: it may have been applied.")
		                      : TEXT("The SplatterVault client was shut down before an answer arrived."))
		          : (bUnknown ? TEXT("The SplatterVault call was cancelled while a send was out: it may have been applied.")
		                      : TEXT("The SplatterVault call was cancelled.")));
	State->Stamp(E);
	E.OutcomeUnknown = bUnknown;
	State->bSendOut = false;
	// Stops the send that is out; its completion (perhaps right inside Cancel) is dropped: no send is out any more.
	if (const TSharedPtr<FSvCancelHandle> Stop = State->SendCancel) Stop->Cancel();
	Finish(State, TSvResult<FSvHttpResponse>::Fail(E));
}

void FSvServerHttp::Finish(const TSharedRef<FCallState>& State, const TSvResult<FSvHttpResponse>& Result)
{
	if (State->bDone) return;
	State->bDone = true;
	State->bSendOut = false;
	CancelTimer(*State);
	InFlight.Remove(State);
	TFunction<void(const TSvResult<FSvHttpResponse>&)> Run = MoveTemp(State->Done);
	State->Done = nullptr;
	// Last: Done may kill or destroy the sender; nothing here touches it afterwards.
	if (Run) Run(Result);
}

void FSvServerHttp::Kill()
{
	// A Done below may drop the owner's last reference: keep the sender alive to the end of the loop (not while it is
	// already being destroyed: the destructor calls Kill).
	const TSharedPtr<FSvServerHttp> Keep = DoesSharedInstanceExist() ? TSharedPtr<FSvServerHttp>(AsShared()) : nullptr;
	bKilled = true;
	Timers->RemoveAll();
	TArray<TSharedRef<FCallState>> Calls = MoveTemp(InFlight);
	InFlight.Reset();
	for (const TSharedRef<FCallState>& State : Calls)
	{
		Abort(State, SvErrorCodes::Shutdown);
	}
}

uint64 FSvServerHttp::Wait(double Seconds, TFunction<void()> Then)
{
	if (bKilled) return 0;
	if (DelayFn)
	{
		DelayFn(Seconds, MoveTemp(Then));
		return 0;
	}
	return Timers->Add(Timers, Seconds, MoveTemp(Then));
}

void FSvServerHttp::CancelTimer(FCallState& State)
{
	const uint64 Id = State.TimerId;
	State.TimerId = 0;
	if (Id != 0) Timers->Remove(Id);
}

void FSvServerHttp::ClampHttpLogging()
{
#if !NO_LOGGING
	if (LogHttp.GetVerbosity() > ELogVerbosity::Log)
	{
		LogHttp.SetVerbosity(ELogVerbosity::Log);
		if (!bWarnedHttpLog)
		{
			bWarnedHttpLog = true;
			UE_LOG(LogSplatterVaultServer, Warning,
				TEXT("LogHttp verbose logging was lowered to Log: Unreal's HTTP module prints every request header at Verbose, and the organization API key must not be printed."));
		}
	}
#endif
}
#endif
