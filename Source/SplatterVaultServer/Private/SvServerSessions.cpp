// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerSessions.h"

#include "SvConstants.h"
#include "SvServerCalls.h"
#include "SvServerHttp.h"
#include "SvServerSessionJson.h"

using namespace SvServerCalls;

namespace
{
	using FQuery = TArray<TPair<FString, FString>>;

	FString OptionalId(bool bHas, int64 Value)
	{
		return bHas ? Id(Value) : FString();
	}

	FSvServerCall Call(const TCHAR* OperationId, const FString& BodyJson = FString(), FQuery Query = FQuery())
	{
		FSvServerCall C;
		C.OperationId = OperationId;
		C.BodyJson = BodyJson;
		C.Query = MoveTemp(Query);
		return C;
	}

	FQuery SessionsQuery(const FSvSessionListFilter& Filter)
	{
		FQuery Q;
		Q.Emplace(TEXT("organizationId"), OptionalId(Filter.HasOrganizationId, Filter.OrganizationId));
		Q.Emplace(TEXT("status"), Filter.Status);
		return Q;
	}

	/** { "friendlyName": "..." } (Unity FriendlyNameBody). */
	FString RenameBody(const FString& FriendlyName)
	{
		SvServerJson::FObjectWriter W;
		W.String(TEXT("friendlyName"), FriendlyName);
		return W.Close();
	}

	/** Unity sends an empty object as the body of stop and cancel-schedule (Node sends none). */
	const TCHAR* GEmptyBody = TEXT("{}");

	/** A create body, or the reason it is refused (a launch-argument value that is not JSON). */
	bool CreateBody(const FSvCreateCreditSessionRequest& Body, FString& OutJson, FString& OutError)
	{
		const FString Bad = SvServerJson::FirstBadRawValue(Body.EnvironmentVariablesJson);
		if (!Bad.IsEmpty())
		{
			OutError = FString::Printf(TEXT("EnvironmentVariablesJson[%s] is not one JSON value (use SetVariable)."), *Bad);
			return false;
		}
		OutJson = SvServerJson::WriteBody(Body);
		return true;
	}

	bool RescheduleBody(const FSvRescheduleSessionRequest& Body, FString& OutJson, FString& OutError)
	{
		if (Body.ClearScheduledEndTime && !Body.ScheduledEndTime.IsEmpty())
		{
			OutError = TEXT("Give a ScheduledEndTime or ClearScheduledEndTime, not both.");
			return false;
		}
		OutJson = SvServerJson::WriteBody(Body);
		return true;
	}

	template <typename T>
	TSvFuture<T> CreateSession(const TSharedRef<FSvServerHttp>& Http, const TCHAR* OperationId, const FSvCreateCreditSessionRequest& Body, const FSvRequestOptions& Options)
	{
		FString Json, Error;
		if (!CreateBody(Body, Json, Error)) return Failed<T>(Refused(Error, OperationId));
		return SendObject<T>(Http, Call(OperationId, Json), Options);
	}

	TSvFuture<FSvServerSession> RescheduleSession(const TSharedRef<FSvServerHttp>& Http, const TCHAR* OperationId, int64 SessionId,
		const FSvRescheduleSessionRequest& Body, const FSvRequestOptions& Options)
	{
		FString Json, Error;
		FSvServerCall C = At(OperationId, TEXT("sessionId"), Id(SessionId));
		if (!RescheduleBody(Body, Json, Error)) return Failed<FSvServerSession>(Refused(Error, OperationId, C.PathParams));
		C.BodyJson = Json;
		return SendObject<FSvServerSession>(Http, C, Options);
	}

	// ─── WaitUntilReady ─────────────────────────────────────────────────────────────────────────────────────────────

	constexpr int32 GMaxPollIntervalMs = 10000;
	constexpr int32 GMaxConsecutivePollFailures = 3;
	const TCHAR* GGetOp = TEXT("sessions.get");

