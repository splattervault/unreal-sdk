// Copyright (c) SplatterVault. Licensed under the MIT License.

// The keyed client's region and billing calls: one test per operation (method, URL, exact body, key or no key, answer
// read), the limits (nothing sent), the public routes (no key; Areas with the key only with a game key) and the models.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SplatterVaultServerClient.h"
#include "Tests/SvServerTestSupport.h"
#include "SvConstants.h"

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

	TArray<FString> Ips(int32 N)
	{
		TArray<FString> Out;
		for (int32 I = 0; I < N; ++I) Out.Add(FString::Printf(TEXT("198.51.100.%d"), I % 250));
		return Out;
	}
}

// ─── Regions ──────────────────────────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvRegionsNearestTest, "SplatterVault.Server.Unit.Regions.Nearest", SV_SERVER_TEST_FLAGS)
bool FSvRegionsNearestTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"regions\":[{\"slug\":\"NYC3\",\"name\":\"New York 3\",\"area\":\"us-east\"},{\"slug\":\"AMS3\",\"name\":\"Amsterdam 3\",\"area\":null}],")
		TEXT("\"basis\":\"players\",\"playersLocated\":2}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TArray<FString> Players;
	Players.Add(TEXT("198.51.100.23"));
	Players.Add(TEXT("2001:db8::1"));
	TSvFuture<FSvNearestRegionsAnswer> F = Sv.Regions().Nearest(Players);
	const TSvResult<FSvNearestRegionsAnswer> R = Result(*this, F);
	TestEqual(TEXT("method"), Rig.Last().Method, FString(TEXT("POST")));
	TestEqual(TEXT("url"), Rig.Last().Url, FString(GBase) + TEXT("/regions/nearest"));
	TestEqual(TEXT("body"), Rig.Last().Body, FString(TEXT("{\"playerIps\":[\"198.51.100.23\",\"2001:db8::1\"]}")));
	ExpectNoKey(*this, Rig.Last());
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("two regions"), R.GetValue().Regions.Num(), 2);
	TestEqual(TEXT("slug"), R.GetValue().Regions[0].Slug, FString(TEXT("NYC3")));
	TestEqual(TEXT("name"), R.GetValue().Regions[0].Name, FString(TEXT("New York 3")));
	TestEqual(TEXT("area"), R.GetValue().Regions[0].Area, FString(TEXT("us-east")));
	TestEqual(TEXT("null area is empty"), R.GetValue().Regions[1].Area, FString());
	TestEqual(TEXT("basis"), R.GetValue().Basis, FString(TEXT("players")));
	TestEqual(TEXT("located"), R.GetValue().PlayersLocated, 2);

	// None: ranked from the server's own address, an empty object.
	TSvFuture<FSvNearestRegionsAnswer> None = Sv.Regions().Nearest();
	Result(*this, None);
	TestEqual(TEXT("no addresses: empty body"), Rig.Last().Body, FString(TEXT("{}")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvRegionsPlayerAreasTest, "SplatterVault.Server.Unit.Regions.PlayerAreas", SV_SERVER_TEST_FLAGS)
bool FSvRegionsPlayerAreasTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"players\":[{\"ip\":\"203.0.113.10\",\"located\":true,\"area\":\"us-east\",\"region\":\"NYC3\",\"countryCode\":\"US\",\"vpn\":true},")
		TEXT("{\"ip\":\"10.0.0.1\",\"located\":false,\"area\":\"europe\",\"region\":null,\"countryCode\":null,\"vpn\":false}]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TArray<FString> Players;
	Players.Add(TEXT("203.0.113.10"));
	Players.Add(TEXT("10.0.0.1"));
	TArray<FString> Areas;
	Areas.Add(TEXT("europe"));
	Areas.Add(TEXT("us-east"));
	TSvFuture<FSvPlayerAreasAnswer> F = Sv.Regions().PlayerAreas(Players, Areas);
	const TSvResult<FSvPlayerAreasAnswer> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), TEXT("/regions/player-areas"),
		TEXT("{\"playerIps\":[\"203.0.113.10\",\"10.0.0.1\"],\"areas\":[\"europe\",\"us-east\"]}"));
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("two entries"), R.GetValue().Players.Num(), 2);
	TestEqual(TEXT("ip"), R.GetValue().Players[0].Ip, FString(TEXT("203.0.113.10")));
	TestTrue(TEXT("located"), R.GetValue().Players[0].Located);
	TestEqual(TEXT("area"), R.GetValue().Players[0].Area, FString(TEXT("us-east")));
	TestEqual(TEXT("region"), R.GetValue().Players[0].Region, FString(TEXT("NYC3")));
	TestEqual(TEXT("country"), R.GetValue().Players[0].CountryCode, FString(TEXT("US")));
	TestTrue(TEXT("vpn"), R.GetValue().Players[0].Vpn);
	TestFalse(TEXT("unplaced"), R.GetValue().Players[1].Located);
	TestFalse(TEXT("unplaced is not a vpn"), R.GetValue().Players[1].Vpn);
	TestEqual(TEXT("unplaced area is the first listed"), R.GetValue().Players[1].Area, FString(TEXT("europe")));
	TestEqual(TEXT("null region is empty"), R.GetValue().Players[1].Region, FString());
	TestEqual(TEXT("null country is empty"), R.GetValue().Players[1].CountryCode, FString());

	// No areas: left out of the body.
	TSvFuture<FSvPlayerAreasAnswer> NoAreas = Sv.Regions().PlayerAreas(Players);
	Result(*this, NoAreas);
	TestEqual(TEXT("no areas: left out"), Rig.Last().Body, FString(TEXT("{\"playerIps\":[\"203.0.113.10\",\"10.0.0.1\"]}")));

	// An older API without vpn: reads false and still parses.
	Rig.Answer(200, TEXT("{\"players\":[{\"ip\":\"203.0.113.10\",\"located\":true,\"area\":\"us-east\",\"region\":\"NYC3\",\"countryCode\":\"US\"}]}"));
	TSvFuture<FSvPlayerAreasAnswer> Older = Sv.Regions().PlayerAreas(Players);
	const TSvResult<FSvPlayerAreasAnswer> O = Result(*this, Older);
	if (!TestTrue(TEXT("older API: answered"), O.IsOk())) return false;
	TestEqual(TEXT("older API: one entry"), O.GetValue().Players.Num(), 1);
	TestTrue(TEXT("older API: located"), O.GetValue().Players[0].Located);
	TestFalse(TEXT("older API: vpn reads false"), O.GetValue().Players[0].Vpn);

	// A vpn that is not a boolean is not an answer.
	Rig.Answer(200, TEXT("{\"players\":[{\"ip\":\"203.0.113.10\",\"located\":true,\"area\":\"us-east\",\"region\":\"NYC3\",\"countryCode\":\"US\",\"vpn\":\"yes\"}]}"));
	TSvFuture<FSvPlayerAreasAnswer> Wrong = Sv.Regions().PlayerAreas(Players);
	const TSvResult<FSvPlayerAreasAnswer> W = Result(*this, Wrong);
	TestTrue(TEXT("vpn not a boolean: invalid_response"), W.IsError() && W.GetError().Is(SvErrorCodes::InvalidResponse));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvRegionsPlayerAreaTest, "SplatterVault.Server.Unit.Regions.PlayerArea", SV_SERVER_TEST_FLAGS)
bool FSvRegionsPlayerAreaTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"players\":[{\"ip\":\"203.0.113.10\",\"located\":true,\"area\":\"europe\",\"region\":\"FRA1\",\"countryCode\":\"DE\",\"vpn\":false}]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TArray<FString> Areas;
	Areas.Add(TEXT("us-east"));
	Areas.Add(TEXT("europe"));
	TSvFuture<FSvPlayerAreaInfo> F = Sv.Regions().PlayerArea(TEXT("203.0.113.10"), Areas);
	const TSvResult<FSvPlayerAreaInfo> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), TEXT("/regions/player-areas"), TEXT("{\"playerIps\":[\"203.0.113.10\"],\"areas\":[\"us-east\",\"europe\"]}"));
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("area"), R.GetValue().Area, FString(TEXT("europe")));
	TestEqual(TEXT("region"), R.GetValue().Region, FString(TEXT("FRA1")));
	TestFalse(TEXT("not a vpn"), R.GetValue().Vpn);

	// An answer with no entry is not a player.
	Rig.Answer(200, TEXT("{\"players\":[]}"));
	TSvFuture<FSvPlayerAreaInfo> Empty = Sv.Regions().PlayerArea(TEXT("203.0.113.10"));
	const TSvResult<FSvPlayerAreaInfo> E = Result(*this, Empty);
	TestTrue(TEXT("no entry: invalid_response"), E.IsError() && E.GetError().Is(SvErrorCodes::InvalidResponse));

	// A blank address is refused, nothing sent.
	const int32 Before = Rig.Sent();
	TSvFuture<FSvPlayerAreaInfo> Blank = Sv.Regions().PlayerArea(TEXT("  "));
	const TSvResult<FSvPlayerAreaInfo> B = Result(*this, Blank);
	TestTrue(TEXT("blank refused"), B.IsError() && IsInvalidArgument(B.GetError()));
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvRegionsReadyTimesTest, "SplatterVault.Server.Unit.Regions.ReadyTimes", SV_SERVER_TEST_FLAGS)
bool FSvRegionsReadyTimesTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"windowDays\":14,\"minSessions\":5,\"computedAt\":\"2026-12-15T11:00:00Z\",\"regions\":[")
		TEXT("{\"region\":\"NYC3\",\"area\":\"us-east\",\"enoughData\":true,\"medianSeconds\":41.5,\"warmMedianSeconds\":9,\"coldMedianSeconds\":62.25,\"serverWaitingNow\":true},")
		TEXT("{\"region\":\"VSAO\",\"area\":null,\"enoughData\":false,\"medianSeconds\":null,\"warmMedianSeconds\":null,\"coldMedianSeconds\":null,")
		TEXT("\"serverWaitingNow\":false,\"estimatedSeconds\":75,\"estimated\":true}]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	FSvReadyTimesGame Game;
	Game.GameKey = TEXT("my-game");
	Game.HasOrganizationId = true;
	Game.OrganizationId = 11;
	Game.HasServerSizeId = true;
	Game.ServerSizeId = 3;
	Game.HasLive = true;
	Game.Live = false;
	TSvFuture<FSvReadyTimesAnswer> F = Sv.Regions().ReadyTimes(Game);
	const TSvResult<FSvReadyTimesAnswer> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/regions/ready-times?gameKey=my-game&organizationId=11&serverSizeId=3&live=false"), FString());
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	const FSvReadyTimesAnswer& A = R.GetValue();
	TestEqual(TEXT("window"), A.WindowDays, 14.0);
	TestEqual(TEXT("min sessions"), A.MinSessions, 5.0);
	TestEqual(TEXT("computedAt"), A.ComputedAt, FString(TEXT("2026-12-15T11:00:00Z")));
	if (!TestEqual(TEXT("two regions"), A.Regions.Num(), 2)) return false;
	TestTrue(TEXT("enough data"), A.Regions[0].EnoughData);
	TestTrue(TEXT("median there"), A.Regions[0].HasMedianSeconds);
	TestEqual(TEXT("median"), A.Regions[0].MedianSeconds, 41.5);
	TestEqual(TEXT("warm"), A.Regions[0].WarmMedianSeconds, 9.0);
	TestEqual(TEXT("cold"), A.Regions[0].ColdMedianSeconds, 62.25);
	TestTrue(TEXT("waiting"), A.Regions[0].ServerWaitingNow);
	TestFalse(TEXT("no estimate"), A.Regions[0].HasEstimatedSeconds);
	TestFalse(TEXT("no estimated flag"), A.Regions[0].HasEstimated);
	TestEqual(TEXT("null area is empty"), A.Regions[1].Area, FString());
	TestFalse(TEXT("null median"), A.Regions[1].HasMedianSeconds);
	TestTrue(TEXT("estimate"), A.Regions[1].HasEstimatedSeconds && A.Regions[1].EstimatedSeconds == 75.0);
	TestTrue(TEXT("estimated"), A.Regions[1].HasEstimated && A.Regions[1].Estimated);

	// By id, everything else unset: only the id is sent.
	FSvReadyTimesGame ById;
	ById.HasGameTypeConfigId = true;
	ById.GameTypeConfigId = 4294967297; // above 2^32
	TSvFuture<FSvReadyTimesAnswer> G = Sv.Regions().ReadyTimes(ById);
	Result(*this, G);
	TestEqual(TEXT("id only"), Rig.Last().Url, FString(GBase) + TEXT("/regions/ready-times?gameTypeConfigId=4294967297"));

	// Refusals: nothing sent.
	const int32 Before = Rig.Sent();
	auto Refused = [&](const FSvReadyTimesGame& Bad, const TCHAR* What)
	{
		TSvFuture<FSvReadyTimesAnswer> X = Sv.Regions().ReadyTimes(Bad);
		const TSvResult<FSvReadyTimesAnswer> Y = Result(*this, X);
		TestTrue(What, Y.IsError() && IsInvalidArgument(Y.GetError()));
	};
	Refused(FSvReadyTimesGame(), TEXT("no game named"));
	FSvReadyTimesGame Blank;
	Blank.GameKey = TEXT("  ");
	Refused(Blank, TEXT("blank key"));
	FSvReadyTimesGame Zero;
	Zero.HasGameTypeConfigId = true;
	Zero.GameTypeConfigId = 0;
	Refused(Zero, TEXT("id below 1"));
	FSvReadyTimesGame BadOrg;
	BadOrg.GameKey = TEXT("g");
	BadOrg.HasOrganizationId = true;
	BadOrg.OrganizationId = -2;
	Refused(BadOrg, TEXT("org below 1"));
	FSvReadyTimesGame BadSize;
	BadSize.GameKey = TEXT("g");
	BadSize.HasServerSizeId = true;
	BadSize.ServerSizeId = 0;
	Refused(BadSize, TEXT("size below 1"));
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvRegionsAreasTest, "SplatterVault.Server.Unit.Regions.Areas", SV_SERVER_TEST_FLAGS)
bool FSvRegionsAreasTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"areas\":[{\"id\":\"us-east\",\"label\":\"US East\",\"regions\":[\"NYC3\",\"NYC1\",\"TOR1\"]},{\"id\":\"latam\",\"label\":\"Latin America\",\"regions\":[\"VSAO\"]}]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvRegionAreasAnswer> F = Sv.Regions().Areas();
	const TSvResult<FSvRegionAreasAnswer> R = Result(*this, F);
	TestEqual(TEXT("method"), Rig.Last().Method, FString(TEXT("GET")));
	TestEqual(TEXT("no query"), Rig.Last().Url, FString(GBase) + TEXT("/regions/areas"));
	TestEqual(TEXT("no body"), Rig.Last().Body, FString());
	ExpectNoKey(*this, Rig.Last());
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	if (!TestEqual(TEXT("two areas"), R.GetValue().Areas.Num(), 2)) return false;
	TestEqual(TEXT("id"), R.GetValue().Areas[0].Id, FString(TEXT("us-east")));
	TestEqual(TEXT("label"), R.GetValue().Areas[0].Label, FString(TEXT("US East")));
	TestEqual(TEXT("regions"), R.GetValue().Areas[0].Regions.Num(), 3);
	TestEqual(TEXT("first region"), R.GetValue().Areas[0].Regions[0], FString(TEXT("NYC3")));

	// For pools: the query says so.
	FSvAreasQuery Pools;
	Pools.For = TEXT("pools");
	TSvFuture<FSvRegionAreasAnswer> P = Sv.Regions().Areas(Pools);
	Result(*this, P);
	TestEqual(TEXT("for pools"), Rig.Last().Url, FString(GBase) + TEXT("/regions/areas?for=pools"));

	// "sessions" is the default: it is left out (Unity).
	FSvAreasQuery Sessions;
	Sessions.For = TEXT("sessions");
	TSvFuture<FSvRegionAreasAnswer> S = Sv.Regions().Areas(Sessions);
	Result(*this, S);
	TestEqual(TEXT("for sessions"), Rig.Last().Url, FString(GBase) + TEXT("/regions/areas"));

	// Refusals: nothing sent.
	const int32 Before = Rig.Sent();
	FSvAreasQuery BadKey;
	BadKey.GameKey = TEXT(" ");
	TSvFuture<FSvRegionAreasAnswer> X = Sv.Regions().Areas(BadKey);
	const TSvResult<FSvRegionAreasAnswer> XR = Result(*this, X);
	TestTrue(TEXT("blank game key refused"), XR.IsError() && IsInvalidArgument(XR.GetError()));
	FSvAreasQuery BadFor;
	BadFor.For = TEXT("regions");
	TSvFuture<FSvRegionAreasAnswer> Y = Sv.Regions().Areas(BadFor);
	const TSvResult<FSvRegionAreasAnswer> YR = Result(*this, Y);
	TestTrue(TEXT("bad for refused"), YR.IsError() && IsInvalidArgument(YR.GetError()));
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvRegionsPublicNoKeyTest, "SplatterVault.Server.Unit.Regions.PublicNoKey", SV_SERVER_TEST_FLAGS)
bool FSvRegionsPublicNoKeyTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"regions\":[],\"basis\":\"none\",\"playersLocated\":0}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	// Nearest never carries the key, with or without addresses.
	TArray<FString> Players;
	Players.Add(TEXT("198.51.100.23"));
	TSvFuture<FSvNearestRegionsAnswer> N = Sv.Regions().Nearest(Players);
	Result(*this, N);
	ExpectNoKey(*this, Rig.Last());

	// Areas: no key by default.
	Rig.Answer(200, TEXT("{\"areas\":[]}"));
	TSvFuture<FSvRegionAreasAnswer> A = Sv.Regions().Areas();
	Result(*this, A);
	ExpectNoKey(*this, Rig.Last());

	// bWithKey alone sends nothing: the key goes only with a game key for sessions (Node and Unity).
	FSvAreasQuery WithKey;
	WithKey.bWithKey = true;
	TSvFuture<FSvRegionAreasAnswer> B = Sv.Regions().Areas(WithKey);
	Result(*this, B);
	ExpectNoKey(*this, Rig.Last());
	TestEqual(TEXT("url"), Rig.Last().Url, FString(GBase) + TEXT("/regions/areas"));

	// A game key for sessions sends it too (Node and Unity: a private game's own regions); pools never do.
	FSvAreasQuery Game;
	Game.GameKey = TEXT("my game/1");
	TSvFuture<FSvRegionAreasAnswer> C = Sv.Regions().Areas(Game);
	Result(*this, C);
	TestEqual(TEXT("game key escaped"), Rig.Last().Url, FString(GBase) + TEXT("/regions/areas?gameKey=my%20game%2F1"));
	const FString* Key = Rig.Last().Headers.Find(TEXT("X-API-Key"));
	TestTrue(TEXT("game key sends the key"), Key != nullptr && *Key == GKey);

	// The same with bWithKey off or on: the game key decides.
	Game.bWithKey = true;
	TSvFuture<FSvRegionAreasAnswer> C2 = Sv.Regions().Areas(Game);
	Result(*this, C2);
	TestTrue(TEXT("game key with bWithKey sends the key"), Rig.Last().Headers.Find(TEXT("X-API-Key")) != nullptr);

	FSvAreasQuery Pools;
	Pools.GameKey = TEXT("my-game");
	Pools.For = TEXT("pools");
	Pools.bWithKey = true;
	TSvFuture<FSvRegionAreasAnswer> D = Sv.Regions().Areas(Pools);
	Result(*this, D);
	TestEqual(TEXT("pools url"), Rig.Last().Url, FString(GBase) + TEXT("/regions/areas?gameKey=my-game&for=pools"));
	ExpectNoKey(*this, Rig.Last());

	// The keyed ones carry it.
	Rig.Answer(200, TEXT("{\"players\":[{\"ip\":\"1.2.3.4\",\"located\":false,\"area\":\"us-east\",\"region\":null,\"countryCode\":null,\"vpn\":false}]}"));
	TSvFuture<FSvPlayerAreaInfo> E = Sv.Regions().PlayerArea(TEXT("1.2.3.4"));
	Result(*this, E);
	TestTrue(TEXT("playerAreas sends the key"), Rig.Last().Headers.Find(TEXT("X-API-Key")) != nullptr);
	Rig.Answer(200, TEXT("{\"windowDays\":14,\"minSessions\":5,\"computedAt\":null,\"regions\":[]}"));
	FSvReadyTimesGame G;
	G.GameKey = TEXT("g");
	TSvFuture<FSvReadyTimesAnswer> H = Sv.Regions().ReadyTimes(G);
	const TSvResult<FSvReadyTimesAnswer> HR = Result(*this, H);
	TestTrue(TEXT("readyTimes sends the key"), Rig.Last().Headers.Find(TEXT("X-API-Key")) != nullptr);
	TestTrue(TEXT("null computedAt is empty"), HR.IsOk() && HR.GetValue().ComputedAt.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvRegionsLimitsTest, "SplatterVault.Server.Unit.Regions.Limits", SV_SERVER_TEST_FLAGS)
