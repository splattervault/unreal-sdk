// Copyright (c) SplatterVault. Licensed under the MIT License.

// The keyed client's player calls (Players(), Players().Connect(), Players().Servers()): one test per operation
// (method, URL, exact body, key, answer read, retry mode, timeout), the limits (nothing sent), the secrets (a connect
// code, state or link never reaches an error or a log) and the models.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SplatterVaultServerClient.h"
#include "Tests/SvServerTestSupport.h"
#include "SvConstants.h"
#include "SvServerOperations.h"
#include "SvStudioPlayerJson.h"

#include <type_traits>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const TCHAR* GKey = TEXT("sv_org_SECRET_9f8e7d6c5b4a");
	const TCHAR* GBase = TEXT("https://splattervault.com/rest");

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

	/** The request carried no API key header. */
	void ExpectNoKey(FAutomationTestBase& Test, const FSvHttpRequest& R)
	{
		Test.TestTrue(TEXT("no API key is sent"), R.Headers.Find(TEXT("X-API-Key")) == nullptr);
	}

	bool IsInvalidArgument(const FSvError& E)
	{
		return E.Is(SvErrorCodes::InvalidArgument);
	}
}

namespace
{
	const TCHAR* GPlayer = TEXT("00000000-0000-4000-8000-000000000000");
	const FString GServers = FString(TEXT("/studio/players/")) + GPlayer + TEXT("/servers");

	FSvSignInRequest SignInBody()
	{
		FSvSignInRequest B;
		B.GameKey = TEXT("my-game");
		B.ExternalId = TEXT("ext-1");
		B.DisplayName = TEXT("Ada");
		return B;
	}

	FSvPlayerConnectStartRequest ConnectBody()
	{
		FSvPlayerConnectStartRequest B;
		B.GameId = 42;
		B.PlayerId = GPlayer;
		B.PlayerDisplayName = TEXT("Player One");
		B.RedirectUri = TEXT("https://g.example/c");
		B.State = TEXT("0123456789abcdef");
		return B;
	}

	FSvPlayerServerStartRequest StartBody()
	{
		FSvPlayerServerStartRequest B;
		B.GameId = 42;
		B.ServerSizeId = 7;
		return B;
	}

	const TCHAR* GTransientBody = TEXT("{\"error\":\"unavailable\",\"message\":\"try later\"}");
}

