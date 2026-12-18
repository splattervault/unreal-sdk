// Copyright (c) SplatterVault. Licensed under the MIT License.

// The keyed client's player-data calls (PlayerData()): one test per operation (method, URL, exact body, key, answer
// read, timeout), the limits (nothing sent), the retry rule (IfVersion: only when every op has one), the erased-player
// pager, and int64 / null / exact-value round trips.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SplatterVaultServerClient.h"
#include "Tests/SvServerTestSupport.h"
#include "SvConstants.h"
#include "SvServerOperations.h"
#include "SvStudioDataJson.h"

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
	const FString GGame = TEXT("/studio-data/games/7");
	const TCHAR* GTransient = TEXT("{\"error\":\"unavailable\",\"message\":\"try later\"}");
	const TCHAR* GBadRequest = TEXT("{\"error\":\"bad\",\"message\":\"nope\"}");

	FSvStudioDataOp VersionedSet(const TCHAR* Key, int64 Version)
	{
		return FSvStudioDataOp::Set(TEXT("player"), Key, TEXT("1")).WithIfVersion(Version);
	}

	TArray<FSvStudioDataOp> OpsOf(int32 Count)
	{
		TArray<FSvStudioDataOp> Ops;
		for (int32 I = 0; I < Count; ++I) Ops.Add(FSvStudioDataOp::Set(TEXT("player"), FString::Printf(TEXT("k%d"), I), TEXT("1")));
		return Ops;
	}

	const TCHAR* GResults = TEXT("{\"results\":[{\"store\":\"player\",\"key\":\"a\",\"version\":3}]}");
}