	/**
	 * One WaitUntilReady (Unity preview.9 SplatterVaultClient.WaitUntilReadyAsync): reads the session, decides, waits on
	 * the sender's timer, reads again. Held by the read in flight or the timer waiting; the sender is held weakly, so a
	 * wait never keeps a destroyed client's sender alive.
	 */
	struct FWaitUntilReady : TSharedFromThis<FWaitUntilReady>
	{
		TWeakPtr<FSvServerHttp> Http;
		int64 SessionId = 0;
		FSvWaitUntilReadyOptions Wait;
		FSvRequestOptions Options;
		TSharedRef<TPromiseBox<FSvReadySession>> Box = MakeShared<TPromiseBox<FSvReadySession>>();

		FDateTime GiveUpAt;
		int32 IntervalMs = 0;
		int32 MaxIntervalMs = 0;
		bool bWaitForConnection = false;
		int32 Failures = 0;
		bool bHasLast = false;
		FSvServerSession Last;
		FString LastJson;
		FString LastMissing;

		bool IsDone() const { return Box->IsSet(); }

		FString IdText() const { return Id(SessionId); }

		TMap<FString, FString> PathParams() const
		{
			TMap<FString, FString> P;
			P.Add(TEXT("id"), IdText());
			return P;
		}

		void Fail(const FSvError& Error) { Box->Set(TSvResult<FSvReadySession>::Fail(Error)); }

		/** Unity's WaitCancelled: aborted, with the read's operation, method and path. */
		void Abort()
		{
			if (IsDone()) return;
			Fail(Stamp(FSvError(0, SvErrorCodes::Aborted, TEXT("The SplatterVault call was cancelled.")), GGetOp, PathParams()));
		}

		/** session_ended / wait_timeout, with Unity's SessionWaitException fields in DetailsJson. */
		void FailWait(const TCHAR* Code, const FString& Message)
		{
			SvServerJson::FObjectWriter W;
			W.Int64(TEXT("sessionId"), SessionId);
			if (bHasLast && !Last.Status.IsEmpty()) W.String(TEXT("sessionStatus"), Last.Status);
			else W.Null(TEXT("sessionStatus"));
			if (bHasLast && !Last.StopReason.IsEmpty()) W.String(TEXT("stopReason"), Last.StopReason);
			else W.Null(TEXT("stopReason"));
			if (bHasLast) W.RawJson(TEXT("session"), LastJson);
			else W.Null(TEXT("session"));
			FSvError E(0, Code, Message);
			E.DetailsJson = W.Close();
			Fail(E);
		}

		void Start()
		{
			const TSharedPtr<FSvServerHttp> H = Http.Pin();
			GiveUpAt = H->Now() + FTimespan::FromMilliseconds((double)Wait.TimeoutMs);
			if (Options.Cancel.IsValid())
			{
				// Weak: the game's handle never keeps a finished wait alive.
				const TWeakPtr<FWaitUntilReady> Weak = AsShared();
				Options.Cancel->OnCancel([Weak]()
				{
					if (const TSharedPtr<FWaitUntilReady> Self = Weak.Pin()) Self->Abort();
				});
				if (IsDone()) return;
			}
			Poll();
		}

		void Poll()
		{
			if (IsDone()) return;
			const TSharedPtr<FSvServerHttp> H = Http.Pin();
			if (!H.IsValid())
			{
				Fail(FSvError(0, SvErrorCodes::Shutdown, TEXT("The SplatterVault client was shut down before an answer arrived.")));
				return;
			}
			// This read may take at most the time left (and at least 1 ms), never longer than the client's timeout.
			const double Remaining = (GiveUpAt - H->Now()).GetTotalSeconds();
			FSvRequestOptions ReadOptions = Options;
			ReadOptions.TimeoutSeconds = FMath::Max(0.001, FMath::Min(H->GetTimeoutSeconds(), Remaining));

			FSvServerCall C = At(GGetOp, TEXT("id"), IdText());
			C.Query.Emplace(TEXT("slim"), TEXT("true"));
			const TSharedRef<FWaitUntilReady> Self = AsShared();
			H->Send(C, ReadOptions, FString(), [Self](const TSvResult<FSvHttpResponse>& R) { Self->OnRead(R); });
		}

