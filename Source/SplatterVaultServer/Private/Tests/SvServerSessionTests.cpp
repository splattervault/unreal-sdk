// Copyright (c) SplatterVault. Licensed under the MIT License.

// The keyed client's session, game and server-pool calls: one test per operation (method, URL, exact body, key, answer
// read), ids above 2^31 and a cleared nullable, WaitUntilReady (ready signal, join port, wss url, backoff, session_ended,
// wait_timeout, failures, cancel), the pool claim conflict and the client itself.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SplatterVaultServerClient.h"
#include "Tests/SvServerTestSupport.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SvConstants.h"

namespace
{
	const TCHAR* GKey = TEXT("sv_org_SECRET_9f8e7d6c5b4a");
	const TCHAR* GBase = TEXT("https://splattervault.com/rest");
	const TCHAR* GSession = TEXT("{\"id\":4211,\"status\":\"Pending\",\"code\":\"ABCD\",\"region\":\"NYC3\",\"connection\":null}");

	/** A client over a fake transport, instant fake timers that move a fake clock, and fixed jitter. */
	struct FRig
	{
		TSharedRef<SvServerTest::FFakeTransport> Transport = MakeShared<SvServerTest::FFakeTransport>();
		FSvServerClientOptions Options;
		FDateTime Now = FDateTime(2026, 12, 15, 12, 0, 0);
		/** Every wait asked of the timer (seconds). */
		TArray<double> Waits;
		/** False: waits are queued in Pending instead of run (cancel tests). */
		bool bInstant = true;
		TArray<TFunction<void()>> Pending;
		TSharedPtr<FSplatterVaultServerClient> Client;

		FRig()
		{
			Options.ApiKey = GKey;
			Options.BaseUrl = GBase;
			Options.Transport = Transport;
			Options.Clock = [this]() { return Now; };
			Options.Delay = [this](double Seconds, TFunction<void()> Then)
			{
				Waits.Add(Seconds);
				if (!bInstant)
				{
					Pending.Add(MoveTemp(Then));
					return;
				}
				Now += FTimespan::FromSeconds(Seconds);
				Then();
			};
			Options.Retry.Random = []() { return 1.0; };
		}

		FSplatterVaultServerClient& Make()
		{
			FSvError Error;
			Client = FSplatterVaultServerClient::Create(Options, Error);
			check(Client.IsValid());
			return *Client;
		}

		/** Answers every request with Status and Body. */
		void Answer(int32 Status, const FString& Body)
		{
			Transport->Handler = [Status, Body](const FSvHttpRequest&) { return FSvHttpResponse::Make(Status, Body); };
		}

		/** Answers the requests with Seq in order (the last one again once it runs out). */
		void Answers(TArray<TPair<int32, FString>> Seq)
		{
			TSharedRef<int32> N = MakeShared<int32>(0);
			Transport->Handler = [Seq, N](const FSvHttpRequest&)
			{
				const int32 I = FMath::Min(*N, Seq.Num() - 1);
				++*N;
				return FSvHttpResponse::Make(Seq[I].Key, Seq[I].Value);
			};
		}

		int32 Sent() const { return Transport->Requests.Num(); }

		const FSvHttpRequest& Last() const
		{
			static const FSvHttpRequest None;
			return Transport->Requests.Num() > 0 ? Transport->Requests.Last() : None;
		}
	};

	TPair<int32, FString> A(int32 Status, const FString& Body)
	{
		return TPair<int32, FString>(Status, Body);
	}

	/** The future's result (it must be complete already: the fake transport answers inside Send). */
	template <typename T>
	TSvResult<T> Result(FAutomationTestBase& Test, TSvFuture<T>& Future)
	{
		if (!Future.IsReady())
		{
			Test.AddError(TEXT("the future is not complete"));
			return TSvResult<T>::Fail(FSvError(0, TEXT("not_complete"), TEXT("")));
		}
		return Future.Get();
	}

	/** Checks one request: method, URL after the base, exact body (empty: none), and the API key header. */
	void ExpectRequest(FAutomationTestBase& Test, const FSvHttpRequest& R, const TCHAR* Method, const FString& Tail, const FString& Body)
	{
		Test.TestEqual(TEXT("method"), R.Method, FString(Method));
		Test.TestEqual(TEXT("url"), R.Url, FString(GBase) + Tail);
		Test.TestEqual(TEXT("body"), R.Body, Body);
		const FString* Key = R.Headers.Find(TEXT("X-API-Key"));
		Test.TestTrue(TEXT("the API key is sent"), Key != nullptr && *Key == GKey);
	}

	FString ActiveSession(const FString& Extra)
	{
		return FString::Printf(TEXT("{\"id\":77,\"status\":\"Active\"%s}"), *Extra);
	}
}