bool FSvRegionsLimitsTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("MaxPlayerIps"), SvRegionLimits::MaxPlayerIps, 32);
	TestEqual(TEXT("MaxPlayerAreaIps"), SvRegionLimits::MaxPlayerAreaIps, 100);
	TestEqual(TEXT("MaxPlayerAreaList"), SvRegionLimits::MaxPlayerAreaList, 8);

	FRig Rig;
	Rig.Answer(200, TEXT("{\"regions\":[],\"basis\":\"none\",\"playersLocated\":0}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	// Nearest: 32 is the last that is sent, 33 is refused.
	TSvFuture<FSvNearestRegionsAnswer> Ok32 = Sv.Regions().Nearest(Ips(32));
	TestTrue(TEXT("32 addresses go out"), Result(*this, Ok32).IsOk());
	const int32 Sent = Rig.Sent();
	TSvFuture<FSvNearestRegionsAnswer> Over = Sv.Regions().Nearest(Ips(33));
	const TSvResult<FSvNearestRegionsAnswer> OverR = Result(*this, Over);
	TestTrue(TEXT("33 refused"), OverR.IsError() && IsInvalidArgument(OverR.GetError()));
	TestEqual(TEXT("op named"), OverR.GetError().OperationId, FString(TEXT("regions.nearest")));
	TestTrue(TEXT("says how many"), OverR.GetError().Message.Contains(TEXT("at most 32")) && OverR.GetError().Message.Contains(TEXT("got 33")));
	TArray<FString> WithEmpty;
	WithEmpty.Add(TEXT(""));
	TSvFuture<FSvNearestRegionsAnswer> Empty = Sv.Regions().Nearest(WithEmpty);
	TestTrue(TEXT("empty address refused"), Result(*this, Empty).IsError());
	TArray<FString> WithBlank;
	WithBlank.Add(TEXT(" "));
	TSvFuture<FSvNearestRegionsAnswer> BlankF = Sv.Regions().Nearest(WithBlank);
	TestTrue(TEXT("blank address refused"), Result(*this, BlankF).IsError());
	TestEqual(TEXT("nothing more sent"), Rig.Sent(), Sent);

	// PlayerAreas: 1..100 addresses, at most 8 areas.
	Rig.Answer(200, TEXT("{\"players\":[]}"));
	TSvFuture<FSvPlayerAreasAnswer> Ok100 = Sv.Regions().PlayerAreas(Ips(100));
	TestTrue(TEXT("100 addresses go out"), Result(*this, Ok100).IsOk());
	TArray<FString> Eight;
	for (int32 I = 0; I < 8; ++I) Eight.Add(FString::Printf(TEXT("area-%d"), I));
	TSvFuture<FSvPlayerAreasAnswer> Ok8 = Sv.Regions().PlayerAreas(Ips(1), Eight);
	TestTrue(TEXT("8 areas go out"), Result(*this, Ok8).IsOk());
	const int32 Before = Rig.Sent();

	TSvFuture<FSvPlayerAreasAnswer> None = Sv.Regions().PlayerAreas(TArray<FString>());
	const TSvResult<FSvPlayerAreasAnswer> NoneR = Result(*this, None);
	TestTrue(TEXT("0 addresses refused"), NoneR.IsError() && IsInvalidArgument(NoneR.GetError()));
	TestEqual(TEXT("op named"), NoneR.GetError().OperationId, FString(TEXT("regions.playerAreas")));
	TSvFuture<FSvPlayerAreasAnswer> Over100 = Sv.Regions().PlayerAreas(Ips(101));
	const TSvResult<FSvPlayerAreasAnswer> Over100R = Result(*this, Over100);
	TestTrue(TEXT("101 refused"), Over100R.IsError() && IsInvalidArgument(Over100R.GetError()));
	TestTrue(TEXT("says the range"), Over100R.GetError().Message.Contains(TEXT("1 to 100")) && Over100R.GetError().Message.Contains(TEXT("got 101")));
	TArray<FString> Nine = Eight;
	Nine.Add(TEXT("area-8"));
	TSvFuture<FSvPlayerAreasAnswer> OverAreas = Sv.Regions().PlayerAreas(Ips(1), Nine);
	const TSvResult<FSvPlayerAreasAnswer> OverAreasR = Result(*this, OverAreas);
	TestTrue(TEXT("9 areas refused"), OverAreasR.IsError() && IsInvalidArgument(OverAreasR.GetError()));
	TestTrue(TEXT("says the range"), OverAreasR.GetError().Message.Contains(TEXT("1 to 8")));
	TArray<FString> BlankIp;
	BlankIp.Add(TEXT("198.51.100.1"));
	BlankIp.Add(TEXT(" "));
	TSvFuture<FSvPlayerAreasAnswer> Blank = Sv.Regions().PlayerAreas(BlankIp);
	const TSvResult<FSvPlayerAreasAnswer> BlankR = Result(*this, Blank);
	TestTrue(TEXT("blank address refused"), BlankR.IsError() && IsInvalidArgument(BlankR.GetError()));
	TArray<FString> BlankArea;
	BlankArea.Add(TEXT(""));
	TSvFuture<FSvPlayerAreasAnswer> BlankAreaF = Sv.Regions().PlayerAreas(Ips(1), BlankArea);
	TestTrue(TEXT("blank area refused"), Result(*this, BlankAreaF).IsError());
	TestEqual(TEXT("nothing sent by any refusal"), Rig.Sent(), Before);
	return true;
}

// ─── Billing ──────────────────────────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvBillingGetCreditsTest, "SplatterVault.Server.Unit.Billing.GetCredits", SV_SERVER_TEST_FLAGS)
bool FSvBillingGetCreditsTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"id\":0,\"balance\":120.5,\"availableBalance\":80.25,\"subscriptionBalance\":40.25,\"adHocBalance\":80.25,\"subscriptionCreditsFrozen\":true,")
		TEXT("\"graceExpiresAt\":\"2026-12-20T00:00:00Z\",\"isInGracePeriod\":true,\"totalPurchased\":500,\"totalUsed\":379.5,\"alertsEnabled\":true,")
		TEXT("\"alertThreshold\":10,\"lastAlertSent\":null,\"createdAt\":null,\"updatedAt\":null,\"user\":null}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvCreditBalance> F = Sv.Billing().GetCredits();
	const TSvResult<FSvCreditBalance> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/credits"), FString());
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	const FSvCreditBalance& B = R.GetValue();
	TestEqual(TEXT("id"), B.Id, (int64)0);
	TestEqual(TEXT("balance"), B.Balance, 120.5);
	TestTrue(TEXT("available there"), B.HasAvailableBalance);
	TestEqual(TEXT("available"), B.AvailableBalance, 80.25);
	TestEqual(TEXT("subscription"), B.SubscriptionBalance, 40.25);
	TestEqual(TEXT("ad hoc"), B.AdHocBalance, 80.25);
	TestTrue(TEXT("frozen"), B.SubscriptionCreditsFrozen);
	TestTrue(TEXT("grace"), B.IsInGracePeriod);
	TestEqual(TEXT("grace end"), B.GraceExpiresAt, FString(TEXT("2026-12-20T00:00:00Z")));
	TestEqual(TEXT("purchased"), B.TotalPurchased, 500.0);
	TestEqual(TEXT("used"), B.TotalUsed, 379.5);
	TestTrue(TEXT("alerts"), B.AlertsEnabled);
	TestEqual(TEXT("threshold"), B.AlertThreshold, 10.0);
	TestEqual(TEXT("null date is empty"), B.CreatedAt, FString());
	TestEqual(TEXT("GetAvailableBalance"), B.GetAvailableBalance(), 80.25);
	TestTrue(TEXT("hours"), FMath::IsNearlyEqual(B.GetBalanceInHours(0.0223), 80.25 / 0.0223 / 60.0));
	TestTrue(TEXT("enough"), B.HasEnoughCredits(100, 0.0223) && !B.HasEnoughCredits(100000, 0.0223));

	// Without the API's availableBalance it is worked out: frozen subscription credits are left out.
	Rig.Answer(200, TEXT("{\"balance\":10,\"subscriptionBalance\":4,\"adHocBalance\":6,\"subscriptionCreditsFrozen\":true}"));
	TSvFuture<FSvCreditBalance> G = Sv.Billing().GetCredits();
	const TSvResult<FSvCreditBalance> GR = Result(*this, G);
	TestTrue(TEXT("answered"), GR.IsOk());
	TestFalse(TEXT("no available"), GR.GetValue().HasAvailableBalance);
	TestEqual(TEXT("worked out, frozen"), GR.GetValue().GetAvailableBalance(), 6.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvBillingGetCreditStatsTest, "SplatterVault.Server.Unit.Billing.GetCreditStats", SV_SERVER_TEST_FLAGS)
bool FSvBillingGetCreditStatsTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"balance\":9007199254740991,\"subscriptionBalance\":1,\"adHocBalance\":2,\"subscriptionCreditsFrozen\":false,\"canStartSession\":true,")
		TEXT("\"totalPurchased\":100,\"totalUsed\":50,\"monthlyUsage\":12.5,\"recentTransactions\":[")
		TEXT("{\"id\":4294967296123,\"amount\":-3.5,\"type\":\"usage\",\"description\":null,\"createdAt\":\"2026-12-14T10:00:00Z\"}]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvCreditStats> F = Sv.Billing().GetCreditStats(11);
	const TSvResult<FSvCreditStats> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/credits/stats?organizationId=11"), FString());
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	const FSvCreditStats& S = R.GetValue();
	TestEqual(TEXT("balance"), S.Balance, 9007199254740991.0);
	TestTrue(TEXT("can start"), S.CanStartSession);
	TestEqual(TEXT("monthly"), S.MonthlyUsage, 12.5);
	if (!TestEqual(TEXT("one transaction"), S.RecentTransactions.Num(), 1)) return false;
	TestEqual(TEXT("id above 2^32"), S.RecentTransactions[0].Id, (int64)4294967296123);
	TestEqual(TEXT("amount"), S.RecentTransactions[0].Amount, -3.5);
	TestEqual(TEXT("type"), S.RecentTransactions[0].Type, FString(TEXT("usage")));
	TestEqual(TEXT("null description is empty"), S.RecentTransactions[0].Description, FString());

	TSvFuture<FSvCreditStats> Own = Sv.Billing().GetCreditStats();
	Result(*this, Own);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/credits/stats"), FString());
	return true;
}