// ─── Sign-in, import, erase ───────────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioPlayersSignInTest, "SplatterVault.Server.Unit.StudioPlayers.SignIn", SV_SERVER_TEST_FLAGS)
bool FSvStudioPlayersSignInTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"token\":\"TOKEN.PART.SIG\",\"expiresAt\":\"2026-12-16T13:00:00Z\",")
		TEXT("\"player\":{\"id\":\"00000000-0000-4000-8000-000000000000\",\"displayName\":\"Ada\",\"createdAt\":\"2026-12-16T12:00:00Z\",\"newPlayer\":true},")
		TEXT("\"identities\":[{\"provider\":\"studio\",\"linkedAt\":\"2026-12-16T12:00:00Z\"},{\"provider\":\"email\",\"linkedAt\":\"2026-12-16T12:01:00Z\"}]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvPlayerSignIn> F = Sv.Players().SignIn(SignInBody());
	const TSvResult<FSvPlayerSignIn> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), TEXT("/player-auth/studio"), TEXT("{\"gameKey\":\"my-game\",\"externalId\":\"ext-1\",\"displayName\":\"Ada\"}"));
	TestEqual(TEXT("default timeout"), Rig.Last().TimeoutSeconds, 30.0);
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("token"), R.GetValue().Token, FString(TEXT("TOKEN.PART.SIG")));
	TestEqual(TEXT("expiresAt"), R.GetValue().ExpiresAt, FString(TEXT("2026-12-16T13:00:00Z")));
	TestEqual(TEXT("player id"), R.GetValue().Player.Id, FString(GPlayer));
	TestEqual(TEXT("player name"), R.GetValue().Player.DisplayName, FString(TEXT("Ada")));
	TestTrue(TEXT("new player"), R.GetValue().Player.NewPlayer);
	TestEqual(TEXT("two identities"), R.GetValue().Identities.Num(), 2);
	TestEqual(TEXT("provider"), R.GetValue().Identities[1].Provider, FString(TEXT("email")));
	TestEqual(TEXT("linkedAt"), R.GetValue().Identities[1].LinkedAt, FString(TEXT("2026-12-16T12:01:00Z")));

	// A game id, no name: the empty name is left out.
	FSvSignInRequest ById;
	ById.HasGameId = true;
	ById.GameId = 42;
	ById.ExternalId = TEXT("ext-2");
	TSvFuture<FSvPlayerSignIn> G = Sv.Players().SignIn(ById);
	Result(*this, G);
	TestEqual(TEXT("by id"), Rig.Last().Body, FString(TEXT("{\"gameId\":42,\"externalId\":\"ext-2\"}")));

	// Never sent again: one send for a 503, and its error is the API's.
	Rig.Answer(503, GTransientBody);
	const int32 Before = Rig.Sent();
	TSvFuture<FSvPlayerSignIn> H = Sv.Players().SignIn(SignInBody());
	const TSvResult<FSvPlayerSignIn> HR = Result(*this, H);
	TestTrue(TEXT("503 is an error"), HR.IsError() && HR.GetError().Status == 503);
	TestEqual(TEXT("sent once"), Rig.Sent(), Before + 1);
	TestEqual(TEXT("op named"), HR.GetError().OperationId, FString(TEXT("playerAuth.studio.signIn")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioPlayersImportTest, "SplatterVault.Server.Unit.StudioPlayers.Import", SV_SERVER_TEST_FLAGS)
bool FSvStudioPlayersImportTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"importId\":\"11111111-1111-4111-8111-111111111111\",\"dryRun\":true,")
		TEXT("\"counts\":{\"rows\":3,\"created\":1,\"updated\":0,\"unchanged\":1,\"conflict\":1,\"invalid\":0},")
		TEXT("\"results\":[{\"line\":1,\"status\":\"created\",\"playerId\":\"p-1\",\"ref\":\"r1\"},")
		TEXT("{\"line\":2,\"status\":\"unchanged\",\"playerId\":\"p-2\"},")
		TEXT("{\"line\":3,\"status\":\"conflict\",\"message\":\"email taken\",\"ref\":\"r3\"}]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvPlayerImportRequest Body;
	Body.HasGameId = true;
	Body.GameId = 42;
	Body.DryRun = true;
	Body.HasCreateMissingPlayers = true;
	Body.CreateMissingPlayers = false;
	Body.HasProviderApps = true;
	Body.ProviderApps.Playfab = TEXT("PF1");
	Body.JobId = TEXT("job-1");
	Body.HasBatch = true;
	Body.Batch = 0;
	Body.HasMetaAgreement = true;
	Body.MetaAgreement = true;
	FSvPlayerImportRow Row1;
	FSvPlayerImportIdentity Id1;
	Id1.Provider = TEXT("steam");
	Id1.ProviderId = TEXT("7656");
	FSvPlayerImportIdentity Id2;
	Id2.Provider = TEXT("playfab");
	Id2.ProviderId = TEXT("pf-9");
	Id2.ProviderApp = TEXT("PF2");
	Row1.Identities.Add(Id1);
	Row1.Identities.Add(Id2);
	Row1.Email = TEXT("a@b.example");
	Row1.HasEmailVerified = true;
	Row1.EmailVerified = false;
	Row1.PasswordHash = TEXT("$2b$10$abc");
	Row1.DisplayName = TEXT("Ada");
	Row1.Ref = TEXT("r1");
	FSvPlayerImportRow Row2;
	Row2.Email = TEXT("c@d.example");
	Body.Rows.Add(Row1);
	Body.Rows.Add(Row2);

	TSvFuture<FSvPlayerImportReport> F = Sv.Players().Import(Body);
	const TSvResult<FSvPlayerImportReport> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), TEXT("/player-auth/studio/import"),
		TEXT("{\"gameId\":42,\"dryRun\":true,\"createMissingPlayers\":false,\"providerApps\":{\"playfab\":\"PF1\"},\"jobId\":\"job-1\",\"batch\":0,\"metaAgreement\":true,")
		TEXT("\"rows\":[{\"identities\":[{\"provider\":\"steam\",\"providerId\":\"7656\"},{\"provider\":\"playfab\",\"providerId\":\"pf-9\",\"providerApp\":\"PF2\"}],")
		TEXT("\"email\":\"a@b.example\",\"emailVerified\":false,\"passwordHash\":\"$2b$10$abc\",\"displayName\":\"Ada\",\"ref\":\"r1\"},{\"email\":\"c@d.example\"}]}"));
	TestEqual(TEXT("import timeout"), Rig.Last().TimeoutSeconds, 120.0);
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	const FSvPlayerImportReport& Report = R.GetValue();
	TestEqual(TEXT("importId"), Report.ImportId, FString(TEXT("11111111-1111-4111-8111-111111111111")));
	TestTrue(TEXT("dryRun"), Report.DryRun);
	TestEqual(TEXT("rows"), Report.Counts.Rows, 3);
	TestEqual(TEXT("created"), Report.Counts.Created, 1);
	TestEqual(TEXT("updated"), Report.Counts.Updated, 0);
	TestEqual(TEXT("unchanged"), Report.Counts.Unchanged, 1);
	TestEqual(TEXT("conflict"), Report.Counts.Conflict, 1);
	TestEqual(TEXT("invalid"), Report.Counts.Invalid, 0);
	if (!TestEqual(TEXT("three results"), Report.Results.Num(), 3)) return false;
	TestEqual(TEXT("line"), Report.Results[0].Line, 1);
	TestEqual(TEXT("status"), Report.Results[0].Status, FString(TEXT("created")));
	TestEqual(TEXT("playerId"), Report.Results[0].PlayerId, FString(TEXT("p-1")));
	TestEqual(TEXT("ref"), Report.Results[0].Ref, FString(TEXT("r1")));
	TestEqual(TEXT("no ref"), Report.Results[1].Ref, FString());
	TestEqual(TEXT("message"), Report.Results[2].Message, FString(TEXT("email taken")));
	TestEqual(TEXT("no player for a conflict"), Report.Results[2].PlayerId, FString());

	// The smallest request: dryRun is always sent, the rest only when set.
	FSvPlayerImportRequest Small;
	Small.GameKey = TEXT("g");
	FSvPlayerImportRow One;
	One.Email = TEXT("x@y.example");
	Small.Rows.Add(One);
	TSvFuture<FSvPlayerImportReport> S = Sv.Players().Import(Small);
	Result(*this, S);
	TestEqual(TEXT("minimal body"), Rig.Last().Body, FString(TEXT("{\"gameKey\":\"g\",\"dryRun\":false,\"rows\":[{\"email\":\"x@y.example\"}]}")));

	// The same rows change nothing again: sent again after a failure that may pass (503 then the report).
	Rig.Answers({A(503, GTransientBody), A(200, TEXT("{\"importId\":\"i\",\"dryRun\":false,\"counts\":{},\"results\":[]}"))});
	const int32 Before = Rig.Sent();
	TSvFuture<FSvPlayerImportReport> T = Sv.Players().Import(Small);
	TestTrue(TEXT("retried to success"), Result(*this, T).IsOk());
	TestEqual(TEXT("two sends"), Rig.Sent(), Before + 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioPlayersEraseTest, "SplatterVault.Server.Unit.StudioPlayers.Erase", SV_SERVER_TEST_FLAGS)
bool FSvStudioPlayersEraseTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(204, FString());
	FSplatterVaultServerClient& Sv = Rig.Make();

	// 204 is a success with nothing to read.
	TSvFuture<FSvVoid> F = Sv.Players().Erase(GPlayer);
	const TSvResult<FSvVoid> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("DELETE"), FString(TEXT("/player-auth/studio/players/")) + GPlayer, FString());
	TestTrue(TEXT("erased"), R.IsOk());

	// The id is one escaped path segment.
	TSvFuture<FSvVoid> E = Sv.Players().Erase(TEXT("steam:7656/x?y#z %"));
	Result(*this, E);
	TestEqual(TEXT("escaped"), Rig.Last().Url, FString(GBase) + TEXT("/player-auth/studio/players/steam%3A7656%2Fx%3Fy%23z%20%25"));

	// Refused before sending: empty, blank, dot segments.
	const int32 Sent = Rig.Sent();
	for (const TCHAR* Bad : {TEXT(""), TEXT(" "), TEXT("."), TEXT("..")})
	{
		TSvFuture<FSvVoid> X = Sv.Players().Erase(Bad);
		const TSvResult<FSvVoid> XR = Result(*this, X);
		TestTrue(FString::Printf(TEXT("'%s' refused"), Bad), XR.IsError() && IsInvalidArgument(XR.GetError()));
	}
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Sent);

	// Never sent again, and the API's refusal is kept.
	Rig.Answer(404, TEXT("{\"error\":\"not_found\",\"message\":\"No such player\"}"));
	TSvFuture<FSvVoid> N = Sv.Players().Erase(GPlayer);
	const TSvResult<FSvVoid> NR = Result(*this, N);
	TestTrue(TEXT("404"), NR.IsError() && NR.GetError().Status == 404 && NR.GetError().Is(TEXT("not_found")));
	Rig.Answer(503, GTransientBody);
	const int32 Before = Rig.Sent();
	TSvFuture<FSvVoid> T = Sv.Players().Erase(GPlayer);
	Result(*this, T);
	TestEqual(TEXT("sent once"), Rig.Sent(), Before + 1);
	return true;
}

// ─── Connect ────────────────────────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioPlayersConnectStartTest, "SplatterVault.Server.Unit.StudioPlayers.ConnectStart", SV_SERVER_TEST_FLAGS)
bool FSvStudioPlayersConnectStartTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"authorizeUrl\":\"https://splattervault.com/authorize?x=1\",\"expiresIn\":600}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvPlayerConnectStart> F = Sv.Players().Connect().Start(ConnectBody());
	const TSvResult<FSvPlayerConnectStart> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), TEXT("/studio/player-connect"),
		FString::Printf(TEXT("{\"gameId\":42,\"playerId\":\"%s\",\"playerDisplayName\":\"Player One\",\"redirectUri\":\"https://g.example/c\",\"state\":\"0123456789abcdef\"}"), GPlayer));
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("authorizeUrl"), R.GetValue().AuthorizeUrl, FString(TEXT("https://splattervault.com/authorize?x=1")));
	TestEqual(TEXT("expiresIn"), R.GetValue().ExpiresIn, 600);

	// The suggested limit, at both ends.
	FSvPlayerConnectStartRequest WithLimit = ConnectBody();
	WithLimit.HasSuggestedMonthlyLimit = true;
	WithLimit.SuggestedMonthlyLimit = 25;
	TSvFuture<FSvPlayerConnectStart> L = Sv.Players().Connect().Start(WithLimit);
	Result(*this, L);
	TestTrue(TEXT("limit sent"), Rig.Last().Body.EndsWith(TEXT(",\"suggestedMonthlyLimit\":25}")));
	WithLimit.SuggestedMonthlyLimit = 100000;
	TSvFuture<FSvPlayerConnectStart> H = Sv.Players().Connect().Start(WithLimit);
	Result(*this, H);
	TestTrue(TEXT("max limit sent"), Rig.Last().Body.EndsWith(TEXT(",\"suggestedMonthlyLimit\":100000}")));

	// Limits: nothing sent.
	const int32 Sent = Rig.Sent();
	auto Refuse = [&](const TCHAR* What, const FSvPlayerConnectStartRequest& Body)
	{
		TSvFuture<FSvPlayerConnectStart> X = Sv.Players().Connect().Start(Body);
		const TSvResult<FSvPlayerConnectStart> XR = Result(*this, X);
		TestTrue(What, XR.IsError() && IsInvalidArgument(XR.GetError()) && XR.GetError().OperationId == TEXT("playerServers.connect.start"));
	};
	FSvPlayerConnectStartRequest B = ConnectBody();
	B.GameId = 0; Refuse(TEXT("gameId 0"), B);
	B = ConnectBody(); B.PlayerId = TEXT(" "); Refuse(TEXT("blank player"), B);
	B = ConnectBody(); B.PlayerDisplayName = TEXT(""); Refuse(TEXT("no name"), B);
	B = ConnectBody(); B.PlayerDisplayName = FString::ChrN(65, 'a'); Refuse(TEXT("65-character name"), B);
	B = ConnectBody(); B.RedirectUri = TEXT(""); Refuse(TEXT("no redirect"), B);
	B = ConnectBody(); B.State = TEXT(""); Refuse(TEXT("no state"), B);
	B = ConnectBody(); B.State = TEXT("0123456789abcde"); Refuse(TEXT("15-character state"), B);
	B = ConnectBody(); B.State = FString::ChrN(513, 's'); Refuse(TEXT("513-character state"), B);
	B = ConnectBody(); B.HasSuggestedMonthlyLimit = true; B.SuggestedMonthlyLimit = 24; Refuse(TEXT("limit 24"), B);
	B = ConnectBody(); B.HasSuggestedMonthlyLimit = true; B.SuggestedMonthlyLimit = 100001; Refuse(TEXT("limit 100001"), B);
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Sent);
	B = ConnectBody(); B.PlayerDisplayName = FString::ChrN(64, 'a'); B.State = FString::ChrN(512, 's');
	TSvFuture<FSvPlayerConnectStart> Edge = Sv.Players().Connect().Start(B);
	TestTrue(TEXT("64-character name and 512-character state go out"), Result(*this, Edge).IsOk());

	// Never sent again.
	Rig.Answer(503, GTransientBody);
	const int32 Before = Rig.Sent();
	TSvFuture<FSvPlayerConnectStart> T = Sv.Players().Connect().Start(ConnectBody());
	Result(*this, T);
	TestEqual(TEXT("sent once"), Rig.Sent(), Before + 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioPlayersConnectExchangeTest, "SplatterVault.Server.Unit.StudioPlayers.ConnectExchange", SV_SERVER_TEST_FLAGS)
bool FSvStudioPlayersConnectExchangeTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, FString::Printf(TEXT("{\"playerId\":\"%s\",\"connected\":true,\"spending\":{\"enabled\":true,\"monthlyLimit\":500,\"spentThisMonth\":0,\"remaining\":500}}"), GPlayer));
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvPlayerConnectExchangeRequest Body;
	Body.Code = TEXT("C0DE");
	Body.RedirectUri = TEXT("https://g.example/c");
	TSvFuture<FSvPlayerConnection> F = Sv.Players().Connect().Exchange(Body);
	const TSvResult<FSvPlayerConnection> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), TEXT("/studio/player-connect/exchange"), TEXT("{\"code\":\"C0DE\",\"redirectUri\":\"https://g.example/c\"}"));
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("player"), R.GetValue().PlayerId, FString(GPlayer));
	TestTrue(TEXT("connected"), R.GetValue().Connected);
	TestTrue(TEXT("spending on"), R.GetValue().Spending.Enabled);
	TestTrue(TEXT("limit"), R.GetValue().Spending.HasMonthlyLimit && R.GetValue().Spending.MonthlyLimit == 500.0);
	TestEqual(TEXT("remaining"), R.GetValue().Spending.Remaining, 500.0);
	TestFalse(TEXT("exchange answers no canStart"), R.GetValue().CanStart);

	// Refused before sending.
	const int32 Sent = Rig.Sent();
	FSvPlayerConnectExchangeRequest NoCode = Body;
	NoCode.Code = TEXT(" ");
	TSvFuture<FSvPlayerConnection> A1 = Sv.Players().Connect().Exchange(NoCode);
	TestTrue(TEXT("blank code refused"), Result(*this, A1).IsError());
	FSvPlayerConnectExchangeRequest NoUri = Body;
	NoUri.RedirectUri = TEXT("");
	TSvFuture<FSvPlayerConnection> A2 = Sv.Players().Connect().Exchange(NoUri);
	TestTrue(TEXT("no redirect refused"), Result(*this, A2).IsError());
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Sent);

	// Never sent again (a code works once); the refusal is the API's.
	Rig.Answer(503, GTransientBody);
	const int32 Before = Rig.Sent();
	TSvFuture<FSvPlayerConnection> T = Sv.Players().Connect().Exchange(Body);
	const TSvResult<FSvPlayerConnection> TR = Result(*this, T);
	TestEqual(TEXT("sent once"), Rig.Sent(), Before + 1);
	TestTrue(TEXT("503"), TR.IsError() && TR.GetError().Status == 503);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioPlayersConnectionTest, "SplatterVault.Server.Unit.StudioPlayers.Connection", SV_SERVER_TEST_FLAGS)
bool FSvStudioPlayersConnectionTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, FString::Printf(TEXT("{\"playerId\":\"%s\",\"connected\":true,\"spending\":{\"enabled\":true,\"monthlyLimit\":500.5,\"spentThisMonth\":10,\"remaining\":490.5},")
		TEXT("\"canStart\":false,\"buyUrl\":\"https://splattervault.com/buy\",\"needsCredits\":true}"), GPlayer));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvPlayerConnection> F = Sv.Players().Connection(GPlayer, 42);
	const TSvResult<FSvPlayerConnection> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), FString(TEXT("/studio/players/")) + GPlayer + TEXT("/connection?gameId=42"), FString());
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestTrue(TEXT("connected"), R.GetValue().Connected);
	TestEqual(TEXT("limit"), R.GetValue().Spending.MonthlyLimit, 500.5);
	TestEqual(TEXT("spent"), R.GetValue().Spending.SpentThisMonth, 10.0);
	TestEqual(TEXT("remaining"), R.GetValue().Spending.Remaining, 490.5);
	TestFalse(TEXT("canStart"), R.GetValue().CanStart);
	TestEqual(TEXT("buyUrl"), R.GetValue().BuyUrl, FString(TEXT("https://splattervault.com/buy")));
	TestTrue(TEXT("needsCredits"), R.GetValue().NeedsCredits);

	// A player who is not connected is an answer, not an error; a null limit is unset.
	Rig.Answer(200, TEXT("{\"playerId\":\"p\",\"connected\":false,\"spending\":{\"enabled\":false,\"monthlyLimit\":null,\"spentThisMonth\":0,\"remaining\":0},")
		TEXT("\"canStart\":false,\"buyUrl\":\"https://splattervault.com/buy\",\"needsCredits\":false}"));
	TSvFuture<FSvPlayerConnection> N = Sv.Players().Connection(TEXT("a/b c"), 7);
	const TSvResult<FSvPlayerConnection> NR = Result(*this, N);
	TestEqual(TEXT("escaped path"), Rig.Last().Url, FString(GBase) + TEXT("/studio/players/a%2Fb%20c/connection?gameId=7"));
	if (!TestTrue(TEXT("answered"), NR.IsOk())) return false;
	TestFalse(TEXT("not connected"), NR.GetValue().Connected);
	TestFalse(TEXT("no limit"), NR.GetValue().Spending.HasMonthlyLimit);

	// A read is sent again after a transient failure.
	Rig.Answers({A(503, GTransientBody), A(200, TEXT("{\"playerId\":\"p\",\"connected\":false}"))});
	const int32 Before = Rig.Sent();
	TSvFuture<FSvPlayerConnection> T = Sv.Players().Connection(GPlayer, 42);
	TestTrue(TEXT("retried to success"), Result(*this, T).IsOk());
	TestEqual(TEXT("two sends"), Rig.Sent(), Before + 2);

	// Refused before sending.
	const int32 Sent = Rig.Sent();
	TSvFuture<FSvPlayerConnection> B1 = Sv.Players().Connection(GPlayer, 0);
	TestTrue(TEXT("gameId 0 refused"), Result(*this, B1).IsError());
	TSvFuture<FSvPlayerConnection> B2 = Sv.Players().Connection(TEXT(" "), 42);
	TestTrue(TEXT("blank player refused"), Result(*this, B2).IsError());
	TSvFuture<FSvPlayerConnection> B3 = Sv.Players().Connection(TEXT(".."), 42);
	TestTrue(TEXT("dot segment refused"), Result(*this, B3).IsError());
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Sent);
	return true;
}