// ─── Sessions (credit) ────────────────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsCreateTest, "SplatterVault.Server.Unit.Sessions.Create", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsCreateTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(201, GSession);
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvCreateCreditSessionRequest Body;
	Body.GameTypeConfigKey = TEXT("my-game");
	Body.FriendlyName = TEXT("Match 7");
	Body.HasIdleTimeoutMinutes = true;
	Body.IdleTimeoutMinutes = 15;
	Body.SetVariable(TEXT("-maxPlayers"), (int64)16);
	Body.SetVariable(TEXT("-mode"), TEXT("Ranked \"A\""));
	Body.SetVariable(TEXT("-public"), true);
	Body.PlayerIps.Add(TEXT("198.51.100.23"));
	FSvConfigFileValues File;
	File.Values.Add(TEXT("motd"), TEXT("hi"));
	Body.ConfigFileOverrides.Add(TEXT("server.cfg"), File);
	Body.HasAutoDestroyOnProcessExit = true;
	Body.AutoDestroyOnProcessExit = false;

	TSvFuture<FSvServerSession> F = Sv.Sessions().Create(Body);
	const TSvResult<FSvServerSession> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), TEXT("/credits/sessions"),
		TEXT("{\"gameTypeConfigKey\":\"my-game\",\"region\":\"NYC3\",\"friendlyName\":\"Match 7\",")
		TEXT("\"environmentVariables\":{\"-maxPlayers\":16,\"-mode\":\"Ranked \\\"A\\\"\",\"-public\":true},")
		TEXT("\"configFileOverrides\":{\"server.cfg\":{\"motd\":\"hi\"}},\"autoDestroyOnProcessExit\":false,")
		TEXT("\"idleTimeoutMinutes\":15,\"playerIps\":[\"198.51.100.23\"]}"));
	TestTrue(TEXT("answered"), R.IsOk());
	TestEqual(TEXT("id"), R.GetValue().Id, (int64)4211);
	TestEqual(TEXT("status"), R.GetValue().Status, FString(TEXT("Pending")));
	TestEqual(TEXT("code"), R.GetValue().Code, FString(TEXT("ABCD")));
	TestFalse(TEXT("connection null"), R.GetValue().HasConnection);

	// A launch-argument value that is not JSON is refused before anything is sent.
	FSvCreateCreditSessionRequest Bad;
	Bad.EnvironmentVariablesJson.Add(TEXT("-mode"), TEXT("Ranked"));
	const int32 Before = Rig.Sent();
	TSvFuture<FSvServerSession> BadF = Sv.Sessions().Create(Bad);
	const TSvResult<FSvServerSession> BadR = Result(*this, BadF);
	TestTrue(TEXT("bad value refused"), BadR.IsError() && BadR.GetError().Is(SvErrorCodes::InvalidArgument));
	TestEqual(TEXT("refusal names the operation"), BadR.GetError().OperationId, FString(TEXT("sessions.createCredit")));
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsListTest, "SplatterVault.Server.Unit.Sessions.List", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsListTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, FString::Printf(TEXT("[%s]"), GSession));
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvSessionListFilter Filter;
	Filter.HasOrganizationId = true;
	Filter.OrganizationId = 7;
	Filter.Status = TEXT("Active,Pending");
	TSvFuture<TArray<FSvServerSession>> F = Sv.Sessions().List(Filter);
	const TSvResult<TArray<FSvServerSession>> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/credits/sessions?organizationId=7&status=Active%2CPending"), FString());
	TestTrue(TEXT("one session"), R.IsOk() && R.GetValue().Num() == 1 && R.GetValue()[0].Id == 4211);

	TSvFuture<TArray<FSvServerSession>> All = Sv.Sessions().List();
	Result(*this, All);
	TestEqual(TEXT("no filter: no query"), Rig.Last().Url, FString(GBase) + TEXT("/credits/sessions"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsGetTest, "SplatterVault.Server.Unit.Sessions.Get", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsGetTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"id\":4211,\"code\":\"ABCD\",\"serverName\":\"sv-1\",\"hostname\":\"h1\",\"friendlyName\":\"Match\",\"status\":\"Active\",")
		TEXT("\"gameType\":\"PPG\",\"region\":\"NYC3\",\"requestedArea\":\"us-east\",\"mode\":\"Ranked\",\"scheduledStartTime\":null,")
		TEXT("\"scheduledEndTime\":\"2026-12-15T13:00:00Z\",\"serverStart\":\"2026-12-15T12:00:00Z\",\"serverStoppedAt\":null,")
		TEXT("\"slaveIp\":\"203.0.113.10\",\"slavePort\":8100,\"createdById\":12,\"serverType\":\"Credit\",\"serverSizeId\":3,")
		TEXT("\"buildId\":null,\"volumeId\":5,\"creditsDeducted\":true,\"organizationId\":11,\"stopReason\":null,")
		TEXT("\"stopReasonDetails\":{\"exitCode\":0},\"idleTimeoutMinutes\":15,\"idleSince\":null,\"lastPeerSampleAt\":\"2026-12-15T12:01:00Z\",")
		TEXT("\"idleMonitorState\":\"active\",\"ready\":true,\"readyAt\":\"2026-12-15T12:00:30Z\",\"readyDeadlineAt\":\"2026-12-15T12:05:00Z\",")
		TEXT("\"serverSize\":{\"id\":3,\"friendlyName\":\"Medium\",\"creditsPerMinute\":0.0201,\"listCreditsPerMinute\":0.0223,\"discountPercent\":10},\"extra\":[1,2],")
		TEXT("\"connection\":{\"host\":\"play.example.com\",\"primaryPort\":7777,\"ports\":[{\"id\":\"game\",\"label\":\"Game\",\"port\":7777,")
		TEXT("\"protocol\":\"udp\",\"url\":\"wss://203.0.113.10:7777\"}],\"password\":\"ABCD\",\"code\":\"ABCD\",\"serverName\":\"sv-1\",")
		TEXT("\"connectionMode\":\"direct_ip\",\"launchUrl\":null,\"showHost\":true,\"showPassword\":false,\"version\":\"1.2\",\"platform\":\"pc\",")
		TEXT("\"instructions\":{\"summary\":\"Join\",\"steps\":[\"a\",\"b\"]},\"url\":\"wss://203.0.113.10:7777\",\"tlsExpiresAt\":\"2027-03-01T00:00:00Z\"}}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvGetSessionQuery Slim;
	Slim.Slim = true;
	TSvFuture<FSvServerSession> F = Sv.Sessions().Get(4211, Slim);
	const TSvResult<FSvServerSession> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/game-sessions/4211?slim=true"), FString());
	TestTrue(TEXT("answered"), R.IsOk());
	const FSvServerSession& S = R.GetValue();
	TestEqual(TEXT("id"), S.Id, (int64)4211);
	TestEqual(TEXT("hostname"), S.Hostname, FString(TEXT("h1")));
	TestEqual(TEXT("requestedArea"), S.RequestedArea, FString(TEXT("us-east")));
	TestEqual(TEXT("null string: empty"), S.ScheduledStartTime, FString());
	TestEqual(TEXT("scheduledEndTime"), S.ScheduledEndTime, FString(TEXT("2026-12-15T13:00:00Z")));
	TestTrue(TEXT("slavePort"), S.HasSlavePort && S.SlavePort == 8100);
	TestTrue(TEXT("createdById"), S.HasCreatedById && S.CreatedById == 12);
	TestTrue(TEXT("serverSizeId"), S.HasServerSizeId && S.ServerSizeId == 3);
	TestFalse(TEXT("buildId null"), S.HasBuildId);
	TestTrue(TEXT("volumeId"), S.HasVolumeId && S.VolumeId == 5);
	TestTrue(TEXT("creditsDeducted"), S.CreditsDeducted);
	TestTrue(TEXT("organizationId"), S.HasOrganizationId && S.OrganizationId == 11);
	TestEqual(TEXT("stopReasonDetails kept as JSON"), S.StopReasonDetailsJson, FString(TEXT("{\"exitCode\":0}")));
	TestTrue(TEXT("idleTimeoutMinutes"), S.HasIdleTimeoutMinutes && S.IdleTimeoutMinutes == 15);
	TestEqual(TEXT("idleMonitorState"), S.IdleMonitorState, FString(TEXT("active")));
	TestTrue(TEXT("ready"), S.IsReady());
	TestEqual(TEXT("readyDeadlineAt"), S.ReadyDeadlineAt, FString(TEXT("2026-12-15T12:05:00Z")));
	TestTrue(TEXT("serverSize"), S.HasServerSize && S.ServerSize.Id == 3 && FMath::IsNearlyEqual(S.ServerSize.CreditsPerMinute, 0.0201));
	TestTrue(TEXT("serverSize list rate (an organization pays)"),
		S.ServerSize.HasListCreditsPerMinute && FMath::IsNearlyEqual(S.ServerSize.ListCreditsPerMinute, 0.0223));
	TestTrue(TEXT("serverSize discount"), S.ServerSize.HasDiscountPercent && FMath::IsNearlyEqual(S.ServerSize.DiscountPercent, 10.0));
	TestTrue(TEXT("connection"), S.HasConnection);
	TestEqual(TEXT("host"), S.Connection.Host, FString(TEXT("play.example.com")));
	TestTrue(TEXT("primaryPort"), S.Connection.HasPrimaryPort && S.Connection.PrimaryPort == 7777);
	TestTrue(TEXT("ports"), S.Connection.Ports.Num() == 1 && S.Connection.Ports[0].Port == 7777 && S.Connection.Ports[0].Protocol == TEXT("udp"));
	TestTrue(TEXT("instructions"), S.Connection.HasInstructions && S.Connection.Instructions.Steps.Num() == 2);
	TestTrue(TEXT("showHost / showPassword"), S.Connection.ShowHost && !S.Connection.ShowPassword);
	TestEqual(TEXT("tlsExpiresAt"), S.Connection.TlsExpiresAt, FString(TEXT("2027-03-01T00:00:00Z")));
	TestEqual(TEXT("JoinHost"), S.JoinHost(), FString(TEXT("play.example.com")));
	int32 Port = 0;
	TestTrue(TEXT("JoinPort"), S.JoinPort(Port) && Port == 7777);
	TestEqual(TEXT("SvConnectionUrl"), SvConnectionUrl(S), FString(TEXT("wss://203.0.113.10:7777")));

	TSvFuture<FSvServerSession> Full = Sv.Sessions().Get(4211);
	Result(*this, Full);
	TestEqual(TEXT("not slim: no query"), Rig.Last().Url, FString(GBase) + TEXT("/game-sessions/4211"));

	// A person pays: the size has no list rate and no discount.
	FRig Personal;
	Personal.Answer(200, TEXT("{\"id\":4212,\"status\":\"Active\",\"serverSize\":{\"id\":3,\"friendlyName\":\"Medium\",\"creditsPerMinute\":0.0223}}"));
	TSvFuture<FSvServerSession> PF = Personal.Make().Sessions().Get(4212);
	const TSvResult<FSvServerSession> PR = Result(*this, PF);
	TestTrue(TEXT("personal answered"), PR.IsOk() && PR.GetValue().HasServerSize);
	TestTrue(TEXT("personal rate"), FMath::IsNearlyEqual(PR.GetValue().ServerSize.CreditsPerMinute, 0.0223));
	TestFalse(TEXT("personal: no list rate"), PR.GetValue().ServerSize.HasListCreditsPerMinute);
	TestFalse(TEXT("personal: no discount"), PR.GetValue().ServerSize.HasDiscountPercent);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsListMineTest, "SplatterVault.Server.Unit.Sessions.ListMine", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsListMineTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, FString::Printf(TEXT("[%s,%s]"), GSession, GSession));
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvMySessionsFilter Filter;
	Filter.GameType = TEXT("PPG");
	Filter.Status = TEXT("Active");
	TSvFuture<TArray<FSvServerSession>> F = Sv.Sessions().ListMine(Filter);
	const TSvResult<TArray<FSvServerSession>> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/game-sessions/my-sessions?gameType=PPG&status=Active"), FString());
	TestTrue(TEXT("two sessions"), R.IsOk() && R.GetValue().Num() == 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsStopTest, "SplatterVault.Server.Unit.Sessions.Stop", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsStopTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"session\":{\"id\":4211,\"status\":\"Not Active\",\"stopReason\":\"USER_STOP\"},\"totalHours\":0.5,\"totalCost\":0.67}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvStopSessionResult> F = Sv.Sessions().Stop(4211);
	const TSvResult<FSvStopSessionResult> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), TEXT("/credits/sessions/4211/stop"), TEXT("{}"));
	TestTrue(TEXT("answered"), R.IsOk());
	TestTrue(TEXT("session stopped"), R.GetValue().Session.IsStopped() && R.GetValue().Session.StopReason == TEXT("USER_STOP"));
	TestTrue(TEXT("hours and cost"), FMath::IsNearlyEqual(R.GetValue().TotalHours, 0.5) && FMath::IsNearlyEqual(R.GetValue().TotalCost, 0.67));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsDeletePendingTest, "SplatterVault.Server.Unit.Sessions.DeletePending", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsDeletePendingTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"message\":\"Session deleted and droplet destroyed\",\"session\":{\"id\":4211,\"status\":\"Not Active\"}}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	// A DELETE with no body, on the /subscriptions path whatever the session's type.
	TSvFuture<FSvDeleteSessionResult> F = Sv.Sessions().DeletePending(4211);
	const TSvResult<FSvDeleteSessionResult> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("DELETE"), TEXT("/subscriptions/sessions/4211"), FString());
	TestEqual(TEXT("slow timeout, like Stop"), Rig.Last().TimeoutSeconds, 60.0);
	TestTrue(TEXT("answered"), R.IsOk());
	TestEqual(TEXT("message"), R.GetValue().Message, FString(TEXT("Session deleted and droplet destroyed")));
	TestEqual(TEXT("session"), R.GetValue().Session.Id, (int64)4211);
	TestTrue(TEXT("session ended"), R.GetValue().Session.IsStopped());

	// A session already Active: the platform's 400, sent once.
	FRig Active;
	Active.Answer(400, TEXT("{\"name\":\"BAD_REQUEST\",\"message\":\"Can only delete pending or scheduled sessions\",\"status\":400}"));
	TSvFuture<FSvDeleteSessionResult> AF = Active.Make().Sessions().DeletePending(4211);
	const TSvResult<FSvDeleteSessionResult> AR = Result(*this, AF);
	TestTrue(TEXT("400 refused"), AR.IsError() && AR.GetError().Status == 400 && AR.GetError().ErrorName == TEXT("BAD_REQUEST"));
	TestEqual(TEXT("400 operation"), AR.GetError().OperationId, FString(TEXT("sessions.deletePending")));
	TestEqual(TEXT("400 sent once"), Active.Sent(), 1);

	// Never sent again (like Stop): a 500 leaves its outcome unknown after one send.
	FRig Broken;
	Broken.Answer(500, TEXT("{\"name\":\"INTERNAL_SERVER_ERROR\",\"message\":\"Oops.\"}"));
	TSvFuture<FSvDeleteSessionResult> BF = Broken.Make().Sessions().DeletePending(4211);
	const TSvResult<FSvDeleteSessionResult> BR = Result(*this, BF);
	TestTrue(TEXT("500 outcome unknown"), BR.IsError() && BR.GetError().OutcomeUnknown);
	TestEqual(TEXT("500 sent once"), Broken.Sent(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsRenameTest, "SplatterVault.Server.Unit.Sessions.Rename", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsRenameTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"id\":4211,\"status\":\"Pending\",\"friendlyName\":\"Finals\"}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvServerSession> F = Sv.Sessions().Rename(4211, TEXT("Finals"));
	const TSvResult<FSvServerSession> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("PUT"), TEXT("/credits/sessions/4211/friendly-name"), TEXT("{\"friendlyName\":\"Finals\"}"));
	TestTrue(TEXT("renamed"), R.IsOk() && R.GetValue().FriendlyName == TEXT("Finals"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsRescheduleTest, "SplatterVault.Server.Unit.Sessions.Reschedule", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsRescheduleTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, GSession);
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvRescheduleSessionRequest Body;
	Body.ScheduledStartTime = TEXT("2026-11-16T18:00:00Z");
	Body.ScheduledEndTime = TEXT("2026-11-16T20:00:00Z");
	TSvFuture<FSvServerSession> F = Sv.Sessions().Reschedule(4211, Body);
	const TSvResult<FSvServerSession> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("PUT"), TEXT("/credits/sessions/4211/schedule"),
		TEXT("{\"scheduledStartTime\":\"2026-11-16T18:00:00Z\",\"scheduledEndTime\":\"2026-11-16T20:00:00Z\"}"));
	TestTrue(TEXT("answered"), R.IsOk() && R.GetValue().Id == 4211);

	// An end time and "clear the end time" together are refused before anything is sent (Unity ScheduleBody).
	Body.ClearScheduledEndTime = true;
	const int32 Before = Rig.Sent();
	TSvFuture<FSvServerSession> BadF = Sv.Sessions().Reschedule(4211, Body);
	const TSvResult<FSvServerSession> Bad = Result(*this, BadF);
	TestTrue(TEXT("both refused"), Bad.IsError() && Bad.GetError().Is(SvErrorCodes::InvalidArgument));
	TestEqual(TEXT("refusal has the path"), Bad.GetError().Path, FString(TEXT("/credits/sessions/4211/schedule")));
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsCancelScheduleTest, "SplatterVault.Server.Unit.Sessions.CancelSchedule", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsCancelScheduleTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, FString::Printf(TEXT("{\"message\":\"Scheduled session canceled\",\"session\":%s}"), GSession));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvCancelScheduleResult> F = Sv.Sessions().CancelSchedule(4211);
	const TSvResult<FSvCancelScheduleResult> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), TEXT("/credits/sessions/4211/cancel-schedule"), TEXT("{}"));
	TestTrue(TEXT("answered"), R.IsOk());
	TestEqual(TEXT("message"), R.GetValue().Message, FString(TEXT("Scheduled session canceled")));
	TestEqual(TEXT("session"), R.GetValue().Session.Id, (int64)4211);
	return true;
}

