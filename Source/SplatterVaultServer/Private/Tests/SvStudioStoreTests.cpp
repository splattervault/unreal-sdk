// Copyright (c) SplatterVault. Licensed under the MIT License.

// The keyed client's studio store calls (Store()): one test per operation (method, URL, exact body, key and
// Idempotency-Key headers, answer read, timeout), the idempotency rules through the store calls (one key across
// resends, the key on every error, outcome-unknown writes not resent beyond the sender's rules), player refs as one
// escaped path segment, int64 amounts, and the history pager.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SplatterVaultServerClient.h"
#include "Tests/SvServerTestSupport.h"
#include "SvConstants.h"
#include "SvServerOperations.h"
#include "SvStudioStoreJson.h"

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

	bool IsInvalidArgument(const FSvError& E)
	{
		return E.Is(SvErrorCodes::InvalidArgument);
	}
}

namespace
{
	const FString GStore = TEXT("/store/studio");
	const FString GPlayer = TEXT("/store/studio/players/p1");
	const TCHAR* GTransient = TEXT("{\"error\":\"unavailable\",\"message\":\"try later\"}");
	const TCHAR* GServer500 = TEXT("{\"error\":\"server_error\",\"message\":\"boom\"}");
	const TCHAR* GBadRequest = TEXT("{\"error\":\"bad\",\"message\":\"nope\"}");

	const TCHAR* GTxnAnswer = TEXT("{\"txn\":{\"id\":\"t-1\",\"kind\":\"grant\",\"createdAt\":\"2026-12-16T12:00:00Z\",\"reason\":\"welcome\",\"reverses\":null},")
		TEXT("\"changes\":[{\"currency\":\"GOLD\",\"delta\":50,\"after\":4294967346},{\"sku\":\"sword\",\"instanceId\":\"i-1\",\"delta\":1,\"after\":1}],")
		TEXT("\"balances\":[{\"currency\":\"GOLD\",\"amount\":4294967346}],")
		TEXT("\"items\":[{\"instanceId\":\"i-1\",\"sku\":\"sword\",\"quantity\":1,\"custom\":{\"skin\":\"red\"},\"acquiredAt\":\"2026-12-16T12:00:00Z\"}],")
		TEXT("\"shortfall\":[],\"replayed\":false}");

	const TCHAR* GReportAnswer = TEXT("{\"dryRun\":true,\"counts\":{\"rows\":2,\"created\":1,\"updated\":0,\"unchanged\":0,\"conflict\":0,\"invalid\":1},")
		TEXT("\"results\":[{\"line\":1,\"status\":\"created\",\"sku\":\"sword\"},{\"line\":2,\"status\":\"invalid\",\"currency\":\"GOLD\",\"playerId\":\"p1\",\"message\":\"bad code\"}]}");

	bool IsHex32(const FString& S)
	{
		if (S.Len() != 32) return false;
		for (const TCHAR C : S)
		{
			if (!((C >= '0' && C <= '9') || (C >= 'a' && C <= 'f'))) return false;
		}
		return true;
	}

	/** The URL of request I, or empty when fewer were sent. */
	FString UrlAt(const FRig& Rig, int32 I)
	{
		return Rig.Transport->Requests.IsValidIndex(I) ? Rig.Transport->Requests[I].Url : FString();
	}

	FString Header(const FSvHttpRequest& R, const TCHAR* Name)
	{
		const FString* V = R.Headers.Find(Name);
		return V ? *V : FString();
	}

	FSvStoreGrantRequest GrantOne()
	{
		FSvStoreGrantRequest G;
		G.Lines.Add(FSvStoreGrantLine::CurrencyLine(TEXT("GOLD"), 1));
		return G;
	}

	FSvIdempotentRequestOptions WithKey(const TCHAR* Key)
	{
		FSvIdempotentRequestOptions O;
		O.IdempotencyKey = Key;
		return O;
	}

	/** The sent request carried exactly this Idempotency-Key (Expected empty: a 32-hex key the SDK made). */
	void ExpectKey(FAutomationTestBase& Test, const FSvHttpRequest& R, const FString& Expected)
	{
		const FString Key = Header(R, TEXT("Idempotency-Key"));
		if (Expected.IsEmpty()) Test.TestTrue(TEXT("a made 32-hex Idempotency-Key"), IsHex32(Key));
		else Test.TestEqual(TEXT("the caller's Idempotency-Key"), Key, Expected);
	}

	void ExpectNoIdempotencyKey(FAutomationTestBase& Test, const FSvHttpRequest& R)
	{
		Test.TestTrue(TEXT("no Idempotency-Key"), R.Headers.Find(TEXT("Idempotency-Key")) == nullptr);
	}
}

// ─── The eleven operations ──────────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStoreGetCatalogTest, "SplatterVault.Server.Unit.StudioStore.GetCatalog", SV_SERVER_TEST_FLAGS)
bool FSvStudioStoreGetCatalogTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"settings\":{\"enabled\":true,\"playerPurchases\":true,\"playerConsume\":false,\"updatedAt\":null},")
		TEXT("\"currencies\":[{\"code\":\"GOLD\",\"name\":\"Gold\",\"cap\":5000000000,\"status\":\"active\",\"updatedAt\":\"u1\"},{\"code\":\"GEM\",\"name\":\"Gem\",\"cap\":null,\"status\":\"archived\",\"updatedAt\":\"u2\"}],")
		TEXT("\"items\":[{\"sku\":\"sword\",\"name\":\"Sword\",\"kind\":\"item\",\"stackable\":false,\"maxOwned\":null,\"playerPurchasable\":true,\"playerConsumable\":false,")
		TEXT("\"prices\":[{\"currency\":\"GOLD\",\"amount\":4294967296}],\"contents\":[],\"tags\":[\"melee\",\"starter\"],\"custom\":{\"dmg\":9007199254740993},\"status\":\"active\",\"updatedAt\":\"u3\"},")
		TEXT("{\"sku\":\"pack\",\"name\":\"Pack\",\"kind\":\"bundle\",\"stackable\":true,\"maxOwned\":3,\"playerPurchasable\":false,\"playerConsumable\":true,")
		TEXT("\"prices\":[],\"contents\":[{\"sku\":\"sword\",\"quantity\":1},{\"currency\":\"GOLD\",\"quantity\":100}],\"tags\":[],\"custom\":null,\"importRefs\":{\"playfab\":\"x\"},\"status\":\"active\",\"updatedAt\":\"u4\"}]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();
	TSvFuture<FSvStudioStoreCatalog> F = Sv.Store().GetCatalog();
	const TSvResult<FSvStudioStoreCatalog> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), GStore + TEXT("/catalog"), TEXT(""));
	ExpectNoIdempotencyKey(*this, Rig.Last());
	TestEqual(TEXT("default timeout"), Rig.Last().TimeoutSeconds, 30.0);
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	const FSvStudioStoreCatalog& C = R.GetValue();
	TestTrue(TEXT("enabled"), C.Settings.Enabled);
	TestTrue(TEXT("playerPurchases"), C.Settings.PlayerPurchases);
	TestFalse(TEXT("playerConsume"), C.Settings.PlayerConsume);
	TestTrue(TEXT("null updatedAt"), C.Settings.UpdatedAt.IsEmpty());
	if (!TestEqual(TEXT("two currencies"), C.Currencies.Num(), 2)) return false;
	TestTrue(TEXT("cap above 2^31"), C.Currencies[0].HasCap && C.Currencies[0].Cap == 5000000000LL);
	TestFalse(TEXT("null cap"), C.Currencies[1].HasCap);
	TestEqual(TEXT("status"), C.Currencies[1].Status, FString(TEXT("archived")));
	if (!TestEqual(TEXT("two items"), C.Items.Num(), 2)) return false;
	TestEqual(TEXT("price above 2^31"), C.Items[0].Prices[0].Amount, (int64)4294967296LL);
	TestEqual(TEXT("tags"), FString::Join(C.Items[0].Tags, TEXT(",")), FString(TEXT("melee,starter")));
	TestEqual(TEXT("custom exact"), C.Items[0].CustomJson, FString(TEXT("{\"dmg\":9007199254740993}")));
	TestFalse(TEXT("no maxOwned"), C.Items[0].HasMaxOwned);
	TestTrue(TEXT("maxOwned"), C.Items[1].HasMaxOwned && C.Items[1].MaxOwned == 3);
	TestEqual(TEXT("bundle"), C.Items[1].Kind, FString(TEXT("bundle")));
	TestEqual(TEXT("contents"), C.Items[1].Contents.Num(), 2);
	TestEqual(TEXT("bundle currency line"), C.Items[1].Contents[1].Currency, FString(TEXT("GOLD")));
	TestEqual(TEXT("bundle quantity"), C.Items[1].Contents[1].Quantity, (int64)100);
	TestTrue(TEXT("null custom"), C.Items[1].CustomJson.IsEmpty());
	TestEqual(TEXT("importRefs"), C.Items[1].ImportRefsJson, FString(TEXT("{\"playfab\":\"x\"}")));
	TestTrue(TEXT("stackable"), C.Items[1].Stackable);
	TestTrue(TEXT("playerConsumable"), C.Items[1].PlayerConsumable);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStoreGetPlayerTest, "SplatterVault.Server.Unit.StudioStore.GetPlayer", SV_SERVER_TEST_FLAGS)
bool FSvStudioStoreGetPlayerTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"player\":{\"id\":\"uuid-1\"},\"balances\":[{\"currency\":\"GOLD\",\"amount\":9007199254740991}],")
		TEXT("\"items\":[{\"instanceId\":\"i-1\",\"sku\":\"potion\",\"quantity\":\"5000000000\",\"custom\":null,\"acquiredAt\":\"a1\"}]}"));
	FSplatterVaultServerClient& Sv = Rig.Make();
	TSvFuture<FSvStudioStoreHoldings> F = Sv.Store().GetPlayer(TEXT("p1"));
	const TSvResult<FSvStudioStoreHoldings> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), GPlayer, TEXT(""));
	ExpectNoIdempotencyKey(*this, Rig.Last());
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("player id"), R.GetValue().Player.Id, FString(TEXT("uuid-1")));
	TestEqual(TEXT("balance 2^53-1 exact"), R.GetValue().Balances[0].Amount, (int64)9007199254740991LL);
	TestEqual(TEXT("currency"), R.GetValue().Balances[0].Currency, FString(TEXT("GOLD")));
	TestEqual(TEXT("string quantity read"), R.GetValue().Items[0].Quantity, (int64)5000000000LL);
	TestTrue(TEXT("null custom"), R.GetValue().Items[0].CustomJson.IsEmpty());
	TestEqual(TEXT("acquiredAt"), R.GetValue().Items[0].AcquiredAt, FString(TEXT("a1")));

	// A ref of another system: one escaped segment.
	TSvFuture<FSvStudioStoreHoldings> G = Sv.Store().GetPlayer(TEXT("steam:76561198000000000"));
	Result(*this, G);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), GStore + TEXT("/players/steam%3A76561198000000000"), TEXT(""));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStoreGetHistoryTest, "SplatterVault.Server.Unit.StudioStore.GetHistory", SV_SERVER_TEST_FLAGS)
bool FSvStudioStoreGetHistoryTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"txns\":[{\"id\":\"t-2\",\"kind\":\"reversal\",\"createdAt\":\"c2\",\"reverses\":\"t-1\",")
		TEXT("\"changes\":[{\"currency\":\"GOLD\",\"delta\":-4294967296,\"after\":0}],\"shortfall\":[{\"sku\":\"sword\",\"missing\":1}],\"actorType\":\"org_key\",\"reason\":\"gift\"}],\"next\":null}"));
	FSplatterVaultServerClient& Sv = Rig.Make();
	FSvStoreHistoryQuery Q;
	Q.Before = TEXT("cursor 1/2");
	TSvFuture<FSvStudioStoreHistoryPage> F = Sv.Store().GetHistory(TEXT("p1"), Q);
	const TSvResult<FSvStudioStoreHistoryPage> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), GPlayer + TEXT("/history?before=cursor%201%2F2"), TEXT(""));
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	const FSvStoreHistoryEntry& E = R.GetValue().Txns[0];
	TestEqual(TEXT("id"), E.Id, FString(TEXT("t-2")));
	TestEqual(TEXT("kind"), E.Kind, FString(TEXT("reversal")));
	TestEqual(TEXT("reverses"), E.Reverses, FString(TEXT("t-1")));
	TestEqual(TEXT("negative delta above 2^31"), E.Changes[0].Delta, (int64)-4294967296LL);
	TestEqual(TEXT("shortfall"), E.Shortfall[0].Missing, (int64)1);
	TestEqual(TEXT("actorType"), E.ActorType, FString(TEXT("org_key")));
	TestEqual(TEXT("reason"), E.Reason, FString(TEXT("gift")));
	TestTrue(TEXT("null next is empty"), R.GetValue().Next.IsEmpty());

	// No before: the newest page, no query.
	TSvFuture<FSvStudioStoreHistoryPage> G = Sv.Store().GetHistory(TEXT("p1"));
	Result(*this, G);
	ExpectRequest(*this, Rig.Last(), TEXT("GET"), GPlayer + TEXT("/history"), TEXT(""));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStoreGrantTest, "SplatterVault.Server.Unit.StudioStore.Grant", SV_SERVER_TEST_FLAGS)
bool FSvStudioStoreGrantTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(201, GTxnAnswer);
	FSplatterVaultServerClient& Sv = Rig.Make();
	FSvStoreGrantRequest G;
	FSvStoreGrantLine Sword = FSvStoreGrantLine::ItemLine(TEXT("sword"), 2);
	Sword.CustomJson = TEXT("{\"skin\":\"red\",\"seed\":9007199254740993}");
	G.Lines.Add(Sword);
	G.Lines.Add(FSvStoreGrantLine::CurrencyLine(TEXT("GOLD"), 5000000000LL));
	G.Reason = TEXT("welcome");
	TSvFuture<FSvStudioStoreTxnResult> F = Sv.Store().Grant(TEXT("p1"), G, WithKey(TEXT("grant-key-1")));
	const TSvResult<FSvStudioStoreTxnResult> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), GPlayer + TEXT("/grants"),
		TEXT("{\"lines\":[{\"sku\":\"sword\",\"quantity\":2,\"custom\":{\"skin\":\"red\",\"seed\":9007199254740993}},{\"currency\":\"GOLD\",\"amount\":5000000000}],\"reason\":\"welcome\"}"));
	ExpectKey(*this, Rig.Last(), TEXT("grant-key-1"));
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	const FSvStudioStoreTxnResult& T = R.GetValue();
	TestEqual(TEXT("txn id"), T.Txn.Id, FString(TEXT("t-1")));
	TestEqual(TEXT("txn kind"), T.Txn.Kind, FString(TEXT("grant")));
	TestEqual(TEXT("txn reason"), T.Txn.Reason, FString(TEXT("welcome")));
	TestTrue(TEXT("null reverses"), T.Txn.Reverses.IsEmpty());
	TestEqual(TEXT("after above 2^31"), T.Changes[0].After, (int64)4294967346LL);
	TestEqual(TEXT("instance"), T.Changes[1].InstanceId, FString(TEXT("i-1")));
	TestEqual(TEXT("balance"), T.Balances[0].Amount, (int64)4294967346LL);
	TestEqual(TEXT("item custom"), T.Items[0].CustomJson, FString(TEXT("{\"skin\":\"red\"}")));
	TestEqual(TEXT("no shortfall"), T.Shortfall.Num(), 0);
	TestFalse(TEXT("not replayed"), T.Replayed);

	// No key given: the SDK makes one (32 hex).
	TSvFuture<FSvStudioStoreTxnResult> M = Sv.Store().Grant(TEXT("p1"), GrantOne());
	Result(*this, M);
	ExpectKey(*this, Rig.Last(), FString());

	// A line's custom must be one JSON object: nothing sent otherwise.
	const int32 Before = Rig.Sent();
	FSvStoreGrantRequest Bad;
	FSvStoreGrantLine Line = FSvStoreGrantLine::ItemLine(TEXT("sword"), 1);
	Line.CustomJson = TEXT("[1]");
	Bad.Lines.Add(Line);
	TSvFuture<FSvStudioStoreTxnResult> B = Sv.Store().Grant(TEXT("p1"), Bad);
	const TSvResult<FSvStudioStoreTxnResult> BR = Result(*this, B);
	TestTrue(TEXT("refused"), BR.IsError() && IsInvalidArgument(BR.GetError()));
	Bad.Lines[0].CustomJson = TEXT("{\"a\":");
	TSvFuture<FSvStudioStoreTxnResult> B2 = Sv.Store().Grant(TEXT("p1"), Bad);
	TestTrue(TEXT("broken JSON refused"), Result(*this, B2).IsError());
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStoreConsumeTest, "SplatterVault.Server.Unit.StudioStore.Consume", SV_SERVER_TEST_FLAGS)
bool FSvStudioStoreConsumeTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(201, GTxnAnswer);
	FSplatterVaultServerClient& Sv = Rig.Make();
	FSvStoreStudioConsumeRequest C;
	FSvStoreConsumeLine BySku;
	BySku.Sku = TEXT("potion");
	BySku.HasQuantity = true;
	BySku.Quantity = 3;
	FSvStoreConsumeLine ByInstance;
	ByInstance.InstanceId = TEXT("i-1");
	FSvStoreConsumeLine Coins;
	Coins.Currency = TEXT("GOLD");
	Coins.HasAmount = true;
	Coins.Amount = 4294967296LL;
	C.Lines = {BySku, ByInstance, Coins};
	TSvFuture<FSvStudioStoreTxnResult> F = Sv.Store().Consume(TEXT("p1"), C, WithKey(TEXT("consume-1")));
	TestTrue(TEXT("answered"), Result(*this, F).IsOk());
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), GPlayer + TEXT("/consume"),
		TEXT("{\"lines\":[{\"sku\":\"potion\",\"quantity\":3},{\"instanceId\":\"i-1\"},{\"currency\":\"GOLD\",\"amount\":4294967296}]}"));
	ExpectKey(*this, Rig.Last(), TEXT("consume-1"));
	TSvFuture<FSvStudioStoreTxnResult> M = Sv.Store().Consume(TEXT("p1"), C);
	Result(*this, M);
	ExpectKey(*this, Rig.Last(), FString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStorePurchaseTest, "SplatterVault.Server.Unit.StudioStore.Purchase", SV_SERVER_TEST_FLAGS)
bool FSvStudioStorePurchaseTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(201, GTxnAnswer);
	FSplatterVaultServerClient& Sv = Rig.Make();
	FSvStoreStudioPurchaseRequest P;
	P.Sku = TEXT("sword");
	P.Currency = TEXT("GOLD");
	P.HasQuantity = true;
	P.Quantity = 2;
	P.HasExpectedPrice = true;
	P.ExpectedPrice = 4294967296LL;
	P.Reason = TEXT("shop");
	TSvFuture<FSvStudioStoreTxnResult> F = Sv.Store().Purchase(TEXT("p1"), P, WithKey(TEXT("buy-1")));
	TestTrue(TEXT("answered"), Result(*this, F).IsOk());
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), GPlayer + TEXT("/purchases"),
		TEXT("{\"sku\":\"sword\",\"currency\":\"GOLD\",\"quantity\":2,\"expectedPrice\":4294967296,\"reason\":\"shop\"}"));
	ExpectKey(*this, Rig.Last(), TEXT("buy-1"));

	// Unset quantity / expectedPrice are left out; an expected price of 0 is sent.
	FSvStoreStudioPurchaseRequest Free;
	Free.Sku = TEXT("a");
	Free.Currency = TEXT("GOLD");
	Free.HasExpectedPrice = true;
	TSvFuture<FSvStudioStoreTxnResult> G = Sv.Store().Purchase(TEXT("p1"), Free);
	Result(*this, G);
	TestEqual(TEXT("body"), Rig.Last().Body, FString(TEXT("{\"sku\":\"a\",\"currency\":\"GOLD\",\"expectedPrice\":0}")));
	ExpectKey(*this, Rig.Last(), FString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStoreUpdateItemTest, "SplatterVault.Server.Unit.StudioStore.UpdateItem", SV_SERVER_TEST_FLAGS)
bool FSvStudioStoreUpdateItemTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, GTxnAnswer);
	FSplatterVaultServerClient& Sv = Rig.Make();
	FSvStoreItemUpdateRequest U;
	U.CustomJson = TEXT("{\"skin\":\"blue\"}");
	TSvFuture<FSvStudioStoreTxnResult> F = Sv.Store().UpdateItem(TEXT("p1"), TEXT("i-1"), U, WithKey(TEXT("upd-1")));
	TestTrue(TEXT("answered"), Result(*this, F).IsOk());
	ExpectRequest(*this, Rig.Last(), TEXT("PATCH"), GPlayer + TEXT("/items/i-1"), TEXT("{\"custom\":{\"skin\":\"blue\"}}"));
	ExpectKey(*this, Rig.Last(), TEXT("upd-1"));

	// ClearCustom sends JSON null (never left out); the instance id is one escaped segment.
	FSvStoreItemUpdateRequest Clear;
	Clear.ClearCustom = true;
	TSvFuture<FSvStudioStoreTxnResult> G = Sv.Store().UpdateItem(TEXT("p1"), TEXT("a/b?c#d%e"), Clear);
	Result(*this, G);
	ExpectRequest(*this, Rig.Last(), TEXT("PATCH"), GPlayer + TEXT("/items/a%2Fb%3Fc%23d%25e"), TEXT("{\"custom\":null}"));
	ExpectKey(*this, Rig.Last(), FString());

	// Refused before sending: neither, both, not an object, a dot instance id.
	const int32 Before = Rig.Sent();
	FSvStoreItemUpdateRequest Neither;
	TSvFuture<FSvStudioStoreTxnResult> N = Sv.Store().UpdateItem(TEXT("p1"), TEXT("i-1"), Neither);
	const TSvResult<FSvStudioStoreTxnResult> NR = Result(*this, N);
	TestTrue(TEXT("neither refused"), NR.IsError() && IsInvalidArgument(NR.GetError()));
	FSvStoreItemUpdateRequest Both;
	Both.CustomJson = TEXT("{}");
	Both.ClearCustom = true;
	TSvFuture<FSvStudioStoreTxnResult> B = Sv.Store().UpdateItem(TEXT("p1"), TEXT("i-1"), Both);
	const TSvResult<FSvStudioStoreTxnResult> BR = Result(*this, B);
	TestTrue(TEXT("both refused"), BR.IsError() && IsInvalidArgument(BR.GetError()));
	TestEqual(TEXT("both: the message"), BR.IsError() ? BR.GetError().Message : FString(), FString(TEXT("Give a CustomJson or ClearCustom, not both.")));
	FSvStoreItemUpdateRequest Scalar;
	Scalar.CustomJson = TEXT("\"x\"");
	TSvFuture<FSvStudioStoreTxnResult> S = Sv.Store().UpdateItem(TEXT("p1"), TEXT("i-1"), Scalar);
	TestTrue(TEXT("scalar refused"), Result(*this, S).IsError());
	TSvFuture<FSvStudioStoreTxnResult> D = Sv.Store().UpdateItem(TEXT("p1"), TEXT(".."), U);
	const TSvResult<FSvStudioStoreTxnResult> DR = Result(*this, D);
	TestTrue(TEXT("dot instance refused"), DR.IsError() && IsInvalidArgument(DR.GetError()));
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStoreReverseTest, "SplatterVault.Server.Unit.StudioStore.Reverse", SV_SERVER_TEST_FLAGS)
bool FSvStudioStoreReverseTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(201, TEXT("{\"txn\":{\"id\":\"t-9\",\"kind\":\"reversal\",\"createdAt\":\"c\",\"reason\":\"fraud\",\"reverses\":\"t-1\"},\"changes\":[],\"balances\":[],\"items\":[],")
		TEXT("\"shortfall\":[{\"currency\":\"GOLD\",\"missing\":5000000000}],\"replayed\":true}"));
	FSplatterVaultServerClient& Sv = Rig.Make();
	FSvStoreReversalRequest ByTxn;
	ByTxn.Txn = TEXT("t-1");
	ByTxn.Reason = TEXT("fraud");
	TSvFuture<FSvStudioStoreTxnResult> F = Sv.Store().Reverse(TEXT("p1"), ByTxn, WithKey(TEXT("rev-1")));
	const TSvResult<FSvStudioStoreTxnResult> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), GPlayer + TEXT("/reversals"), TEXT("{\"txn\":\"t-1\",\"reason\":\"fraud\"}"));
	ExpectKey(*this, Rig.Last(), TEXT("rev-1"));
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("reverses"), R.GetValue().Txn.Reverses, FString(TEXT("t-1")));
	TestEqual(TEXT("shortfall above 2^31"), R.GetValue().Shortfall[0].Missing, (int64)5000000000LL);
	TestTrue(TEXT("replayed"), R.GetValue().Replayed);

	FSvStoreReversalRequest ByKey;
	ByKey.OriginalKey = TEXT("grant-key-1");
	TSvFuture<FSvStudioStoreTxnResult> G = Sv.Store().Reverse(TEXT("p1"), ByKey);
	Result(*this, G);
	TestEqual(TEXT("by original key"), Rig.Last().Body, FString(TEXT("{\"originalKey\":\"grant-key-1\"}")));
	ExpectKey(*this, Rig.Last(), FString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStoreSyncMetaTest, "SplatterVault.Server.Unit.StudioStore.SyncMetaPurchases", SV_SERVER_TEST_FLAGS)
bool FSvStudioStoreSyncMetaTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, TEXT("{\"granted\":1,\"alreadyGranted\":2,\"unmapped\":3,\"consumePending\":4}"));
	FSplatterVaultServerClient& Sv = Rig.Make();
	FSvStudioMetaPurchaseSyncRequest M;
	M.GameId = 4294967296LL;
	M.AppId = TEXT("app-1");
	TSvFuture<FSvMetaPurchaseSyncAnswer> F = Sv.Store().SyncMetaPurchases(TEXT("meta:123"), M);
	const TSvResult<FSvMetaPurchaseSyncAnswer> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), GStore + TEXT("/players/meta%3A123/platform-purchases/meta"), TEXT("{\"gameId\":4294967296,\"appId\":\"app-1\"}"));
	ExpectNoIdempotencyKey(*this, Rig.Last());
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestEqual(TEXT("granted"), R.GetValue().Granted, 1);
	TestEqual(TEXT("alreadyGranted"), R.GetValue().AlreadyGranted, 2);
	TestEqual(TEXT("unmapped"), R.GetValue().Unmapped, 3);
	TestEqual(TEXT("consumePending"), R.GetValue().ConsumePending, 4);

	// Never sent again: one send after a 500, whose outcome is unknown.
	FRig Once;
	Once.Answers({A(500, GServer500), A(200, TEXT("{}"))});
	FSvStudioMetaPurchaseSyncRequest One;
	One.GameId = 1;
	TSvFuture<FSvMetaPurchaseSyncAnswer> G = Once.Make().Store().SyncMetaPurchases(TEXT("p1"), One);
	const TSvResult<FSvMetaPurchaseSyncAnswer> GR = Result(*this, G);
	TestEqual(TEXT("one send"), Once.Sent(), 1);
	TestTrue(TEXT("outcome unknown"), GR.IsError() && GR.GetError().OutcomeUnknown);
	TestEqual(TEXT("body without appId"), Once.Last().Body, FString(TEXT("{\"gameId\":1}")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStoreImportCatalogTest, "SplatterVault.Server.Unit.StudioStore.ImportCatalog", SV_SERVER_TEST_FLAGS)
bool FSvStudioStoreImportCatalogTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answers({A(503, GTransient), A(200, GReportAnswer)});
	FSplatterVaultServerClient& Sv = Rig.Make();
	FSvStoreCatalogImportRequest I;
	I.DryRun = true;
	I.Format = TEXT("playfab");
	I.HasOverwrite = true;
	I.Overwrite = true;
	I.CodeMap.Add(FSvStoreCodeMapEntry::Make(TEXT("GD"), TEXT("GOLD")));
	I.Rows = {TEXT("{\"ItemId\":\"sword\",\"Price\":9007199254740993}"), TEXT("{}")};
	TSvFuture<FSvStoreImportReport> F = Sv.Store().ImportCatalog(I);
	const TSvResult<FSvStoreImportReport> R = Result(*this, F);
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), GStore + TEXT("/imports/catalog"),
		TEXT("{\"dryRun\":true,\"format\":\"playfab\",\"overwrite\":true,\"codeMap\":{\"GD\":\"GOLD\"},\"rows\":[{\"ItemId\":\"sword\",\"Price\":9007199254740993},{}]}"));
	ExpectNoIdempotencyKey(*this, Rig.Last());
	TestEqual(TEXT("sent again after a 503"), Rig.Sent(), 2);
	TestEqual(TEXT("import timeout"), Rig.Last().TimeoutSeconds, 120.0);
	if (!TestTrue(TEXT("answered"), R.IsOk())) return false;
	TestTrue(TEXT("dryRun"), R.GetValue().DryRun);
	TestEqual(TEXT("counts rows"), R.GetValue().Counts.Rows, 2);
	TestEqual(TEXT("counts invalid"), R.GetValue().Counts.Invalid, 1);
	TestEqual(TEXT("result sku"), R.GetValue().Results[0].Sku, FString(TEXT("sword")));
	TestEqual(TEXT("result currency"), R.GetValue().Results[1].Currency, FString(TEXT("GOLD")));
	TestEqual(TEXT("result player"), R.GetValue().Results[1].PlayerId, FString(TEXT("p1")));
	TestEqual(TEXT("result message"), R.GetValue().Results[1].Message, FString(TEXT("bad code")));
	TestEqual(TEXT("result line"), R.GetValue().Results[1].Line, 2);

	// dryRun false is sent; an empty codeMap is left out.
	FSvStoreCatalogImportRequest Plain;
	Plain.Format = TEXT("sv");
	Plain.Rows = {TEXT("{}")};
	TSvFuture<FSvStoreImportReport> G = Sv.Store().ImportCatalog(Plain);
	Result(*this, G);
	TestEqual(TEXT("plain body"), Rig.Last().Body, FString(TEXT("{\"dryRun\":false,\"format\":\"sv\",\"rows\":[{}]}")));

	// codeMap ids that differ only by case are two ids: both are sent, in order.
	FSvStoreCatalogImportRequest Cased;
	Cased.Format = TEXT("xsolla");
	Cased.CodeMap = {FSvStoreCodeMapEntry::Make(TEXT("gd"), TEXT("GOLD")), FSvStoreCodeMapEntry::Make(TEXT("GD"), TEXT("GEMS"))};
	Cased.Rows = {TEXT("{}")};
	TSvFuture<FSvStoreImportReport> CF = Sv.Store().ImportCatalog(Cased);
	TestTrue(TEXT("case-distinct ids sent"), Result(*this, CF).IsOk());
	TestEqual(TEXT("both ids survive"), Rig.Last().Body, FString(TEXT("{\"dryRun\":false,\"format\":\"xsolla\",\"codeMap\":{\"gd\":\"GOLD\",\"GD\":\"GEMS\"},\"rows\":[{}]}")));

	// A row that is not one JSON object, or an exact duplicate codeMap id: nothing sent.
	const int32 Before = Rig.Sent();
	Cased.CodeMap.Add(FSvStoreCodeMapEntry::Make(TEXT("gd"), TEXT("GEMS")));
	TSvFuture<FSvStoreImportReport> DF = Sv.Store().ImportCatalog(Cased);
	const TSvResult<FSvStoreImportReport> DR = Result(*this, DF);
	TestTrue(TEXT("duplicate id refused"), DR.IsError() && IsInvalidArgument(DR.GetError()));
	TestEqual(TEXT("names the duplicate"), DR.IsError() ? DR.GetError().Message : FString(), FString(TEXT("codeMap[2] repeats the id of codeMap[0] (each id once)")));
	Plain.Rows = {TEXT("{}"), TEXT("[]")};
	TSvFuture<FSvStoreImportReport> B = Sv.Store().ImportCatalog(Plain);
	const TSvResult<FSvStoreImportReport> BR = Result(*this, B);
	TestTrue(TEXT("refused"), BR.IsError() && IsInvalidArgument(BR.GetError()));
	TestEqual(TEXT("names the row"), BR.IsError() ? BR.GetError().Message : FString(), FString(TEXT("rows[1] must be a JSON object (JSON text)")));
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStoreImportHoldingsTest, "SplatterVault.Server.Unit.StudioStore.ImportHoldings", SV_SERVER_TEST_FLAGS)
bool FSvStudioStoreImportHoldingsTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answers({A(500, GServer500), A(200, GReportAnswer)});
	FSplatterVaultServerClient& Sv = Rig.Make();
	FSvStoreHoldingsImportRequest I;
	I.GameId = 42;
	I.HasCreateMissingPlayers = true;
	I.CreateMissingPlayers = true;
	I.Source = TEXT("playfab");
	I.CodeMap.Add(FSvStoreCodeMapEntry::Make(TEXT("GD"), TEXT("GOLD")));
	I.HasMetaAgreement = true;
	I.MetaAgreement = true;
	FSvStoreHoldingsRow Ann;
	Ann.HasPlayer = true;
	Ann.Player.Provider = TEXT("steam");
	Ann.Player.ProviderId = TEXT("7656");
	Ann.DisplayName = TEXT("Ann");
	Ann.Balances.Add(TEXT("GOLD"), 5000000000LL);
	Ann.Items = {TEXT("{\"sku\":\"sword\",\"quantity\":1}")};
	Ann.PlayfabItems = {TEXT("{\"ItemId\":\"x\"}")};
	FSvStoreHoldingsRow Bob;
	Bob.PlayerId = TEXT("uuid-2");
	I.Rows = {Ann, Bob};
	TSvFuture<FSvStoreImportReport> F = Sv.Store().ImportHoldings(I);
	TestTrue(TEXT("answered"), Result(*this, F).IsOk());
	ExpectRequest(*this, Rig.Last(), TEXT("POST"), GStore + TEXT("/imports/holdings"),
		TEXT("{\"gameId\":42,\"dryRun\":false,\"createMissingPlayers\":true,\"source\":\"playfab\",\"codeMap\":{\"GD\":\"GOLD\"},\"metaAgreement\":true,")
		TEXT("\"rows\":[{\"player\":{\"provider\":\"steam\",\"providerId\":\"7656\"},\"displayName\":\"Ann\",\"balances\":{\"GOLD\":5000000000},")
		TEXT("\"items\":[{\"sku\":\"sword\",\"quantity\":1}],\"playfabItems\":[{\"ItemId\":\"x\"}]},{\"playerId\":\"uuid-2\"}]}"));
	ExpectNoIdempotencyKey(*this, Rig.Last());
	TestEqual(TEXT("sent again after a 500"), Rig.Sent(), 2);
	TestEqual(TEXT("import timeout"), Rig.Last().TimeoutSeconds, 120.0);

	// A ref made with ById is sent as the row's playerId (never "player":{}); case-distinct codeMap ids both survive.
	Rig.Answer(200, GReportAnswer);
	FSvStoreHoldingsImportRequest ById;
	ById.GameId = 1;
	ById.CodeMap = {FSvStoreCodeMapEntry::Make(TEXT("coin"), TEXT("GOLD")), FSvStoreCodeMapEntry::Make(TEXT("Coin"), TEXT("GEMS"))};
	FSvStoreHoldingsRow Ref;
	Ref.HasPlayer = true;
	Ref.Player = FSvStudioPlayerRef::ById(TEXT("uuid-3"));
	ById.Rows = {Ref};
	TSvFuture<FSvStoreImportReport> RF = Sv.Store().ImportHoldings(ById);
	TestTrue(TEXT("by id sent"), Result(*this, RF).IsOk());
	TestEqual(TEXT("ref by id as playerId"), Rig.Last().Body,
		FString(TEXT("{\"gameId\":1,\"dryRun\":false,\"codeMap\":{\"coin\":\"GOLD\",\"Coin\":\"GEMS\"},\"rows\":[{\"playerId\":\"uuid-3\"}]}")));

	// Refused, nothing sent: a ById ref and the row's PlayerId both set; an exact duplicate codeMap id; an item that is not one JSON object.
	const int32 Before = Rig.Sent();
	FSvStoreHoldingsImportRequest Twice = ById;
	Twice.CodeMap.Reset();
	Twice.Rows[0].PlayerId = TEXT("uuid-3");
	TSvFuture<FSvStoreImportReport> TF = Sv.Store().ImportHoldings(Twice);
	const TSvResult<FSvStoreImportReport> TR = Result(*this, TF);
	TestTrue(TEXT("twice refused"), TR.IsError() && IsInvalidArgument(TR.GetError()));
	TestEqual(TEXT("names the row"), TR.IsError() ? TR.GetError().Message : FString(), FString(TEXT("rows[0] names the player twice: give PlayerId or a Player ref, not both")));
	FSvStoreHoldingsImportRequest Dup = ById;
	Dup.CodeMap.Add(FSvStoreCodeMapEntry::Make(TEXT("Coin"), TEXT("GOLD")));
	TSvFuture<FSvStoreImportReport> DF = Sv.Store().ImportHoldings(Dup);
	const TSvResult<FSvStoreImportReport> DR = Result(*this, DF);
	TestTrue(TEXT("duplicate id refused"), DR.IsError() && IsInvalidArgument(DR.GetError()));
	TestEqual(TEXT("names the duplicate"), DR.IsError() ? DR.GetError().Message : FString(), FString(TEXT("codeMap[2] repeats the id of codeMap[1] (each id once)")));
	FSvStoreHoldingsImportRequest Bad;
	Bad.GameId = 1;
	FSvStoreHoldingsRow Row;
	Row.PlayerId = TEXT("p");
	Row.PlayfabItems = {TEXT("7")};
	Bad.Rows = {Row};
	TSvFuture<FSvStoreImportReport> B = Sv.Store().ImportHoldings(Bad);
	const TSvResult<FSvStoreImportReport> BR = Result(*this, B);
	TestTrue(TEXT("refused"), BR.IsError() && IsInvalidArgument(BR.GetError()));
	TestEqual(TEXT("names the item"), BR.IsError() ? BR.GetError().Message : FString(), FString(TEXT("rows[0].playfabItems[0] must be a JSON object (JSON text)")));
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Before);
	return true;
}