namespace
{
	const TCHAR* GOrgCredits = TEXT("{\"balance\":100,\"availableBalance\":70,\"subscriptionBalance\":30,\"adHocBalance\":70,\"subscriptionCreditsFrozen\":true,")
		TEXT("\"totalPurchased\":300,\"totalUsed\":200,\"hasSubscription\":true,\"autoBuyEnabled\":true,\"autoBuyThreshold\":25.5,")
		TEXT("\"autoBuyPack\":{\"credits\":500,\"price\":24.99},\"autoBuyPricing\":{\"rule\":\"custom\"}}");

	void CheckOrgCredits(FAutomationTestBase& Test, const FSvOrgCreditStats& S)
	{
		Test.TestEqual(TEXT("balance"), S.Balance, 100.0);
		Test.TestTrue(TEXT("available there"), S.HasAvailableBalance);
		Test.TestEqual(TEXT("available"), S.AvailableBalance, 70.0);
		Test.TestEqual(TEXT("subscription"), S.SubscriptionBalance, 30.0);
		Test.TestEqual(TEXT("ad hoc"), S.AdHocBalance, 70.0);
		Test.TestTrue(TEXT("frozen"), S.SubscriptionCreditsFrozen);
		Test.TestEqual(TEXT("purchased"), S.TotalPurchased, 300.0);
		Test.TestEqual(TEXT("used"), S.TotalUsed, 200.0);
		Test.TestTrue(TEXT("has subscription"), S.HasSubscription);
		Test.TestTrue(TEXT("auto-buy"), S.AutoBuyEnabled);
		Test.TestTrue(TEXT("threshold there"), S.HasAutoBuyThreshold);
		Test.TestEqual(TEXT("threshold"), S.AutoBuyThreshold, 25.5);
		Test.TestTrue(TEXT("pack there"), S.HasAutoBuyPack);
		Test.TestEqual(TEXT("pack credits"), S.AutoBuyPack.Credits, 500.0);
		Test.TestEqual(TEXT("pack price"), S.AutoBuyPack.Price, 24.99);
	}