// ─── Sessions (subscription) ──────────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsSubscriptionCreateTest, "SplatterVault.Server.Unit.Sessions.SubscriptionCreate", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsSubscriptionCreateTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(201, GSession);
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvCreateSubscriptionSessionRequest Body;
	Body.GameTypeConfigKey = TEXT("my-game");
	TSvFuture<FSvServerSession> F = Sv.Sessions().Subscription().Create(Body);
	const TSvResult<FSvServerSession> R = Result(*this, F);
	// Region defaults to "NYC3" as Unity's CreateSessionRequest (Node sends no region unless given).
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), TEXT("/subscriptions/sessions"), TEXT("{\"gameTypeConfigKey\":\"my-game\",\"region\":\"NYC3\"}"));
	TestTrue(TEXT("answered"), R.IsOk() && R.GetValue().Id == 4211);

	Body.Region.Reset();
	TSvFuture<FSvServerSession> NoRegion = Sv.Sessions().Subscription().Create(Body);
	Result(*this, NoRegion);
	TestEqual(TEXT("empty region: left out"), Rig.Last().Body, FString(TEXT("{\"gameTypeConfigKey\":\"my-game\"}")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsSubscriptionListTest, "SplatterVault.Server.Unit.Sessions.SubscriptionList", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsSubscriptionListTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("[]"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvSessionListFilter Filter;
	Filter.HasOrganizationId = true;
	Filter.OrganizationId = 0;
	TSvFuture<TArray<FSvServerSession>> F = Sv.Sessions().Subscription().List(Filter);
	const TSvResult<TArray<FSvServerSession>> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/subscriptions/sessions?organizationId=0"), FString());
	TestTrue(TEXT("empty list"), R.IsOk() && R.GetValue().Num() == 0);

	// No content reads as an empty list (Unity); an object where a list belongs is invalid_response.
	Rig.Answer(204, FString());
	TSvFuture<TArray<FSvServerSession>> NoContent = Sv.Sessions().Subscription().List();
	const TSvResult<TArray<FSvServerSession>> N = Result(*this, NoContent);
	TestTrue(TEXT("204: empty list"), N.IsOk() && N.GetValue().Num() == 0);
	Rig.Answer(200, GSession);
	TSvFuture<TArray<FSvServerSession>> Wrong = Sv.Sessions().Subscription().List();
	const TSvResult<TArray<FSvServerSession>> W = Result(*this, Wrong);
	TestTrue(TEXT("object instead of a list: invalid_response"), W.IsError() && W.GetError().Is(SvErrorCodes::InvalidResponse) && W.GetError().Status == 200);
	TestEqual(TEXT("names the operation"), W.GetError().OperationId, FString(TEXT("sessions.listSubscription")));
	TestEqual(TEXT("and its method"), W.GetError().Method, FString(TEXT("GET")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsSubscriptionStopTest, "SplatterVault.Server.Unit.Sessions.SubscriptionStop", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsSubscriptionStopTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"id\":9,\"status\":\"Not Active\"}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvServerSession> F = Sv.Sessions().Subscription().Stop(9);
	const TSvResult<FSvServerSession> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), TEXT("/subscriptions/sessions/9/stop"), TEXT("{}"));
	TestTrue(TEXT("stopped"), R.IsOk() && R.GetValue().Id == 9 && R.GetValue().IsStopped());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsSubscriptionRenameTest, "SplatterVault.Server.Unit.Sessions.SubscriptionRename", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsSubscriptionRenameTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"id\":9,\"status\":\"Active\",\"friendlyName\":\"Scrim\"}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvServerSession> F = Sv.Sessions().Subscription().Rename(9, TEXT("Scrim"));
	const TSvResult<FSvServerSession> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("PUT"), TEXT("/subscriptions/sessions/9/friendly-name"), TEXT("{\"friendlyName\":\"Scrim\"}"));
	TestTrue(TEXT("renamed"), R.IsOk() && R.GetValue().FriendlyName == TEXT("Scrim"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsSubscriptionRescheduleTest, "SplatterVault.Server.Unit.Sessions.SubscriptionReschedule", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsSubscriptionRescheduleTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"id\":9,\"status\":\"Active\",\"scheduledEndTime\":\"2026-11-16T20:00:00Z\"}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvRescheduleSessionRequest Body;
	Body.ScheduledEndTime = TEXT("2026-11-16T20:00:00Z");
	TSvFuture<FSvServerSession> F = Sv.Sessions().Subscription().Reschedule(9, Body);
	const TSvResult<FSvServerSession> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("PUT"), TEXT("/subscriptions/sessions/9/schedule"), TEXT("{\"scheduledEndTime\":\"2026-11-16T20:00:00Z\"}"));
	TestTrue(TEXT("rescheduled"), R.IsOk() && R.GetValue().ScheduledEndTime == TEXT("2026-11-16T20:00:00Z"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsSubscriptionCancelScheduleTest, "SplatterVault.Server.Unit.Sessions.SubscriptionCancelSchedule", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsSubscriptionCancelScheduleTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"message\":\"ok\",\"session\":{\"id\":9,\"status\":\"Not Active\"}}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvCancelScheduleResult> F = Sv.Sessions().Subscription().CancelSchedule(9);
	const TSvResult<FSvCancelScheduleResult> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), TEXT("/subscriptions/sessions/9/cancel-schedule"), TEXT("{}"));
	TestTrue(TEXT("cancelled"), R.IsOk() && R.GetValue().Message == TEXT("ok") && R.GetValue().Session.Id == 9);
	return true;
}

// ─── Games and pools ──────────────────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerGamesGetConfigurableArgsTest, "SplatterVault.Server.Unit.Games.GetConfigurableArgs", SV_SERVER_TEST_FLAGS)
bool FSvServerGamesGetConfigurableArgsTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("[{\"flag\":\"-maxPlayers\",\"value\":\"{{maxPlayers}}\",\"type\":\"number\",\"userConfigurable\":true,\"label\":\"Max\",")
		TEXT("\"required\":true,\"min\":2,\"max\":16.5,\"semantic\":null,\"excludeWhenPublic\":false},")
		TEXT("{\"flag\":\"-mode\",\"type\":\"select\",\"options\":[{\"label\":\"Ranked\",\"value\":\"ranked\"}],\"falseValue\":null,\"min\":null}]"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<TArray<FSvLaunchArgument>> F = Sv.Games().GetConfigurableArgs(TEXT("my game"));
	const TSvResult<TArray<FSvLaunchArgument>> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/game-types/my%20game/configurable-args"), FString());
	TestTrue(TEXT("two args"), R.IsOk() && R.GetValue().Num() == 2);
	if (R.IsOk() && R.GetValue().Num() == 2)
	{
		const FSvLaunchArgument& Max = R.GetValue()[0];
		TestEqual(TEXT("flag"), Max.Flag, FString(TEXT("-maxPlayers")));
		TestTrue(TEXT("userConfigurable, required"), Max.UserConfigurable && Max.Required);
		TestTrue(TEXT("min / max"), Max.HasMin && Max.Min == 2 && Max.HasMax && Max.Max == 16.5);
		const FSvLaunchArgument& Mode = R.GetValue()[1];
		TestTrue(TEXT("options"), Mode.Options.Num() == 1 && Mode.Options[0].Value == TEXT("ranked"));
		TestFalse(TEXT("min null"), Mode.HasMin);
	}

	const int32 Before = Rig.Sent();
	TSvFuture<TArray<FSvLaunchArgument>> Empty = Sv.Games().GetConfigurableArgs(FString());
	const TSvResult<TArray<FSvLaunchArgument>> E = Result(*this, Empty);
	TestTrue(TEXT("no game: refused"), E.IsError() && E.GetError().Is(SvErrorCodes::InvalidArgument));
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerPoolsClaimTest, "SplatterVault.Server.Unit.Pools.Claim", SV_SERVER_TEST_FLAGS)
bool FSvServerPoolsClaimTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"sessionId\":4300,\"serverInstanceId\":77,\"connection\":{\"host\":\"203.0.113.9\",\"primaryPort\":7777,\"code\":\"QWER\"}}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvPoolClaimRequest Body;
	Body.FriendlyName = TEXT("Ranked #88");
	Body.Mode = TEXT("Ranked");
	Body.HasTtlSeconds = true;
	Body.TtlSeconds = 3600;
	Body.SetArg(TEXT("-maxPlayers"), (int64)8);
	Body.ShareTargets.TeamIds.Add(5);
	TSvFuture<FSvPoolClaimResult> F = Sv.ServerPools().Claim(12, Body);
	const TSvResult<FSvPoolClaimResult> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), TEXT("/server-pools/12/claim"),
		TEXT("{\"friendlyName\":\"Ranked #88\",\"mode\":\"Ranked\",\"argOverrides\":{\"-maxPlayers\":8},\"shareTargets\":{\"teamIds\":[5]},\"ttlSeconds\":3600}"));
	TestTrue(TEXT("answered"), R.IsOk());
	TestEqual(TEXT("sessionId"), R.GetValue().SessionId, (int64)4300);
	TestEqual(TEXT("serverInstanceId"), R.GetValue().ServerInstanceId, (int64)77);
	TestTrue(TEXT("connection"), R.GetValue().HasConnection && R.GetValue().Connection.Host == TEXT("203.0.113.9") && R.GetValue().Connection.PrimaryPort == 7777);
	TestEqual(TEXT("code"), R.GetValue().Connection.Code, FString(TEXT("QWER")));

	TSvFuture<FSvPoolClaimResult> NoBody = Sv.ServerPools().Claim(3);
	Result(*this, NoBody);
	TestEqual(TEXT("no body: an empty object"), Rig.Last().Body, FString(TEXT("{}")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerPoolsListTest, "SplatterVault.Server.Unit.Pools.List", SV_SERVER_TEST_FLAGS)
bool FSvServerPoolsListTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("[{\"id\":12,\"name\":\"NYC warm\",\"description\":null,\"ownerUserId\":4,\"ownerOrganizationId\":null,\"gameTypeConfigId\":9,")
		TEXT("\"region\":\"NYC3\",\"serverSizeId\":null,\"status\":\"active\",\"provisioningMode\":\"live\",\"sizingMode\":\"autoscale\",")
		TEXT("\"minInstances\":1,\"maxInstances\":4,\"autoClaim\":true,\"shared\":false,\"warmStart\":true,\"buildId\":383,")
		TEXT("\"liveBurnPerMinute\":0.05,\"createdAt\":\"2026-12-01T00:00:00Z\",\"updatedAt\":\"2026-12-02T00:00:00Z\"}]"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<TArray<FSvServerPool>> F = Sv.ServerPools().List();
	const TSvResult<TArray<FSvServerPool>> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/server-pools"), FString());
	TestTrue(TEXT("one pool"), R.IsOk() && R.GetValue().Num() == 1);
	if (R.IsOk() && R.GetValue().Num() == 1)
	{
		const FSvServerPool& P = R.GetValue()[0];
		TestEqual(TEXT("id"), P.Id, (int64)12);
		TestEqual(TEXT("gameTypeConfigId"), P.GameTypeConfigId, (int64)9);
		TestTrue(TEXT("owner user, no owner org"), P.HasOwnerUserId && P.OwnerUserId == 4 && !P.HasOwnerOrganizationId);
		TestTrue(TEXT("autoscale 1..4"), P.HasMinInstances && P.MinInstances == 1 && P.HasMaxInstances && P.MaxInstances == 4 && !P.HasFixedCount);
		TestTrue(TEXT("flags"), P.AutoClaim && !P.Shared && P.WarmStart);
		TestTrue(TEXT("buildId"), P.HasBuildId && P.BuildId == 383);
		TestTrue(TEXT("burn"), P.HasLiveBurnPerMinute && FMath::IsNearlyEqual(P.LiveBurnPerMinute, 0.05));
	}

	FSvServerPoolListFilter Filter;
	Filter.HasOrganizationId = true;
	Filter.OrganizationId = 11;
	TSvFuture<TArray<FSvServerPool>> Org = Sv.ServerPools().List(Filter);
	Result(*this, Org);
	TestEqual(TEXT("organization filter"), Rig.Last().Url, FString(GBase) + TEXT("/server-pools?organizationId=11"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerPoolsClaimConflictTest, "SplatterVault.Server.Unit.Pools.ClaimConflict", SV_SERVER_TEST_FLAGS)
bool FSvServerPoolsClaimConflictTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	FSplatterVaultServerClient& Sv = Rig.Make();

	auto ClaimError = [&](int32 Status, const FString& Body)
	{
		Rig.Answer(Status, Body);
		TSvFuture<FSvPoolClaimResult> F = Sv.ServerPools().Claim(12);
		return Result(*this, F).GetError();
	};

	struct FCase
	{
		const TCHAR* Message;
		bool bBusy;
	};
	const FCase Cases[] = {
		{TEXT("Pool claim is busy \\u2014 retry"), true},
		{TEXT("No warm server connected in this pool \\u2014 retry."), true},
		{TEXT("Pool claim is busy - RETRY ! "), true},
		{TEXT("No warm server available in this pool"), false},
		{TEXT("please retryable"), false},
		{TEXT("autoretry"), false},
		{TEXT("Something new"), false},
	};
	for (const FCase& C : Cases)
	{
		const FSvError E = ClaimError(409, FString::Printf(TEXT("{\"name\":\"CONFLICT\",\"message\":\"%s\"}"), C.Message));
		FSvPoolClaimConflict Out;
		TestTrue(FString::Printf(TEXT("a 409 of claim is a conflict: %s"), C.Message), SvPoolClaimConflict(E, Out));
		TestEqual(FString::Printf(TEXT("kind of: %s"), C.Message), Out.Kind, C.bBusy ? ESvPoolClaimConflictKind::Busy : ESvPoolClaimConflictKind::NoWarmServer);
		TestEqual(FString::Printf(TEXT("name of: %s"), C.Message), Out.Name, FString(C.bBusy ? TEXT("busy") : TEXT("no_warm_server")));
	}

	FSvPoolClaimConflict Out;
	const FSvError NoMessage = ClaimError(409, TEXT("{\"name\":\"CONFLICT\"}"));
	TestTrue(TEXT("a 409 without a message: no_warm_server"), SvPoolClaimConflict(NoMessage, Out) && Out.Kind == ESvPoolClaimConflictKind::NoWarmServer);
	TestFalse(TEXT("another status: not a conflict"), SvPoolClaimConflict(ClaimError(400, TEXT("{\"name\":\"BAD_REQUEST\",\"message\":\"x \\u2014 retry\"}")), Out));

	Rig.Answer(409, TEXT("{\"name\":\"CONFLICT\",\"message\":\"busy \\u2014 retry\"}"));
	TSvFuture<FSvServerSession> Other = Sv.Sessions().Create(FSvCreateCreditSessionRequest());
	TestFalse(TEXT("a 409 of another operation: not a claim conflict"), SvPoolClaimConflict(Result(*this, Other).GetError(), Out));
	return true;
}

// ─── Int64 and null (Review Focus 3) ──────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsInt64AndNullRoundTripTest, "SplatterVault.Server.Unit.Sessions.Int64AndNullRoundTrip", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsInt64AndNullRoundTripTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"id\":4294967296123,\"status\":\"Active\",\"organizationId\":9007199254740991,\"createdById\":2147483648,\"buildId\":-9007199254740991}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	// Ids above 2^31 in a path and in an answer, exactly.
	TSvFuture<FSvServerSession> F = Sv.Sessions().Get(4294967296123LL);
	const TSvResult<FSvServerSession> R = Result(*this, F);
	TestEqual(TEXT("id in the path"), Rig.Last().Url, FString(GBase) + TEXT("/game-sessions/4294967296123"));
	TestTrue(TEXT("answered"), R.IsOk());
	TestEqual(TEXT("id"), R.GetValue().Id, (int64)4294967296123LL);
	TestEqual(TEXT("organizationId = 2^53 - 1"), R.GetValue().OrganizationId, (int64)9007199254740991LL);
	TestEqual(TEXT("createdById = 2^31"), R.GetValue().CreatedById, (int64)2147483648LL);
	TestEqual(TEXT("buildId = -(2^53 - 1)"), R.GetValue().BuildId, (int64)-9007199254740991LL);

	// Ids above 2^31 in request bodies, exactly.
	Rig.Answer(201, GSession);
	FSvCreateCreditSessionRequest Create;
	Create.GameTypeConfigKey = TEXT("g");
	Create.Region.Reset();
	Create.HasOrganizationId = true;
	Create.OrganizationId = 5000000000LL;
	Create.HasBuildId = true;
	Create.BuildId = 9007199254740991LL;
	TSvFuture<FSvServerSession> C = Sv.Sessions().Create(Create);
	Result(*this, C);
	TestEqual(TEXT("create body"), Rig.Last().Body, FString(TEXT("{\"gameTypeConfigKey\":\"g\",\"organizationId\":5000000000,\"buildId\":9007199254740991}")));

	Rig.Answer(200, TEXT("{\"sessionId\":4294967297,\"serverInstanceId\":3000000000,\"connection\":null}"));
	FSvPoolClaimRequest Claim;
	Claim.HasPresetId = true;
	Claim.PresetId = 3000000000LL;
	Claim.ShareTargets.UserIds.Add(4294967297LL);
	TSvFuture<FSvPoolClaimResult> P = Sv.ServerPools().Claim(8589934592LL, Claim);
	const TSvResult<FSvPoolClaimResult> PR = Result(*this, P);
	TestEqual(TEXT("claim url"), Rig.Last().Url, FString(GBase) + TEXT("/server-pools/8589934592/claim"));
	TestEqual(TEXT("claim body"), Rig.Last().Body, FString(TEXT("{\"presetId\":3000000000,\"shareTargets\":{\"userIds\":[4294967297]}}")));
	TestTrue(TEXT("claim answer"), PR.IsOk() && PR.GetValue().SessionId == 4294967297LL && PR.GetValue().ServerInstanceId == 3000000000LL && !PR.GetValue().HasConnection);

	// A cleared end time is sent as JSON null, never left out.
	Rig.Answer(200, GSession);
	FSvRescheduleSessionRequest Clear;
	Clear.ScheduledStartTime = TEXT("2026-11-16T18:00:00Z");
	Clear.ClearScheduledEndTime = true;
	TSvFuture<FSvServerSession> S = Sv.Sessions().Reschedule(4211, Clear);
	Result(*this, S);
	TestEqual(TEXT("cleared end time: null"), Rig.Last().Body, FString(TEXT("{\"scheduledStartTime\":\"2026-11-16T18:00:00Z\",\"scheduledEndTime\":null}")));
	FSvRescheduleSessionRequest OnlyClear;
	OnlyClear.ClearScheduledEndTime = true;
	TSvFuture<FSvServerSession> S2 = Sv.Sessions().Subscription().Reschedule(9, OnlyClear);
	Result(*this, S2);
	TestEqual(TEXT("only the clear"), Rig.Last().Body, FString(TEXT("{\"scheduledEndTime\":null}")));

	// A whole-number string is read as Json.NET reads it (an id above 2^31 too).
	Rig.Answer(200, TEXT("{\"id\":\"4294967296123\",\"status\":\"Active\"}"));
	TSvFuture<FSvServerSession> Text = Sv.Sessions().Get(1);
	const TSvResult<FSvServerSession> TR = Result(*this, Text);
	TestTrue(TEXT("id as a string: read"), TR.IsOk() && TR.GetValue().Id == 4294967296123LL);

	// An answer that does not fit the model is invalid_response (an object, a fraction or beyond 2^53 for an id).
	const TCHAR* Bad[] = {
		TEXT("{\"id\":{},\"status\":\"Active\"}"),
		TEXT("{\"id\":\"4211x\",\"status\":\"Active\"}"),
		TEXT("{\"id\":1.5,\"status\":\"Active\"}"),
		TEXT("{\"id\":9007199254740993,\"status\":\"Active\"}"),
		TEXT("{\"id\":1,\"slavePort\":4294967296}"),
		TEXT("{\"id\":1,\"connection\":{\"ports\":{}}}"),
		TEXT("[1]"),
		TEXT(""),
	};
	for (const TCHAR* Body : Bad)
	{
		Rig.Answer(200, Body);
		TSvFuture<FSvServerSession> B = Sv.Sessions().Get(1);
		const TSvResult<FSvServerSession> BR = Result(*this, B);
		TestTrue(FString::Printf(TEXT("invalid_response for %s"), Body), BR.IsError() && BR.GetError().Is(SvErrorCodes::InvalidResponse) && BR.GetError().Status == 200);
		TestEqual(FString::Printf(TEXT("path for %s"), Body), BR.GetError().Path, FString(TEXT("/game-sessions/1")));
	}
	return true;
}

// ─── WaitUntilReady ───────────────────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsWaitUntilReadySignalTest, "SplatterVault.Server.Unit.Sessions.WaitUntilReadySignal", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsWaitUntilReadySignalTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answers({
		A(200, TEXT("{\"id\":77,\"status\":\"Pending\",\"ready\":false}")),
		A(200, ActiveSession(TEXT(",\"ready\":false,\"readyDeadlineAt\":\"2026-1215T12:05:00Z\""))),
		A(200, ActiveSession(TEXT(",\"ready\":false,\"readyDeadlineAt\":\"2026-12-15T12:05:00Z\""))),
		A(200, ActiveSession(TEXT(",\"ready\":true,\"slaveIp\":\"203.0.113.10\",\"slavePort\":8100"))),
	});
	FSplatterVaultServerClient& Sv = Rig.Make();

	int32 Polls = 0;
	FSvWaitUntilReadyOptions Wait;
	Wait.OnPoll = [&Polls](const FSvServerSession&) { ++Polls; };
	TSvFuture<FSvReadySession> F = Sv.Sessions().WaitUntilReady(77, Wait);
	const TSvResult<FSvReadySession> R = Result(*this, F);
	TestTrue(TEXT("ready"), R.IsOk() && R.GetValue().Session.IsReady());
	TestEqual(TEXT("four reads"), Rig.Sent(), 4);
	TestEqual(TEXT("OnPoll per read"), Polls, 4);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/game-sessions/77?slim=true"), FString());
	TestEqual(TEXT("each read's timeout: the client's"), Rig.Last().TimeoutSeconds, 30.0);
	TestTrue(TEXT("waits 2, 3, 4.5 s"), Rig.Waits.Num() == 3 && Rig.Waits[0] == 2.0 && Rig.Waits[1] == 3.0 && Rig.Waits[2] == 4.5);
	TestEqual(TEXT("join host: slaveIp without connection"), R.GetValue().JoinHost, FString(TEXT("203.0.113.10")));
	TestTrue(TEXT("join port: slavePort without connection"), R.GetValue().HasJoinPort && R.GetValue().JoinPort == 8100);

	// No "ready" field (an older API): Active is enough. WaitForGameReady false: Active is enough too.
	FRig Old;
	Old.Answer(200, ActiveSession(FString()));
	TSvFuture<FSvReadySession> OldF = Old.Make().Sessions().WaitUntilReady(77);
	TestTrue(TEXT("no ready field: ready when Active"), Result(*this, OldF).IsOk() && Old.Sent() == 1);
	FRig NoGame;
	NoGame.Answer(200, ActiveSession(TEXT(",\"ready\":false")));
	FSvWaitUntilReadyOptions ServerOnly;
	ServerOnly.WaitForGameReady = false;
	TSvFuture<FSvReadySession> NoGameF = NoGame.Make().Sessions().WaitUntilReady(77, ServerOnly);
	TestTrue(TEXT("WaitForGameReady false: Active is enough"), Result(*this, NoGameF).IsOk() && NoGame.Sent() == 1);

	// "ready": null (or false) with a deadline: answered once the deadline passes, Ready false.
	FRig Deadline;
	Deadline.Answer(200, ActiveSession(TEXT(",\"ready\":null,\"readyDeadlineAt\":\"2026-12-15T12:00:05Z\"")));
	TSvFuture<FSvReadySession> DF = Deadline.Make().Sessions().WaitUntilReady(77);
	const TSvResult<FSvReadySession> DR = Result(*this, DF);
	TestTrue(TEXT("deadline passed: answered, not ready"), DR.IsOk() && !DR.GetValue().Session.IsReady());
	TestEqual(TEXT("at t=5 s: three reads"), Deadline.Sent(), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsWaitUntilReadyJoinPortTest, "SplatterVault.Server.Unit.Sessions.WaitUntilReadyJoinPort", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsWaitUntilReadyJoinPortTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answers({
		A(200, ActiveSession(TEXT(",\"ready\":true,\"slavePort\":8100,\"connection\":{\"host\":\"203.0.113.9\",\"primaryPort\":null}"))),
		A(200, ActiveSession(TEXT(",\"ready\":true,\"slavePort\":8100,\"connection\":{\"host\":\"203.0.113.9\",\"primaryPort\":7777}"))),
	});
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvWaitUntilReadyOptions Wait;
	Wait.WaitForConnection = true;
	TSvFuture<FSvReadySession> F = Sv.Sessions().WaitUntilReady(77, Wait);
	const TSvResult<FSvReadySession> R = Result(*this, F);
	TestTrue(TEXT("ready"), R.IsOk());
	TestEqual(TEXT("waited for the port"), Rig.Sent(), 2);
	TestEqual(TEXT("join host"), R.GetValue().JoinHost, FString(TEXT("203.0.113.9")));
	TestTrue(TEXT("join port: primaryPort, not slavePort"), R.GetValue().HasJoinPort && R.GetValue().JoinPort == 7777);
	TestEqual(TEXT("no url"), R.GetValue().Url, FString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsWaitUntilReadySecureUrlTest, "SplatterVault.Server.Unit.Sessions.WaitUntilReadySecureUrl", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsWaitUntilReadySecureUrlTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answers({
		A(200, ActiveSession(TEXT(",\"ready\":true,\"connection\":{\"host\":\"203.0.113.10\",\"primaryPort\":8100}"))),
		A(200, ActiveSession(TEXT(",\"ready\":true,\"connection\":{\"host\":\"203.0.113.10\",\"primaryPort\":8100,\"url\":\"\"}"))),
		A(200, ActiveSession(TEXT(",\"ready\":true,\"connection\":{\"host\":\"203.0.113.10\",\"primaryPort\":8100,\"url\":\"wss://203.0.113.10:8100\"}"))),
	});
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvWaitUntilReadyOptions Wait;
	Wait.RequireSecureUrl = true;
	TSvFuture<FSvReadySession> F = Sv.Sessions().WaitUntilReady(77, Wait);
	const TSvResult<FSvReadySession> R = Result(*this, F);
	TestTrue(TEXT("ready"), R.IsOk());
	TestEqual(TEXT("waited for the url"), Rig.Sent(), 3);
	TestEqual(TEXT("url"), R.GetValue().Url, FString(TEXT("wss://203.0.113.10:8100")));
	TestTrue(TEXT("port too"), R.GetValue().HasJoinPort && R.GetValue().JoinPort == 8100);

	// A game without browser players never gets a url: wait_timeout says what was missing.
	FRig Never;
	Never.Answer(200, ActiveSession(TEXT(",\"ready\":true,\"connection\":{\"host\":\"203.0.113.10\",\"primaryPort\":8100}")));
	FSvWaitUntilReadyOptions Short;
	Short.RequireSecureUrl = true;
	Short.TimeoutMs = 5000;
	TSvFuture<FSvReadySession> NF = Never.Make().Sessions().WaitUntilReady(77, Short);
	const TSvResult<FSvReadySession> NR = Result(*this, NF);
	TestTrue(TEXT("wait_timeout"), NR.IsError() && NR.GetError().Is(SvSessionWaitCodes::WaitTimeout));
	TestEqual(TEXT("message"), NR.GetError().Message,
		FString(TEXT("session 77 was not ready within 5000 ms (last status: Active, no wss:// url yet: is Browser players (secure WebSockets) turned on for this game?)")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsWaitUntilReadyBackoffTest, "SplatterVault.Server.Unit.Sessions.WaitUntilReadyBackoff", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsWaitUntilReadyBackoffTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"id\":77,\"status\":\"Pending\"}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvWaitUntilReadyOptions Wait;
	Wait.TimeoutMs = 60000;
	TSvFuture<FSvReadySession> F = Sv.Sessions().WaitUntilReady(77, Wait);
	const TSvResult<FSvReadySession> R = Result(*this, F);
	// 2 s growing by half (rounded half up) to 10 s, the last wait cut to the time left.
	const TArray<double> Expected = {2.0, 3.0, 4.5, 6.75, 10.0, 10.0, 10.0, 10.0, 3.75};
	bool bSame = Rig.Waits.Num() == Expected.Num();
	for (int32 I = 0; bSame && I < Expected.Num(); ++I) bSame = FMath::IsNearlyEqual(Rig.Waits[I], Expected[I], 1e-9);
	TestTrue(TEXT("waits 2, 3, 4.5, 6.75, 10, 10, 10, 10, 3.75"), bSame);
	TestEqual(TEXT("a read after every wait"), Rig.Sent(), Expected.Num() + 1);
	TestTrue(TEXT("wait_timeout"), R.IsError() && R.GetError().Is(SvSessionWaitCodes::WaitTimeout) && R.GetError().Status == 0);
	TestEqual(TEXT("message"), R.GetError().Message, FString(TEXT("session 77 was not ready within 60000 ms (last status: Pending)")));
	FSvSessionWaitDetails D;
	TestTrue(TEXT("details"), SvSessionWaitDetails(R.GetError(), D));
	TestTrue(TEXT("details: id, status, session"), D.SessionId == 77 && D.SessionStatus == TEXT("Pending") && D.HasSession && D.Session.Id == 77);
	TestEqual(TEXT("no stop reason"), D.StopReason, FString());

	// The cap is the first interval when that is longer than 10 s; the reads' timeout never passes the time left.
	FRig Long;
	Long.Answer(200, TEXT("{\"id\":77,\"status\":\"Pending\"}"));
	FSvWaitUntilReadyOptions Slow;
	Slow.TimeoutMs = 40000;
	Slow.IntervalMs = 15000;
	TSvFuture<FSvReadySession> LF = Long.Make().Sessions().WaitUntilReady(77, Slow);
	Result(*this, LF);
	TestTrue(TEXT("15 s cap"), Long.Waits.Num() == 3 && Long.Waits[0] == 15.0 && Long.Waits[1] == 15.0 && FMath::IsNearlyEqual(Long.Waits[2], 10.0));
	TestTrue(TEXT("the last read's timeout is the time left"), FMath::IsNearlyEqual(Long.Last().TimeoutSeconds, 0.001));

	// Numbers out of range: refused before anything is read.
	FRig Bad;
	FSplatterVaultServerClient& BadSv = Bad.Make();
	FSvWaitUntilReadyOptions TooFast;
	TooFast.IntervalMs = 249;
	TSvFuture<FSvReadySession> B1 = BadSv.Sessions().WaitUntilReady(77, TooFast);
	FSvWaitUntilReadyOptions NoTime;
	NoTime.TimeoutMs = 0;
	TSvFuture<FSvReadySession> B2 = BadSv.Sessions().WaitUntilReady(77, NoTime);
	TestTrue(TEXT("IntervalMs 249 refused"), Result(*this, B1).GetError().Is(SvErrorCodes::InvalidArgument));
	TestTrue(TEXT("TimeoutMs 0 refused"), Result(*this, B2).GetError().Is(SvErrorCodes::InvalidArgument));
	TestEqual(TEXT("nothing read"), Bad.Sent(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsWaitUntilReadySessionEndedTest, "SplatterVault.Server.Unit.Sessions.WaitUntilReadySessionEnded", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsWaitUntilReadySessionEndedTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answers({
		A(200, TEXT("{\"id\":77,\"status\":\"Pending\"}")),
		A(200, TEXT("{\"id\":77,\"status\":\"Not Active\",\"stopReason\":\"GAME_CRASH\"}")),
	});
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvReadySession> F = Sv.Sessions().WaitUntilReady(77);
	const TSvResult<FSvReadySession> R = Result(*this, F);
	TestTrue(TEXT("session_ended"), R.IsError() && R.GetError().Is(SvSessionWaitCodes::SessionEnded));
	TestEqual(TEXT("message"), R.GetError().Message, FString(TEXT("session 77 ended before it was ready (stop reason: GAME_CRASH)")));
	TestEqual(TEXT("at once: two reads"), Rig.Sent(), 2);
	FSvSessionWaitDetails D;
	TestTrue(TEXT("details"), SvSessionWaitDetails(R.GetError(), D) && D.SessionStatus == TEXT("Not Active") && D.StopReason == TEXT("GAME_CRASH") && D.Session.IsStopped());
	FSvSessionWaitDetails Other;
	TestFalse(TEXT("details of another error: none"), SvSessionWaitDetails(FSvError(404, TEXT(""), TEXT("x")), Other));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsWaitUntilReadyFailuresTest, "SplatterVault.Server.Unit.Sessions.WaitUntilReadyFailures", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsWaitUntilReadyFailuresTest::RunTest(const FString& Parameters)
{
	// A non-transient refusal (404) fails at once: one read, no wait.
	FRig NotFound;
	NotFound.Answer(404, TEXT("{\"name\":\"NOT_FOUND\",\"message\":\"Session not found\"}"));
	TSvFuture<FSvReadySession> NF = NotFound.Make().Sessions().WaitUntilReady(77);
	const TSvResult<FSvReadySession> NR = Result(*this, NF);
	TestTrue(TEXT("404 at once"), NR.IsError() && NR.GetError().Status == 404 && NR.GetError().ErrorName == TEXT("NOT_FOUND"));
	TestEqual(TEXT("one read"), NotFound.Sent(), 1);
	TestEqual(TEXT("no wait"), NotFound.Waits.Num(), 0);

	// A transient failure is tolerated twice in a row (the sender's own retries off here).
	FSvRequestOptions NoRetry;
	NoRetry.MaxRetries = 0;
	FRig Flaky;
	Flaky.Answers({A(503, FString()), A(503, FString()), A(200, ActiveSession(TEXT(",\"ready\":true")))});
	TSvFuture<FSvReadySession> FF = Flaky.Make().Sessions().WaitUntilReady(77, FSvWaitUntilReadyOptions(), NoRetry);
	TestTrue(TEXT("two 503s then ready"), Result(*this, FF).IsOk() && Flaky.Sent() == 3);

	// The third in a row is the answer.
	FRig Down;
	Down.Answer(503, FString());
	TSvFuture<FSvReadySession> DF = Down.Make().Sessions().WaitUntilReady(77, FSvWaitUntilReadyOptions(), NoRetry);
	const TSvResult<FSvReadySession> DR = Result(*this, DF);
	TestTrue(TEXT("three 503s: the 503"), DR.IsError() && DR.GetError().Status == 503);
	TestEqual(TEXT("three reads"), Down.Sent(), 3);

	// A 2xx that is not a session: invalid_response at once.
	FRig Garbage;
	Garbage.Answer(200, TEXT("[]"));
	TSvFuture<FSvReadySession> GF = Garbage.Make().Sessions().WaitUntilReady(77);
	const TSvResult<FSvReadySession> GR = Result(*this, GF);
	TestTrue(TEXT("not a session: invalid_response"), GR.IsError() && GR.GetError().Is(SvErrorCodes::InvalidResponse) && GR.GetError().Status == 200);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSessionsWaitUntilReadyCancelTest, "SplatterVault.Server.Unit.Sessions.WaitUntilReadyCancel", SV_SERVER_TEST_FLAGS)
bool FSvServerSessionsWaitUntilReadyCancelTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.bInstant = false;
	Rig.Answer(200, TEXT("{\"id\":77,\"status\":\"Pending\"}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvRequestOptions Options;
	Options.Cancel = MakeShared<FSvCancelHandle>();
	TSvFuture<FSvReadySession> F = Sv.Sessions().WaitUntilReady(77, FSvWaitUntilReadyOptions(), Options);
	TestFalse(TEXT("waiting"), F.IsReady());
	TestEqual(TEXT("one read, then a wait"), Rig.Sent(), 1);
	TestEqual(TEXT("a wait queued"), Rig.Pending.Num(), 1);

	Options.Cancel->Cancel();
	const TSvResult<FSvReadySession> R = Result(*this, F);
	TestTrue(TEXT("aborted at once"), R.IsError() && R.GetError().Is(SvErrorCodes::Aborted));
	TestEqual(TEXT("aborted names the read"), R.GetError().OperationId, FString(TEXT("sessions.get")));
	TestEqual(TEXT("and its path"), R.GetError().Path, FString(TEXT("/game-sessions/77")));
	for (TFunction<void()>& Then : Rig.Pending) Then();
	TestEqual(TEXT("no read after the cancel"), Rig.Sent(), 1);

	// Cancelled before it starts: aborted, nothing read.
	FRig Early;
	FSvRequestOptions Gone;
	Gone.Cancel = MakeShared<FSvCancelHandle>();
	Gone.Cancel->Cancel();
	TSvFuture<FSvReadySession> EF = Early.Make().Sessions().WaitUntilReady(77, FSvWaitUntilReadyOptions(), Gone);
	TestTrue(TEXT("aborted"), Result(*this, EF).GetError().Is(SvErrorCodes::Aborted));
	TestEqual(TEXT("nothing read"), Early.Sent(), 0);

	// The client destroyed while waiting: client_shutdown.
	FRig Shut;
	Shut.bInstant = false;
	Shut.Answer(200, TEXT("{\"id\":77,\"status\":\"Pending\"}"));
	TSvFuture<FSvReadySession> SF = Shut.Make().Sessions().WaitUntilReady(77);
	Shut.Client.Reset();
	for (TFunction<void()>& Then : Shut.Pending) Then();
	Shut.Pending.Reset();
	TestTrue(TEXT("client_shutdown"), Result(*this, SF).GetError().Is(SvErrorCodes::Shutdown));
	TestEqual(TEXT("no read after the shutdown"), Shut.Sent(), 1);
	return true;
}

// ─── The client ───────────────────────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerClientCreateAndShutdownTest, "SplatterVault.Server.Unit.Client.CreateAndShutdown", SV_SERVER_TEST_FLAGS)
bool FSvServerClientCreateAndShutdownTest::RunTest(const FString& Parameters)
{
	FSvServerClientOptions Bad;
	Bad.BaseUrl = GBase;
	FSvError Error;
	TestFalse(TEXT("no key: no client"), FSplatterVaultServerClient::Create(Bad, Error).IsValid());
	TestTrue(TEXT("not_configured"), Error.Is(SvErrorCodes::NotConfigured) && Error.Status == 0);
	Bad.ApiKey = GKey;
	Bad.BaseUrl = TEXT("https://example.com/rest");
	TestFalse(TEXT("another host: no client"), FSplatterVaultServerClient::Create(Bad, Error).IsValid());
	TestFalse(TEXT("the refusal never names the key"), Error.Message.Contains(GKey));

	// A call in flight when the client goes away completes once, with client_shutdown.
	FRig Rig;
	Rig.bInstant = false; // the send's timeout waits
	Rig.Transport->bDeferred = true;
	Rig.Answer(200, GSession);
	TSvFuture<FSvServerSession> F = Rig.Make().Sessions().Get(4211);
	TestFalse(TEXT("in flight"), F.IsReady());
	TestFalse(TEXT("ToString never names the key"), Rig.Client->ToString().Contains(GKey));
	Rig.Client.Reset();
	TestTrue(TEXT("client_shutdown"), Result(*this, F).GetError().Is(SvErrorCodes::Shutdown));
	Rig.Transport->Pump(); // the late answer is dropped
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerClientVerifyPlayerTokenTest, "SplatterVault.Server.Unit.Client.VerifyPlayerToken", SV_SERVER_TEST_FLAGS)
bool FSvServerClientVerifyPlayerTokenTest::RunTest(const FString& Parameters)
{
	FSvPlayerTokenVerifier::ResetSharedForTests();
	FRig Rig;
	Rig.Options.BaseUrl = TEXT("https://t9.splattervault.com/rest");
	Rig.Options.bAllowAnyHostForDevelopment = true;
	Rig.Answer(503, FString());
	FSplatterVaultServerClient& Sv = Rig.Make();

	// The player module's verifier for this client's base URL and transport: a bad game id is refused, nothing fetched.
	TSvFuture<FSvPlayerTokenClaims> Bad = Sv.VerifyPlayerToken(TEXT("x.y.z"), TEXT("abc"));
	TestTrue(TEXT("bad game id: invalid_argument"), Bad.IsReady() && Bad.Get().GetError().Is(SvErrorCodes::InvalidArgument));
	TestEqual(TEXT("nothing fetched"), Rig.Sent(), 0);
	TestEqual(TEXT("the verifier for this base URL"), FSvPlayerTokenVerifier::Get(TEXT("https://t9.splattervault.com/rest"))->GetKeysUrl(),
		FString(TEXT("https://t9.splattervault.com/rest/player-auth/keys")));
	FSvPlayerTokenVerifier::ResetSharedForTests();
	return true;
}

#endif
#endif