// ─── Idempotency, refs, pager ───────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStoreKeyOnErrorTest, "SplatterVault.Server.Unit.StudioStore.IdempotencyKeyReturnedOnError", SV_SERVER_TEST_FLAGS)
bool FSvStudioStoreKeyOnErrorTest::RunTest(const FString& Parameters)
{
	// A made key: one key on every resend (3 sends at most), on the error, and the outcome is unknown after 500s.
	{
		FRig Rig;
		Rig.Answer(500, GServer500);
		TSvFuture<FSvStudioStoreTxnResult> F = Rig.Make().Store().Grant(TEXT("p1"), GrantOne());
		const TSvResult<FSvStudioStoreTxnResult> R = Result(*this, F);
		if (!TestTrue(TEXT("fails"), R.IsError())) return false;
		const FString Key = R.GetError().IdempotencyKey;
		TestTrue(TEXT("the made key is on the error"), IsHex32(Key));
		TestEqual(TEXT("three sends, no more"), Rig.Sent(), 3);
		for (const FSvHttpRequest& Q : Rig.Transport->Requests) TestEqual(TEXT("one key on every send"), Header(Q, TEXT("Idempotency-Key")), Key);
		TestTrue(TEXT("outcome unknown"), R.GetError().OutcomeUnknown);
		TestEqual(TEXT("attempts"), R.GetError().Attempts, 3);
		TestEqual(TEXT("op named"), R.GetError().OperationId, FString(TEXT("store.studio.grant")));

		// Sending again with that key reaches the API with the same key (the studio's retry).
		Rig.Answer(200, TEXT("{\"txn\":{\"id\":\"t-1\"},\"replayed\":true}"));
		FSvIdempotentRequestOptions Again;
		Again.IdempotencyKey = Key;
		TSvFuture<FSvStudioStoreTxnResult> G = Rig.Client->Store().Grant(TEXT("p1"), GrantOne(), Again);
		const TSvResult<FSvStudioStoreTxnResult> GR = Result(*this, G);
		ExpectKey(*this, Rig.Last(), Key);
		TestTrue(TEXT("the replay"), GR.IsOk() && GR.GetValue().Replayed);
	}
	// No answer at all: resent with the same key, then outcome unknown with the key.
	{
		FRig Rig;
		Rig.Transport->Handler = nullptr; // network failure on every send
		TSvFuture<FSvStudioStoreTxnResult> F = Rig.Make().Store().Consume(TEXT("p1"), FSvStoreStudioConsumeRequest(), WithKey(TEXT("net-1")));
		const TSvResult<FSvStudioStoreTxnResult> R = Result(*this, F);
		TestTrue(TEXT("outcome unknown"), R.IsError() && R.GetError().OutcomeUnknown);
		TestEqual(TEXT("the caller's key on the error"), R.IsError() ? R.GetError().IdempotencyKey : FString(), FString(TEXT("net-1")));
		TestEqual(TEXT("three sends, no more"), Rig.Sent(), 3);
		for (const FSvHttpRequest& Q : Rig.Transport->Requests) TestEqual(TEXT("the caller's key every time"), Header(Q, TEXT("Idempotency-Key")), FString(TEXT("net-1")));
	}
	// A refusal (4xx): one send, the caller's key on the error, the outcome is known (not applied).
	{
		FRig Rig;
		Rig.Answer(409, TEXT("{\"error\":\"insufficient_funds\",\"message\":\"no\"}"));
		FSvStoreStudioPurchaseRequest P;
		P.Sku = TEXT("a");
		P.Currency = TEXT("GOLD");
		TSvFuture<FSvStudioStoreTxnResult> F = Rig.Make().Store().Purchase(TEXT("p1"), P, WithKey(TEXT("mine-9")));
		const TSvResult<FSvStudioStoreTxnResult> R = Result(*this, F);
		if (!TestTrue(TEXT("fails"), R.IsError())) return false;
		TestEqual(TEXT("key"), R.GetError().IdempotencyKey, FString(TEXT("mine-9")));
		TestTrue(TEXT("code"), R.GetError().Is(TEXT("insufficient_funds")));
		TestFalse(TEXT("outcome known"), R.GetError().OutcomeUnknown);
		TestEqual(TEXT("one send"), Rig.Sent(), 1);
	}
	// A made key on a refusal, for UpdateItem and Reverse too.
	{
		FRig Rig;
		Rig.Answer(400, GBadRequest);
		FSplatterVaultServerClient& Sv = Rig.Make();
		FSvStoreItemUpdateRequest U;
		U.ClearCustom = true;
		TSvFuture<FSvStudioStoreTxnResult> F = Sv.Store().UpdateItem(TEXT("p1"), TEXT("i-1"), U);
		const TSvResult<FSvStudioStoreTxnResult> R = Result(*this, F);
		TestTrue(TEXT("update: made key on the error"), R.IsError() && IsHex32(R.GetError().IdempotencyKey) && R.GetError().IdempotencyKey == Header(Rig.Last(), TEXT("Idempotency-Key")));
		FSvStoreReversalRequest Rev;
		Rev.Txn = TEXT("t-1");
		TSvFuture<FSvStudioStoreTxnResult> G = Sv.Store().Reverse(TEXT("p1"), Rev);
		const TSvResult<FSvStudioStoreTxnResult> GR = Result(*this, G);
		TestTrue(TEXT("reverse: made key on the error"), GR.IsError() && IsHex32(GR.GetError().IdempotencyKey) && GR.GetError().IdempotencyKey == Header(Rig.Last(), TEXT("Idempotency-Key")));
		TestTrue(TEXT("a new key per call"), R.IsError() && GR.IsError() && R.GetError().IdempotencyKey != GR.GetError().IdempotencyKey);
	}
	// A resend that meets idempotency_conflict (its own first send still in progress) waits and sends again with the key.
	{
		FRig Rig;
		Rig.Answers({A(500, GServer500), A(409, TEXT("{\"error\":\"idempotency_conflict\",\"message\":\"in progress\"}")), A(201, GTxnAnswer)});
		TSvFuture<FSvStudioStoreTxnResult> F = Rig.Make().Store().Grant(TEXT("p1"), GrantOne(), WithKey(TEXT("k-c")));
		TestTrue(TEXT("succeeds"), Result(*this, F).IsOk());
		TestEqual(TEXT("three sends"), Rig.Sent(), 3);
		for (const FSvHttpRequest& Q : Rig.Transport->Requests) TestEqual(TEXT("same key"), Header(Q, TEXT("Idempotency-Key")), FString(TEXT("k-c")));
	}
	// The in-progress conflict on the last allowed send: outcome unknown, with the key.
	{
		FRig Rig;
		Rig.Answers({A(500, GServer500), A(409, TEXT("{\"error\":\"idempotency_conflict\",\"message\":\"in progress\"}"))});
		TSvFuture<FSvStudioStoreTxnResult> F = Rig.Make().Store().Grant(TEXT("p1"), GrantOne(), WithKey(TEXT("k-d")));
		const TSvResult<FSvStudioStoreTxnResult> R = Result(*this, F);
		TestTrue(TEXT("outcome unknown"), R.IsError() && R.GetError().OutcomeUnknown && R.GetError().IdempotencyKey == TEXT("k-d"));
		TestEqual(TEXT("three sends, no more"), Rig.Sent(), 3);
	}
	// A bad caller key: invalid_argument, nothing sent.
	{
		FRig Rig;
		Rig.Answer(201, GTxnAnswer);
		TSvFuture<FSvStudioStoreTxnResult> F = Rig.Make().Store().Grant(TEXT("p1"), GrantOne(), WithKey(TEXT("bad key with spaces")));
		const TSvResult<FSvStudioStoreTxnResult> R = Result(*this, F);
		TestTrue(TEXT("refused"), R.IsError() && IsInvalidArgument(R.GetError()));
		TestEqual(TEXT("nothing sent"), Rig.Sent(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStorePlayerRefTest, "SplatterVault.Server.Unit.StudioStore.PlayerRefEscapedAndRefused", SV_SERVER_TEST_FLAGS)
bool FSvStudioStorePlayerRefTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	Rig.Answer(200, GTxnAnswer);
	FSplatterVaultServerClient& Sv = Rig.Make();
	{
		TSvFuture<FSvStudioStoreHoldings> F = Sv.Store().GetPlayer(TEXT("xsolla:proj/1:u?x=1#y%z"));
		Result(*this, F);
		ExpectRequest(*this, Rig.Last(), TEXT("GET"), GStore + TEXT("/players/xsolla%3Aproj%2F1%3Au%3Fx%3D1%23y%25z"), TEXT(""));
	}
	{
		TSvFuture<FSvStudioStoreHoldings> F = Sv.Store().GetPlayer(TEXT("../../admin"));
		Result(*this, F);
		ExpectRequest(*this, Rig.Last(), TEXT("GET"), GStore + TEXT("/players/..%2F..%2Fadmin"), TEXT(""));
	}
	{
		TSvFuture<FSvStudioStoreTxnResult> F = Sv.Store().Grant(TEXT("meta:a b/c"), GrantOne());
		Result(*this, F);
		ExpectRequest(*this, Rig.Last(), TEXT("POST"), GStore + TEXT("/players/meta%3Aa%20b%2Fc/grants"), TEXT("{\"lines\":[{\"currency\":\"GOLD\",\"amount\":1}]}"));
	}
	{
		FSvStoreHistoryQuery Q;
		Q.Before = TEXT("c?1");
		TSvFuture<FSvStudioStoreHistoryPage> F = Sv.Store().GetHistory(TEXT("studio:x#1"), Q);
		Result(*this, F);
		ExpectRequest(*this, Rig.Last(), TEXT("GET"), GStore + TEXT("/players/studio%3Ax%231/history?before=c%3F1"), TEXT(""));
	}
	// Empty, "." and "..": invalid_argument, nothing sent, on reads and changes.
	const int32 Before = Rig.Sent();
	for (const TCHAR* Bad : {TEXT(""), TEXT("."), TEXT("..")})
	{
		TSvFuture<FSvStudioStoreHoldings> F = Sv.Store().GetPlayer(Bad);
		const TSvResult<FSvStudioStoreHoldings> R = Result(*this, F);
		TestTrue(TEXT("read refused"), R.IsError() && IsInvalidArgument(R.GetError()));
		TSvFuture<FSvStudioStoreTxnResult> G = Sv.Store().Grant(Bad, GrantOne());
		const TSvResult<FSvStudioStoreTxnResult> GR = Result(*this, G);
		TestTrue(TEXT("change refused"), GR.IsError() && IsInvalidArgument(GR.GetError()));
		TestFalse(TEXT("a refusal before sending is not outcome-unknown"), GR.IsError() && GR.GetError().OutcomeUnknown);
		TSvFuture<FSvMetaPurchaseSyncAnswer> M = Sv.Store().SyncMetaPurchases(Bad, FSvStudioMetaPurchaseSyncRequest());
		TestTrue(TEXT("meta refused"), Result(*this, M).IsError());
	}
	TestEqual(TEXT("nothing sent"), Rig.Sent(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStorePagesTest, "SplatterVault.Server.Unit.StudioStore.HistoryPagesStops", SV_SERVER_TEST_FLAGS)
bool FSvStudioStorePagesTest::RunTest(const FString& Parameters)
{
	const FString P1 = TEXT("{\"txns\":[{\"id\":\"a\"}],\"next\":\"h1\"}");
	const FString P2 = TEXT("{\"txns\":[{\"id\":\"b\"}],\"next\":\"h2\"}");
	const FString P3 = TEXT("{\"txns\":[{\"id\":\"c\"}],\"next\":null}");
	const FString Hist = FString(GBase) + GPlayer + TEXT("/history");
	auto Always = [](const FSvStudioStoreHistoryPage&) { return true; };

	// Every page until one has no next: one call each, from the page before's next.
	{
		FRig Rig;
		Rig.Answers({A(200, P1), A(200, P2), A(200, P3)});
		TArray<FString> Seen;
		TSvFuture<FSvVoid> F = Rig.Make().Store().HistoryPages(TEXT("p1"), FSvStoreHistoryQuery(), [&Seen](const FSvStudioStoreHistoryPage& Page) { Seen.Add(Page.Txns.Num() > 0 ? Page.Txns[0].Id : FString(TEXT("?"))); return true; });
		TestTrue(TEXT("completed ok"), Result(*this, F).IsOk());
		TestEqual(TEXT("pages in order"), FString::Join(Seen, TEXT(",")), FString(TEXT("a,b,c")));
		TestEqual(TEXT("one call per page"), Rig.Sent(), 3);
		TestEqual(TEXT("first: the newest"), UrlAt(Rig, 0), Hist);
		TestEqual(TEXT("then before h1"), UrlAt(Rig, 1), Hist + TEXT("?before=h1"));
		TestEqual(TEXT("then before h2"), UrlAt(Rig, 2), Hist + TEXT("?before=h2"));
	}
	// From a given before; an empty-string next also ends the walk.
	{
		FRig Rig;
		Rig.Answer(200, TEXT("{\"txns\":[],\"next\":\"\"}"));
		FSvStoreHistoryQuery Q;
		Q.Before = TEXT("h0");
		TSvFuture<FSvVoid> F = Rig.Make().Store().HistoryPages(TEXT("p1"), Q, Always);
		TestTrue(TEXT("ok"), Result(*this, F).IsOk());
		TestEqual(TEXT("one call"), Rig.Sent(), 1);
		TestEqual(TEXT("from before"), Rig.Last().Url, Hist + TEXT("?before=h0"));
	}
	// OnPage returns false: stops there, ok, nothing more is read.
	{
		FRig Rig;
		Rig.Answers({A(200, P1), A(200, P2), A(200, P3)});
		int32 Calls = 0;
		TSvFuture<FSvVoid> F = Rig.Make().Store().HistoryPages(TEXT("p1"), FSvStoreHistoryQuery(), [&Calls](const FSvStudioStoreHistoryPage&) { return ++Calls < 2; });
		TestTrue(TEXT("completed ok"), Result(*this, F).IsOk());
		TestEqual(TEXT("two pages handed over"), Calls, 2);
		TestEqual(TEXT("two calls"), Rig.Sent(), 2);
	}
	// A failing page fails the future with its error; no later page is read.
	{
		FRig Rig;
		Rig.Answers({A(200, P1), A(400, GBadRequest), A(200, P3)});
		int32 Calls = 0;
		TSvFuture<FSvVoid> F = Rig.Make().Store().HistoryPages(TEXT("p1"), FSvStoreHistoryQuery(), [&Calls](const FSvStudioStoreHistoryPage&) { ++Calls; return true; });
		const TSvResult<FSvVoid> R = Result(*this, F);
		TestTrue(TEXT("fails"), R.IsError() && R.GetError().Status == 400);
		TestEqual(TEXT("op named"), R.IsError() ? R.GetError().OperationId : FString(), FString(TEXT("store.studio.getPlayerHistory")));
		TestEqual(TEXT("one page handed over"), Calls, 1);
		TestEqual(TEXT("two calls"), Rig.Sent(), 2);
	}
	// A next that repeats the cursor asked with: the page is handed over, then invalid_response (never a quiet end).
	{
		FRig Rig;
		Rig.Answers({A(200, P1), A(200, TEXT("{\"txns\":[{\"id\":\"b\"}],\"next\":\"h1\"}")), A(200, P3)});
		int32 Calls = 0;
		TSvFuture<FSvVoid> F = Rig.Make().Store().HistoryPages(TEXT("p1"), FSvStoreHistoryQuery(), [&Calls](const FSvStudioStoreHistoryPage&) { ++Calls; return true; });
		const TSvResult<FSvVoid> R = Result(*this, F);
		TestTrue(TEXT("invalid_response"), R.IsError() && R.GetError().Is(SvErrorCodes::InvalidResponse));
		TestEqual(TEXT("op named"), R.IsError() ? R.GetError().OperationId : FString(), FString(TEXT("store.studio.getPlayerHistory")));
		TestEqual(TEXT("both pages handed over"), Calls, 2);
		TestEqual(TEXT("two calls"), Rig.Sent(), 2);
	}
	// Repeats the starting before.
	{
		FRig Rig;
		Rig.Answer(200, TEXT("{\"txns\":[],\"next\":\"h0\"}"));
		FSvStoreHistoryQuery Q;
		Q.Before = TEXT("h0");
		TSvFuture<FSvVoid> F = Rig.Make().Store().HistoryPages(TEXT("p1"), Q, Always);
		const TSvResult<FSvVoid> R = Result(*this, F);
		TestTrue(TEXT("invalid_response"), R.IsError() && R.GetError().Is(SvErrorCodes::InvalidResponse));
		TestEqual(TEXT("one call"), Rig.Sent(), 1);
	}
	// OnPage is required; a bad player is refused: nothing sent.
	{
		FRig Rig;
		Rig.Answer(200, P3);
		FSplatterVaultServerClient& Sv = Rig.Make();
		TSvFuture<FSvVoid> F = Sv.Store().HistoryPages(TEXT("p1"), FSvStoreHistoryQuery(), nullptr);
		const TSvResult<FSvVoid> R = Result(*this, F);
		TestTrue(TEXT("no OnPage refused"), R.IsError() && IsInvalidArgument(R.GetError()));
		TSvFuture<FSvVoid> G = Sv.Store().HistoryPages(TEXT(".."), FSvStoreHistoryQuery(), Always);
		const TSvResult<FSvVoid> GR = Result(*this, G);
		TestTrue(TEXT("bad player refused"), GR.IsError() && IsInvalidArgument(GR.GetError()));
		TestEqual(TEXT("nothing sent"), Rig.Sent(), 0);
	}
	// Cancel from OnPage: the next page is not read, the future is aborted.
	{
		FRig Rig;
		Rig.Answers({A(200, P1), A(200, P2)});
		FSvRequestOptions Options;
		Options.Cancel = MakeShared<FSvCancelHandle>();
		const TSharedPtr<FSvCancelHandle> Cancel = Options.Cancel;
		TSvFuture<FSvVoid> F = Rig.Make().Store().HistoryPages(TEXT("p1"), FSvStoreHistoryQuery(), [Cancel](const FSvStudioStoreHistoryPage&) { Cancel->Cancel(); return true; }, Options);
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
		TSvFuture<FSvVoid> F = Rig.Make().Store().HistoryPages(TEXT("p1"), FSvStoreHistoryQuery(), Always, Options);
		const TSvResult<FSvVoid> R = Result(*this, F);
		TestTrue(TEXT("aborted"), R.IsError() && R.GetError().Is(SvErrorCodes::Aborted));
		TestEqual(TEXT("nothing sent"), Rig.Sent(), 0);
	}
	// Cancel while a page is in flight: aborted, once.
	{
		FRig Rig;
		Rig.bInstant = false; // the timeout timer must not fire at once
		Rig.Transport->bDeferred = true;
		Rig.Answer(200, P1);
		FSvRequestOptions Options;
		Options.Cancel = MakeShared<FSvCancelHandle>();
		int32 Calls = 0;
		TSvFuture<FSvVoid> F = Rig.Make().Store().HistoryPages(TEXT("p1"), FSvStoreHistoryQuery(), [&Calls](const FSvStudioStoreHistoryPage&) { ++Calls; return true; }, Options);
		TestFalse(TEXT("pending"), F.IsReady());
		Options.Cancel->Cancel();
		Options.Cancel->Cancel(); // twice: still one completion
		const TSvResult<FSvVoid> R = Result(*this, F);
		TestTrue(TEXT("aborted"), R.IsError() && R.GetError().Is(SvErrorCodes::Aborted));
		Rig.Transport->Pump(); // a late answer changes nothing
		TestEqual(TEXT("no page handed over"), Calls, 0);
	}
	// The client goes away mid-walk: client_shutdown, once; a late answer is dropped.
	{
		FRig Rig;
		Rig.bInstant = false; // the timeout timer must not fire at once
		Rig.Transport->bDeferred = true;
		Rig.Answer(200, P1);
		int32 Calls = 0;
		TSvFuture<FSvVoid> F = Rig.Make().Store().HistoryPages(TEXT("p1"), FSvStoreHistoryQuery(), [&Calls](const FSvStudioStoreHistoryPage&) { ++Calls; return true; });
		TArray<TFunction<void()>> Late = Rig.Transport->TakeQueued();
		Rig.Client.Reset();
		const TSvResult<FSvVoid> R = Result(*this, F);
		TestTrue(TEXT("shutdown"), R.IsError() && R.GetError().Is(SvErrorCodes::Shutdown));
		for (TFunction<void()>& Run : Late) Run();
		TestEqual(TEXT("no page handed over after shutdown"), Calls, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvStudioStoreJsonTest, "SplatterVault.Server.Unit.StudioStore.Int64AndShapes", SV_SERVER_TEST_FLAGS)
bool FSvStudioStoreJsonTest::RunTest(const FString& Parameters)
{
	// Amounts read exactly up to 2^53-1 (as numbers or strings); fractions, objects and values beyond fail the read.
	FSvStudioStoreHoldings H;
	if (!TestTrue(TEXT("reads"), SvServerJson::ReadText(TEXT("{\"balances\":[{\"currency\":\"A\",\"amount\":-9007199254740991},{\"currency\":\"B\",\"amount\":\"2147483648\"}]}"), H)) || !TestEqual(TEXT("two"), H.Balances.Num(), 2)) return false;
	TestEqual(TEXT("negative 2^53-1"), H.Balances[0].Amount, (int64)-9007199254740991LL);
	TestEqual(TEXT("2^31 from a string"), H.Balances[1].Amount, (int64)2147483648LL);
	TestFalse(TEXT("fraction fails"), SvServerJson::ReadText(TEXT("{\"balances\":[{\"amount\":1.5}]}"), H));
	TestFalse(TEXT("object fails"), SvServerJson::ReadText(TEXT("{\"balances\":[{\"amount\":{}}]}"), H));
	TestFalse(TEXT("beyond 2^53 fails"), SvServerJson::ReadText(TEXT("{\"balances\":[{\"amount\":9007199254740993}]}"), H));
	TestFalse(TEXT("an object for balances fails"), SvServerJson::ReadText(TEXT("{\"balances\":{}}"), H));

	// An answer that is not an object: invalid_response through a call.
	FRig Rig;
	Rig.Answer(200, TEXT("[]"));
	TSvFuture<FSvStudioStoreTxnResult> F = Rig.Make().Store().Grant(TEXT("p1"), GrantOne());
	const TSvResult<FSvStudioStoreTxnResult> R = Result(*this, F);
	TestTrue(TEXT("invalid_response"), R.IsError() && R.GetError().Is(SvErrorCodes::InvalidResponse));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
#endif // SV_SERVER_ENGINE_SUPPORTED
