// Copyright (c) SplatterVault. Licensed under the MIT License.

// The keyed sender (FSvServerHttp): headers, URL building, retries per mode, Idempotency-Key, timeouts, error mapping,
// redirect refusal, cancel and shutdown, and that the API key never leaves through a log line or an error.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerHttp.h"
#include "Tests/SvServerTestSupport.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SvConstants.h"
#include "SvServerErrors.h"
#include "Http.h"

#include <limits>

namespace
{
	const TCHAR* GKey = TEXT("sv_org_SECRET_9f8e7d6c5b4a");
	const TCHAR* GBase = TEXT("https://splattervault.com/rest");

	using FResult = TSvResult<FSvHttpResponse>;

	/** A sender over a fake transport and fake timers (instant by default), with a fixed clock and jitter. */
	struct FRig
	{
		TSharedRef<SvServerTest::FFakeTransport> Transport = MakeShared<SvServerTest::FFakeTransport>();
		SvServerTest::FFakeTimers Timers;
		FSvServerClientOptions Options;
		FDateTime Now = FDateTime(2026, 12, 15, 12, 0, 0);
		TSharedPtr<FSvServerHttp> Http;

		FRig()
		{
			Options.ApiKey = GKey;
			Options.BaseUrl = GBase;
			Options.Transport = Transport;
			Options.Delay = Timers.Delay();
			Options.Clock = [this]() { return Now; };
			Options.Retry.Random = []() { return 1.0; };
		}

		FSvServerHttp& Make()
		{
			Http = MakeShared<FSvServerHttp>(Options);
			return *Http;
		}

		/** Answers the requests with Seq in order (the last one again once it runs out). */
		void Answer(TArray<FSvHttpResponse> Seq)
		{
			TSharedRef<int32> N = MakeShared<int32>(0);
			Transport->Handler = [Seq, N](const FSvHttpRequest&)
			{
				const int32 I = FMath::Min(*N, Seq.Num() - 1);
				++*N;
				return Seq[I];
			};
		}

		void Answer(const FSvHttpResponse& R) { Answer(TArray<FSvHttpResponse>{R}); }
	};

	struct FOutcome
	{
		int32 Calls = 0;
		FResult Result;
	};

	TSharedRef<FOutcome> Run(FSvServerHttp& Http, const FSvServerCall& Call, const FSvRequestOptions& Options = FSvRequestOptions(), const FString& Key = FString())
	{
		TSharedRef<FOutcome> Out = MakeShared<FOutcome>();
		Http.Send(Call, Options, Key, [Out](const FResult& R)
		{
			Out->Calls++;
			Out->Result = R;
		});
		return Out;
	}

	FSvServerCall Call(const TCHAR* Op, TMap<FString, FString> Params = TMap<FString, FString>(), const FString& Body = FString())
	{
		FSvServerCall C;
		C.OperationId = Op;
		C.PathParams = MoveTemp(Params);
		C.BodyJson = Body;
		return C;
	}

	FSvHttpResponse Answer(int32 Status, const FString& Body = FString(), TMap<FString, FString> Headers = TMap<FString, FString>())
	{
		return FSvHttpResponse::Make(Status, Body, Headers);
	}

	FSvHttpResponse NoAnswer()
	{
		return FSvHttpResponse::Failed(ESvTransportFailure::Network);
	}

	FSvRequestOptions Retries(int32 N)
	{
		FSvRequestOptions O;
		O.MaxRetries = N;
		return O;
	}

	/** The header's value, or "<none>" (so a failing test never dereferences null). */
	FString Header(const FSvHttpRequest& R, const TCHAR* Name)
	{
		const FString* V = R.Headers.Find(Name);
		return V ? *V : FString(TEXT("<none>"));
	}

	bool Has(const FSvHttpRequest& R, const TCHAR* Name)
	{
		return R.Headers.Contains(Name);
	}

	/** The last request, or an empty one (so a failing test never indexes an empty array). */
	const FSvHttpRequest& Last(const SvServerTest::FFakeTransport& T)
	{
		static const FSvHttpRequest None;
		return T.Requests.Num() > 0 ? T.Requests.Last() : None;
	}

	TMap<FString, FString> P(const TCHAR* K, const FString& V)
	{
		TMap<FString, FString> M;
		M.Add(K, V);
		return M;
	}

	TPair<FString, FString> Q(const TCHAR* K, const TCHAR* V)
	{
		return TPair<FString, FString>(K, V);
	}

	bool SameWaits(const TArray<double>& A, const TArray<double>& B)
	{
		if (A.Num() != B.Num()) return false;
		for (int32 I = 0; I < A.Num(); ++I)
		{
			if (!FMath::IsNearlyEqual(A[I], B[I], 1e-9)) return false;
		}
		return true;
	}

	TMap<FString, FString> P2(const TCHAR* K1, const FString& V1, const TCHAR* K2, const FString& V2)
	{
		TMap<FString, FString> M;
		M.Add(K1, V1);
		M.Add(K2, V2);
		return M;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerHttpKeyHeaderRulesTest, "SplatterVault.Server.Unit.Http.KeyHeaderRules", SV_SERVER_TEST_FLAGS)
bool FSvServerHttpKeyHeaderRulesTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(Answer(200, TEXT("{}")));
	FSvServerHttp& Http = Rig.Make();

	FSvRequestOptions Extra;
	Extra.Headers.Add(TEXT("x-api-key"), TEXT("sv_org_OTHER"));
	Extra.Headers.Add(TEXT("Accept"), TEXT("text/html"));
	Extra.Headers.Add(TEXT("X-Trace"), TEXT("t1"));

	TestEqual(TEXT("keyed op answers"), Run(Http, Call(TEXT("billing.getCredits")), Extra)->Result.IsOk(), true);
	const FSvHttpRequest& Keyed = Last(*Rig.Transport);
	TestTrue(TEXT("keyed op carries the key"), Has(Keyed, TEXT("X-API-Key")) && Header(Keyed, TEXT("X-API-Key")) == GKey);
	TestEqual(TEXT("a caller's X-API-Key never replaces it"), Header(Keyed, TEXT("X-API-Key")), FString(GKey));
	TestEqual(TEXT("Accept is the SDK's"), Header(Keyed, TEXT("Accept")), FString(TEXT("application/json")));
	TestTrue(TEXT("a caller's own header passes"), Has(Keyed, TEXT("X-Trace")) && Header(Keyed, TEXT("X-Trace")) == TEXT("t1"));
	TestFalse(TEXT("no Content-Type without a body"), Has(Keyed, TEXT("Content-Type")));
	TestEqual(TEXT("GET"), Keyed.Method, FString(TEXT("GET")));
	TestEqual(TEXT("url"), Keyed.Url, FString(TEXT("https://splattervault.com/rest/credits")));

	FSvServerCall Nearest = Call(TEXT("regions.nearest"), {}, TEXT("{\"ip\":\"1.2.3.4\"}"));
	Nearest.bWithKey = true; // ignored: not key-optional
	Run(Http, Nearest, Extra);
	const FSvHttpRequest& Public = Last(*Rig.Transport);
	TestFalse(TEXT("public op: no key, even with bWithKey or a caller's header"), Has(Public, TEXT("X-API-Key")));
	TestTrue(TEXT("Content-Type with a body"), Has(Public, TEXT("Content-Type")) && Header(Public, TEXT("Content-Type")) == TEXT("application/json"));
	TestEqual(TEXT("body as given"), Public.Body, FString(TEXT("{\"ip\":\"1.2.3.4\"}")));

	Run(Http, Call(TEXT("regions.areas")));
	TestFalse(TEXT("key-optional op without bWithKey: no key"), Has(Last(*Rig.Transport), TEXT("X-API-Key")));
	FSvServerCall Areas = Call(TEXT("regions.areas"));
	Areas.bWithKey = true;
	Run(Http, Areas);
	TestTrue(TEXT("key-optional op with bWithKey: the key"), Has(Last(*Rig.Transport), TEXT("X-API-Key")) && Header(Last(*Rig.Transport), TEXT("X-API-Key")) == GKey);

	// A header that could split the request is refused before anything is sent.
	FSvRequestOptions Bad;
	Bad.Headers.Add(TEXT("X-Bad"), TEXT("a\r\nX-API-Key: x"));
	const int32 Before = Rig.Transport->Requests.Num();
	const TSharedRef<FOutcome> R = Run(Http, Call(TEXT("billing.getCredits")), Bad);
	TestTrue(TEXT("bad header value refused"), R->Result.IsError() && R->Result.GetError().Is(SvErrorCodes::InvalidArgument));
	TestEqual(TEXT("nothing sent"), Rig.Transport->Requests.Num(), Before);

