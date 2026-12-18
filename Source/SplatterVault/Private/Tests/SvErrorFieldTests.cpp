// Copyright (c) SplatterVault. Licensed under the MIT License.

// Error fields the keyed (studio) client relies on, the SDK error codes it adds, and the transport's cancel path.

#include "Tests/SvTestSupport.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SvHttp.h"
#include "SvPipeline.h"

using namespace SvTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvErrorFieldsReadTest, "SplatterVault.Unit.ErrorFields.ReadsRequestIdBuyUrlErrors", SV_TEST_FLAGS)
bool FSvErrorFieldsReadTest::RunTest(const FString& Parameters)
{
	const FDateTime Now(2026, 11, 15, 12, 0, 0);
	TMap<FString, FString> H;
	H.Add(TEXT("X-Request-Id"), TEXT("r1"));
	const FSvError E = FSvPipeline::ErrorFromResponse(
		JsonReply(403, TEXT("{\"error\":\"insufficient_funds\",\"message\":\"m\",\"buyUrl\":\"https://x/b\",\"errors\":[{\"field\":\"a\"}]}"), H), Now);
	TestEqual(TEXT("code unchanged"), E.Code, FString(TEXT("insufficient_funds")));
	TestEqual(TEXT("request id"), E.RequestId, FString(TEXT("r1")));
	TestEqual(TEXT("buy url"), E.BuyUrl, FString(TEXT("https://x/b")));
	TestEqual(TEXT("errors json"), E.ErrorsJson, FString(TEXT("[{\"field\":\"a\"}]")));
	TestTrue(TEXT("to string names the request"), E.ToString().EndsWith(TEXT(" [request r1]")));
	// Not set by the player pipeline; present for the keyed client.
	TestTrue(TEXT("keyed-client fields empty"), E.OperationId.IsEmpty() && E.Method.IsEmpty() && E.Path.IsEmpty());
	const FSvError Plain = FSvPipeline::ErrorFromResponse(JsonReply(404, TEXT("{\"error\":\"not_found\",\"message\":\"m\"}")), Now);
	TestTrue(TEXT("no request id: ToString has no suffix"), Plain.RequestId.IsEmpty() && !Plain.ToString().Contains(TEXT("[request")));
	TestTrue(TEXT("no buyUrl / errors"), Plain.BuyUrl.IsEmpty() && Plain.ErrorsJson.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvErrorFieldsPlayerCodesTest, "SplatterVault.Unit.ErrorFields.PlayerCodesUnchanged", SV_TEST_FLAGS)
bool FSvErrorFieldsPlayerCodesTest::RunTest(const FString& Parameters)
{
	const FDateTime Now(2026, 11, 15, 12, 0, 0);
	const FSvError E = FSvPipeline::ErrorFromResponse(
		JsonReply(429, TEXT("{\"success\":false,\"error\":\"Too many requests, please try again later.\"}")), Now);
	TestEqual(TEXT("status"), E.Status, 429);
	TestEqual(TEXT("code as before"), E.Code, FString(TEXT("Too many requests, please try again later.")));
	TestTrue(TEXT("new codes"), FString(SvErrorCodes::RedirectNotFollowed) == TEXT("redirect_not_followed")
		&& FString(SvErrorCodes::Aborted) == TEXT("aborted") && FString(SvErrorCodes::OutcomeUnknown) == TEXT("outcome_unknown")
		&& FString(SvErrorCodes::Banned) == TEXT("banned"));
	TestEqual(TEXT("player redirect code kept"), FString(SvErrorCodes::RedirectRefused), FString(TEXT("redirect_refused")));
	TestEqual(TEXT("player cancel code kept"), FString(SvErrorCodes::Cancelled), FString(TEXT("cancelled")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvHttpCancelHandleMovedTest, "SplatterVault.Unit.Http.CancelHandleMovedStillWorks", SV_TEST_FLAGS)
bool FSvHttpCancelHandleMovedTest::RunTest(const FString& Parameters)
{
	// FSvCancelHandle comes from SvHttp.h now (SplatterVaultClient.h still reaches it).
	FSvHttpRequest Req;
	TestFalse(TEXT("no cancel handle by default"), Req.Cancel.IsValid());
	Req.Cancel = MakeShared<FSvCancelHandle>();
	int32 Ran = 0;
	Req.Cancel->OnCancel([&Ran]() { ++Ran; });
	Req.Cancel->Cancel();
	Req.Cancel->Cancel();
	TestEqual(TEXT("callback ran once"), Ran, 1);
	TestTrue(TEXT("cancelled"), Req.Cancel->IsCancelled());
	Req.Cancel->OnCancel([&Ran]() { ++Ran; });
	TestEqual(TEXT("late registration runs at once"), Ran, 2);
	const FSvHttpResponse R = FSvHttpResponse::Failed(ESvTransportFailure::Network);
	TestFalse(TEXT("bCancelled false by default"), R.bCancelled);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvTransportCancelBeforeSendTest, "SplatterVault.Unit.Http.TransportCancelBeforeSend", SV_TEST_FLAGS)
bool FSvTransportCancelBeforeSendTest::RunTest(const FString& Parameters)
{
	FSvHttpRequest Req;
	Req.Method = TEXT("GET");
	Req.Url = TEXT("http://10.255.255.1/");
	Req.TimeoutSeconds = 5.0;
	Req.Cancel = MakeShared<FSvCancelHandle>();
	Req.Cancel->Cancel();
	int32 Completions = 0;
	FSvHttpResponse Got;
	FSvUnrealHttpTransport().Send(Req, [&Completions, &Got](const FSvHttpResponse& R) { ++Completions; Got = R; });
	// An already-cancelled handle completes inside Send itself: nothing is sent.
	TestEqual(TEXT("completed synchronously, exactly once"), Completions, 1);
	TestTrue(TEXT("network failure"), Got.Failure == ESvTransportFailure::Network);
	TestTrue(TEXT("bCancelled"), Got.bCancelled);
	TestEqual(TEXT("no status"), Got.Status, 0);
	return true;
}

namespace
{
	struct FSvCancelInFlightState
	{
		int32 Completions = 0;
		bool bCancelled = false;
		bool bNetwork = false;
		int32 AtCancel = -1;
		double Deadline = 0;
		TSharedPtr<FSvCancelHandle> Handle;
	};

	class FSvCancelInFlightWait : public IAutomationLatentCommand
	{
	public:
		FSvCancelInFlightWait(TSharedRef<FSvCancelInFlightState> InState, FAutomationTestBase* InTest) : State(InState), Test(InTest) {}
		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() < State->Deadline) return false;
			Test->TestEqual(TEXT("one completion right after Cancel"), State->AtCancel, 1);
			Test->TestEqual(TEXT("still one completion after the engine's own answer window"), State->Completions, 1);
			Test->TestTrue(TEXT("bCancelled"), State->bCancelled);
			Test->TestTrue(TEXT("network failure"), State->bNetwork);
			return true;
		}
	private:
		TSharedRef<FSvCancelInFlightState> State;
		FAutomationTestBase* Test;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvTransportCancelInFlightTest, "SplatterVault.Unit.Http.TransportCancelInFlight", SV_TEST_FLAGS)
bool FSvTransportCancelInFlightTest::RunTest(const FString& Parameters)
{
	const TSharedRef<FSvCancelInFlightState> State = MakeShared<FSvCancelInFlightState>();
	FSvHttpRequest Req;
	Req.Method = TEXT("GET");
	Req.Url = TEXT("http://10.255.255.1/"); // never answers
	Req.TimeoutSeconds = 5.0;
	Req.Cancel = MakeShared<FSvCancelHandle>();
	FSvUnrealHttpTransport().Send(Req, [State](const FSvHttpResponse& R)
	{
		++State->Completions;
		State->bCancelled = R.bCancelled;
		State->bNetwork = R.Failure == ESvTransportFailure::Network;
	});
	TestEqual(TEXT("not completed before Cancel"), State->Completions, 0);
	Req.Cancel->Cancel();
	State->AtCancel = State->Completions;
	Req.Cancel->Cancel(); // twice: nothing more
	State->Deadline = FPlatformTime::Seconds() + 1.5;
	ADD_LATENT_AUTOMATION_COMMAND(FSvCancelInFlightWait(State, this));
	return true;
}

#endif