		void OnRead(const TSvResult<FSvHttpResponse>& R)
		{
			if (IsDone()) return;
			const TSharedPtr<FSvServerHttp> H = Http.Pin();
			if (!H.IsValid())
			{
				Fail(FSvError(0, SvErrorCodes::Shutdown, TEXT("The SplatterVault client was shut down before an answer arrived.")));
				return;
			}
			if (R.IsError())
			{
				const FSvError& E = R.GetError();
				// A transient failure (after the sender's own retries) is tolerated a couple of times; anything else is real.
				if (E.Is(SvErrorCodes::Aborted) || !E.IsTransient() || ++Failures >= GMaxConsecutivePollFailures || H->Now() >= GiveUpAt)
				{
					Fail(E);
					return;
				}
			}
			else
			{
				Failures = 0;
				const FSvHttpResponse& Answer = R.GetValue();
				FSvRawJson Json;
				FSvServerSession Session;
				if (!Json.Parse(Answer.Body) || !SvJsonRead(Json, Json.Root(), Session))
				{
					FSvError E = InvalidAnswer(Answer, GGetOp, PathParams(), TEXT("an object"));
					E.Message = FString::Printf(TEXT("The API answered no session %s (HTTP %d)."), *IdText(), Answer.Status);
					Fail(E);
					return;
				}
				bHasLast = true;
				Last = Session;
				LastJson = Json.Raw(Json.Root());
				if (Wait.OnPoll) Wait.OnPoll(Session);
				if (IsDone()) return; // OnPoll cancelled
				if (Session.Status == TEXT("Not Active"))
				{
					const FString Reason = Session.StopReason.IsEmpty() ? FString() : FString::Printf(TEXT(" (stop reason: %s)"), *Session.StopReason);
					FailWait(SvSessionWaitCodes::SessionEnded, FString::Printf(TEXT("session %s ended before it was ready%s"), *IdText(), *Reason));
					return;
				}
				LastMissing = StillWaitingFor(Session, Json, H->Now());
				if (LastMissing.IsEmpty())
				{
					FSvReadySession Ready;
					Ready.Session = Session;
					Ready.JoinHost = Session.JoinHost();
					Ready.HasJoinPort = Session.JoinPort(Ready.JoinPort);
					Ready.Url = SvConnectionUrl(Session);
					Box->Set(TSvResult<FSvReadySession>::Ok(MoveTemp(Ready)));
					return;
				}
			}

			const double LeftMs = (GiveUpAt - H->Now()).GetTotalMilliseconds();
			if (LeftMs <= 0)
			{
				const FString Detail = bHasLast && Last.Status == TEXT("Active") && !LastMissing.IsEmpty() ? TEXT(", ") + LastMissing : FString();
				const FString State = bHasLast ? FString::Printf(TEXT(" (last status: %s%s)"), Last.Status.IsEmpty() ? TEXT("null") : *Last.Status, *Detail) : FString();
				FailWait(SvSessionWaitCodes::WaitTimeout,
					FString::Printf(TEXT("session %s was not ready within %d ms%s"), *IdText(), Wait.TimeoutMs, *State));
				return;
			}
			const double WaitMs = FMath::Min((double)IntervalMs, LeftMs);
			// JavaScript's Math.round (half up), as Node and Unity.
			IntervalMs = (int32)FMath::Min(FMath::FloorToDouble(IntervalMs * 1.5 + 0.5), (double)MaxIntervalMs);
			const TSharedRef<FWaitUntilReady> Self = AsShared();
			H->After(WaitMs / 1000.0, [Self]() { Self->Poll(); });
		}

		/** What the session still lacks (empty: it is ready). Unity StillWaitingFor. */
		FString StillWaitingFor(const FSvServerSession& Session, const FSvRawJson& Json, const FDateTime& Now) const
		{
			if (Session.Status != TEXT("Active")) return TEXT("not Active yet");
			if (Wait.WaitForGameReady && !GameReady(Session, Json, Now)) return TEXT("game not ready yet");
			if (bWaitForConnection && (!Session.HasConnection || Session.Connection.Host.IsEmpty() || !Session.Connection.HasPrimaryPort))
			{
				return TEXT("no connection port yet");
			}
			if (Wait.RequireSecureUrl && SvConnectionUrl(Session).IsEmpty())
			{
				return TEXT("no wss:// url yet: is Browser players (secure WebSockets) turned on for this game?");
			}
			return FString();
		}