// ─── Player servers ─────────────────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioPlayersServerStartTest, "SplatterVault.Server.Unit.StudioPlayers.ServerStart", SV_SERVER_TEST_FLAGS)
bool FSvStudioPlayersServerStartTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"id\":4294967296123,\"code\":\"ABCD\",\"status\":\"Pending\",\"friendlyName\":\"Lobby\",\"connection\":null}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvPlayerServerStartRequest Body = StartBody();
	Body.RequestedArea = TEXT("us-east");
	Body.FriendlyName = TEXT("Lobby");
	Body.LaunchArgs.Add(TEXT("--mode"), TEXT("x"));
	Body.HasIdleTimeoutMinutes = true;
	Body.IdleTimeoutMinutes = 15;
	TSvFuture<FSvStartedPlayerServer> F = Sv.Players().Servers().Start(GPlayer, Body);
	const TSvResult<FSvStartedPlayerServer> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), GServers,
		TEXT("{\"gameId\":42,\"serverSizeId\":7,\"requestedArea\":\"us-east\",\"friendlyName\":\"Lobby\",\"launchArgs\":{\"--mode\":\"x\"},\"idleTimeoutMinutes\":15}"));
	TestEqual(TEXT("slow timeout"), Rig.Last().TimeoutSeconds, 60.0);
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("id above 2^32 is exact"), R.GetValue().Id, (int64)4294967296123LL);
	TestEqual(TEXT("code"), R.GetValue().Code, FString(TEXT("ABCD")));
	TestEqual(TEXT("status"), R.GetValue().Status, FString(TEXT("Pending")));
	TestEqual(TEXT("name"), R.GetValue().FriendlyName, FString(TEXT("Lobby")));
	TestFalse(TEXT("no address yet"), R.GetValue().HasConnection);

	// The smallest request, and an answer with an address.
	Rig.Answer(200, TEXT("{\"id\":9,\"status\":\"Active\",\"connection\":{\"host\":\"1.2.3.4\",\"primaryPort\":7777}}"));
	TSvFuture<FSvStartedPlayerServer> S = Sv.Players().Servers().Start(GPlayer, StartBody());
	const TSvResult<FSvStartedPlayerServer> SR = Result(*this, S);
	TestEqual(TEXT("minimal body"), Rig.Last().Body, FString(TEXT("{\"gameId\":42,\"serverSizeId\":7}")));
	if (!TestTrue(TEXT("answered"), SR.IsOk())) return false;
	TestTrue(TEXT("connection"), SR.GetValue().HasConnection);
	TestEqual(TEXT("host"), SR.GetValue().Connection.Host, FString(TEXT("1.2.3.4")));
	TestTrue(TEXT("port"), SR.GetValue().Connection.HasPrimaryPort && SR.GetValue().Connection.PrimaryPort == 7777);
	TestEqual(TEXT("null code is empty"), SR.GetValue().Code, FString());

	// Limits: nothing sent.
	const int32 Sent = Rig.Sent();
	auto Refuse = [&](const TCHAR* What, const FSvPlayerServerStartRequest& B, const FString& Player = GPlayer)
	{
		TSvFuture<FSvStartedPlayerServer> X = Sv.Players().Servers().Start(Player, B);
		const TSvResult<FSvStartedPlayerServer> XR = Result(*this, X);
		TestTrue(What, XR.IsError() && IsInvalidArgument(XR.GetError()) && XR.GetError().OperationId == TEXT("playerServers.start"));
	};
	FSvPlayerServerStartRequest B = StartBody();
	B.GameId = 0; Refuse(TEXT("gameId 0"), B);
	B = StartBody(); B.ServerSizeId = 0; Refuse(TEXT("size 0"), B);
	B = StartBody(); B.RequestedArea = TEXT(" "); Refuse(TEXT("blank area"), B);
	B = StartBody(); B.FriendlyName = TEXT(" "); Refuse(TEXT("blank name"), B);
	B = StartBody(); B.FriendlyName = FString::ChrN(65, 'n'); Refuse(TEXT("65-character name"), B);
	B = StartBody(); B.LaunchArgs.Add(TEXT(" "), TEXT("v")); Refuse(TEXT("blank flag"), B);
	B = StartBody(); B.HasIdleTimeoutMinutes = true; B.IdleTimeoutMinutes = 4; Refuse(TEXT("idle 4"), B);
	B = StartBody(); B.HasIdleTimeoutMinutes = true; B.IdleTimeoutMinutes = 1441; Refuse(TEXT("idle 1441"), B);
	B = StartBody(); Refuse(TEXT("blank player"), B, TEXT(" "));
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Sent);
	B = StartBody(); B.FriendlyName = FString::ChrN(64, 'n'); B.HasIdleTimeoutMinutes = true; B.IdleTimeoutMinutes = 5;
	TSvFuture<FSvStartedPlayerServer> Lo = Sv.Players().Servers().Start(GPlayer, B);
	TestTrue(TEXT("64-character name, idle 5"), Result(*this, Lo).IsOk());
	B.IdleTimeoutMinutes = 1440;
	TSvFuture<FSvStartedPlayerServer> Hi = Sv.Players().Servers().Start(GPlayer, B);
	TestTrue(TEXT("idle 1440"), Result(*this, Hi).IsOk());

	// insufficient_credits: the buy link, and no second send (a repeat would start a second server).
	Rig.Answer(402, TEXT("{\"error\":\"insufficient_credits\",\"message\":\"Not enough credits\",\"buyUrl\":\"https://splattervault.com/buy?x=1\"}"));
	const int32 Before = Rig.Sent();
	TSvFuture<FSvStartedPlayerServer> C = Sv.Players().Servers().Start(GPlayer, StartBody());
	const TSvResult<FSvStartedPlayerServer> CR = Result(*this, C);
	TestEqual(TEXT("sent once"), Rig.Sent(), Before + 1);
	TestTrue(TEXT("402 insufficient_credits"), CR.IsError() && CR.GetError().Status == 402 && CR.GetError().Is(TEXT("insufficient_credits")));
	TestEqual(TEXT("buyUrl"), CR.GetError().BuyUrl, FString(TEXT("https://splattervault.com/buy?x=1")));
	Rig.Answer(403, TEXT("{\"error\":\"not_connected\",\"message\":\"No connection\"}"));
	TSvFuture<FSvStartedPlayerServer> NC = Sv.Players().Servers().Start(GPlayer, StartBody());
	const TSvResult<FSvStartedPlayerServer> NCR = Result(*this, NC);
	TestTrue(TEXT("not_connected"), NCR.IsError() && NCR.GetError().Is(TEXT("not_connected")) && NCR.GetError().BuyUrl.IsEmpty());
	Rig.Answer(503, GTransientBody);
	const int32 Before503 = Rig.Sent();
	TSvFuture<FSvStartedPlayerServer> T = Sv.Players().Servers().Start(GPlayer, StartBody());
	Result(*this, T);
	TestEqual(TEXT("a 503 is not sent again"), Rig.Sent(), Before503 + 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioPlayersServerListTest, "SplatterVault.Server.Unit.StudioPlayers.ServerList", SV_SERVER_TEST_FLAGS)
bool FSvStudioPlayersServerListTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("[{\"id\":9,\"code\":\"ABCD\",\"status\":\"Active\",\"friendlyName\":\"L\",\"createdAt\":\"2026-12-13T00:00:00Z\",\"stoppedAt\":null,\"stopReason\":null,")
		TEXT("\"connection\":{\"host\":\"1.2.3.4\",\"primaryPort\":7777}},")
		TEXT("{\"id\":4294967296124,\"code\":null,\"status\":\"Not Active\",\"friendlyName\":null,\"createdAt\":\"2026-12-12T10:00:00Z\",\"stoppedAt\":\"2026-12-12T11:00:00Z\",\"stopReason\":\"idle\",\"connection\":null}]"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<TArray<FSvPlayerServerSummary>> F = Sv.Players().Servers().List(GPlayer, 42);
	const TSvResult<TArray<FSvPlayerServerSummary>> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), GServers + TEXT("?gameId=42"), FString());
	if (!TestTrue(TEXT("answered"), R.IsOk()) || !TestEqual(TEXT("two servers"), R.GetValue().Num(), 2)) return false;
	const FSvPlayerServerSummary& Run = R.GetValue()[0];
	TestEqual(TEXT("id"), Run.Id, (int64)9);
	TestEqual(TEXT("status"), Run.Status, FString(TEXT("Active")));
	TestEqual(TEXT("createdAt"), Run.CreatedAt, FString(TEXT("2026-12-13T00:00:00Z")));
	TestEqual(TEXT("running: no stoppedAt"), Run.StoppedAt, FString());
	TestEqual(TEXT("running: no stopReason"), Run.StopReason, FString());
	TestTrue(TEXT("connection"), Run.HasConnection && Run.Connection.Host == TEXT("1.2.3.4"));
	const FSvPlayerServerSummary& Done = R.GetValue()[1];
	TestEqual(TEXT("id above 2^32"), Done.Id, (int64)4294967296124LL);
	TestEqual(TEXT("stoppedAt"), Done.StoppedAt, FString(TEXT("2026-12-12T11:00:00Z")));
	TestEqual(TEXT("stopReason"), Done.StopReason, FString(TEXT("idle")));
	TestFalse(TEXT("stopped: no connection"), Done.HasConnection);

	// No content is an empty list.
	Rig.Answer(204, FString());
	TSvFuture<TArray<FSvPlayerServerSummary>> E = Sv.Players().Servers().List(GPlayer, 42);
	const TSvResult<TArray<FSvPlayerServerSummary>> ER = Result(*this, E);
	TestTrue(TEXT("empty list"), ER.IsOk() && ER.GetValue().Num() == 0);

	// A read is sent again after a transient failure; refusals send nothing.
	Rig.Answers({A(503, GTransientBody), A(200, TEXT("[]"))});
	const int32 Before = Rig.Sent();
	TSvFuture<TArray<FSvPlayerServerSummary>> T = Sv.Players().Servers().List(GPlayer, 42);
	TestTrue(TEXT("retried to success"), Result(*this, T).IsOk());
	TestEqual(TEXT("two sends"), Rig.Sent(), Before + 2);
	const int32 Sent = Rig.Sent();
	TSvFuture<TArray<FSvPlayerServerSummary>> B1 = Sv.Players().Servers().List(GPlayer, 0);
	TestTrue(TEXT("gameId 0 refused"), Result(*this, B1).IsError());
	TSvFuture<TArray<FSvPlayerServerSummary>> B2 = Sv.Players().Servers().List(TEXT(""), 42);
	TestTrue(TEXT("no player refused"), Result(*this, B2).IsError());
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Sent);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioPlayersServerStopTest, "SplatterVault.Server.Unit.StudioPlayers.ServerStop", SV_SERVER_TEST_FLAGS)
bool FSvStudioPlayersServerStopTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"id\":9,\"status\":\"Not Active\"}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvStopPlayerServerResult> F = Sv.Players().Servers().Stop(GPlayer, 9);
	const TSvResult<FSvStopPlayerServerResult> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), GServers + TEXT("/9/stop"), TEXT("{}"));
	TestEqual(TEXT("slow timeout"), Rig.Last().TimeoutSeconds, 60.0);
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("id"), R.GetValue().Id, (int64)9);
	TestEqual(TEXT("status"), R.GetValue().Status, FString(TEXT("Not Active")));

	const int32 Sent = Rig.Sent();
	TSvFuture<FSvStopPlayerServerResult> B1 = Sv.Players().Servers().Stop(GPlayer, 0);
	const TSvResult<FSvStopPlayerServerResult> B1R = Result(*this, B1);
	TestTrue(TEXT("session 0 refused"), B1R.IsError() && IsInvalidArgument(B1R.GetError()));
	TSvFuture<FSvStopPlayerServerResult> B2 = Sv.Players().Servers().Stop(TEXT(" "), 9);
	TestTrue(TEXT("blank player refused"), Result(*this, B2).IsError());
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Sent);

	// Never sent again.
	Rig.Answer(503, GTransientBody);
	const int32 Before = Rig.Sent();
	TSvFuture<FSvStopPlayerServerResult> T = Sv.Players().Servers().Stop(GPlayer, 9);
	Result(*this, T);
	TestEqual(TEXT("sent once"), Rig.Sent(), Before + 1);
	return true;
}