	const TCHAR* GSubscriptions = TEXT("[{\"id\":9,\"tier\":\"pro\",\"status\":\"active\",\"periodEnd\":\"2027-01-01T00:00:00Z\",\"monthlyCredits\":4000,\"currentInstances\":2},")
		TEXT("{\"id\":4294967296000,\"tier\":\"basic\",\"status\":\"canceled\",\"periodEnd\":null,\"monthlyCredits\":null,\"currentInstances\":0}]");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvBillingGetOrgCreditsTest, "SplatterVault.Server.Unit.Billing.GetOrgCredits", SV_SERVER_TEST_FLAGS)
bool FSvBillingGetOrgCreditsTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, GOrgCredits);
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvOrgCreditStats> F = Sv.Billing().GetOrgCredits();
	const TSvResult<FSvOrgCreditStats> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/org/credits"), FString());
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	CheckOrgCredits(*this, R.GetValue());
	TestEqual(TEXT("GetAvailableBalance"), R.GetValue().GetAvailableBalance(), 70.0);

	TSvFuture<FSvOrgCreditStats> Other = Sv.Billing().GetOrgCredits(8);
	Result(*this, Other);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/org/credits?organizationId=8"), FString());

	// A null threshold and no pack stay unset.
	Rig.Answer(200, TEXT("{\"balance\":1,\"availableBalance\":1,\"subscriptionBalance\":0,\"adHocBalance\":1,\"autoBuyThreshold\":null}"));
	TSvFuture<FSvOrgCreditStats> Bare = Sv.Billing().GetOrgCredits();
	const TSvResult<FSvOrgCreditStats> BareR = Result(*this, Bare);
	TestTrue(TEXT("answered"), BareR.IsOk());
	TestFalse(TEXT("null threshold"), BareR.GetValue().HasAutoBuyThreshold);
	TestFalse(TEXT("no pack"), BareR.GetValue().HasAutoBuyPack);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvBillingGetOrgSubscriptionsTest, "SplatterVault.Server.Unit.Billing.GetOrgSubscriptions", SV_SERVER_TEST_FLAGS)
bool FSvBillingGetOrgSubscriptionsTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, GSubscriptions);
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<TArray<FSvPlanSubscription>> F = Sv.Billing().GetOrgSubscriptions();
	const TSvResult<TArray<FSvPlanSubscription>> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/org/subscription"), FString());
	if (!TestTrue(TEXT("answered"), R.IsOk()) || !TestEqual(TEXT("two"), R.GetValue().Num(), 2)) return false;
	TestEqual(TEXT("id"), R.GetValue()[0].Id, (int64)9);
	TestEqual(TEXT("tier"), R.GetValue()[0].Tier, FString(TEXT("pro")));
	TestEqual(TEXT("status"), R.GetValue()[0].Status, FString(TEXT("active")));
	TestEqual(TEXT("period end"), R.GetValue()[0].PeriodEnd, FString(TEXT("2027-01-01T00:00:00Z")));
	TestEqual(TEXT("credits"), R.GetValue()[0].MonthlyCredits, (int64)4000);
	TestEqual(TEXT("instances"), R.GetValue()[0].CurrentInstances, 2);
	TestEqual(TEXT("id above 2^32"), R.GetValue()[1].Id, (int64)4294967296000);
	TestEqual(TEXT("null period end is empty"), R.GetValue()[1].PeriodEnd, FString());
	TestEqual(TEXT("null credits is 0"), R.GetValue()[1].MonthlyCredits, (int64)0);

	TSvFuture<TArray<FSvPlanSubscription>> Other = Sv.Billing().GetOrgSubscriptions(8);
	Result(*this, Other);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/org/subscription?organizationId=8"), FString());

	// No content is no subscriptions.
	Rig.Answer(204, FString());
	TSvFuture<TArray<FSvPlanSubscription>> None = Sv.Billing().GetOrgSubscriptions();
	const TSvResult<TArray<FSvPlanSubscription>> NoneR = Result(*this, None);
	TestTrue(TEXT("204 reads as none"), NoneR.IsOk() && NoneR.GetValue().Num() == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvBillingGetOrgCreditsByIdTest, "SplatterVault.Server.Unit.Billing.GetOrgCreditsById", SV_SERVER_TEST_FLAGS)
bool FSvBillingGetOrgCreditsByIdTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, GOrgCredits);
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvOrgCreditStats> F = Sv.Billing().GetOrgCreditsById(4294967297);
	const TSvResult<FSvOrgCreditStats> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/organizations/4294967297/credits"), FString());
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	CheckOrgCredits(*this, R.GetValue());

	Rig.Answer(404, TEXT("{\"name\":\"NOT_FOUND\",\"message\":\"no\",\"status\":404}"));
	TSvFuture<FSvOrgCreditStats> Missing = Sv.Billing().GetOrgCreditsById(5);
	const TSvResult<FSvOrgCreditStats> M = Result(*this, Missing);
	TestTrue(TEXT("404 is an error"), M.IsError() && M.GetError().Status == 404);
	TestEqual(TEXT("op"), M.GetError().OperationId, FString(TEXT("billing.getOrgCredits")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvBillingGetOrgSubscriptionByIdTest, "SplatterVault.Server.Unit.Billing.GetOrgSubscriptionById", SV_SERVER_TEST_FLAGS)
bool FSvBillingGetOrgSubscriptionByIdTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	FString Overview = TEXT("{\"current\":");
	Overview += FString(TEXT("{\"id\":9,\"tier\":\"pro\",\"status\":\"active\",\"periodEnd\":\"2027-01-01T00:00:00Z\",\"monthlyCredits\":4000,\"currentInstances\":2},\"all\":"));
	Overview += GSubscriptions;
	Overview += TEXT("}");
	Rig.Answer(200, Overview);
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvSubscriptionOverview> F = Sv.Billing().GetOrgSubscriptionById(11);
	const TSvResult<FSvSubscriptionOverview> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/organizations/11/subscription"), FString());
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestTrue(TEXT("current"), R.GetValue().HasCurrent);
	TestEqual(TEXT("current tier"), R.GetValue().Current.Tier, FString(TEXT("pro")));
	TestEqual(TEXT("all"), R.GetValue().All.Num(), 2);
	TestTrue(TEXT("no history"), R.GetValue().HistoryJson.IsEmpty() && R.GetValue().InvoicesJson.IsEmpty());

	// A null current is none.
	Rig.Answer(200, TEXT("{\"current\":null,\"all\":[]}"));
	TSvFuture<FSvSubscriptionOverview> None = Sv.Billing().GetOrgSubscriptionById(11);
	const TSvResult<FSvSubscriptionOverview> NoneR = Result(*this, None);
	TestTrue(TEXT("none"), NoneR.IsOk() && !NoneR.GetValue().HasCurrent && NoneR.GetValue().All.Num() == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvBillingGetSubscriptionsTest, "SplatterVault.Server.Unit.Billing.GetSubscriptions", SV_SERVER_TEST_FLAGS)
bool FSvBillingGetSubscriptionsTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"current\":{\"id\":9,\"tier\":\"pro\",\"status\":\"active\",\"monthlyCredits\":4000,\"currentInstances\":2},\"all\":[],")
		TEXT("\"history\":[{\"id\":\"sub_1\",\"created\":\"2026-11-01T00:00:00Z\",\"n\":4294967296123}],\"invoices\":[{\"id\":\"in_1\",\"total\":1999}]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvSubscriptionOverview> Plain = Sv.Billing().GetSubscriptions();
	Result(*this, Plain);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/subscriptions"), FString());

	TSvFuture<FSvSubscriptionOverview> F = Sv.Billing().GetSubscriptions(true);
	const TSvResult<FSvSubscriptionOverview> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/subscriptions?includeStripeHistory=true"), FString());
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestTrue(TEXT("current"), R.GetValue().HasCurrent);
	TestEqual(TEXT("status"), R.GetValue().Current.Status, FString(TEXT("active")));
	// History and invoices come back as the JSON text the API sent: a date stays text, a big number stays exact.
	TestEqual(TEXT("history as sent"), R.GetValue().HistoryJson, FString(TEXT("[{\"id\":\"sub_1\",\"created\":\"2026-11-01T00:00:00Z\",\"n\":4294967296123}]")));
	TestEqual(TEXT("invoices as sent"), R.GetValue().InvoicesJson, FString(TEXT("[{\"id\":\"in_1\",\"total\":1999}]")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvBillingGetUsageTest, "SplatterVault.Server.Unit.Billing.GetUsage", SV_SERVER_TEST_FLAGS)
bool FSvBillingGetUsageTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"currentInstances\":2,\"maxInstances\":5,\"creditBalance\":88.5,\"creditHours\":12.25,\"monthlyCredits\":4294967296,\"totalSessions\":40,\"activeSessionsThisMonth\":7}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvUsageStats> F = Sv.Billing().GetUsage();
	const TSvResult<FSvUsageStats> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/subscriptions/usage"), FString());
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("instances"), R.GetValue().CurrentInstances, 2);
	TestEqual(TEXT("max"), R.GetValue().MaxInstances, 5);
	TestEqual(TEXT("balance"), R.GetValue().CreditBalance, 88.5);
	TestEqual(TEXT("hours"), R.GetValue().CreditHours, 12.25);
	TestEqual(TEXT("monthly above 2^32"), R.GetValue().MonthlyCredits, (int64)4294967296);
	TestEqual(TEXT("sessions"), R.GetValue().TotalSessions, 40);
	TestEqual(TEXT("active this month"), R.GetValue().ActiveSessionsThisMonth, 7);

	// A wrong shape is invalid_response.
	Rig.Answer(200, TEXT("[1,2]"));
	TSvFuture<FSvUsageStats> Bad = Sv.Billing().GetUsage();
	const TSvResult<FSvUsageStats> BadR = Result(*this, Bad);
	TestTrue(TEXT("array for object"), BadR.IsError() && BadR.GetError().Is(SvErrorCodes::InvalidResponse));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
#endif // SV_SERVER_ENGINE_SUPPORTED