		/** The game said ready, or the answer has no "ready" at all (an older API), or its ready deadline passed. */
		static bool GameReady(const FSvServerSession& Session, const FSvRawJson& Json, const FDateTime& Now)
		{
			if (Session.HasReady && Session.Ready) return true;
			// Node's "ready === undefined": the field is absent. A "ready": null is not that, and waits for the deadline.
			if (Json.Member(Json.Root(), TEXT("ready")) == FSvRawJson::None) return true;
			FDateTime Deadline;
			return !Session.ReadyDeadlineAt.IsEmpty() && FDateTime::ParseIso8601(*Session.ReadyDeadlineAt, Deadline) && Now >= Deadline;
		}
	};
}

// ─── FSvServerSubscriptionSessions ──────────────────────────────────────────────────────────────────────────────────────

FSvServerSubscriptionSessions::FSvServerSubscriptionSessions(const TSharedRef<FSvServerHttp>& InHttp)
	: Http(InHttp)
{
}

TSvFuture<FSvServerSession> FSvServerSubscriptionSessions::Create(const FSvCreateSubscriptionSessionRequest& Body, const FSvRequestOptions& Options)
{
	return CreateSession<FSvServerSession>(Http, TEXT("sessions.createSubscription"), Body, Options);
}

TSvFuture<TArray<FSvServerSession>> FSvServerSubscriptionSessions::List(const FSvSessionListFilter& Filter, const FSvRequestOptions& Options)
{
	return SendArray<FSvServerSession>(Http, Call(TEXT("sessions.listSubscription"), FString(), SessionsQuery(Filter)), Options);
}

TSvFuture<FSvServerSession> FSvServerSubscriptionSessions::Stop(int64 SessionId, const FSvRequestOptions& Options)
{
	return SendObject<FSvServerSession>(Http, At(TEXT("sessions.stopSubscription"), TEXT("sessionId"), Id(SessionId), GEmptyBody), Options);
}

TSvFuture<FSvServerSession> FSvServerSubscriptionSessions::Rename(int64 SessionId, const FString& FriendlyName, const FSvRequestOptions& Options)
{
	return SendObject<FSvServerSession>(Http, At(TEXT("sessions.renameSubscription"), TEXT("sessionId"), Id(SessionId), RenameBody(FriendlyName)), Options);
}

TSvFuture<FSvServerSession> FSvServerSubscriptionSessions::Reschedule(int64 SessionId, const FSvRescheduleSessionRequest& Body, const FSvRequestOptions& Options)
{
	return RescheduleSession(Http, TEXT("sessions.rescheduleSubscription"), SessionId, Body, Options);
}

TSvFuture<FSvCancelScheduleResult> FSvServerSubscriptionSessions::CancelSchedule(int64 SessionId, const FSvRequestOptions& Options)
{
	return SendObject<FSvCancelScheduleResult>(Http, At(TEXT("sessions.cancelScheduledSubscription"), TEXT("sessionId"), Id(SessionId), GEmptyBody), Options);
}

// ─── FSvServerSessions ──────────────────────────────────────────────────────────────────────────────────────────────────

FSvServerSessions::FSvServerSessions(const TSharedRef<FSvServerHttp>& InHttp)
	: Http(InHttp)
	, SubscriptionSessions(InHttp)
{
}

TSvFuture<FSvServerSession> FSvServerSessions::Create(const FSvCreateCreditSessionRequest& Body, const FSvRequestOptions& Options)
{
	return CreateSession<FSvServerSession>(Http, TEXT("sessions.createCredit"), Body, Options);
}

TSvFuture<TArray<FSvServerSession>> FSvServerSessions::List(const FSvSessionListFilter& Filter, const FSvRequestOptions& Options)
{
	return SendArray<FSvServerSession>(Http, Call(TEXT("sessions.listCredit"), FString(), SessionsQuery(Filter)), Options);
}

TSvFuture<FSvServerSession> FSvServerSessions::Get(int64 SessionId, const FSvGetSessionQuery& Query, const FSvRequestOptions& Options)
{
	FSvServerCall C = At(TEXT("sessions.get"), TEXT("id"), Id(SessionId));
	C.Query.Emplace(TEXT("slim"), Query.Slim ? TEXT("true") : TEXT(""));
	return SendObject<FSvServerSession>(Http, C, Options);
}