// ─── Retry modes, secrets, accessors ──────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioPlayersOperationsTest, "SplatterVault.Server.Unit.StudioPlayers.Operations", SV_SERVER_TEST_FLAGS)
bool FSvStudioPlayersOperationsTest::RunTest(const FString& Parameters)
{
	struct FExpect { const TCHAR* Id; const TCHAR* Method; ESvServerRetry Retry; int32 Timeout; };
	const FExpect Expected[] = {
		{TEXT("playerAuth.studio.signIn"), TEXT("POST"), ESvServerRetry::Never, 0},
		{TEXT("playerAuth.studio.importPlayers"), TEXT("POST"), ESvServerRetry::Safe, 120},
		{TEXT("playerAuth.studio.erasePlayer"), TEXT("DELETE"), ESvServerRetry::Never, 0},
		{TEXT("playerServers.connect.start"), TEXT("POST"), ESvServerRetry::Never, 0},
		{TEXT("playerServers.connect.exchange"), TEXT("POST"), ESvServerRetry::Never, 0},
		{TEXT("playerServers.connection"), TEXT("GET"), ESvServerRetry::Safe, 0},
		{TEXT("playerServers.start"), TEXT("POST"), ESvServerRetry::Never, 60},
		{TEXT("playerServers.list"), TEXT("GET"), ESvServerRetry::Safe, 0},
		{TEXT("playerServers.stop"), TEXT("POST"), ESvServerRetry::Never, 60},
	};
	for (const FExpect& E : Expected)
	{
		const FSvOperationSpec* Op = SvFindOperation(E.Id);
		if (!TestNotNull(E.Id, Op)) continue;
		TestEqual(FString::Printf(TEXT("%s method"), E.Id), FString(Op->Method), FString(E.Method));
		TestTrue(FString::Printf(TEXT("%s retry"), E.Id), Op->Retry == E.Retry);
		TestEqual(FString::Printf(TEXT("%s timeout"), E.Id), (int32)Op->TimeoutSeconds, E.Timeout);
		// None of these is a store change: a caller's idempotency key would be refused, so no method takes one.
		TestFalse(FString::Printf(TEXT("%s is not an idempotency-key op"), E.Id), Op->Retry == ESvServerRetry::IdempotencyKey);
	}

	// The sub-objects are owned by the client: never copied.
	static_assert(!std::is_copy_constructible<FSvServerPlayers>::value && !std::is_copy_assignable<FSvServerPlayers>::value, "players are not copied");
	static_assert(!std::is_copy_constructible<FSvServerPlayerConnect>::value && !std::is_copy_assignable<FSvServerPlayerConnect>::value, "connect is not copied");
	static_assert(!std::is_copy_constructible<FSvServerPlayerServers>::value && !std::is_copy_assignable<FSvServerPlayerServers>::value, "servers are not copied");
	FRig Rig;
	FSplatterVaultServerClient& Sv = Rig.Make();
	TestTrue(TEXT("one Connect object"), &Sv.Players().Connect() == &Sv.Players().Connect());
	TestTrue(TEXT("one Servers object"), &Sv.Players().Servers() == &Sv.Players().Servers());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioPlayersSecretsTest, "SplatterVault.Server.Unit.StudioPlayers.SecretsNeverLogged", SV_SERVER_TEST_FLAGS)