// ─── The ten operations ─────────────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataResolveTest, "SplatterVault.Server.Unit.StudioData.Resolve", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataResolveTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"players\":[{\"index\":0,\"id\":\"p-1\"},{\"index\":1,\"id\":null},{\"index\":2}]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TArray<FSvStudioPlayerRef> Refs;
	FSvStudioPlayerRef Steam;
	Steam.Provider = TEXT("steam");
	Steam.ProviderId = TEXT("7656");
	Steam.ProviderApp = TEXT("app\"1");
	Refs.Add(Steam);
	Refs.Add(FSvStudioPlayerRef::ById(TEXT("sv-id\\2")));
	FSvStudioPlayerRef Studio;
	Studio.Provider = TEXT("studio");
	Studio.ProviderId = TEXT("ext");
	Refs.Add(Studio);
	TSvFuture<FSvResolvePlayersAnswer> F = Sv.PlayerData().Resolve(7, Refs);
	const TSvResult<FSvResolvePlayersAnswer> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), GGame + TEXT("/players/resolve"),
		TEXT("{\"refs\":[{\"provider\":\"steam\",\"providerId\":\"7656\",\"providerApp\":\"app\\\"1\"},\"sv-id\\\\2\",{\"provider\":\"studio\",\"providerId\":\"ext\"}]}"));
	TestEqual(TEXT("default timeout"), Rig.Last().TimeoutSeconds, 30.0);
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("three answers"), R.GetValue().Players.Num(), 3);
	TestEqual(TEXT("first id"), R.GetValue().Players[0].Id, FString(TEXT("p-1")));
	TestEqual(TEXT("index"), R.GetValue().Players[1].Index, 1);
	TestTrue(TEXT("null id is empty"), R.GetValue().Players[1].Id.IsEmpty());
	TestTrue(TEXT("missing id is empty"), R.GetValue().Players[2].Id.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataGetTest, "SplatterVault.Server.Unit.StudioData.Get", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataGetTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"data\":{\"player\":{\"fov\":{\"value\":{\"x\":1},\"version\":3,\"sizeBytes\":7,\"updatedAt\":\"2026-12-16T12:00:00Z\",\"updatedBy\":\"player\"}},")
		TEXT("\"readonly\":{},\"internal\":{\"flag\":{\"value\":true,\"version\":1,\"sizeBytes\":4,\"updatedAt\":null,\"updatedBy\":\"studio\"}}}}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvStudioPlayerDataAnswer> All = Sv.PlayerData().Get(7, TEXT("p/1"));
	const TSvResult<FSvStudioPlayerDataAnswer> R = Result(*this, All);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), GGame + TEXT("/players/p%2F1/data"), TEXT(""));
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	const FSvStudioPlayerStores& D = R.GetValue().Data;
	TestEqual(TEXT("one player key"), D.Player.Num(), 1);
	TestEqual(TEXT("key"), D.Player[0].Key, FString(TEXT("fov")));
	TestEqual(TEXT("value kept as text"), D.Player[0].ValueJson, FString(TEXT("{\"x\":1}")));
	TestEqual(TEXT("version"), D.Player[0].Version, (int64)3);
	TestEqual(TEXT("size"), D.Player[0].SizeBytes, (int64)7);
	TestEqual(TEXT("updatedAt"), D.Player[0].UpdatedAt, FString(TEXT("2026-12-16T12:00:00Z")));
	TestEqual(TEXT("updatedBy"), D.Player[0].UpdatedBy, FString(TEXT("player")));
	TestEqual(TEXT("empty readonly"), D.Readonly.Num(), 0);
	TestEqual(TEXT("internal"), D.Internal.Num(), 1);
	TestEqual(TEXT("bool value text"), D.Internal[0].ValueJson, FString(TEXT("true")));
	TestTrue(TEXT("null updatedAt is empty"), D.Internal[0].UpdatedAt.IsEmpty());

	FSvStudioDataReadQuery Q;
	Q.HasStores = true;
	Q.Stores = {TEXT("player"), TEXT("internal")};
	Q.HasKeys = true;
	Q.Keys = {TEXT("fov"), TEXT("a:b")};
	Q.HasKeysOnly = true;
	Q.KeysOnly = false;
	TSvFuture<FSvStudioPlayerDataAnswer> Some = Sv.PlayerData().Get(7, TEXT("p1"), Q);
	Result(*this, Some);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), GGame + TEXT("/players/p1/data?stores=player%2Cinternal&keys=fov%2Ca%3Ab&keysOnly=false"), TEXT(""));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataUpdateTest, "SplatterVault.Server.Unit.StudioData.Update", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataUpdateTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"results\":[{\"store\":\"player\",\"key\":\"fov\",\"version\":4},{\"store\":\"player\",\"key\":\"old\",\"version\":null},")
		TEXT("{\"store\":\"internal\",\"key\":\"coins\",\"version\":9,\"value\":120}]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TArray<FSvStudioDataOp> Ops;
	Ops.Add(FSvStudioDataOp::Set(TEXT("player"), TEXT("fov"), TEXT("{\"v\":90}")).WithIfVersion(3));
	Ops.Add(FSvStudioDataOp::Delete(TEXT("player"), TEXT("old")));
	FSvStudioDataOp Inc = FSvStudioDataOp::Inc(TEXT("internal"), TEXT("coins"), -5);
	Inc.Field = TEXT("n");
	Inc.HasMin = true;
	Inc.Min = 0;
	Inc.HasMax = true;
	Inc.Max = 999;
	Ops.Add(Inc);
	TSvFuture<FSvStudioDataOpResults> F = Sv.PlayerData().Update(7, TEXT("p1"), Ops);
	const TSvResult<FSvStudioDataOpResults> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("PATCH"), GGame + TEXT("/players/p1/data"),
		TEXT("{\"ops\":[{\"op\":\"set\",\"store\":\"player\",\"key\":\"fov\",\"value\":{\"v\":90},\"ifVersion\":3},")
		TEXT("{\"op\":\"delete\",\"store\":\"player\",\"key\":\"old\"},")
		TEXT("{\"op\":\"inc\",\"store\":\"internal\",\"key\":\"coins\",\"by\":-5,\"field\":\"n\",\"min\":0,\"max\":999}]}"));
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("three results"), R.GetValue().Results.Num(), 3);
	TestTrue(TEXT("version set"), R.GetValue().Results[0].HasVersion && R.GetValue().Results[0].Version == 4);
	TestFalse(TEXT("a deleted key's version is null"), R.GetValue().Results[1].HasVersion);
	TestEqual(TEXT("inc value"), R.GetValue().Results[2].ValueJson, FString(TEXT("120")));
	TestEqual(TEXT("inc store"), R.GetValue().Results[2].Store, FString(TEXT("internal")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataClearTest, "SplatterVault.Server.Unit.StudioData.Clear", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataClearTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(204, TEXT(""));
	FSplatterVaultServerClient& Sv = Rig.Make();
	TSvFuture<FSvVoid> F = Sv.PlayerData().Clear(7, TEXT("p1"));
	TestTrue(TEXT("204 succeeds"), Result(*this, F).IsOk());
	ExpectRequest(*this, Rig.Last(), TEXT("DELETE"), GGame + TEXT("/players/p1/data"), TEXT(""));

	Rig.Answer(200, TEXT("{\"ignored\":1}"));
	TSvFuture<FSvVoid> G = Sv.PlayerData().Clear(7, TEXT("p1"));
	TestTrue(TEXT("a 200 body is ignored"), Result(*this, G).IsOk());

	Rig.Answer(404, TEXT("{\"error\":\"not_found\",\"message\":\"no player\"}"));
	TSvFuture<FSvVoid> H = Sv.PlayerData().Clear(7, TEXT("p1"));
	const TSvResult<FSvVoid> HR = Result(*this, H);
	TestTrue(TEXT("404 is an error"), HR.IsError() && HR.GetError().Status == 404);
	TestEqual(TEXT("op named"), HR.GetError().OperationId, FString(TEXT("studioData.clearPlayerData")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataGetManyTest, "SplatterVault.Server.Unit.StudioData.GetMany", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataGetManyTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"players\":{\"pA\":{\"player\":{\"Score\":{\"value\":1,\"version\":2,\"sizeBytes\":1},\"score\":{\"value\":2,\"version\":3,\"sizeBytes\":1}}},")
		TEXT("\"pB\":{\"readonly\":{\"x\":{\"version\":1,\"sizeBytes\":1}}}},\"notFound\":[\"pC\"]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();
	FSvPlayersDataRequest Body;
	Body.Players = {TEXT("pA"), TEXT("pB"), TEXT("pC")};
	Body.HasStores = true;
	Body.Stores = {TEXT("player")};
	Body.HasKeys = true;
	Body.Keys = {TEXT("Score")};
	TSvFuture<FSvPlayersDataAnswer> F = Sv.PlayerData().GetMany(7, Body);
	const TSvResult<FSvPlayersDataAnswer> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), GGame + TEXT("/data/get"), TEXT("{\"players\":[\"pA\",\"pB\",\"pC\"],\"stores\":[\"player\"],\"keys\":[\"Score\"]}"));
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("two players"), R.GetValue().Players.Num(), 2);
	TestEqual(TEXT("player id"), R.GetValue().Players[0].PlayerId, FString(TEXT("pA")));
	TestEqual(TEXT("case-different keys stay two"), R.GetValue().Players[0].Player.Num(), 2);
	TestEqual(TEXT("first key"), R.GetValue().Players[0].Player[0].Key, FString(TEXT("Score")));
	TestEqual(TEXT("second key"), R.GetValue().Players[0].Player[1].Key, FString(TEXT("score")));
	TestEqual(TEXT("keysOnly-style entry has no value"), R.GetValue().Players[1].Readonly[0].ValueJson, FString());
	TestEqual(TEXT("notFound"), R.GetValue().NotFound.Num(), 1);
	TestEqual(TEXT("notFound id"), R.GetValue().NotFound[0], FString(TEXT("pC")));

	FSvPlayersDataRequest Bare;
	Bare.Players = {TEXT("pA")};
	TSvFuture<FSvPlayersDataAnswer> G = Sv.PlayerData().GetMany(7, Bare);
	Result(*this, G);
	TestEqual(TEXT("empty lists are left out"), Rig.Last().Body, FString(TEXT("{\"players\":[\"pA\"]}")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataWriteManyTest, "SplatterVault.Server.Unit.StudioData.WriteMany", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataWriteManyTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"results\":[{\"player\":\"pA\",\"results\":[{\"store\":\"player\",\"key\":\"a\",\"version\":1}]},")
		TEXT("{\"player\":\"pB\",\"results\":[{\"store\":\"internal\",\"key\":\"b\",\"version\":null}]}]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();
	FSvPlayersWriteRequest Body;
	FSvPlayerWrite A;
	A.Player = TEXT("pA");
	A.Ops.Add(FSvStudioDataOp::Set(TEXT("player"), TEXT("a"), TEXT("\"x\"")));
	FSvPlayerWrite B;
	B.Player = TEXT("pB");
	B.Ops.Add(FSvStudioDataOp::Delete(TEXT("internal"), TEXT("b")).WithIfVersion(0));
	Body.Writes = {A, B};
	TSvFuture<FSvPlayersWriteAnswer> F = Sv.PlayerData().WriteMany(7, Body);
	const TSvResult<FSvPlayersWriteAnswer> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), GGame + TEXT("/data/write"),
		TEXT("{\"writes\":[{\"player\":\"pA\",\"ops\":[{\"op\":\"set\",\"store\":\"player\",\"key\":\"a\",\"value\":\"x\"}]},")
		TEXT("{\"player\":\"pB\",\"ops\":[{\"op\":\"delete\",\"store\":\"internal\",\"key\":\"b\",\"ifVersion\":0}]}]}"));
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("two players"), R.GetValue().Results.Num(), 2);
	TestEqual(TEXT("player"), R.GetValue().Results[0].Player, FString(TEXT("pA")));
	TestTrue(TEXT("version"), R.GetValue().Results[0].Results[0].HasVersion && R.GetValue().Results[0].Results[0].Version == 1);
	TestFalse(TEXT("deleted: null version"), R.GetValue().Results[1].Results[0].HasVersion);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataGetGameDataTest, "SplatterVault.Server.Unit.StudioData.GetGameData", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataGetGameDataTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"data\":{\"public\":{\"motd\":{\"value\":\"hi\",\"version\":5,\"sizeBytes\":4,\"updatedAt\":\"t\",\"updatedBy\":\"console\"}},\"internal\":{}}}"));
	FSplatterVaultServerClient& Sv = Rig.Make();
	TSvFuture<FSvStudioGameDataAnswer> F = Sv.PlayerData().GetGameData(7);
	const TSvResult<FSvStudioGameDataAnswer> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), GGame + TEXT("/game-data"), TEXT(""));
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("public"), R.GetValue().Data.Public.Num(), 1);
	TestEqual(TEXT("key"), R.GetValue().Data.Public[0].Key, FString(TEXT("motd")));
	TestEqual(TEXT("value"), R.GetValue().Data.Public[0].ValueJson, FString(TEXT("\"hi\"")));
	TestEqual(TEXT("updatedBy"), R.GetValue().Data.Public[0].UpdatedBy, FString(TEXT("console")));
	TestEqual(TEXT("internal empty"), R.GetValue().Data.Internal.Num(), 0);

	FSvStudioDataReadQuery Q;
	Q.HasStores = true;
	Q.Stores = {TEXT("public")};
	Q.HasKeysOnly = true;
	Q.KeysOnly = true;
	TSvFuture<FSvStudioGameDataAnswer> G = Sv.PlayerData().GetGameData(7, Q);
	Result(*this, G);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), GGame + TEXT("/game-data?stores=public&keysOnly=true"), TEXT(""));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataUpdateGameDataTest, "SplatterVault.Server.Unit.StudioData.UpdateGameData", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataUpdateGameDataTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, GResults);
	FSplatterVaultServerClient& Sv = Rig.Make();
	TArray<FSvStudioGameDataOp> Ops;
	Ops.Add(FSvStudioGameDataOp::Set(TEXT("public"), TEXT("motd"), TEXT("\"hello\"")).WithIfVersion(4));
	Ops.Add(FSvStudioGameDataOp::Delete(TEXT("internal"), TEXT("old")));
	TSvFuture<FSvStudioDataOpResults> F = Sv.PlayerData().UpdateGameData(7, Ops);
	const TSvResult<FSvStudioDataOpResults> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("PATCH"), GGame + TEXT("/game-data"),
		TEXT("{\"ops\":[{\"op\":\"set\",\"store\":\"public\",\"key\":\"motd\",\"value\":\"hello\",\"ifVersion\":4},{\"op\":\"delete\",\"store\":\"internal\",\"key\":\"old\"}]}"));
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("result"), R.GetValue().Results.Num(), 1);
	TestEqual(TEXT("key"), R.GetValue().Results[0].Key, FString(TEXT("a")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataImportTest, "SplatterVault.Server.Unit.StudioData.Import", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataImportTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"importId\":\"i-1\",\"dryRun\":true,\"counts\":{\"rows\":2,\"created\":1,\"conflict\":1},")
		TEXT("\"results\":[{\"line\":5,\"status\":\"created\",\"playerId\":\"p1\"},{\"line\":6,\"status\":\"conflict\",\"message\":\"differs\"}]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();
	FSvDataImportRequest Body;
	Body.DryRun = true;
	Body.HasOverwrite = true;
	Body.Overwrite = false;
	FSvDataImportRow Player;
	Player.Type = TEXT("player");
	Player.HasLine = true;
	Player.Line = 5;
	Player.HasRef = true;
	Player.Ref.Provider = TEXT("steam");
	Player.Ref.ProviderId = TEXT("7656");
	Player.DataJson = TEXT("{\"player\":{\"k\":9007199254740993}}");
	FSvDataImportRow Game;
	Game.Type = TEXT("gameData");
	Game.Store = TEXT("public");
	Game.DataJson = TEXT("{\"motd\":\"hi\"}");
	Body.Rows = {Player, Game};
	TSvFuture<FSvDataImportReport> F = Sv.PlayerData().Import(7, Body);
	const TSvResult<FSvDataImportReport> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), GGame + TEXT("/import"),
		TEXT("{\"dryRun\":true,\"overwrite\":false,\"rows\":[{\"type\":\"player\",\"line\":5,\"ref\":{\"provider\":\"steam\",\"providerId\":\"7656\"},\"data\":{\"player\":{\"k\":9007199254740993}}},")
		TEXT("{\"type\":\"gameData\",\"store\":\"public\",\"data\":{\"motd\":\"hi\"}}]}"));
	TestEqual(TEXT("import timeout"), Rig.Last().TimeoutSeconds, 120.0);
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("importId"), R.GetValue().ImportId, FString(TEXT("i-1")));
	TestTrue(TEXT("dryRun"), R.GetValue().DryRun);
	TestEqual(TEXT("counts rows"), R.GetValue().Counts.Rows, 2);
	TestEqual(TEXT("counts conflict"), R.GetValue().Counts.Conflict, 1);
	TestEqual(TEXT("two results"), R.GetValue().Results.Num(), 2);
	TestEqual(TEXT("line"), R.GetValue().Results[1].Line, 6);
	TestEqual(TEXT("status"), R.GetValue().Results[1].Status, FString(TEXT("conflict")));
	TestEqual(TEXT("message"), R.GetValue().Results[1].Message, FString(TEXT("differs")));
	TestEqual(TEXT("playerId"), R.GetValue().Results[0].PlayerId, FString(TEXT("p1")));

	// dryRun is always sent, also false.
	FSvDataImportRequest Plain;
	Plain.Rows = {Game};
	TSvFuture<FSvDataImportReport> G = Sv.PlayerData().Import(7, Plain);
	Result(*this, G);
	TestEqual(TEXT("dryRun false is sent"), Rig.Last().Body, FString(TEXT("{\"dryRun\":false,\"rows\":[{\"type\":\"gameData\",\"store\":\"public\",\"data\":{\"motd\":\"hi\"}}]}")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataListErasedPlayersTest, "SplatterVault.Server.Unit.StudioData.ListErasedPlayers", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataListErasedPlayersTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"players\":[{\"id\":\"p1\",\"erasedAt\":\"2026-12-15T00:00:00Z\"},{\"id\":\"p2\",\"erasedAt\":\"2026-12-15T00:01:00Z\"}],\"next\":\"c-2\",\"until\":\"2026-12-16T00:00:00Z\",\"more\":true}"));
	FSplatterVaultServerClient& Sv = Rig.Make();

	TSvFuture<FSvErasedPlayersPage> F = Sv.PlayerData().ListErasedPlayers();
	const TSvResult<FSvErasedPlayersPage> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/studio-data/erased-players"), TEXT(""));
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("two players"), R.GetValue().Players.Num(), 2);
	TestEqual(TEXT("erasedAt"), R.GetValue().Players[1].ErasedAt, FString(TEXT("2026-12-15T00:01:00Z")));
	TestEqual(TEXT("next"), R.GetValue().Next, FString(TEXT("c-2")));
	TestEqual(TEXT("until"), R.GetValue().Until, FString(TEXT("2026-12-16T00:00:00Z")));
	TestTrue(TEXT("more"), R.GetValue().More);

	FSvErasedPlayersQuery Q;
	Q.Cursor = TEXT("c 1");
	Q.Since = TEXT("2026-01-01T00:00:00Z"); // ignored: the cursor wins
	TSvFuture<FSvErasedPlayersPage> G = Sv.PlayerData().ListErasedPlayers(Q);
	Result(*this, G);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/studio-data/erased-players?cursor=c%201"), TEXT(""));

	FSvErasedPlayersQuery T;
	T.HasSinceTime = true;
	T.SinceTime = FDateTime(2026, 12, 15, 1, 2, 3, 456);
	TSvFuture<FSvErasedPlayersPage> H = Sv.PlayerData().ListErasedPlayers(T);
	Result(*this, H);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/studio-data/erased-players?since=2026-12-15T01%3A02%3A03.456Z"), TEXT(""));

	FSvErasedPlayersQuery S;
	S.Since = TEXT("2026-12-15T00:00:00Z");
	TSvFuture<FSvErasedPlayersPage> I = Sv.PlayerData().ListErasedPlayers(S);
	Result(*this, I);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), TEXT("/studio-data/erased-players?since=2026-12-15T00%3A00%3A00Z"), TEXT(""));
	return true;
}