TSvFuture<FSvReadySession> FSvServerSessions::WaitUntilReady(int64 SessionId, const FSvWaitUntilReadyOptions& WaitOptions, const FSvRequestOptions& Options)
{
	TMap<FString, FString> Path;
	Path.Add(TEXT("id"), Id(SessionId));
	// Checked before anything is read (Unity: ArgumentOutOfRangeException).
	if (WaitOptions.TimeoutMs < 1)
	{
		return Failed<FSvReadySession>(Refused(FString::Printf(TEXT("TimeoutMs must be 1 to 2147483647 ms (got %d)."), WaitOptions.TimeoutMs), GGetOp, Path));
	}
	if (WaitOptions.IntervalMs < 250 || WaitOptions.IntervalMs > 60000)
	{
		return Failed<FSvReadySession>(Refused(FString::Printf(TEXT("IntervalMs must be 250 to 60000 ms (got %d)."), WaitOptions.IntervalMs), GGetOp, Path));
	}
	const TSharedRef<FWaitUntilReady> W = MakeShared<FWaitUntilReady>();
	W->Http = Http;
	W->SessionId = SessionId;
	W->Wait = WaitOptions;
	W->Options = Options;
	W->IntervalMs = WaitOptions.IntervalMs;
	W->MaxIntervalMs = FMath::Max(GMaxPollIntervalMs, WaitOptions.IntervalMs);
	W->bWaitForConnection = WaitOptions.WaitForConnection || WaitOptions.RequireSecureUrl;
	TSvFuture<FSvReadySession> Future = W->Box->GetFuture();
	W->Start();
	return Future;
}

TSvFuture<TArray<FSvServerSession>> FSvServerSessions::ListMine(const FSvMySessionsFilter& Filter, const FSvRequestOptions& Options)
{
	FQuery Q;
	Q.Emplace(TEXT("gameType"), Filter.GameType);
	Q.Emplace(TEXT("status"), Filter.Status);
	return SendArray<FSvServerSession>(Http, Call(TEXT("sessions.listMine"), FString(), MoveTemp(Q)), Options);
}

TSvFuture<FSvStopSessionResult> FSvServerSessions::Stop(int64 SessionId, const FSvRequestOptions& Options)
{
	return SendObject<FSvStopSessionResult>(Http, At(TEXT("sessions.stopCredit"), TEXT("sessionId"), Id(SessionId), GEmptyBody), Options);
}

TSvFuture<FSvDeleteSessionResult> FSvServerSessions::DeletePending(int64 SessionId, const FSvRequestOptions& Options)
{
	// A DELETE with no body (Node and Unity send none), on the /subscriptions path whatever the session's type.
	return SendObject<FSvDeleteSessionResult>(Http, At(TEXT("sessions.deletePending"), TEXT("sessionId"), Id(SessionId)), Options);
}

TSvFuture<FSvServerSession> FSvServerSessions::Rename(int64 SessionId, const FString& FriendlyName, const FSvRequestOptions& Options)
{
	return SendObject<FSvServerSession>(Http, At(TEXT("sessions.renameCredit"), TEXT("sessionId"), Id(SessionId), RenameBody(FriendlyName)), Options);
}

TSvFuture<FSvServerSession> FSvServerSessions::Reschedule(int64 SessionId, const FSvRescheduleSessionRequest& Body, const FSvRequestOptions& Options)
{
	return RescheduleSession(Http, TEXT("sessions.rescheduleCredit"), SessionId, Body, Options);
}

TSvFuture<FSvCancelScheduleResult> FSvServerSessions::CancelSchedule(int64 SessionId, const FSvRequestOptions& Options)
{
	return SendObject<FSvCancelScheduleResult>(Http, At(TEXT("sessions.cancelScheduledCredit"), TEXT("sessionId"), Id(SessionId), GEmptyBody), Options);
}

// ─── FSvServerGames ─────────────────────────────────────────────────────────────────────────────────────────────────────

FSvServerGames::FSvServerGames(const TSharedRef<FSvServerHttp>& InHttp)
	: Http(InHttp)
{
}