bool FSvStudioPlayersSecretsTest::RunTest(const FString& Parameters)
{
	const FString Code = TEXT("CODE_SECRET_8f3a1c");
	const FString State = TEXT("STATE_SECRET_5d2e7b_0123456789");
	const FString Ticket = TEXT("TICKET_SECRET_77aa");
	const FString ShortState = TEXT("SHORTSECRET_123"); // 15 characters: refused as too short

	SvServerTest::FLogCapture Log;
	TArray<FSvError> Errors;
	TArray<FString> Urls;

	FRig Rig;
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvPlayerConnectExchangeRequest Exchange;
	Exchange.Code = Code;
	Exchange.RedirectUri = TEXT("https://g.example/c");
	FSvPlayerConnectStartRequest Start = ConnectBody();
	Start.State = State;

	// Every kind of failure of both calls: the API's refusals, a 5xx, an unreadable answer, no answer.
	const FSvHttpResponse Shapes[] = {
		FSvHttpResponse::Make(400, TEXT("{\"error\":\"invalid_code\",\"message\":\"The code is not valid.\"}")),
		FSvHttpResponse::Make(401, TEXT("{\"error\":\"invalid_api_key\",\"message\":\"Bad key.\"}")),
		FSvHttpResponse::Make(403, TEXT("{\"error\":\"not_connected\",\"message\":\"No connection\"}")),
		FSvHttpResponse::Make(500, TEXT("<html>oops</html>")),
		FSvHttpResponse::Make(503, GTransientBody),
		// 2xx answers the models cannot read: the answer's text (a ticket in the link) is never quoted.
		FSvHttpResponse::Make(200, FString::Printf(TEXT("{\"authorizeUrl\":[\"%s\"],\"expiresIn\":1,\"playerId\":[\"%s\"],\"connected\":[\"%s\"]}"), *Ticket, *Ticket, *Ticket)),
		FSvHttpResponse::Make(200, FString::Printf(TEXT("[\"%s\"]"), *Ticket)),
		FSvHttpResponse::Make(200, FString::Printf(TEXT("not json %s"), *Ticket)),
		FSvHttpResponse::Failed(ESvTransportFailure::Network),
	};
	for (const FSvHttpResponse& S : Shapes)
	{
		Rig.Transport->Handler = [S](const FSvHttpRequest&) { return S; };
		TSvFuture<FSvPlayerConnection> E = Sv.Players().Connect().Exchange(Exchange);
		const TSvResult<FSvPlayerConnection> ER = Result(*this, E);
		if (ER.IsError()) Errors.Add(ER.GetError());
		TSvFuture<FSvPlayerConnectStart> B = Sv.Players().Connect().Start(Start);
		const TSvResult<FSvPlayerConnectStart> BR = Result(*this, B);
		if (BR.IsError()) Errors.Add(BR.GetError());
	}
	// Sign-in answers a player token: an unreadable 200 holding it, and a 5xx whose body holds it, never reach an error.
	const FString Token = TEXT("TOKEN_SECRET_a1b2c3d4");
	const FSvHttpResponse SignInShapes[] = {
		FSvHttpResponse::Make(200, FString::Printf(TEXT("{\"token\":\"%s\",\"player\":[]}"), *Token)),
		FSvHttpResponse::Make(500, FString::Printf(TEXT("{\"error\":\"boom\",\"message\":\"server error\",\"token\":\"%s\"}"), *Token)),
		FSvHttpResponse::Make(500, FString::Printf(TEXT("<html>%s</html>"), *Token)),
		FSvHttpResponse::Make(502, FString::Printf(TEXT("token=%s"), *Token)),
	};
	for (const FSvHttpResponse& S : SignInShapes)
	{
		Rig.Transport->Handler = [S](const FSvHttpRequest&) { return S; };
		TSvFuture<FSvPlayerSignIn> SF = Sv.Players().SignIn(SignInBody());
		const TSvResult<FSvPlayerSignIn> SR = Result(*this, SF);
		TestTrue(TEXT("sign-in failed"), SR.IsError());
		if (SR.IsError()) Errors.Add(SR.GetError());
	}
	// Refused before sending: a code with no redirect, a state too short.
	FSvPlayerConnectExchangeRequest NoUri = Exchange;
	NoUri.RedirectUri = TEXT("");
	TSvFuture<FSvPlayerConnection> R1 = Sv.Players().Connect().Exchange(NoUri);
	Errors.Add(Result(*this, R1).GetError());
	FSvPlayerConnectStartRequest Short = Start;
	Short.State = ShortState;
	TSvFuture<FSvPlayerConnectStart> R2 = Sv.Players().Connect().Start(Short);
	Errors.Add(Result(*this, R2).GetError());
	// The client shut down with the exchange in flight.
	{
		FRig Late;
		Late.Transport->bDeferred = true;
		Late.Answer(200, TEXT("{}"));
		FSplatterVaultServerClient& Gone = Late.Make();
		TSvFuture<FSvPlayerConnection> L = Gone.Players().Connect().Exchange(Exchange);
		Late.Client.Reset();
		const TSvResult<FSvPlayerConnection> LR = Result(*this, L);
		if (LR.IsError()) Errors.Add(LR.GetError());
	}
	for (const FSvHttpRequest& Q : Rig.Transport->Requests) Urls.Add(Q.Url);

	GLog->Flush();
	TestTrue(TEXT("enough errors were checked"), Errors.Num() >= 18);
	for (const FSvError& E : Errors)
	{
		const FString All = E.ToString() + E.Message + E.DetailsJson + E.ErrorsJson + E.Path + E.OperationId + E.Method + E.RequestId + E.BuyUrl +
			E.IdempotencyKey + E.ErrorName + E.Code;
		for (const FString& Secret : {Code, State, Ticket, ShortState, Token})
		{
			TestFalse(FString::Printf(TEXT("no secret in %s"), *E.Code), All.Contains(Secret));
		}
	}
	for (const FString& U : Urls)
	{
		TestFalse(TEXT("no code in a URL"), U.Contains(Code));
		TestFalse(TEXT("no state in a URL"), U.Contains(State));
	}
	for (const FString& Secret : {Code, State, Ticket, ShortState, Token})
	{
		TestFalse(TEXT("no secret in any log line"), Log.AnyContains(Secret));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioPlayersModelsTest, "SplatterVault.Server.Unit.StudioPlayers.Models", SV_SERVER_TEST_FLAGS)
bool FSvStudioPlayersModelsTest::RunTest(const FString& Parameters)
{
	// Json.NET's coercions and the strict list, on a player model: a string id reads, an object for a string fails.
	FSvStartedPlayerServer S;
	TestTrue(TEXT("string id reads"), SvServerJson::ReadText(TEXT("{\"id\":\"4294967296123\",\"status\":\"Active\",\"unknown\":{\"x\":1}}"), S));
	TestEqual(TEXT("id"), S.Id, (int64)4294967296123LL);
	TestFalse(TEXT("an object for a string"), SvServerJson::ReadText(TEXT("{\"id\":1,\"status\":{}}"), S));
	TestFalse(TEXT("a fraction for an id"), SvServerJson::ReadText(TEXT("{\"id\":1.5}"), S));
	FSvPlayerSignIn SignIn;
	TestFalse(TEXT("an array for the player"), SvServerJson::ReadText(TEXT("{\"token\":\"t\",\"player\":[]}"), SignIn));
	TestTrue(TEXT("a missing player is the default"), SvServerJson::ReadText(TEXT("{\"token\":\"t\"}"), SignIn) && SignIn.Player.Id.IsEmpty() && SignIn.Identities.Num() == 0);
	FSvPlayerConnection C;
	TestTrue(TEXT("whole numbers read as credits"), SvServerJson::ReadText(TEXT("{\"playerId\":\"p\",\"spending\":{\"monthlyLimit\":\"25\",\"remaining\":3}}"), C)
		&& C.Spending.HasMonthlyLimit && C.Spending.MonthlyLimit == 25.0 && C.Spending.Remaining == 3.0);
	// An answer that is not an object is invalid_response through the client.
	FRig Rig;
	Rig.Answer(200, TEXT("[]"));
	TSvFuture<FSvPlayerSignIn> F = Rig.Make().Players().SignIn(SignInBody());
	const TSvResult<FSvPlayerSignIn> R = Result(*this, F);
	TestTrue(TEXT("invalid_response"), R.IsError() && R.GetError().Is(SvErrorCodes::InvalidResponse));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
#endif // SV_SERVER_ENGINE_SUPPORTED