	// Options that fail Validate: not_configured, nothing sent.
	FRig Off;
	Off.Options.ApiKey = TEXT("has space");
	FSvServerHttp& OffHttp = Off.Make();
	const TSharedRef<FOutcome> O = Run(OffHttp, Call(TEXT("billing.getCredits")));
	TestTrue(TEXT("not_configured"), O->Result.IsError() && O->Result.GetError().Is(SvErrorCodes::NotConfigured));
	TestEqual(TEXT("nothing sent when not configured"), Off.Transport->Requests.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerHttpEscapesPathSegmentsTest, "SplatterVault.Server.Unit.Http.EscapesPathSegments", SV_SERVER_TEST_FLAGS)
bool FSvServerHttpEscapesPathSegmentsTest::RunTest(const FString& Parameters)
{
	struct FCase
	{
		FString In;
		FString Out;
	};
	const FCase Cases[] = {
		{TEXT("steam:7656/../x?y#z%20 a"), TEXT("steam%3A7656%2F..%2Fx%3Fy%23z%2520%20a")},
		{TEXT("-._~AZaz09"), TEXT("-._~AZaz09")},
		{TEXT("!'()*+,;=@$&"), TEXT("%21%27%28%29%2A%2B%2C%3B%3D%40%24%26")},
		{FString(TEXT("café")), TEXT("caf%C3%A9")},
		{FString(TEXT("日")), TEXT("%E6%97%A5")},
		{FString(TEXT("\U0001F600")), TEXT("%F0%9F%98%80")},
		{TEXT("a\\b\"c<d>"), TEXT("a%5Cb%22c%3Cd%3E")},
	};
	for (const FCase& C : Cases)
	{
		FString Out;
		TestTrue(FString::Printf(TEXT("escapes %s"), *C.Out), FSvServerHttp::EscapeSegment(C.In, Out));
		TestEqual(FString::Printf(TEXT("escape of %s"), *C.Out), Out, C.Out);
	}
	if (sizeof(TCHAR) == 2)
	{
		FString Out;
		TestFalse(TEXT("lone high surrogate refused"), FSvServerHttp::EscapeSegment(FString(TEXT("a")) + FString::Chr((TCHAR)0xD800), Out));
		TestFalse(TEXT("lone low surrogate refused"), FSvServerHttp::EscapeSegment(FString::Chr((TCHAR)0xDC00) + TEXT("b"), Out));
	}

	FRig Rig;
	Rig.Answer(Answer(404, TEXT("{\"error\":\"not_found\",\"message\":\"no such player\"}")));
	FSvServerHttp& Http = Rig.Make();
	const TSharedRef<FOutcome> R = Run(Http, Call(TEXT("store.studio.getPlayer"), P(TEXT("player"), TEXT("steam:7656/../x?y#z%20 a"))));
	TestEqual(TEXT("one segment, never another route"), Last(*Rig.Transport).Url,
		FString(TEXT("https://splattervault.com/rest/store/studio/players/steam%3A7656%2F..%2Fx%3Fy%23z%2520%20a")));
	TestEqual(TEXT("the error's path is the escaped path"), R->Result.GetError().Path, FString(TEXT("/store/studio/players/steam%3A7656%2F..%2Fx%3Fy%23z%2520%20a")));

	Run(Http, Call(TEXT("store.studio.updateItem"), P2(TEXT("player"), TEXT("a/b"), TEXT("instanceId"), TEXT("c d"))), FSvRequestOptions(), TEXT("k1"));
	TestEqual(TEXT("each param its own segment"), Last(*Rig.Transport).Url, FString(TEXT("https://splattervault.com/rest/store/studio/players/a%2Fb/items/c%20d")));

	// Refused before sending: a missing, empty, "." or ".." value, or a lone surrogate.
	TArray<TMap<FString, FString>> Bad = {TMap<FString, FString>(), P(TEXT("player"), TEXT("")), P(TEXT("player"), TEXT(".")), P(TEXT("player"), TEXT("..")),
		P(TEXT("Player"), TEXT("x"))};
	if (sizeof(TCHAR) == 2) Bad.Add(P(TEXT("player"), FString::Chr((TCHAR)0xD83D)));
	for (const TMap<FString, FString>& Params : Bad)
	{
		const int32 Before = Rig.Transport->Requests.Num();
		const TSharedRef<FOutcome> B = Run(Http, Call(TEXT("store.studio.getPlayer"), Params));
		TestTrue(TEXT("invalid_argument"), B->Calls == 1 && B->Result.IsError() && B->Result.GetError().Is(SvErrorCodes::InvalidArgument));
		TestEqual(TEXT("nothing sent"), Rig.Transport->Requests.Num(), Before);
		TestEqual(TEXT("never sent: 0 attempts"), B->Result.GetError().Attempts, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerHttpQueryOmitsUnsetTest, "SplatterVault.Server.Unit.Http.QueryOmitsUnset", SV_SERVER_TEST_FLAGS)
bool FSvServerHttpQueryOmitsUnsetTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(Answer(200, TEXT("[]")));
	FSvServerHttp& Http = Rig.Make();
	FSvServerCall C = Call(TEXT("sessions.listMine"));
	C.Query = {Q(TEXT("status"), TEXT("Active")), Q(TEXT("unset"), TEXT("")), Q(TEXT("c d"), TEXT("x&y=z/#")), Q(TEXT("limit"), TEXT("10"))};
	TestTrue(TEXT("answers"), Run(Http, C)->Result.IsOk());
	TestEqual(TEXT("order kept, unset left out, escaped"), Last(*Rig.Transport).Url,
		FString(TEXT("https://splattervault.com/rest/game-sessions/my-sessions?status=Active&c%20d=x%26y%3Dz%2F%23&limit=10")));

	C.Query = {Q(TEXT("a"), TEXT(""))};
	Run(Http, C);
	TestEqual(TEXT("no query at all when every value is unset"), Last(*Rig.Transport).Url, FString(TEXT("https://splattervault.com/rest/game-sessions/my-sessions")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerHttpRetryModesTest, "SplatterVault.Server.Unit.Http.RetryModes", SV_SERVER_TEST_FLAGS)
bool FSvServerHttpRetryModesTest::RunTest(const FString& Parameters)
{
	struct FCase
	{
		const TCHAR* Label;
		const TCHAR* Op;
		bool bConditional;
		int32 Status; // 0: no answer
		int32 Sends;
		bool bOutcomeUnknown;
	};
	const FCase Cases[] = {
		// Safe read: every transient failure resent, a 409 never; a read's outcome is never unknown.
		{TEXT("safe 503"), TEXT("billing.getCredits"), false, 503, 3, false},
		{TEXT("safe 500"), TEXT("billing.getCredits"), false, 500, 3, false},
		{TEXT("safe none"), TEXT("billing.getCredits"), false, 0, 3, false},
		{TEXT("safe 409"), TEXT("billing.getCredits"), false, 409, 1, false},
		// Safe write (clearing a player's data): resent, but a lost send leaves its outcome unknown.
		{TEXT("safe write 500"), TEXT("studioData.clearPlayerData"), false, 500, 3, true},
		{TEXT("safe write 503"), TEXT("studioData.clearPlayerData"), false, 503, 3, false},
		// Never: one send; a 500 or no answer leaves the outcome unknown.
		{TEXT("never 503"), TEXT("sessions.createCredit"), false, 503, 1, false},
		{TEXT("never 500"), TEXT("sessions.createCredit"), false, 500, 1, true},
		{TEXT("never none"), TEXT("sessions.createCredit"), false, 0, 1, true},
		{TEXT("never 409"), TEXT("sessions.createCredit"), false, 409, 1, false},
		// IfVersion with every op versioned: resent only after 408/429/503.
		{TEXT("ifversion 503"), TEXT("studioData.updatePlayerData"), true, 503, 3, false},
		{TEXT("ifversion 500"), TEXT("studioData.updatePlayerData"), true, 500, 1, true},
		{TEXT("ifversion none"), TEXT("studioData.updatePlayerData"), true, 0, 1, true},
		{TEXT("ifversion 409"), TEXT("studioData.updatePlayerData"), true, 409, 1, false},
		// IfVersion without every op versioned: like Never.
		{TEXT("unversioned 503"), TEXT("studioData.updatePlayerData"), false, 503, 1, false},
		{TEXT("unversioned 500"), TEXT("studioData.updatePlayerData"), false, 500, 1, true},
		{TEXT("unversioned none"), TEXT("studioData.updatePlayerData"), false, 0, 1, true},
		{TEXT("unversioned 409"), TEXT("studioData.updatePlayerData"), false, 409, 1, false},
		// IdempotencyKey: every transient failure resent with the same key.
		{TEXT("idem 503"), TEXT("store.studio.grant"), false, 503, 3, false},
		{TEXT("idem 500"), TEXT("store.studio.grant"), false, 500, 3, true},
		{TEXT("idem none"), TEXT("store.studio.grant"), false, 0, 3, true},
		{TEXT("idem 409"), TEXT("store.studio.grant"), false, 409, 1, false},
	};
	TMap<FString, FString> Params;
	Params.Add(TEXT("gameId"), TEXT("7"));
	Params.Add(TEXT("playerId"), TEXT("p1"));
	Params.Add(TEXT("player"), TEXT("p1"));
	for (const FCase& C : Cases)
	{
		FRig Rig;
		Rig.Answer(C.Status == 0 ? NoAnswer() : Answer(C.Status, TEXT("{\"error\":\"e\",\"message\":\"m\"}")));
		FSvServerHttp& Http = Rig.Make();
		FSvServerCall SC = Call(C.Op, Params, TEXT("{}"));
		SC.bEveryOpHasIfVersion = C.bConditional;
		const TSharedRef<FOutcome> R = Run(Http, SC);
		TestEqual(FString::Printf(TEXT("%s: completes once"), C.Label), R->Calls, 1);
		TestTrue(FString::Printf(TEXT("%s: an error"), C.Label), R->Result.IsError());
		TestEqual(FString::Printf(TEXT("%s: sends"), C.Label), Rig.Transport->Requests.Num(), C.Sends);
		TestEqual(FString::Printf(TEXT("%s: attempts"), C.Label), R->Result.GetError().Attempts, C.Sends);
		TestEqual(FString::Printf(TEXT("%s: outcome unknown"), C.Label), R->Result.GetError().OutcomeUnknown, C.bOutcomeUnknown);
		TestEqual(FString::Printf(TEXT("%s: code"), C.Label), R->Result.GetError().Code,
			C.Status == 0 ? FString(SvErrorCodes::NetworkError) : FString(TEXT("e")));
	}

	// Backoff: Node's policy, 0.5 s doubling, spread from half (random 0) to all (random 1) of the wait.
	{
		FRig Rig;
		Rig.Answer(Answer(503));
		Run(Rig.Make(), Call(TEXT("billing.getCredits")));
		TestTrue(TEXT("full waits"), SameWaits(Rig.Timers.Waits, {0.5, 1.0}));
	}
	{
		FRig Rig;
		Rig.Options.Retry.Random = []() { return 0.0; };
		Rig.Answer(Answer(503));
		Run(Rig.Make(), Call(TEXT("billing.getCredits")));
		TestTrue(TEXT("half waits"), SameWaits(Rig.Timers.Waits, {0.25, 0.5}));
	}
	// Retry-After is waited out as given; one longer than 10 s is not, and the error carries it.
	{
		FRig Rig;
		Rig.Answer(Answer(429, FString(), {{TEXT("Retry-After"), TEXT("2")}}));
		Run(Rig.Make(), Call(TEXT("billing.getCredits")));
		TestTrue(TEXT("Retry-After waits"), SameWaits(Rig.Timers.Waits, {2.0, 2.0}));
	}
	{
		FRig Rig;
		Rig.Answer(Answer(503, FString(), {{TEXT("Retry-After"), TEXT("11")}}));
		const TSharedRef<FOutcome> R = Run(Rig.Make(), Call(TEXT("billing.getCredits")));
		TestEqual(TEXT("long Retry-After: one send"), Rig.Transport->Requests.Num(), 1);
		TestTrue(TEXT("long Retry-After kept"), R->Result.GetError().HasRetryAfter && FMath::IsNearlyEqual(R->Result.GetError().RetryAfterSeconds, 11.f));
	}
	// Per-call MaxRetries (0-20).
	{
		FRig Rig;
		Rig.Answer(Answer(503));
		FSvServerHttp& Http = Rig.Make();
		Run(Http, Call(TEXT("billing.getCredits")), Retries(0));
		TestEqual(TEXT("MaxRetries 0: one send"), Rig.Transport->Requests.Num(), 1);
		Run(Http, Call(TEXT("billing.getCredits")), Retries(5));
		TestEqual(TEXT("MaxRetries 5: six sends"), Rig.Transport->Requests.Num(), 7);
		Run(Http, Call(TEXT("sessions.createCredit")), Retries(5));
		TestEqual(TEXT("MaxRetries never makes a Never op retry"), Rig.Transport->Requests.Num(), 8);
		const TSharedRef<FOutcome> Big = Run(Http, Call(TEXT("billing.getCredits")), Retries(21));
		const TSharedRef<FOutcome> Neg = Run(Http, Call(TEXT("billing.getCredits")), Retries(-1));
		TestTrue(TEXT("MaxRetries 21 refused"), Big->Result.GetError().Is(SvErrorCodes::InvalidArgument));
		TestTrue(TEXT("MaxRetries -1 refused"), Neg->Result.GetError().Is(SvErrorCodes::InvalidArgument));
		TestEqual(TEXT("refused: nothing sent"), Rig.Transport->Requests.Num(), 8);
	}
	// A resent ifVersion write that meets version_conflict: outcome_unknown, the answer kept.
	{
		FRig Rig;
		Rig.Answer({Answer(503), Answer(409, TEXT("{\"error\":\"version_conflict\",\"message\":\"m\",\"details\":{\"versions\":{\"a\":3}}}"), {{TEXT("x-request-id"), TEXT("req-9")}})});
		FSvServerCall SC = Call(TEXT("studioData.updatePlayerData"), Params, TEXT("{}"));
		SC.bEveryOpHasIfVersion = true;
		const TSharedRef<FOutcome> R = Run(Rig.Make(), SC);
		const FSvError& E = R->Result.GetError();
		TestEqual(TEXT("outcome_unknown code"), E.Code, FString(SvErrorCodes::OutcomeUnknown));
		TestEqual(TEXT("status 409"), E.Status, 409);
		TestTrue(TEXT("flag"), E.OutcomeUnknown);
		TestEqual(TEXT("attempts 2"), E.Attempts, 2);
		TestTrue(TEXT("details kept"), E.DetailsJson.Contains(TEXT("versions")));
		TestEqual(TEXT("request id kept"), E.RequestId, FString(TEXT("req-9")));
	}
	{
		FRig Rig;
		Rig.Answer(Answer(409, TEXT("{\"error\":\"version_conflict\"}")));
		FSvServerCall SC = Call(TEXT("studioData.updatePlayerData"), Params, TEXT("{}"));
		SC.bEveryOpHasIfVersion = true;
		const FSvError E = Run(Rig.Make(), SC)->Result.GetError();
		TestTrue(TEXT("a first send's version_conflict is a plain refusal"), E.Is(TEXT("version_conflict")) && !E.OutcomeUnknown);
	}
	// A resent store change that meets idempotency_conflict: its own send in progress, sent again, outcome unknown.
	{
		FRig Rig;
		Rig.Answer({Answer(503), Answer(409, TEXT("{\"error\":\"idempotency_conflict\"}"))});
		const TSharedRef<FOutcome> R = Run(Rig.Make(), Call(TEXT("store.studio.grant"), Params, TEXT("{}")));
		TestEqual(TEXT("in progress: sent again"), Rig.Transport->Requests.Num(), 3);
		TestTrue(TEXT("idempotency_conflict, outcome unknown"), R->Result.GetError().Is(TEXT("idempotency_conflict")) && R->Result.GetError().OutcomeUnknown);
	}
	// An unknown outcome on any send stays unknown when a later send is refused cleanly.
	{
		FRig Rig;
		Rig.Answer({Answer(500), Answer(503)});
		const FSvError E = Run(Rig.Make(), Call(TEXT("store.studio.grant"), Params, TEXT("{}")))->Result.GetError();
		TestTrue(TEXT("503 after 500 keeps outcome unknown"), E.Status == 503 && E.OutcomeUnknown && E.Attempts == 3);
	}
	// A success after retries.
	{
		FRig Rig;
		Rig.Answer({Answer(503), NoAnswer(), Answer(200, TEXT("{\"ok\":true}"))});
		const TSharedRef<FOutcome> R = Run(Rig.Make(), Call(TEXT("billing.getCredits")));
		TestTrue(TEXT("third send answers"), R->Result.IsOk() && R->Result.GetValue().Body == TEXT("{\"ok\":true}"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerHttpIdempotencyKeyStableTest, "SplatterVault.Server.Unit.Http.IdempotencyKeyStable", SV_SERVER_TEST_FLAGS)
bool FSvServerHttpIdempotencyKeyStableTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(Answer(503));
	FSvServerHttp& Http = Rig.Make();
	const TSharedRef<FOutcome> R = Run(Http, Call(TEXT("store.studio.grant"), P(TEXT("player"), TEXT("p1")), TEXT("{\"sku\":\"a\"}")));
	TestEqual(TEXT("3 sends"), Rig.Transport->Requests.Num(), 3);
	const FString First = Header(Last(*Rig.Transport), TEXT("Idempotency-Key"));
	TestTrue(TEXT("a key is made"), Has(Last(*Rig.Transport), TEXT("Idempotency-Key")));
	TestEqual(TEXT("32 hex characters"), First.Len(), 32);
	for (const FSvHttpRequest& Req : Rig.Transport->Requests)
	{
		TestEqual(TEXT("the same key on every send"), Header(Req, TEXT("Idempotency-Key")), First);
		TestEqual(TEXT("the same body on every send"), Req.Body, FString(TEXT("{\"sku\":\"a\"}")));
	}
	TestEqual(TEXT("the error carries the key"), R->Result.GetError().IdempotencyKey, First);

	Run(Http, Call(TEXT("store.studio.grant"), P(TEXT("player"), TEXT("p1")), TEXT("{}")));
	TestNotEqual(TEXT("a new call gets a new key"), Header(Last(*Rig.Transport), TEXT("Idempotency-Key")), First);

	Run(Http, Call(TEXT("store.studio.consume"), P(TEXT("player"), TEXT("p1")), TEXT("{}")), FSvRequestOptions(), TEXT("reward:42:p1"));
	TestEqual(TEXT("the caller's key as is"), Header(Last(*Rig.Transport), TEXT("Idempotency-Key")), FString(TEXT("reward:42:p1")));

	const int32 Before = Rig.Transport->Requests.Num();
	const FString Bad[] = {TEXT("has space"), FString::ChrN(129, 'k'), FString(TEXT("café"))};
	for (const FString& Key : Bad)
	{
		const TSharedRef<FOutcome> B = Run(Http, Call(TEXT("store.studio.grant"), P(TEXT("player"), TEXT("p1")), TEXT("{}")), FSvRequestOptions(), Key);
		TestTrue(TEXT("bad key refused"), B->Result.GetError().Is(SvErrorCodes::InvalidArgument));
	}
	const TSharedRef<FOutcome> Wrong = Run(Http, Call(TEXT("billing.getCredits")), FSvRequestOptions(), TEXT("k"));
	TestTrue(TEXT("an op without keys refuses one"), Wrong->Result.GetError().Is(SvErrorCodes::InvalidArgument));
	TestEqual(TEXT("refused: nothing sent"), Rig.Transport->Requests.Num(), Before);
	const TSharedRef<FOutcome> Max = Run(Http, Call(TEXT("store.studio.grant"), P(TEXT("player"), TEXT("p1")), TEXT("{}")), Retries(0), FString::ChrN(128, 'k'));
	TestEqual(TEXT("a 128 character key is sent"), Rig.Transport->Requests.Num(), Before + 1);

	Rig.Answer(Answer(503));
	Run(Http, Call(TEXT("billing.getCredits")), Retries(0));
	TestFalse(TEXT("no Idempotency-Key on other ops"), Has(Last(*Rig.Transport), TEXT("Idempotency-Key")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerHttpTimeoutsPerOperationTest, "SplatterVault.Server.Unit.Http.TimeoutsPerOperation", SV_SERVER_TEST_FLAGS)
bool FSvServerHttpTimeoutsPerOperationTest::RunTest(const FString& Parameters)
{
	{
		FRig Rig;
		Rig.Answer(Answer(200, TEXT("{}")));
		FSvServerHttp& Http = Rig.Make();
		Run(Http, Call(TEXT("sessions.createCredit"), {}, TEXT("{}")));
		TestEqual(TEXT("createCredit 60 s"), Last(*Rig.Transport).TimeoutSeconds, 60.0);
		Run(Http, Call(TEXT("studioData.importData"), P(TEXT("gameId"), TEXT("7")), TEXT("{}")));
		TestEqual(TEXT("importData 120 s"), Last(*Rig.Transport).TimeoutSeconds, 120.0);
		Run(Http, Call(TEXT("billing.getCredits")));
		TestEqual(TEXT("default 30 s"), Last(*Rig.Transport).TimeoutSeconds, 30.0);
		FSvRequestOptions Short;
		Short.TimeoutSeconds = 5.0;
		Run(Http, Call(TEXT("sessions.createCredit"), {}, TEXT("{}")), Short);
		TestEqual(TEXT("per-call override wins"), Last(*Rig.Transport).TimeoutSeconds, 5.0);
		const double BadValues[] = {0.0, -1.0, 3000000.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()};
		const int32 Before = Rig.Transport->Requests.Num();
		for (const double V : BadValues)
		{
			FSvRequestOptions Bad;
			Bad.TimeoutSeconds = V;
			TestTrue(TEXT("bad timeout refused"), Run(Http, Call(TEXT("billing.getCredits")), Bad)->Result.GetError().Is(SvErrorCodes::InvalidArgument));
		}
		TestEqual(TEXT("refused: nothing sent"), Rig.Transport->Requests.Num(), Before);
	}
	{
		FRig Rig;
		Rig.Options.TimeoutSeconds = 90;
		Rig.Answer(Answer(200, TEXT("{}")));
		FSvServerHttp& Http = Rig.Make();
		Run(Http, Call(TEXT("sessions.createCredit"), {}, TEXT("{}")));
		TestEqual(TEXT("the client's longer default wins over 60"), Last(*Rig.Transport).TimeoutSeconds, 90.0);
		Run(Http, Call(TEXT("studioData.importData"), P(TEXT("gameId"), TEXT("7")), TEXT("{}")));
		TestEqual(TEXT("120 wins over the client's 90"), Last(*Rig.Transport).TimeoutSeconds, 120.0);
		Run(Http, Call(TEXT("billing.getCredits")));
		TestEqual(TEXT("the client's default"), Last(*Rig.Transport).TimeoutSeconds, 90.0);
	}
	// The sender holds a send to its timeout itself, even when the transport never answers.
	{
		FRig Rig;
		Rig.Timers.bInstant = false;
		Rig.Transport->bDeferred = true;
		Rig.Answer(Answer(200, TEXT("{}")));
		FSvServerHttp& Http = Rig.Make();
		const TSharedRef<FOutcome> R = Run(Http, Call(TEXT("sessions.createCredit"), {}, TEXT("{}")));
		TestEqual(TEXT("no answer yet"), R->Calls, 0);
		TestTrue(TEXT("the 60 s timer fires"), Rig.Timers.RunWait(60.0));
		TestEqual(TEXT("completes once"), R->Calls, 1);
		TestTrue(TEXT("timeout"), R->Result.IsError() && R->Result.GetError().Is(SvErrorCodes::Timeout));
		TestTrue(TEXT("a write's timeout leaves the outcome unknown"), R->Result.GetError().OutcomeUnknown);
		TestEqual(TEXT("the transport was told to stop"), Rig.Transport->CancelledSends, 1);
		TestEqual(TEXT("the stopped send is gone"), Rig.Transport->Pump(), 0);
		TestEqual(TEXT("still once"), R->Calls, 1);
		TestEqual(TEXT("nothing in flight"), Http.NumInFlight(), 0);
	}
	// A timed-out read is resent; the late answer of the first send is dropped.
	{
		FRig Rig;
		Rig.Timers.bInstant = false;
		Rig.Transport->bDeferred = true;
		Rig.Answer(Answer(200, TEXT("{\"n\":1}")));
		FSvServerHttp& Http = Rig.Make();
		const TSharedRef<FOutcome> R = Run(Http, Call(TEXT("billing.getCredits")));
		TestTrue(TEXT("30 s timer"), Rig.Timers.RunWait(30.0));
		TestTrue(TEXT("backoff then resend"), Rig.Timers.RunWait(0.5));
		TestEqual(TEXT("two sends"), Rig.Transport->Requests.Num(), 2);
		Rig.Transport->Pump();
		TestTrue(TEXT("second send answers"), R->Calls == 1 && R->Result.IsOk());
		Rig.Timers.RunAll();
		TestEqual(TEXT("the second send's timer is a no-op after the answer"), R->Calls, 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerHttpErrorMappingTest, "SplatterVault.Server.Unit.Http.ErrorMapping", SV_SERVER_TEST_FLAGS)
bool FSvServerHttpErrorMappingTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	FSvServerHttp& Http = Rig.Make();
	const double NowEpoch = (Rig.Now - FDateTime(1970, 1, 1)).GetTotalSeconds();

	// The studio shape.
	Rig.Answer(Answer(402, TEXT("{\"error\":\"insufficient_credits\",\"message\":\"Not enough credits.\",\"details\":{\"need\":5},\"buyUrl\":\"https://splattervault.com/buy\"}"),
		{{TEXT("X-Request-Id"), TEXT("req-1")}}));
	{
		const FSvError E = Run(Http, Call(TEXT("sessions.createCredit"), {}, TEXT("{}")))->Result.GetError();
		TestEqual(TEXT("status"), E.Status, 402);
		TestEqual(TEXT("code"), E.Code, FString(TEXT("insufficient_credits")));
		TestEqual(TEXT("message"), E.Message, FString(TEXT("Not enough credits.")));
		TestEqual(TEXT("details"), E.DetailsJson, FString(TEXT("{\"need\":5}")));
		TestEqual(TEXT("buyUrl"), E.BuyUrl, FString(TEXT("https://splattervault.com/buy")));
		TestEqual(TEXT("request id (header name in any case)"), E.RequestId, FString(TEXT("req-1")));
		TestEqual(TEXT("operation"), E.OperationId, FString(TEXT("sessions.createCredit")));
		TestEqual(TEXT("method"), E.Method, FString(TEXT("POST")));
		TestEqual(TEXT("path"), E.Path, FString(TEXT("/credits/sessions")));
		TestEqual(TEXT("attempts"), E.Attempts, 1);
		TestTrue(TEXT("a refusal: outcome known"), !E.OutcomeUnknown);
		TestTrue(TEXT("no idempotency key outside store changes"), E.IdempotencyKey.IsEmpty());
	}
	// The framework shape.
	Rig.Answer(Answer(404, TEXT("{\"name\":\"NOT_FOUND\",\"message\":\"Resource not found\",\"status\":404,\"errors\":[{\"field\":\"id\"}]}")));
	{
		const FSvError E = Run(Http, Call(TEXT("sessions.get"), P(TEXT("id"), TEXT("9"))))->Result.GetError();
		TestTrue(TEXT("no code"), E.Code.IsEmpty());
		TestEqual(TEXT("name"), E.ErrorName, FString(TEXT("NOT_FOUND")));
		TestEqual(TEXT("message"), E.Message, FString(TEXT("Resource not found")));
		TestEqual(TEXT("errors"), E.ErrorsJson, FString(TEXT("[{\"field\":\"id\"}]")));
	}
	// The per-address rate limiter: a sentence, no code, X-RateLimit-Reset.
	Rig.Answer(Answer(429, TEXT("{\"success\":false,\"error\":\"Too many requests. Please try again later.\"}"),
		{{TEXT("X-RateLimit-Reset"), FString::Printf(TEXT("%lld"), (long long)NowEpoch + 5)}}));
	{
		const FSvError E = Run(Http, Call(TEXT("regions.nearest"), {}, TEXT("{}")), Retries(0))->Result.GetError();
		TestTrue(TEXT("rate limiter: no code"), E.Code.IsEmpty());
		TestEqual(TEXT("rate limiter: the sentence"), E.Message, FString(TEXT("Too many requests. Please try again later.")));
		TestTrue(TEXT("X-RateLimit-Reset read as a wait"), E.HasRetryAfter && FMath::IsNearlyEqual(E.RetryAfterSeconds, 5.f, 0.01f));
	}
	// Retry-After wins over X-RateLimit-Reset; an HTTP date is read too; X-RateLimit-Reset only on a 429.
	Rig.Answer(Answer(429, TEXT("{}"), {{TEXT("Retry-After"), TEXT("3")}, {TEXT("X-RateLimit-Reset"), FString::Printf(TEXT("%lld"), (long long)NowEpoch + 50)}}));
	TestTrue(TEXT("Retry-After first"), FMath::IsNearlyEqual(Run(Http, Call(TEXT("billing.getCredits")), Retries(0))->Result.GetError().RetryAfterSeconds, 3.f));
	Rig.Answer(Answer(503, TEXT("{}"), {{TEXT("Retry-After"), (Rig.Now + FTimespan::FromSeconds(7)).ToHttpDate()}}));
	TestTrue(TEXT("HTTP date"), FMath::IsNearlyEqual(Run(Http, Call(TEXT("billing.getCredits")), Retries(0))->Result.GetError().RetryAfterSeconds, 7.f, 0.01f));
	Rig.Answer(Answer(503, TEXT("{}"), {{TEXT("X-RateLimit-Reset"), FString::Printf(TEXT("%lld"), (long long)NowEpoch + 5)}}));
	TestFalse(TEXT("X-RateLimit-Reset ignored on a 503"), Run(Http, Call(TEXT("billing.getCredits")), Retries(0))->Result.GetError().HasRetryAfter);

	// The platform ban.
	Rig.Answer(Answer(403, TEXT("{\"banned\":true,\"type\":\"org\",\"scopes\":[\"sessions\"],\"reason\":\"Terms violation\"}")));
	{
		const FSvError E = Run(Http, Call(TEXT("sessions.createCredit"), {}, TEXT("{}")))->Result.GetError();
		TestEqual(TEXT("banned code"), E.Code, FString(SvErrorCodes::Banned));
		TestEqual(TEXT("banned reason"), E.Message, FString(TEXT("Terms violation")));
		TestTrue(TEXT("banned details"), E.DetailsJson.Contains(TEXT("\"type\":\"org\"")) && E.DetailsJson.Contains(TEXT("\"scopes\":[\"sessions\"]")));
	}
	// A page that is not JSON is never quoted.
	Rig.Answer(Answer(502, TEXT("<html>proxy error</html>")));
	{
		const FSvError E = Run(Http, Call(TEXT("sessions.createCredit"), {}, TEXT("{}")))->Result.GetError();
		TestTrue(TEXT("no code"), E.Code.IsEmpty());
		TestFalse(TEXT("the page is not quoted"), E.Message.Contains(TEXT("proxy")));
		TestTrue(TEXT("502 on a write: outcome unknown"), E.OutcomeUnknown);
	}
	// A 2xx that is not JSON: invalid_response; on a write the outcome is unknown (Unity preview.9), on a read not.
	Rig.Answer(Answer(200, TEXT("<html>captive portal</html>")));
	{
		const FSvError Read = Run(Http, Call(TEXT("billing.getCredits")))->Result.GetError();
		TestTrue(TEXT("read: invalid_response"), Read.Is(SvErrorCodes::InvalidResponse) && Read.Status == 200 && !Read.OutcomeUnknown && Read.Attempts == 1);
		TestFalse(TEXT("the portal is not quoted"), Read.Message.Contains(TEXT("captive")));
		const FSvError Write = Run(Http, Call(TEXT("sessions.createCredit"), {}, TEXT("{}")))->Result.GetError();
		TestTrue(TEXT("write: invalid_response, outcome unknown"), Write.Is(SvErrorCodes::InvalidResponse) && Write.OutcomeUnknown);
	}
	// No content, empty bodies, any JSON value, allowed statuses.
	Rig.Answer(Answer(204));
	TestTrue(TEXT("204"), Run(Http, Call(TEXT("billing.getCredits")))->Result.IsOk());
	Rig.Answer(Answer(200, TEXT("  ")));
	TestTrue(TEXT("empty 200"), Run(Http, Call(TEXT("billing.getCredits")))->Result.IsOk());
	Rig.Answer(Answer(200, TEXT("[1,2]")));
	TestTrue(TEXT("array"), Run(Http, Call(TEXT("billing.getCredits")))->Result.IsOk());
	Rig.Answer(Answer(200, TEXT("true")));
	TestTrue(TEXT("bare value"), Run(Http, Call(TEXT("billing.getCredits")))->Result.IsOk());
	Rig.Answer(Answer(404, TEXT("{\"error\":\"not_found\"}")));
	{
		FSvServerCall C = Call(TEXT("billing.getCredits"));
		C.AllowedStatuses = {404};
		const TSharedRef<FOutcome> R = Run(Http, C);
		TestTrue(TEXT("an allowed status is an answer"), R->Result.IsOk() && R->Result.GetValue().Status == 404);
	}
	// Retry-After parsing (Unity / Node rules; more than 18 digits is capped like Node, where Unity's long overflows).
	{
		double W = -1;
		TestFalse(TEXT("-1 is unreadable"), SvServerErrors::ParseRetryAfter(TEXT("-1"), Rig.Now, W));
		TestFalse(TEXT("garbage is unreadable"), SvServerErrors::ParseRetryAfter(TEXT("soon"), Rig.Now, W));
		TestFalse(TEXT("1.5 is unreadable"), SvServerErrors::ParseRetryAfter(TEXT("1.5"), Rig.Now, W));
		TestFalse(TEXT("empty is absent"), SvServerErrors::ParseRetryAfter(TEXT("  "), Rig.Now, W));
		TestTrue(TEXT("0000005"), SvServerErrors::ParseRetryAfter(TEXT("0000005"), Rig.Now, W) && W == 5.0);
		TestTrue(TEXT("0"), SvServerErrors::ParseRetryAfter(TEXT("0"), Rig.Now, W) && W == 0.0);
		TestTrue(TEXT("000"), SvServerErrors::ParseRetryAfter(TEXT("000"), Rig.Now, W) && W == 0.0);
		TestTrue(TEXT(" 7 "), SvServerErrors::ParseRetryAfter(TEXT(" 7 "), Rig.Now, W) && W == 7.0);
		TestTrue(TEXT("over a day is capped"), SvServerErrors::ParseRetryAfter(TEXT("90000"), Rig.Now, W) && W == 86400.0);
		TestTrue(TEXT("18 digits capped"), SvServerErrors::ParseRetryAfter(TEXT("999999999999999999"), Rig.Now, W) && W == 86400.0);
		TestTrue(TEXT("20 digits capped"), SvServerErrors::ParseRetryAfter(TEXT("12345678901234567890"), Rig.Now, W) && W == 86400.0);
		TestTrue(TEXT("HTTP date"), SvServerErrors::ParseRetryAfter((Rig.Now + FTimespan::FromSeconds(7)).ToHttpDate(), Rig.Now, W) && FMath::IsNearlyEqual(W, 7.0, 0.01));
		TestTrue(TEXT("past HTTP date is 0"), SvServerErrors::ParseRetryAfter((Rig.Now - FTimespan::FromSeconds(30)).ToHttpDate(), Rig.Now, W) && W == 0.0);
		Rig.Answer(Answer(503, TEXT("{}"), {{TEXT("Retry-After"), TEXT("-1")}}));
		TestFalse(TEXT("an unreadable Retry-After is no Retry-After"), Run(Http, Call(TEXT("billing.getCredits")), Retries(0))->Result.GetError().HasRetryAfter);
	}
	// SDK refusals.
	const int32 Before = Rig.Transport->Requests.Num();
	const FSvError Unknown = Run(Http, Call(TEXT("no.such.op")))->Result.GetError();
	TestTrue(TEXT("unknown operation"), Unknown.Is(SvErrorCodes::InvalidArgument) && Unknown.Attempts == 0);
	TestEqual(TEXT("nothing sent"), Rig.Transport->Requests.Num(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerHttpRedirectNotFollowedTest, "SplatterVault.Server.Unit.Http.RedirectNotFollowed", SV_SERVER_TEST_FLAGS)
bool FSvServerHttpRedirectNotFollowedTest::RunTest(const FString& Parameters)
{
	const int32 Statuses[] = {301, 302, 303, 307, 308};
	for (const int32 Status : Statuses)
	{
		FRig Rig;
		Rig.Answer(Answer(Status, FString(), {{TEXT("Location"), TEXT("https://evil.example/steal")}}));
		const FSvError E = Run(Rig.Make(), Call(TEXT("billing.getCredits")))->Result.GetError();
		TestEqual(FString::Printf(TEXT("%d: code"), Status), E.Code, FString(SvErrorCodes::RedirectNotFollowed));
		TestEqual(FString::Printf(TEXT("%d: status kept"), Status), E.Status, Status);
		TestTrue(FString::Printf(TEXT("%d: location in details"), Status), E.DetailsJson.Contains(TEXT("evil.example")));
		TestEqual(FString::Printf(TEXT("%d: never sent again (a Safe op)"), Status), Rig.Transport->Requests.Num(), 1);
	}
	{
		FRig Rig;
		FSvHttpResponse Followed = Answer(200, TEXT("{}"));
		Followed.bRedirected = true;
		Rig.Answer(Followed);
		const FSvError E = Run(Rig.Make(), Call(TEXT("billing.getCredits")))->Result.GetError();
		TestTrue(TEXT("a followed redirect is refused"), E.Is(SvErrorCodes::RedirectNotFollowed) && E.Status == 200);
		TestEqual(TEXT("not sent again"), Rig.Transport->Requests.Num(), 1);
	}
	{
		FRig Rig;
		Rig.Answer(Answer(307));
		TestFalse(TEXT("a first send's redirect: outcome known"), Run(Rig.Make(), Call(TEXT("sessions.createCredit"), {}, TEXT("{}")))->Result.GetError().OutcomeUnknown);
	}
	{
		FRig Rig;
		Rig.Answer({Answer(500), Answer(302)});
		const FSvError E = Run(Rig.Make(), Call(TEXT("store.studio.grant"), P(TEXT("player"), TEXT("p")), TEXT("{}")))->Result.GetError();
		TestTrue(TEXT("a redirect after a lost write: outcome unknown"), E.Is(SvErrorCodes::RedirectNotFollowed) && E.OutcomeUnknown && E.Attempts == 2);
	}
	{
		FRig Rig;
		Rig.Answer(Answer(304));
		const FSvError E = Run(Rig.Make(), Call(TEXT("billing.getCredits")))->Result.GetError();
		TestTrue(TEXT("304 is an error of its own status, not a redirect"), E.Status == 304 && !E.Is(SvErrorCodes::RedirectNotFollowed));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerHttpCancelAndShutdownTest, "SplatterVault.Server.Unit.Http.CancelAndShutdown", SV_SERVER_TEST_FLAGS)
bool FSvServerHttpCancelAndShutdownTest::RunTest(const FString& Parameters)
{
	// Cancelled before the first send: aborted, nothing sent.
	{
		FRig Rig;
		FSvServerHttp& Http = Rig.Make();
		FSvRequestOptions O;
		O.Cancel = MakeShared<FSvCancelHandle>();
		O.Cancel->Cancel();
		const TSharedRef<FOutcome> R = Run(Http, Call(TEXT("sessions.createCredit"), {}, TEXT("{}")), O);
		TestTrue(TEXT("aborted"), R->Calls == 1 && R->Result.GetError().Is(SvErrorCodes::Aborted));
		TestEqual(TEXT("0 attempts"), R->Result.GetError().Attempts, 0);
		TestFalse(TEXT("nothing out: outcome known"), R->Result.GetError().OutcomeUnknown);
		TestEqual(TEXT("nothing sent"), Rig.Transport->Requests.Num(), 0);
	}
	// Cancelled while a write is out: aborted at once, once; the transport stops; Cancel twice changes nothing.
	{
		FRig Rig;
		Rig.Timers.bInstant = false;
		Rig.Transport->bDeferred = true;
		Rig.Answer(Answer(200, TEXT("{}")));
		FSvServerHttp& Http = Rig.Make();
		FSvRequestOptions O;
		O.Cancel = MakeShared<FSvCancelHandle>();
		const TSharedRef<FOutcome> R = Run(Http, Call(TEXT("sessions.createCredit"), {}, TEXT("{}")), O);
		O.Cancel->Cancel();
		TestTrue(TEXT("aborted once"), R->Calls == 1 && R->Result.GetError().Is(SvErrorCodes::Aborted));
		TestTrue(TEXT("a write out: outcome unknown"), R->Result.GetError().OutcomeUnknown);
		TestEqual(TEXT("1 attempt"), R->Result.GetError().Attempts, 1);
		TestEqual(TEXT("the transport was told"), Rig.Transport->CancelledSends, 1);
		O.Cancel->Cancel();
		Rig.Transport->Pump();
		Rig.Timers.RunAll();
		TestEqual(TEXT("still once"), R->Calls, 1);
		TestEqual(TEXT("nothing in flight"), Http.NumInFlight(), 0);
	}
	// Cancelled during the wait between sends: aborted, no further send.
	{
		FRig Rig;
		Rig.Timers.bInstant = false;
		Rig.Answer(Answer(503));
		FSvServerHttp& Http = Rig.Make();
		FSvRequestOptions O;
		O.Cancel = MakeShared<FSvCancelHandle>();
		const TSharedRef<FOutcome> R = Run(Http, Call(TEXT("billing.getCredits")), O);
		TestEqual(TEXT("waiting"), R->Calls, 0);
		O.Cancel->Cancel();
		TestTrue(TEXT("aborted"), R->Calls == 1 && R->Result.GetError().Is(SvErrorCodes::Aborted) && R->Result.GetError().Attempts == 1);
		TestFalse(TEXT("a read: outcome known"), R->Result.GetError().OutcomeUnknown);
		Rig.Timers.RunAll();
		TestEqual(TEXT("no further send"), Rig.Transport->Requests.Num(), 1);
		TestEqual(TEXT("once"), R->Calls, 1);
	}
	// Cancel after completion: no-op.
	{
		FRig Rig;
		Rig.Answer(Answer(200, TEXT("{}")));
		FSvServerHttp& Http = Rig.Make();
		FSvRequestOptions O;
		O.Cancel = MakeShared<FSvCancelHandle>();
		const TSharedRef<FOutcome> R = Run(Http, Call(TEXT("billing.getCredits")), O);
		O.Cancel->Cancel();
		O.Cancel->Cancel();
		TestTrue(TEXT("the real result, once"), R->Calls == 1 && R->Result.IsOk());
	}
	// Kill with a call out: client_shutdown once; the late answer is dropped; later calls refused.
	{
		FRig Rig;
		Rig.Timers.bInstant = false;
		Rig.Transport->bDeferred = true;
		Rig.Answer(Answer(200, TEXT("{}")));
		FSvServerHttp& Http = Rig.Make();
		const TSharedRef<FOutcome> Write = Run(Http, Call(TEXT("sessions.createCredit"), {}, TEXT("{}")));
		const TSharedRef<FOutcome> Read = Run(Http, Call(TEXT("billing.getCredits")));
		TArray<TFunction<void()>> Late = Rig.Transport->TakeQueued();
		Http.Kill();
		TestTrue(TEXT("write: shutdown once"), Write->Calls == 1 && Write->Result.GetError().Is(SvErrorCodes::Shutdown));
		TestTrue(TEXT("write out at shutdown: outcome unknown"), Write->Result.GetError().OutcomeUnknown);
		TestTrue(TEXT("read: shutdown once"), Read->Calls == 1 && Read->Result.GetError().Is(SvErrorCodes::Shutdown) && !Read->Result.GetError().OutcomeUnknown);
		for (TFunction<void()>& L : Late) L();
		Rig.Timers.RunAll();
		TestEqual(TEXT("late answers dropped"), Write->Calls + Read->Calls, 2);
		Http.Kill();
		TestEqual(TEXT("Kill twice: nothing more"), Write->Calls + Read->Calls, 2);
		const TSharedRef<FOutcome> After = Run(Http, Call(TEXT("billing.getCredits")));
		TestTrue(TEXT("after Kill: shutdown, nothing sent"), After->Result.GetError().Is(SvErrorCodes::Shutdown) && Rig.Transport->Requests.Num() == 2);
	}
	// Kill during the wait between sends: the wait never fires a send.
	{
		FRig Rig;
		Rig.Timers.bInstant = false;
		Rig.Answer(Answer(503));
		FSvServerHttp& Http = Rig.Make();
		const TSharedRef<FOutcome> R = Run(Http, Call(TEXT("billing.getCredits")));
		Http.Kill();
		TestTrue(TEXT("shutdown"), R->Calls == 1 && R->Result.GetError().Is(SvErrorCodes::Shutdown));
		Rig.Timers.RunAll();
		TestEqual(TEXT("no send after Kill"), Rig.Transport->Requests.Num(), 1);
		TestEqual(TEXT("once"), R->Calls, 1);
	}
	// The sender destroyed with a call out: shutdown once; the late answer runs safely.
	{
		FRig Rig;
		Rig.Timers.bInstant = false;
		Rig.Transport->bDeferred = true;
		Rig.Answer(Answer(200, TEXT("{}")));
		Rig.Make();
		const TSharedRef<FOutcome> R = Run(*Rig.Http, Call(TEXT("billing.getCredits")));
		TArray<TFunction<void()>> Late = Rig.Transport->TakeQueued();
		Rig.Http.Reset();
		TestTrue(TEXT("destroyed: shutdown"), R->Calls == 1 && R->Result.GetError().Is(SvErrorCodes::Shutdown));
		for (TFunction<void()>& L : Late) L();
		Rig.Timers.RunAll();
		TestEqual(TEXT("once"), R->Calls, 1);
	}
	// Done drops the last reference to the sender (a synchronous answer inside Send), or kills it: no crash, once.
	{
		FRig Rig;
		Rig.Answer(Answer(200, TEXT("{}")));
		Rig.Make();
		int32 Calls = 0;
		FRig* RigPtr = &Rig;
		Rig.Http->Send(Call(TEXT("billing.getCredits")), FSvRequestOptions(), FString(), [&Calls, RigPtr](const FResult&)
		{
			++Calls;
			RigPtr->Http.Reset();
		});
		TestEqual(TEXT("dropped in Done: once"), Calls, 1);
		TestFalse(TEXT("gone"), Rig.Http.IsValid());
	}
	{
		FRig Rig;
		Rig.Answer(Answer(503));
		FSvServerHttp& Http = Rig.Make();
		int32 Calls = 0;
		FSvRequestOptions O;
		O.MaxRetries = 0;
		Http.Send(Call(TEXT("billing.getCredits")), O, FString(), [&Calls, &Http](const FResult&)
		{
			++Calls;
			Http.Kill();
		});
		TestEqual(TEXT("killed in Done: once"), Calls, 1);
	}
	// Kill whose first Done drops the last reference: every call still completes once, no use after free.
	{
		FRig Rig;
		Rig.Timers.bInstant = false;
		Rig.Transport->bDeferred = true;
		Rig.Answer(Answer(200, TEXT("{}")));
		Rig.Make();
		int32 Calls = 0;
		FRig* RigPtr = &Rig;
		for (int32 I = 0; I < 3; ++I)
		{
			Rig.Http->Send(Call(TEXT("billing.getCredits")), FSvRequestOptions(), FString(), [&Calls, RigPtr](const FResult& R)
			{
				if (R.GetError().Is(SvErrorCodes::Shutdown)) ++Calls;
				RigPtr->Http.Reset();
			});
		}
		FSvServerHttp* Raw = Rig.Http.Get();
		Raw->Kill();
		TestEqual(TEXT("all three shut down once"), Calls, 3);
		TestFalse(TEXT("gone"), Rig.Http.IsValid());
		for (TFunction<void()>& L : Rig.Transport->TakeQueued()) L();
		Rig.Timers.RunAll();
		TestEqual(TEXT("still three"), Calls, 3);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerHttpKeyNeverLoggedTest, "SplatterVault.Server.Unit.Http.KeyNeverLogged", SV_SERVER_TEST_FLAGS)
bool FSvServerHttpKeyNeverLoggedTest::RunTest(const FString& Parameters)
{
	SvServerTest::FLogCapture Log;
	TArray<FSvError> Errors;
	TArray<FString> Urls;
	auto Collect = [&Errors](const TSharedRef<FOutcome>& R)
	{
		if (R->Result.IsError()) Errors.Add(R->Result.GetError());
	};

	{
		FRig Rig;
		FSvServerHttp& Http = Rig.Make();
		const FSvHttpResponse Shapes[] = {
			Answer(401, TEXT("{\"error\":\"invalid_api_key\",\"message\":\"Bad key.\"}")),
			Answer(404, TEXT("{\"name\":\"NOT_FOUND\",\"message\":\"x\",\"errors\":[]}")),
			Answer(429, TEXT("{\"success\":false,\"error\":\"Too many requests.\"}")),
			Answer(403, TEXT("{\"banned\":true,\"reason\":\"r\"}")),
			Answer(502, TEXT("<html></html>")),
			Answer(200, TEXT("<html></html>")),
			Answer(302, FString(), {{TEXT("Location"), TEXT("https://evil.example/")}}),
			NoAnswer(),
			FSvHttpResponse::Failed(ESvTransportFailure::Timeout),
		};
		for (const FSvHttpResponse& S : Shapes)
		{
			Rig.Answer(S);
			Collect(Run(Http, Call(TEXT("store.studio.grant"), P(TEXT("player"), TEXT("p")), TEXT("{}"))));
			Collect(Run(Http, Call(TEXT("billing.getCredits"))));
		}
		Collect(Run(Http, Call(TEXT("store.studio.getPlayer"), P(TEXT("player"), TEXT("..")))));
		Collect(Run(Http, Call(TEXT("no.such.op"))));
		FSvRequestOptions Cancelled;
		Cancelled.Cancel = MakeShared<FSvCancelHandle>();
		Cancelled.Cancel->Cancel();
		Collect(Run(Http, Call(TEXT("billing.getCredits")), Cancelled));
		TestFalse(TEXT("ToString"), Http.ToString().Contains(GKey));
		Http.Kill();
		Collect(Run(Http, Call(TEXT("billing.getCredits"))));
		for (const FSvHttpRequest& R : Rig.Transport->Requests) Urls.Add(R.Url);
	}
	{
		// Shutdown with a call out, and not_configured with a malformed key.
		FRig Rig;
		Rig.Timers.bInstant = false;
		Rig.Transport->bDeferred = true;
		Rig.Answer(Answer(200, TEXT("{}")));
		Rig.Make();
		TSharedRef<FOutcome> Out = Run(*Rig.Http, Call(TEXT("sessions.createCredit"), {}, TEXT("{}")));
		Rig.Http.Reset();
		Collect(Out);
		FRig Bad;
		Bad.Options.ApiKey = FString(GKey) + TEXT(" ");
		Collect(Run(Bad.Make(), Call(TEXT("billing.getCredits"))));
	}

	GLog->Flush();
	TestTrue(TEXT("enough errors were checked"), Errors.Num() >= 20);
	for (const FSvError& E : Errors)
	{
		const FString All = E.ToString() + E.Message + E.DetailsJson + E.ErrorsJson + E.Path + E.OperationId + E.Method + E.RequestId + E.BuyUrl +
			E.IdempotencyKey + E.ErrorName + E.Code;
		TestFalse(FString::Printf(TEXT("no key in %s"), *E.Code), All.Contains(GKey));
	}
	for (const FString& U : Urls) TestFalse(TEXT("no key in a URL"), U.Contains(GKey));
	TestFalse(TEXT("no key in any log line"), Log.AnyContains(GKey));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerHttpUserAgentTest, "SplatterVault.Server.Unit.Http.UserAgent", SV_SERVER_TEST_FLAGS)
bool FSvServerHttpUserAgentTest::RunTest(const FString& Parameters)
{
	const FString Sdk = FString::Printf(TEXT("splattervault-unreal/%s"), SPLATTERVAULT_SDK_VERSION);
	TestEqual(TEXT("version"), Sdk, FString(TEXT("splattervault-unreal/0.3.0")));
	{
		FRig Rig;
		Rig.Answer(Answer(200, TEXT("{}")));
		FSvServerHttp& Http = Rig.Make();
		FSvRequestOptions O;
		O.Headers.Add(TEXT("user-agent"), TEXT("spoof"));
		Run(Http, Call(TEXT("regions.areas")), O);
		TestEqual(TEXT("default, on a public op too, not replaceable"), Header(Last(*Rig.Transport), TEXT("User-Agent")), Sdk);
	}
	{
		FRig Rig;
		Rig.Options.UserAgentPrefix = TEXT("MyGame/1.2");
		Rig.Answer(Answer(200, TEXT("{}")));
		FSvServerHttp& Http = Rig.Make();
		Run(Http, Call(TEXT("billing.getCredits")));
		TestEqual(TEXT("prefix + space"), Header(Last(*Rig.Transport), TEXT("User-Agent")), FString(TEXT("MyGame/1.2 ")) + Sdk);
		TestEqual(TEXT("GetUserAgent"), Http.GetUserAgent(), FString(TEXT("MyGame/1.2 ")) + Sdk);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerHttpClampsHttpLoggingTest, "SplatterVault.Server.Unit.Http.ClampsHttpLogging", SV_SERVER_TEST_FLAGS)
bool FSvServerHttpClampsHttpLoggingTest::RunTest(const FString& Parameters)
{
#if !NO_LOGGING
	const ELogVerbosity::Type Original = LogHttp.GetVerbosity();
	const TCHAR* Sentence = TEXT("LogHttp verbose logging was lowered");
	// The warning is expected exactly once (the automation framework fails the test otherwise).
	AddExpectedMessage(Sentence, EAutomationExpectedMessageFlags::Contains, 1);
	{
		SvServerTest::FLogCapture Log;
		FRig Rig;
		Rig.Answer(Answer(200, TEXT("{}")));
		FSvServerHttp& Http = Rig.Make();

		LogHttp.SetVerbosity(ELogVerbosity::Verbose);
		Run(Http, Call(TEXT("regions.nearest"), {}, TEXT("{}")));
		TestEqual(TEXT("a keyless send leaves LogHttp alone"), (int32)LogHttp.GetVerbosity(), (int32)ELogVerbosity::Verbose);

		Run(Http, Call(TEXT("billing.getCredits")));
		TestTrue(TEXT("a keyed send lowers LogHttp to Log at most"), LogHttp.GetVerbosity() <= ELogVerbosity::Log);

		LogHttp.SetVerbosity(ELogVerbosity::VeryVerbose);
		Run(Http, Call(TEXT("billing.getCredits")));
		TestTrue(TEXT("lowered again before every keyed send"), LogHttp.GetVerbosity() <= ELogVerbosity::Log);

		GLog->Flush();
		int32 Warnings = 0;
		for (const FString& L : Log.Lines)
		{
			if (L.Contains(Sentence)) ++Warnings;
			TestFalse(TEXT("no key in the log"), L.Contains(GKey));
		}
		TestEqual(TEXT("one warning"), Warnings, 1);
	}
	LogHttp.SetVerbosity(Original);
#endif
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerHttpReleasesFinishedCallsTest, "SplatterVault.Server.Unit.Http.ReleasesFinishedCalls", SV_SERVER_TEST_FLAGS)
bool FSvServerHttpReleasesFinishedCallsTest::RunTest(const FString& Parameters)
{
	// Answered while its timeout is still waiting: the call (headers, key, body) is released at once.
	{
		FRig Rig;
		Rig.Timers.bInstant = false;
		Rig.Transport->bDeferred = true;
		Rig.Answer(Answer(200, TEXT("{}")));
		FSvServerHttp& Http = Rig.Make();
		const TSharedRef<FOutcome> R = Run(Http, Call(TEXT("billing.getCredits")));
		const TWeakPtr<void> State = Http.GetLastCallForTests();
		TestTrue(TEXT("alive while out"), State.IsValid());
		Rig.Transport->Pump();
		TestTrue(TEXT("answered"), R->Calls == 1 && R->Result.IsOk());
		TestEqual(TEXT("its timeout is still waiting"), Rig.Timers.Pending.Num(), 1);
		TestFalse(TEXT("released"), State.IsValid());
		Rig.Timers.RunAll();
		TestEqual(TEXT("the stale timer does nothing"), R->Calls, 1);
	}
	// Killed while waiting to send again: released while the wait is still pending.
	{
		FRig Rig;
		Rig.Timers.bInstant = false;
		Rig.Answer(Answer(503));
		FSvServerHttp& Http = Rig.Make();
		const TSharedRef<FOutcome> R = Run(Http, Call(TEXT("billing.getCredits")));
		const TWeakPtr<void> State = Http.GetLastCallForTests();
		TestTrue(TEXT("kept while it waits to resend"), State.IsValid() && R->Calls == 0);
		Http.Kill();
		TestEqual(TEXT("the wait is still pending"), Rig.Timers.Pending.Num(), 1);
		TestFalse(TEXT("released after Kill"), State.IsValid());
		Rig.Timers.RunAll();
		TestEqual(TEXT("no send"), Rig.Transport->Requests.Num(), 1);
	}
	// Cancelled while waiting to send again: released too.
	{
		FRig Rig;
		Rig.Timers.bInstant = false;
		Rig.Answer(Answer(503));
		FSvServerHttp& Http = Rig.Make();
		FSvRequestOptions O;
		O.Cancel = MakeShared<FSvCancelHandle>();
		Run(Http, Call(TEXT("billing.getCredits")), O);
		const TWeakPtr<void> State = Http.GetLastCallForTests();
		O.Cancel->Cancel();
		TestFalse(TEXT("released after cancel"), State.IsValid());
	}
	// The default timer (FTSTicker): a finished call's timeout wait is removed and holds nothing.
	{
		FRig Rig;
		Rig.Options.Delay = nullptr;
		Rig.Transport->bDeferred = true;
		Rig.Answer(Answer(200, TEXT("{}")));
		FSvServerHttp& Http = Rig.Make();
		Run(Http, Call(TEXT("billing.getCredits")));
		const TWeakPtr<void> State = Http.GetLastCallForTests();
		Rig.Transport->Pump();
		TestFalse(TEXT("released with the real timer"), State.IsValid());
	}
	return true;
}

#endif
#endif