TSvFuture<TArray<FSvLaunchArgument>> FSvServerGames::GetConfigurableArgs(const FString& Game, const FSvRequestOptions& Options)
{
	// An empty game is refused by the sender before sending (invalid_argument), as Unity's "gameKey is required".
	return SendArray<FSvLaunchArgument>(Http, At(TEXT("games.getConfigurableArgs"), TEXT("id"), Game), Options);
}

// ─── FSvServerPools ─────────────────────────────────────────────────────────────────────────────────────────────────────

FSvServerPools::FSvServerPools(const TSharedRef<FSvServerHttp>& InHttp)
	: Http(InHttp)
{
}

TSvFuture<TArray<FSvServerPool>> FSvServerPools::List(const FSvServerPoolListFilter& Filter, const FSvRequestOptions& Options)
{
	FQuery Q;
	Q.Emplace(TEXT("organizationId"), OptionalId(Filter.HasOrganizationId, Filter.OrganizationId));
	return SendArray<FSvServerPool>(Http, Call(TEXT("serverPools.list"), FString(), MoveTemp(Q)), Options);
}

TSvFuture<FSvPoolClaimResult> FSvServerPools::Claim(int64 PoolId, const FSvPoolClaimRequest& Body, const FSvRequestOptions& Options)
{
	FSvServerCall C = At(TEXT("serverPools.claim"), TEXT("id"), Id(PoolId));
	const FString Bad = SvServerJson::FirstBadRawValue(Body.ArgOverridesJson);
	if (!Bad.IsEmpty())
	{
		return Failed<FSvPoolClaimResult>(Refused(FString::Printf(TEXT("ArgOverridesJson[%s] is not one JSON value (use SetArg)."), *Bad), C.OperationId, C.PathParams));
	}
	C.BodyJson = SvServerJson::WriteBody(Body);
	return SendObject<FSvPoolClaimResult>(Http, C, Options);
}

// ─── Free functions ─────────────────────────────────────────────────────────────────────────────────────────────────────

bool SvPoolClaimConflict(const FSvError& Error, FSvPoolClaimConflict& Out)
{
	Out = FSvPoolClaimConflict();
	if (Error.Status != 409 || Error.OperationId != TEXT("serverPools.claim")) return false;
	// Node: /\bretry\s*[.!]?\s*$/i on the answer's message.
	FString M = Error.Message.TrimEnd();
	if (M.EndsWith(TEXT(".")) || M.EndsWith(TEXT("!"))) M.LeftChopInline(1);
	M.TrimEndInline();
	bool bBusy = false;
	if (M.EndsWith(TEXT("retry"), ESearchCase::IgnoreCase))
	{
		const int32 Before = M.Len() - 6;
		bBusy = Before < 0 || !(FChar::IsAlnum(M[Before]) || M[Before] == TEXT('_'));
	}
	Out.Kind = bBusy ? ESvPoolClaimConflictKind::Busy : ESvPoolClaimConflictKind::NoWarmServer;
	Out.Name = bBusy ? TEXT("busy") : TEXT("no_warm_server");
	return true;
}

FString SvConnectionUrl(const FSvSessionConnection& Connection)
{
	return Connection.Url;
}

FString SvConnectionUrl(const FSvServerSession& Session)
{
	return Session.HasConnection ? SvConnectionUrl(Session.Connection) : FString();
}

bool SvSessionWaitDetails(const FSvError& Error, FSvSessionWaitDetails& Out)
{
	Out = FSvSessionWaitDetails();
	if (!Error.Is(SvSessionWaitCodes::SessionEnded) && !Error.Is(SvSessionWaitCodes::WaitTimeout)) return false;
	FSvRawJson R;
	if (!R.Parse(Error.DetailsJson)) return false;
	SvServerJson::FObjectReader O(R, R.Root());
	O.Int64(TEXT("sessionId"), Out.SessionId);
	O.String(TEXT("sessionStatus"), Out.SessionStatus);
	O.String(TEXT("stopReason"), Out.StopReason);
	O.Object(TEXT("session"), Out.HasSession, Out.Session);
	return O.Ok();
}
#endif