// ─── Limits, retry, pager, round trips ────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataLimitsTest, "SplatterVault.Server.Unit.StudioData.Limits", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataLimitsTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{}"));
	FSplatterVaultServerClient& Sv = Rig.Make();
	FSvServerPlayerData& D = Sv.PlayerData();
	const int32 Before = Rig.Sent();

	auto Refused = [this](const TCHAR* What, const FSvError& E, const TCHAR* Op, const TCHAR* Fragment)
	{
		TestTrue(FString(What) + TEXT(": invalid_argument"), IsInvalidArgument(E));
		TestEqual(FString(What) + TEXT(": op named"), E.OperationId, FString(Op));
		if (Fragment) TestTrue(FString(What) + TEXT(": says ") + Fragment, E.Message.Contains(Fragment));
	};

	// Update: 0 / 101 ops, a bad value, a blank key, a set without a value, a blank player, a bad game.
	{
		TSvFuture<FSvStudioDataOpResults> F = D.Update(7, TEXT("p1"), OpsOf(101));
		const TSvResult<FSvStudioDataOpResults> R = Result(*this, F);
		Refused(TEXT("101 ops"), R.GetError(), TEXT("studioData.updatePlayerData"), TEXT("1 to 100"));
		TestTrue(TEXT("says got 101"), R.GetError().Message.Contains(TEXT("got 101")));
		TSvFuture<FSvStudioDataOpResults> Z = D.Update(7, TEXT("p1"), TArray<FSvStudioDataOp>());
		Refused(TEXT("0 ops"), Result(*this, Z).GetError(), TEXT("studioData.updatePlayerData"), TEXT("got 0"));
		TSvFuture<FSvStudioDataOpResults> A = D.Update(7, TEXT("p1"), OpsOf(100));
		Result(*this, A);
	}
	const int32 AfterBoundary = Rig.Sent();
	TestEqual(TEXT("100 ops went out"), AfterBoundary, Before + 1);
	{
		TSvFuture<FSvStudioDataOpResults> F = D.Update(7, TEXT("p1"), {FSvStudioDataOp::Set(TEXT("player"), TEXT("k"), TEXT("{not json"))});
		Refused(TEXT("bad value"), Result(*this, F).GetError(), TEXT("studioData.updatePlayerData"), TEXT("JSON"));
		TSvFuture<FSvStudioDataOpResults> G = D.Update(7, TEXT("p1"), {FSvStudioDataOp::Set(TEXT("player"), TEXT("k"), TEXT(""))});
		Refused(TEXT("set without value"), Result(*this, G).GetError(), TEXT("studioData.updatePlayerData"), TEXT("needs a value"));
		TSvFuture<FSvStudioDataOpResults> H = D.Update(7, TEXT("p1"), {FSvStudioDataOp::Delete(TEXT("player"), TEXT(" "))});
		Refused(TEXT("blank key"), Result(*this, H).GetError(), TEXT("studioData.updatePlayerData"), TEXT("op, store and key"));
		TSvFuture<FSvStudioDataOpResults> I = D.Update(7, TEXT(" "), OpsOf(1));
		Refused(TEXT("blank player"), Result(*this, I).GetError(), TEXT("studioData.updatePlayerData"), TEXT("playerId"));
		TSvFuture<FSvStudioDataOpResults> J = D.Update(0, TEXT("p1"), OpsOf(1));
		Refused(TEXT("game 0"), Result(*this, J).GetError(), TEXT("studioData.updatePlayerData"), TEXT("gameId"));
	}
	// Reads.
	{
		TSvFuture<FSvStudioPlayerDataAnswer> F = D.Get(7, TEXT(""));
		Refused(TEXT("blank player id"), Result(*this, F).GetError(), TEXT("studioData.getPlayerData"), TEXT("playerId"));
		FSvStudioDataReadQuery Many;
		Many.HasKeys = true;
		for (int32 I = 0; I < 101; ++I) Many.Keys.Add(FString::Printf(TEXT("k%d"), I));
		TSvFuture<FSvStudioPlayerDataAnswer> G = D.Get(7, TEXT("p1"), Many);
		Refused(TEXT("101 keys"), Result(*this, G).GetError(), TEXT("studioData.getPlayerData"), TEXT("at most 100"));
		FSvStudioDataReadQuery Comma;
		Comma.HasKeys = true;
		Comma.Keys = {TEXT("a,b")};
		TSvFuture<FSvStudioGameDataAnswer> H = D.GetGameData(7, Comma);
		Refused(TEXT("comma in a key"), Result(*this, H).GetError(), TEXT("studioData.getGameData"), TEXT("comma"));
		TSvFuture<FSvVoid> I = D.Clear(-1, TEXT("p1"));
		Refused(TEXT("clear game"), Result(*this, I).GetError(), TEXT("studioData.clearPlayerData"), TEXT("gameId"));
	}
	// GetMany: 0 / 101 players, 51 keys.
	{
		FSvPlayersDataRequest B;
		TSvFuture<FSvPlayersDataAnswer> F = D.GetMany(7, B);
		Refused(TEXT("no players"), Result(*this, F).GetError(), TEXT("studioData.getPlayersData"), TEXT("1 to 100"));
		for (int32 I = 0; I < 101; ++I) B.Players.Add(FString::Printf(TEXT("p%d"), I));
		TSvFuture<FSvPlayersDataAnswer> G = D.GetMany(7, B);
		Refused(TEXT("101 players"), Result(*this, G).GetError(), TEXT("studioData.getPlayersData"), TEXT("got 101"));
		B.Players.SetNum(100);
		B.HasKeys = true;
		for (int32 I = 0; I < 51; ++I) B.Keys.Add(FString::Printf(TEXT("k%d"), I));
		TSvFuture<FSvPlayersDataAnswer> H = D.GetMany(7, B);
		Refused(TEXT("51 keys"), Result(*this, H).GetError(), TEXT("studioData.getPlayersData"), TEXT("at most 50"));
		B.Keys.SetNum(50);
		const int32 N = Rig.Sent();
		TSvFuture<FSvPlayersDataAnswer> J = D.GetMany(7, B);
		Result(*this, J);
		TestEqual(TEXT("100 players and 50 keys are sent"), Rig.Sent(), N + 1);
	}
	// WriteMany: 0 / 101 writes, 101 ops of one player, 1001 ops in all.
	{
		FSvPlayersWriteRequest B;
		TSvFuture<FSvPlayersWriteAnswer> F = D.WriteMany(7, B);
		Refused(TEXT("no writes"), Result(*this, F).GetError(), TEXT("studioData.writePlayersData"), TEXT("1 to 100"));
		FSvPlayerWrite W;
		W.Player = TEXT("p");
		W.Ops = OpsOf(1);
		for (int32 I = 0; I < 101; ++I) B.Writes.Add(W);
		TSvFuture<FSvPlayersWriteAnswer> G = D.WriteMany(7, B);
		Refused(TEXT("101 writes"), Result(*this, G).GetError(), TEXT("studioData.writePlayersData"), TEXT("got 101"));
		FSvPlayersWriteRequest Big;
		FSvPlayerWrite Tall;
		Tall.Player = TEXT("p");
		Tall.Ops = OpsOf(101);
		Big.Writes.Add(Tall);
		TSvFuture<FSvPlayersWriteAnswer> H = D.WriteMany(7, Big);
		Refused(TEXT("101 ops of one player"), Result(*this, H).GetError(), TEXT("studioData.writePlayersData"), TEXT("got 101"));
		FSvPlayersWriteRequest Total;
		FSvPlayerWrite Ten;
		Ten.Player = TEXT("p");
		Ten.Ops = OpsOf(100);
		for (int32 I = 0; I < 11; ++I) Total.Writes.Add(Ten);
		TSvFuture<FSvPlayersWriteAnswer> J = D.WriteMany(7, Total);
		Refused(TEXT("1,100 ops in all"), Result(*this, J).GetError(), TEXT("studioData.writePlayersData"), TEXT("1000"));
		Total.Writes.SetNum(10);
		const int32 N = Rig.Sent();
		TSvFuture<FSvPlayersWriteAnswer> K = D.WriteMany(7, Total);
		Result(*this, K);
		TestEqual(TEXT("exactly 1,000 ops are sent"), Rig.Sent(), N + 1);
		FSvPlayersWriteRequest Blank;
		FSvPlayerWrite NoPlayer;
		NoPlayer.Ops = OpsOf(1);
		Blank.Writes.Add(NoPlayer);
		TSvFuture<FSvPlayersWriteAnswer> L = D.WriteMany(7, Blank);
		Refused(TEXT("blank player"), Result(*this, L).GetError(), TEXT("studioData.writePlayersData"), TEXT("player"));
	}
	// Game data, resolve, import.
	{
		TArray<FSvStudioGameDataOp> Over;
		for (int32 I = 0; I < 101; ++I) Over.Add(FSvStudioGameDataOp::Delete(TEXT("public"), TEXT("k")));
		TSvFuture<FSvStudioDataOpResults> F = D.UpdateGameData(7, Over);
		Refused(TEXT("101 game ops"), Result(*this, F).GetError(), TEXT("studioData.updateGameData"), TEXT("got 101"));
		TSvFuture<FSvStudioDataOpResults> G = D.UpdateGameData(7, {FSvStudioGameDataOp::Set(TEXT("public"), TEXT("k"), TEXT("nope"))});
		Refused(TEXT("bad game value"), Result(*this, G).GetError(), TEXT("studioData.updateGameData"), TEXT("JSON"));
		TArray<FSvStudioPlayerRef> Refs;
		for (int32 I = 0; I < 101; ++I) Refs.Add(FSvStudioPlayerRef::ById(TEXT("p")));
		TSvFuture<FSvResolvePlayersAnswer> H = D.Resolve(7, Refs);
		Refused(TEXT("101 refs"), Result(*this, H).GetError(), TEXT("studioData.resolvePlayers"), TEXT("got 101"));
		FSvStudioPlayerRef Bare;
		Bare.Provider = TEXT("steam");
		TSvFuture<FSvResolvePlayersAnswer> I = D.Resolve(7, {Bare});
		Refused(TEXT("ref without a provider id"), Result(*this, I).GetError(), TEXT("studioData.resolvePlayers"), TEXT("ProviderId"));
		TSvFuture<FSvResolvePlayersAnswer> J = D.Resolve(7, TArray<FSvStudioPlayerRef>());
		Refused(TEXT("0 refs"), Result(*this, J).GetError(), TEXT("studioData.resolvePlayers"), TEXT("got 0"));
		FSvDataImportRequest Imp;
		TSvFuture<FSvDataImportReport> K = D.Import(7, Imp);
		Refused(TEXT("0 rows"), Result(*this, K).GetError(), TEXT("studioData.importData"), TEXT("1 to 1000"));
		FSvDataImportRow Row;
		Row.Type = TEXT("gameData");
		for (int32 N = 0; N < 1001; ++N) Imp.Rows.Add(Row);
		TSvFuture<FSvDataImportReport> L = D.Import(7, Imp);
		Refused(TEXT("1,001 rows"), Result(*this, L).GetError(), TEXT("studioData.importData"), TEXT("got 1001"));
		Imp.Rows.SetNum(1);
		Imp.Rows[0].DataJson = TEXT("{broken");
		TSvFuture<FSvDataImportReport> M = D.Import(7, Imp);
		Refused(TEXT("bad row data"), Result(*this, M).GetError(), TEXT("studioData.importData"), TEXT("JSON object"));
	}
	// Erased players: Since and SinceTime together; no OnPage.
	{
		FSvErasedPlayersQuery Q;
		Q.Since = TEXT("2026-01-01T00:00:00Z");
		Q.HasSinceTime = true;
		Q.SinceTime = FDateTime(2026, 1, 1);
		TSvFuture<FSvErasedPlayersPage> F = D.ListErasedPlayers(Q);
		Refused(TEXT("since and sinceTime"), Result(*this, F).GetError(), TEXT("studioData.listErasedPlayers"), TEXT("not both"));
		TSvFuture<FSvVoid> G = D.ErasedPlayerPages(FSvErasedPlayersQuery(), TFunction<bool(const FSvErasedPlayersPage&)>());
		Refused(TEXT("no OnPage"), Result(*this, G).GetError(), TEXT("studioData.listErasedPlayers"), TEXT("OnPage"));
	}
	// Nothing went out for any refusal: only the three accepted boundary calls were sent.
	TestEqual(TEXT("refusals sent nothing"), Rig.Sent(), Before + 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataRetryTest, "SplatterVault.Server.Unit.StudioData.IfVersionRetryOnlyWhenAllOpsVersioned", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataRetryTest::RunTest(const FString& Parameters)
{
	const FString Ok = GResults;
	// Each case: what to send, the answers, the sends expected, whether the error is outcome-unknown.
	enum class EWhat { Update, WriteMany, GameData, Clear };
	struct FCase
	{
		const TCHAR* Label;
		EWhat What;
		bool bAllVersioned;
		TArray<TPair<int32, FString>> Answers; // status 0: no answer
		int32 Sends;
		bool bOk;
		bool bOutcomeUnknown;
	};
	const TArray<FCase> Cases = {
		{TEXT("update, all versioned, 503 then ok"), EWhat::Update, true, {A(503, GTransient), A(200, Ok)}, 2, true, false},
		{TEXT("update, all versioned, 429 then ok"), EWhat::Update, true, {A(429, GTransient), A(200, Ok)}, 2, true, false},
		{TEXT("update, one op not versioned, 503"), EWhat::Update, false, {A(503, GTransient), A(200, Ok)}, 1, false, false},
		{TEXT("update, all versioned, 500 is outcome unknown"), EWhat::Update, true, {A(500, GTransient), A(200, Ok)}, 1, false, true},
		{TEXT("update, all versioned, 504 is outcome unknown"), EWhat::Update, true, {A(504, GTransient), A(200, Ok)}, 1, false, true},
		{TEXT("update, all versioned, no answer is outcome unknown"), EWhat::Update, true, {A(0, TEXT(""))}, 1, false, true},
		{TEXT("update, not versioned, no answer is outcome unknown"), EWhat::Update, false, {A(0, TEXT(""))}, 1, false, true},
		{TEXT("write-many, every op versioned, 503 then ok"), EWhat::WriteMany, true, {A(503, GTransient), A(200, TEXT("{\"results\":[]}"))}, 2, true, false},
		{TEXT("write-many, one player's op not versioned, 503"), EWhat::WriteMany, false, {A(503, GTransient), A(200, TEXT("{\"results\":[]}"))}, 1, false, false},
		{TEXT("game data, all versioned, 408 then ok"), EWhat::GameData, true, {A(408, GTransient), A(200, Ok)}, 2, true, false},
		{TEXT("game data, not versioned, 503"), EWhat::GameData, false, {A(503, GTransient), A(200, Ok)}, 1, false, false},
		{TEXT("clear is safe to repeat: 503 then 204"), EWhat::Clear, false, {A(503, GTransient), A(204, TEXT(""))}, 2, true, false},
	};
	for (const FCase& C : Cases)
	{
		FRig Rig;
		TSharedRef<int32> N = MakeShared<int32>(0);
		const TArray<TPair<int32, FString>> Seq = C.Answers;
		Rig.Transport->Handler = [Seq, N](const FSvHttpRequest&)
		{
			const int32 I = FMath::Min(*N, Seq.Num() - 1);
			++*N;
			return Seq[I].Key == 0 ? FSvHttpResponse::Failed(ESvTransportFailure::Network) : FSvHttpResponse::Make(Seq[I].Key, Seq[I].Value);
		};
		FSvServerPlayerData& D = Rig.Make().PlayerData();
		bool bOk = false;
		FSvError Error;
		auto Take = [&](auto&& Future)
		{
			const auto R = Result(*this, Future);
			bOk = R.IsOk();
			if (R.IsError()) Error = R.GetError();
		};
		switch (C.What)
		{
		case EWhat::Update:
		{
			TArray<FSvStudioDataOp> Ops = {VersionedSet(TEXT("a"), 1), VersionedSet(TEXT("b"), 0)};
			if (!C.bAllVersioned) Ops.Add(FSvStudioDataOp::Set(TEXT("player"), TEXT("c"), TEXT("1")));
			Take(D.Update(7, TEXT("p1"), Ops));
			break;
		}
		case EWhat::WriteMany:
		{
			FSvPlayerWrite A1;
			A1.Player = TEXT("pA");
			A1.Ops = {VersionedSet(TEXT("a"), 1)};
			FSvPlayerWrite B1;
			B1.Player = TEXT("pB");
			B1.Ops = {VersionedSet(TEXT("b"), 2)};
			if (!C.bAllVersioned) B1.Ops.Add(FSvStudioDataOp::Delete(TEXT("player"), TEXT("z")));
			FSvPlayersWriteRequest Body;
			Body.Writes = {A1, B1};
			Take(D.WriteMany(7, Body));
			break;
		}
		case EWhat::GameData:
		{
			TArray<FSvStudioGameDataOp> Ops = {FSvStudioGameDataOp::Set(TEXT("public"), TEXT("a"), TEXT("1")).WithIfVersion(2)};
			if (!C.bAllVersioned) Ops.Add(FSvStudioGameDataOp::Delete(TEXT("public"), TEXT("b")));
			Take(D.UpdateGameData(7, Ops));
			break;
		}
		case EWhat::Clear:
			Take(D.Clear(7, TEXT("p1")));
			break;
		}
		TestEqual(FString::Printf(TEXT("%s: sends"), C.Label), Rig.Sent(), C.Sends);
		TestEqual(FString::Printf(TEXT("%s: result"), C.Label), bOk, C.bOk);
		if (!C.bOk) TestEqual(FString::Printf(TEXT("%s: outcome unknown"), C.Label), Error.OutcomeUnknown, C.bOutcomeUnknown);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataPagesTest, "SplatterVault.Server.Unit.StudioData.ErasedPlayerPagesStops", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataPagesTest::RunTest(const FString& Parameters)
{
	const FString P1 = TEXT("{\"players\":[{\"id\":\"a\",\"erasedAt\":\"t1\"}],\"next\":\"c1\",\"until\":\"u\",\"more\":true}");
	const FString P2 = TEXT("{\"players\":[{\"id\":\"b\",\"erasedAt\":\"t2\"}],\"next\":\"c2\",\"until\":\"u\",\"more\":true}");
	const FString P3 = TEXT("{\"players\":[{\"id\":\"c\",\"erasedAt\":\"t3\"}],\"next\":\"c3\",\"until\":\"u\",\"more\":false}");

	// Every page until more is false: one call each, the cursor of the page before.
	{
		FRig Rig;
		Rig.Answers({A(200, P1), A(200, P2), A(200, P3)});
		FSvErasedPlayersQuery Q;
		Q.Since = TEXT("2026-12-15T00:00:00Z");
		TArray<FString> Seen;
		TSvFuture<FSvVoid> F = Rig.Make().PlayerData().ErasedPlayerPages(Q, [&Seen](const FSvErasedPlayersPage& Page) { Seen.Add(Page.Players[0].Id); return true; });
		TestTrue(TEXT("completed ok"), Result(*this, F).IsOk());
		TestEqual(TEXT("pages in order"), FString::Join(Seen, TEXT(",")), FString(TEXT("a,b,c")));
		TestEqual(TEXT("one call per page"), Rig.Sent(), 3);
		TestEqual(TEXT("first by since"), Rig.Transport->Requests[0].Url, FString(GBase) + TEXT("/studio-data/erased-players?since=2026-12-15T00%3A00%3A00Z"));
		TestEqual(TEXT("then by cursor"), Rig.Transport->Requests[1].Url, FString(GBase) + TEXT("/studio-data/erased-players?cursor=c1"));
		TestEqual(TEXT("then the next"), Rig.Transport->Requests[2].Url, FString(GBase) + TEXT("/studio-data/erased-players?cursor=c2"));
	}
	// OnPage returns false: stops there, ok, nothing more is read.
	{
		FRig Rig;
		Rig.Answers({A(200, P1), A(200, P2), A(200, P3)});
		int32 Calls = 0;
		TSvFuture<FSvVoid> F = Rig.Make().PlayerData().ErasedPlayerPages(FSvErasedPlayersQuery(), [&Calls](const FSvErasedPlayersPage&) { return ++Calls < 2; });
		TestTrue(TEXT("completed ok"), Result(*this, F).IsOk());
		TestEqual(TEXT("two pages were handed over"), Calls, 2);
		TestEqual(TEXT("two calls"), Rig.Sent(), 2);
	}
	// A single page with more false: one call.
	{
		FRig Rig;
		Rig.Answer(200, P3);
		TSvFuture<FSvVoid> F = Rig.Make().PlayerData().ErasedPlayerPages(FSvErasedPlayersQuery(), [](const FSvErasedPlayersPage&) { return true; });
		TestTrue(TEXT("ok"), Result(*this, F).IsOk());
		TestEqual(TEXT("one call"), Rig.Sent(), 1);
	}
	// A failing page fails the future with its error; the earlier page was handed over, no later one is read.
	{
		FRig Rig;
		Rig.Answers({A(200, P1), A(400, GBadRequest), A(200, P3)});
		int32 Calls = 0;
		TSvFuture<FSvVoid> F = Rig.Make().PlayerData().ErasedPlayerPages(FSvErasedPlayersQuery(), [&Calls](const FSvErasedPlayersPage&) { ++Calls; return true; });
		const TSvResult<FSvVoid> R = Result(*this, F);
		TestTrue(TEXT("fails"), R.IsError() && R.GetError().Status == 400);
		TestEqual(TEXT("op named"), R.GetError().OperationId, FString(TEXT("studioData.listErasedPlayers")));
		TestEqual(TEXT("one page handed over"), Calls, 1);
		TestEqual(TEXT("two calls"), Rig.Sent(), 2);
	}
	// More with no new cursor: the page is handed over, then invalid_response (never a quiet end).
	{
		FRig Rig;
		Rig.Answers({A(200, TEXT("{\"players\":[{\"id\":\"a\"}],\"next\":\"\",\"more\":true}")), A(200, P3)});
		int32 Calls = 0;
		TSvFuture<FSvVoid> F = Rig.Make().PlayerData().ErasedPlayerPages(FSvErasedPlayersQuery(), [&Calls](const FSvErasedPlayersPage&) { ++Calls; return true; });
		const TSvResult<FSvVoid> R = Result(*this, F);
		TestTrue(TEXT("invalid_response"), R.IsError() && R.GetError().Is(SvErrorCodes::InvalidResponse));
		TestEqual(TEXT("the page was handed over"), Calls, 1);
		TestEqual(TEXT("one call"), Rig.Sent(), 1);
	}
	// Cancel from OnPage: the next page is not read, the future is aborted.
	{
		FRig Rig;
		Rig.Answers({A(200, P1), A(200, P2)});
		FSvRequestOptions Options;
		Options.Cancel = MakeShared<FSvCancelHandle>();
		const TSharedPtr<FSvCancelHandle> Cancel = Options.Cancel;
		TSvFuture<FSvVoid> F = Rig.Make().PlayerData().ErasedPlayerPages(FSvErasedPlayersQuery(), [Cancel](const FSvErasedPlayersPage&) { Cancel->Cancel(); return true; }, Options);
		const TSvResult<FSvVoid> R = Result(*this, F);
		TestTrue(TEXT("aborted"), R.IsError() && R.GetError().Is(SvErrorCodes::Aborted));
		TestEqual(TEXT("one call"), Rig.Sent(), 1);
	}
	// Cancelled before the first call: aborted, nothing sent.
	{
		FRig Rig;
		Rig.Answer(200, P3);
		FSvRequestOptions Options;
		Options.Cancel = MakeShared<FSvCancelHandle>();
		Options.Cancel->Cancel();
		TSvFuture<FSvVoid> F = Rig.Make().PlayerData().ErasedPlayerPages(FSvErasedPlayersQuery(), [](const FSvErasedPlayersPage&) { return true; }, Options);
		const TSvResult<FSvVoid> R = Result(*this, F);
		TestTrue(TEXT("aborted"), R.IsError() && R.GetError().Is(SvErrorCodes::Aborted));
		TestEqual(TEXT("nothing sent"), Rig.Sent(), 0);
	}
	// Cancel while a page is in flight: aborted by the sender.
	{
		FRig Rig;
		Rig.bInstant = false; // the timeout timer must not fire at once
		Rig.Transport->bDeferred = true;
		Rig.Answer(200, P1);
		FSvRequestOptions Options;
		Options.Cancel = MakeShared<FSvCancelHandle>();
		TSvFuture<FSvVoid> F = Rig.Make().PlayerData().ErasedPlayerPages(FSvErasedPlayersQuery(), [](const FSvErasedPlayersPage&) { return true; }, Options);
		TestFalse(TEXT("pending"), F.IsReady());
		Options.Cancel->Cancel();
		const TSvResult<FSvVoid> R = Result(*this, F);
		TestTrue(TEXT("aborted"), R.IsError() && R.GetError().Is(SvErrorCodes::Aborted));
	}
	// The client goes away mid-walk: client_shutdown, once.
	{
		FRig Rig;
		Rig.bInstant = false; // the timeout timer must not fire at once
		Rig.Transport->bDeferred = true;
		Rig.Answer(200, P1);
		TSvFuture<FSvVoid> F = Rig.Make().PlayerData().ErasedPlayerPages(FSvErasedPlayersQuery(), [](const FSvErasedPlayersPage&) { return true; });
		Rig.Client.Reset();
		const TSvResult<FSvVoid> R = Result(*this, F);
		TestTrue(TEXT("shutdown"), R.IsError() && R.GetError().Is(SvErrorCodes::Shutdown));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataInt64Test, "SplatterVault.Server.Unit.StudioData.Int64AndNullRoundTrip", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataInt64Test::RunTest(const FString& Parameters)
{
	// Reads: versions and sizes above 2^31, a value holding an int above 2^53 and a null, exact; keys that differ in case.
	{
		FSvStudioPlayerDataAnswer A;
		const FString Text = TEXT("{\"data\":{\"player\":{\"Score\":{\"value\":{\"big\":9007199254740993,\"n\":null,\"s\":\"\\u00e9\"},\"version\":4294967296123,\"sizeBytes\":5000000000,\"updatedAt\":null,\"updatedBy\":\"studio\"},")
			TEXT("\"score\":{\"value\":null,\"version\":\"4294967296124\",\"sizeBytes\":1}}}}");
		TestTrue(TEXT("reads"), SvServerJson::ReadText(Text, A));
		TestEqual(TEXT("two keys"), A.Data.Player.Num(), 2);
		TestEqual(TEXT("version above 2^31"), A.Data.Player[0].Version, (int64)4294967296123LL);
		TestEqual(TEXT("size above 2^31"), A.Data.Player[0].SizeBytes, (int64)5000000000LL);
		TestEqual(TEXT("the value is kept exactly"), A.Data.Player[0].ValueJson, FString(TEXT("{\"big\":9007199254740993,\"n\":null,\"s\":\"\\u00e9\"}")));
		TestTrue(TEXT("null updatedAt"), A.Data.Player[0].UpdatedAt.IsEmpty());
		TestTrue(TEXT("a null value is empty"), A.Data.Player[1].ValueJson.IsEmpty());
		TestEqual(TEXT("a string version reads"), A.Data.Player[1].Version, (int64)4294967296124LL);
		TestFalse(TEXT("an array store fails"), SvServerJson::ReadText(TEXT("{\"data\":{\"player\":[]}}"), A));
		TestFalse(TEXT("an object version fails"), SvServerJson::ReadText(TEXT("{\"data\":{\"player\":{\"k\":{\"version\":{}}}}}"), A));
		FSvStudioDataOpResults Res;
		TestTrue(TEXT("results read"), SvServerJson::ReadText(TEXT("{\"results\":[{\"store\":\"player\",\"key\":\"a\",\"version\":null},{\"store\":\"player\",\"key\":\"b\",\"version\":4294967296125,\"value\":12345678901234567}]}"), Res));
		TestFalse(TEXT("null version"), Res.Results[0].HasVersion);
		TestTrue(TEXT("big version"), Res.Results[1].HasVersion && Res.Results[1].Version == 4294967296125LL);
		TestEqual(TEXT("inc value exact"), Res.Results[1].ValueJson, FString(TEXT("12345678901234567")));
	}
	// Writes: ifVersion above 2^31 and 0 are sent as integers; an unset ifVersion is left out; a null value is sent as null.
	{
		FRig Rig;
		Rig.Answer(200, GResults);
		FSplatterVaultServerClient& Sv = Rig.Make();
		TArray<FSvStudioDataOp> Ops;
		Ops.Add(FSvStudioDataOp::Set(TEXT("player"), TEXT("Score"), TEXT("{\"big\":9007199254740993,\"n\":null}")).WithIfVersion(4294967296123LL));
		Ops.Add(FSvStudioDataOp::Set(TEXT("player"), TEXT("score"), TEXT("null")).WithIfVersion(0));
		Ops.Add(FSvStudioDataOp::Delete(TEXT("player"), TEXT("z")));
		FSvStudioDataOp Inc = FSvStudioDataOp::Inc(TEXT("player"), TEXT("n"), 5000000000LL);
		Inc.HasMin = true;
		Inc.Min = -5000000000LL;
		Ops.Add(Inc);
		TSvFuture<FSvStudioDataOpResults> F = Sv.PlayerData().Update(7, TEXT("p1"), Ops);
		Result(*this, F);
		ExpectRequest(*this, Rig.Last(), TEXT("PATCH"), GGame + TEXT("/players/p1/data"),
			TEXT("{\"ops\":[{\"op\":\"set\",\"store\":\"player\",\"key\":\"Score\",\"value\":{\"big\":9007199254740993,\"n\":null},\"ifVersion\":4294967296123},")
			TEXT("{\"op\":\"set\",\"store\":\"player\",\"key\":\"score\",\"value\":null,\"ifVersion\":0},")
			TEXT("{\"op\":\"delete\",\"store\":\"player\",\"key\":\"z\"},")
			TEXT("{\"op\":\"inc\",\"store\":\"player\",\"key\":\"n\",\"by\":5000000000,\"min\":-5000000000}]}"));
		// A game id above 2^31 is one path segment of digits.
		Rig.Answer(204, TEXT(""));
		TSvFuture<FSvVoid> G = Sv.PlayerData().Clear(4294967296LL, TEXT("p1"));
		Result(*this, G);
		ExpectRequest(*this, Rig.Last(), TEXT("DELETE"), TEXT("/studio-data/games/4294967296/players/p1/data"), TEXT(""));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataFiltersTest, "SplatterVault.Server.Unit.StudioData.EmptyFiltersRefused", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataFiltersTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{}"));
	FSvServerPlayerData& D = Rig.Make().PlayerData();
	auto Refused = [this](const TCHAR* What, const FSvError& E, const TCHAR* Fragment)
	{
		TestTrue(FString(What) + TEXT(": invalid_argument"), IsInvalidArgument(E));
		TestTrue(FString(What) + TEXT(": says ") + Fragment, E.Message.Contains(Fragment));
	};
	const int32 Before = Rig.Sent();
	const TCHAR* Unity = TEXT("must not be empty: leave it out to read every one, or name at least one.");

	// Flag set + empty list: refused, with Unity's message, on every read.
	FSvStudioDataReadQuery EmptyStores;
	EmptyStores.HasStores = true;
	FSvStudioDataReadQuery EmptyKeys;
	EmptyKeys.HasKeys = true;
	TSvFuture<FSvStudioPlayerDataAnswer> A = D.Get(7, TEXT("p1"), EmptyStores);
	Refused(TEXT("get, empty stores"), Result(*this, A).GetError(), Unity);
	TSvFuture<FSvStudioPlayerDataAnswer> B = D.Get(7, TEXT("p1"), EmptyKeys);
	Refused(TEXT("get, empty keys"), Result(*this, B).GetError(), Unity);
	TSvFuture<FSvStudioGameDataAnswer> C = D.GetGameData(7, EmptyStores);
	Refused(TEXT("game data, empty stores"), Result(*this, C).GetError(), Unity);
	FSvPlayersDataRequest M1;
	M1.Players = {TEXT("p1")};
	M1.HasStores = true;
	TSvFuture<FSvPlayersDataAnswer> E = D.GetMany(7, M1);
	Refused(TEXT("get-many, empty stores"), Result(*this, E).GetError(), Unity);
	FSvPlayersDataRequest M2;
	M2.Players = {TEXT("p1")};
	M2.HasKeys = true;
	TSvFuture<FSvPlayersDataAnswer> F = D.GetMany(7, M2);
	Refused(TEXT("get-many, empty keys"), Result(*this, F).GetError(), Unity);
	TestEqual(TEXT("nothing sent by any refusal"), Rig.Sent(), Before);

	// A list without its flag still filters (never an unfiltered read, never a refusal).
	FSvStudioDataReadQuery Unflagged;
	Unflagged.Stores = {TEXT("player")};
	TSvFuture<FSvStudioPlayerDataAnswer> G = D.Get(7, TEXT("p1"), Unflagged);
	Result(*this, G);
	TestEqual(TEXT("stores filter sent without HasStores"), Rig.Last().Url, FString(GBase) + GGame + TEXT("/players/p1/data?stores=player"));
	FSvPlayersDataRequest Forgot;
	Forgot.Players = {TEXT("p1")};
	Forgot.Keys = {TEXT("k")};
	TSvFuture<FSvPlayersDataAnswer> Gm = D.GetMany(7, Forgot);
	Result(*this, Gm);
	TestEqual(TEXT("keys filter sent without HasKeys"), Rig.Last().Body, FString(TEXT("{\"players\":[\"p1\"],\"keys\":[\"k\"]}")));
	// Flag unset, list empty: no filter at all.
	TSvFuture<FSvStudioPlayerDataAnswer> H = D.Get(7, TEXT("p1"));
	Result(*this, H);
	TestEqual(TEXT("no query"), Rig.Last().Url, FString(GBase) + GGame + TEXT("/players/p1/data"));
	FSvPlayersDataRequest Bare;
	Bare.Players = {TEXT("p1")};
	TSvFuture<FSvPlayersDataAnswer> I = D.GetMany(7, Bare);
	Result(*this, I);
	TestEqual(TEXT("no filter body"), Rig.Last().Body, FString(TEXT("{\"players\":[\"p1\"]}")));
	// Flag set + a name: sent.
	FSvStudioDataReadQuery One;
	One.HasKeys = true;
	One.Keys = {TEXT("k")};
	TSvFuture<FSvStudioPlayerDataAnswer> J = D.Get(7, TEXT("p1"), One);
	Result(*this, J);
	TestEqual(TEXT("keys sent"), Rig.Last().Url, FString(GBase) + GGame + TEXT("/players/p1/data?keys=k"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioDataOpShapeTest, "SplatterVault.Server.Unit.StudioData.OpShapeRefused", SV_SERVER_TEST_FLAGS)
bool FSvStudioDataOpShapeTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{}"));
	FSvServerPlayerData& D = Rig.Make().PlayerData();
	const int32 Before = Rig.Sent();
	auto Bad = [this](const TCHAR* What, const FSvError& E, const TCHAR* Fragment)
	{
		TestTrue(FString(What) + TEXT(": invalid_argument"), IsInvalidArgument(E));
		TestTrue(FString(What) + TEXT(": says ") + Fragment, E.Message.Contains(Fragment));
	};
	// inc without By.
	FSvStudioDataOp Inc = FSvStudioDataOp::Inc(TEXT("player"), TEXT("n"), 1);
	Inc.HasBy = false;
	TSvFuture<FSvStudioDataOpResults> A = D.Update(7, TEXT("p1"), {Inc});
	Bad(TEXT("inc without By"), Result(*this, A).GetError(), TEXT("needs By"));
	// Op names are lowercase only.
	for (const TCHAR* Name : {TEXT("SET"), TEXT("Set"), TEXT("Delete"), TEXT("INC"), TEXT("bogus")})
	{
		FSvStudioDataOp Op = FSvStudioDataOp::Set(TEXT("player"), TEXT("k"), TEXT("1"));
		Op.Op = Name;
		TSvFuture<FSvStudioDataOpResults> B = D.Update(7, TEXT("p1"), {Op});
		Bad(Name, Result(*this, B).GetError(), TEXT("lowercase"));
	}
	FSvStudioGameDataOp Game = FSvStudioGameDataOp::Set(TEXT("public"), TEXT("k"), TEXT("1"));
	Game.Op = TEXT("SET");
	TSvFuture<FSvStudioDataOpResults> C = D.UpdateGameData(7, {Game});
	Bad(TEXT("game SET"), Result(*this, C).GetError(), TEXT("lowercase"));
	Game.Op = TEXT("inc");
	TSvFuture<FSvStudioDataOpResults> E = D.UpdateGameData(7, {Game});
	Bad(TEXT("game inc"), Result(*this, E).GetError(), TEXT("set or delete"));
	// Import data must be an object.
	for (const TCHAR* Data : {TEXT("[1]"), TEXT("\"s\""), TEXT("5"), TEXT("null")})
	{
		FSvDataImportRequest Imp;
		FSvDataImportRow Row;
		Row.Type = TEXT("gameData");
		Row.Store = TEXT("public");
		Row.DataJson = Data;
		Imp.Rows = {Row};
		TSvFuture<FSvDataImportReport> F = D.Import(7, Imp);
		Bad(Data, Result(*this, F).GetError(), TEXT("JSON object"));
	}
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Before);
	// A valid inc with By and lowercase names still goes out.
	TSvFuture<FSvStudioDataOpResults> G = D.Update(7, TEXT("p1"), {FSvStudioDataOp::Inc(TEXT("player"), TEXT("n"), 1)});
	Result(*this, G);
	TestEqual(TEXT("valid inc sent"), Rig.Sent(), Before + 1);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
#endif // SV_SERVER_ENGINE_SUPPORTED
