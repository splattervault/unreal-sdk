// Copyright (c) SplatterVault. Licensed under the MIT License.

// The offline player token verifier: every case of Fixtures/player-token-cases.json (tokens signed by OpenSSL and
// judged by the Node SDK 0.8.0: same verdict, code, reason, message and claims), the key cache rules (max-age, single
// flight, unknown-kid refetch, stale-if-error 300 s), URL rules, and a token the mock signed.

#include "Tests/SvTestSupport.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/PlatformMisc.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "SvPlayerToken.h"
#include "SvPlayerTokenText.h"

using namespace SvTest;

namespace
{
	FString FixturePath(const TCHAR* Name)
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("SplatterVault"));
		return Plugin.IsValid() ? Plugin->GetBaseDir() / TEXT("Source/SplatterVault/Private/Tests/Fixtures") / Name : FString();
	}

	const TCHAR* const KeysBase = TEXT("https://keys.test/rest");

	/** The fixture, its key set as JSON text, and its cases. */
	struct FFixture
	{
		FSvTokenJson Json;
		FString JwksText;
		FString Kid;
		FString X;
		bool bLoaded = false;

		bool Load(FAutomationTestBase* Test)
		{
			FString Text;
			if (!FFileHelper::LoadFileToString(Text, *FixturePath(TEXT("player-token-cases.json"))) || !Json.Parse(Text))
			{
				Test->AddError(TEXT("cannot read player-token-cases.json"));
				return false;
			}
			const int32 Key = Json.Elements(Json.Member(Json.Member(Json.Root(), TEXT("jwks")), TEXT("keys")))[0];
			Json.IsString(Json.Member(Key, TEXT("kid")), Kid);
			Json.IsString(Json.Member(Key, TEXT("x")), X);
			JwksText = KeysOf(Kid);
			bLoaded = true;
			return true;
		}

		FString KeysOf(const FString& InKid) const
		{
			return FString::Printf(TEXT("{\"keys\":[{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"x\":\"%s\",\"kid\":\"%s\",\"alg\":\"EdDSA\",\"use\":\"sig\"}]}"), *X, *InKid);
		}

		/** A case's token (the first valid one). */
		FString FirstToken() const
		{
			const TArray<int32>& Cases = Json.Elements(Json.Member(Json.Root(), TEXT("cases")));
			FString Token;
			Json.IsString(Json.Member(Cases[0], TEXT("token")), Token);
			return Token;
		}

		int64 FirstNowMs() const
		{
			double Ms = 0;
			Json.GetNumber(Json.Member(Json.Elements(Json.Member(Json.Root(), TEXT("cases")))[0], TEXT("nowMs")), Ms);
			return int64(Ms);
		}
	};

	FString ReasonOf(const FSvError& E)
	{
		return SvJson::GetString(SvJson::ParseObject(E.DetailsJson), TEXT("reason"));
	}

	TMap<FString, FString> CacheControl(const FString& Value)
	{
		TMap<FString, FString> H;
		H.Add(TEXT("Cache-Control"), Value);
		return H;
	}

	/** A verifier on a fake transport and a clock the test moves. */
	struct FRig
	{
		TSharedRef<FFakeTransport> Transport = MakeShared<FFakeTransport>();
		TSharedRef<int64> NowMs = MakeShared<int64>(0);
		TSharedPtr<FSvPlayerTokenVerifier> Verifier;

		explicit FRig(int64 InNowMs, const FString& BaseUrl = KeysBase)
		{
			*NowMs = InNowMs;
			TSharedRef<int64> Clock = NowMs;
			FSvPlayerTokenVerifierOptions O;
			O.NowMs = [Clock]() { return *Clock; };
			Verifier = FSvPlayerTokenVerifier::Create(BaseUrl, Transport, O);
		}

		void AdvanceSeconds(double S) { *NowMs += int64(S * 1000.0); }

		TSvResult<FSvPlayerTokenClaims> Verify(const FString& Token, int32 Game = 42)
		{
			return Now(Verifier->Verify(Token, FString::FromInt(Game)));
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvPlayerTokenCasesTest, "SplatterVault.Unit.PlayerToken.Cases", SV_TEST_FLAGS)
bool FSvPlayerTokenCasesTest::RunTest(const FString& Parameters)
{
	FFixture F;
	if (!F.Load(this)) return false;
	const TArray<int32>& Cases = F.Json.Elements(F.Json.Member(F.Json.Root(), TEXT("cases")));
	TestTrue(TEXT("at least 130 cases"), Cases.Num() >= 130);
	AddInfo(FString::Printf(TEXT("%d fixture cases"), Cases.Num()));
	int32 Accepted = 0, Refused = 0;
	for (const int32 C : Cases)
	{
		FString Name, Token;
		F.Json.IsString(F.Json.Member(C, TEXT("name")), Name);
		F.Json.IsString(F.Json.Member(C, TEXT("token")), Token);
		double NowMsD = 0;
		F.Json.GetNumber(F.Json.Member(C, TEXT("nowMs")), NowMsD);
		TArray<int32> Games;
		for (const int32 G : F.Json.Elements(F.Json.Member(C, TEXT("gameIds"))))
		{
			double D = 0;
			F.Json.GetNumber(G, D);
			Games.Add(int32(D));
		}

		TSharedRef<FFakeTransport> Transport = MakeShared<FFakeTransport>();
		const FString Jwks = F.JwksText;
		Transport->Handler = [Jwks](const FSvHttpRequest&) { return JsonReply(200, Jwks, CacheControl(TEXT("public, max-age=300"))); };
		const int64 NowMs = int64(NowMsD);
		FSvPlayerTokenVerifierOptions O;
		O.NowMs = [NowMs]() { return NowMs; };
		const TSharedRef<FSvPlayerTokenVerifier> V = FSvPlayerTokenVerifier::Create(KeysBase, Transport, O);
		const TSvResult<FSvPlayerTokenClaims> R = Now(V->VerifyForGames(Token, Games));

		bool bOk = false;
		F.Json.IsBool(F.Json.Member(C, TEXT("ok")), bOk);
		if (bOk)
		{
			++Accepted;
			if (!R.IsOk())
			{
				AddError(FString::Printf(TEXT("%s: refused %s/%s %s"), *Name, *R.GetError().Code, *ReasonOf(R.GetError()), *R.GetError().Message));
				continue;
			}
			const FSvPlayerTokenClaims& Got = R.GetValue();
			const int32 N = F.Json.Member(C, TEXT("claims"));
			auto Str = [&](const TCHAR* Field)
			{
				FString S;
				F.Json.IsString(F.Json.Member(N, Field), S);
				return S;
			};
			auto Num = [&](const TCHAR* Field)
			{
				double D = 0;
				F.Json.GetNumber(F.Json.Member(N, Field), D);
				return int64(D);
			};
			TestEqual(Name + TEXT(" iss"), Got.Iss, Str(TEXT("iss")));
			TestTrue(Name + TEXT(" aud"), Got.Aud.Equals(Str(TEXT("aud")), ESearchCase::CaseSensitive));
			TestTrue(Name + TEXT(" sub"), Got.Sub.Equals(Str(TEXT("sub")), ESearchCase::CaseSensitive));
			TestTrue(Name + TEXT(" scope"), Got.Scope.Equals(Str(TEXT("scope")), ESearchCase::CaseSensitive));
			TestEqual(Name + TEXT(" game"), int64(Got.Game), Num(TEXT("game")));
			TestTrue(Name + TEXT(" gk"), Got.Gk.Equals(Str(TEXT("gk")), ESearchCase::CaseSensitive));
			const bool bOrg = F.Json.Type(F.Json.Member(N, TEXT("org"))) == FSvTokenJson::EType::Number;
			TestEqual(Name + TEXT(" has org"), Got.HasOrg, bOrg);
			if (bOrg) TestEqual(Name + TEXT(" org"), int64(Got.Org), Num(TEXT("org")));
			const TArray<int32>& Amr = F.Json.Elements(F.Json.Member(N, TEXT("amr")));
			if (TestEqual(Name + TEXT(" amr count"), Got.Amr.Num(), Amr.Num()) && Amr.Num() == 1)
			{
				FString Method;
				F.Json.IsString(Amr[0], Method);
				TestTrue(Name + TEXT(" amr"), Got.Amr[0].Equals(Method, ESearchCase::CaseSensitive));
				TestTrue(Name + TEXT(" sign-in method"), Got.SignInMethod.Equals(Method, ESearchCase::CaseSensitive));
			}
			const bool bApp = F.Json.Has(N, TEXT("app"));
			TestEqual(Name + TEXT(" has app"), Got.HasApp, bApp);
			if (bApp) TestTrue(Name + TEXT(" app"), Got.App.Equals(Str(TEXT("app")), ESearchCase::CaseSensitive));
			TestEqual(Name + TEXT(" iat"), Got.Iat, Num(TEXT("iat")));
			TestEqual(Name + TEXT(" exp"), Got.Exp, Num(TEXT("exp")));
			TestTrue(Name + TEXT(" jti"), Got.Jti.Equals(Str(TEXT("jti")), ESearchCase::CaseSensitive));
			TestTrue(Name + TEXT(" player id"), Got.PlayerId.Equals(Got.Sub, ESearchCase::CaseSensitive));
		}
		else
		{
			++Refused;
			FString Code, Reason, Message;
			F.Json.IsString(F.Json.Member(C, TEXT("code")), Code);
			F.Json.IsString(F.Json.Member(C, TEXT("reason")), Reason);
			F.Json.IsString(F.Json.Member(C, TEXT("message")), Message);
			if (R.IsOk())
			{
				AddError(FString::Printf(TEXT("%s: accepted, Node refuses with %s/%s"), *Name, *Code, *Reason));
				continue;
			}
			TestTrue(Name + TEXT(" code"), R.GetError().Code.Equals(Code, ESearchCase::CaseSensitive));
			TestTrue(Name + TEXT(" reason"), ReasonOf(R.GetError()).Equals(Reason, ESearchCase::CaseSensitive));
			TestTrue(Name + TEXT(" message"), R.GetError().Message.Equals(Message, ESearchCase::CaseSensitive));
			TestEqual(Name + TEXT(" status"), R.GetError().Status, 0);
		}
	}
	AddInfo(FString::Printf(TEXT("%d accepted, %d refused"), Accepted, Refused));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvPlayerTokenAudienceTest, "SplatterVault.Unit.PlayerToken.AudienceMustMatchGame", SV_TEST_FLAGS)
bool FSvPlayerTokenAudienceTest::RunTest(const FString& Parameters)
{
	FFixture F;
	if (!F.Load(this)) return false;
	FRig Rig(F.FirstNowMs());
	const FString Jwks = F.JwksText;
	Rig.Transport->Handler = [Jwks](const FSvHttpRequest&) { return JsonReply(200, Jwks, CacheControl(TEXT("max-age=300"))); };
	const FString Token = F.FirstToken(); // a token for game 42
	const TSvResult<FSvPlayerTokenClaims> Mine = Rig.Verify(Token, 42);
	TestTrue(TEXT("game 42 accepts it"), Mine.IsOk());
	const TSvResult<FSvPlayerTokenClaims> Other = Rig.Verify(Token, 63);
	if (TestTrue(TEXT("game 63 refuses it"), Other.IsError()))
	{
		TestEqual(TEXT("code"), Other.GetError().Code, FString(SvPlayerTokenCodes::TokenInvalid));
		TestEqual(TEXT("reason"), ReasonOf(Other.GetError()), FString(TEXT("audience")));
	}
	// A game id that is not a positive number is a caller mistake, not a token verdict.
	for (const TCHAR* Bad : {TEXT(""), TEXT("0"), TEXT("042"), TEXT("-1"), TEXT("4x"), TEXT("2147483648"), TEXT("99999999999")})
	{
		const TSvResult<FSvPlayerTokenClaims> R = Now(Rig.Verifier->Verify(Token, Bad));
		TestTrue(FString::Printf(TEXT("game id '%s' refused"), Bad), R.IsError() && R.GetError().Code == SvErrorCodes::InvalidArgument);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvPlayerTokenUnknownAlgTest, "SplatterVault.Unit.PlayerToken.DispatchUnknownAlg", SV_TEST_FLAGS)
bool FSvPlayerTokenUnknownAlgTest::RunTest(const FString& Parameters)
{
	FFixture F;
	if (!F.Load(this)) return false;
	FRig Rig(F.FirstNowMs());
	const FString Jwks = F.JwksText;
	Rig.Transport->Handler = [Jwks](const FSvHttpRequest&) { return JsonReply(200, Jwks, CacheControl(TEXT("max-age=300"))); };
	for (const TCHAR* Alg : {TEXT("ES256"), TEXT("RS256"), TEXT("HS256"), TEXT("none"), TEXT("eddsa")})
	{
		const FString Header = B64Url(FString::Printf(TEXT("{\"alg\":\"%s\",\"typ\":\"JWT\",\"kid\":\"%s\"}"), Alg, *F.Kid));
		const FString Token = Header + TEXT(".") + B64Url(TEXT("{}")) + TEXT(".") + FString::ChrN(86, 'A');
		const TSvResult<FSvPlayerTokenClaims> R = Rig.Verify(Token);
		if (TestTrue(FString::Printf(TEXT("alg %s refused"), Alg), R.IsError()))
		{
			TestEqual(FString::Printf(TEXT("alg %s code"), Alg), R.GetError().Code, FString(SvPlayerTokenCodes::TokenInvalid));
			TestEqual(FString::Printf(TEXT("alg %s reason"), Alg), ReasonOf(R.GetError()), FString(TEXT("header")));
		}
	}
	// A key of another kind (EC P-256, an RSA key, an Ed25519 key meant for another algorithm) is skipped, never used.
	FRig Other(F.FirstNowMs(), TEXT("https://other-keys.test/rest"));
	const FString Mixed = FString::Printf(
		TEXT("{\"keys\":[{\"kty\":\"EC\",\"crv\":\"P-256\",\"x\":\"%s\",\"y\":\"%s\",\"kid\":\"%s\"},{\"kty\":\"OKP\",\"crv\":\"Ed25519\",\"alg\":\"ES256\",\"x\":\"%s\",\"kid\":\"%s\"}]}"),
		*F.X, *F.X, *F.Kid, *F.X, *F.Kid);
	Other.Transport->Handler = [Mixed](const FSvHttpRequest&) { return JsonReply(200, Mixed, CacheControl(TEXT("max-age=300"))); };
	const TSvResult<FSvPlayerTokenClaims> R = Other.Verify(F.FirstToken());
	if (TestTrue(TEXT("no usable key: refused"), R.IsError())) TestEqual(TEXT("unknown_kid"), ReasonOf(R.GetError()), FString(TEXT("unknown_kid")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvPlayerTokenKidRefetchTest, "SplatterVault.Unit.PlayerToken.KidRefetchAndStale", SV_TEST_FLAGS)
bool FSvPlayerTokenKidRefetchTest::RunTest(const FString& Parameters)
{
	FFixture F;
	if (!F.Load(this)) return false;
	FRig Rig(F.FirstNowMs());
	const FString Token = F.FirstToken();
	const FString WithoutIt = F.KeysOf(TEXT("0000000000000001"));
	const FString WithIt = F.JwksText;
	TSharedRef<FString> Body = MakeShared<FString>(WithoutIt);
	TSharedRef<int32> Status = MakeShared<int32>(200);
	Rig.Transport->Handler = [Body, Status](const FSvHttpRequest&)
	{
		if (*Status != 200) return ErrorReply(*Status, TEXT("unavailable"));
		return JsonReply(200, *Body, CacheControl(TEXT("public, max-age=120")));
	};
	auto Reason = [&](const TSvResult<FSvPlayerTokenClaims>& R) { return R.IsOk() ? FString(TEXT("ok")) : R.GetError().Code + TEXT("/") + ReasonOf(R.GetError()); };

	// The first answer lacks the token's kid: unknown_kid. Asked again at once: no second fetch (10 s between refetches).
	TestEqual(TEXT("first: unknown kid"), Reason(Rig.Verify(Token)), FString(TEXT("token_invalid/unknown_kid")));
	TestEqual(TEXT("one fetch"), Rig.Transport->Requests.Num(), 1);
	TestEqual(TEXT("again: unknown kid"), Reason(Rig.Verify(Token)), FString(TEXT("token_invalid/unknown_kid")));
	TestEqual(TEXT("no fetch within the refetch interval"), Rig.Transport->Requests.Num(), 1);

	// The key shows up (a rotation): one refetch after the interval finds it, and later checks use the cache.
	*Body = WithIt;
	Rig.AdvanceSeconds(11);
	TestEqual(TEXT("refetch finds the key"), Reason(Rig.Verify(Token)), FString(TEXT("ok")));
	TestEqual(TEXT("two fetches"), Rig.Transport->Requests.Num(), 2);
	TestEqual(TEXT("cached"), Reason(Rig.Verify(Token)), FString(TEXT("ok")));
	TestEqual(TEXT("still two fetches"), Rig.Transport->Requests.Num(), 2);

	// Past max-age (120 s) with the endpoint down: the old keys serve for 300 s more, with no fetch per verification.
	*Status = 503;
	Rig.AdvanceSeconds(125);
	TestEqual(TEXT("stale keys serve while the fetch fails"), Reason(Rig.Verify(Token)), FString(TEXT("ok")));
	TestEqual(TEXT("one failed fetch"), Rig.Transport->Requests.Num(), 3);
	TestEqual(TEXT("stale keys serve again"), Reason(Rig.Verify(Token)), FString(TEXT("ok")));
	TestEqual(TEXT("no fetch right after a failure"), Rig.Transport->Requests.Num(), 3);

	// The stale window ends 300 s after the set's lifetime (fetched at 11 s, max-age 120 s: fresh until 131 s), not 300 s
	// after the fetch. Now: 136 s. 299 s past the end of the lifetime (430 s) the old keys still serve ...
	Rig.AdvanceSeconds(294);
	TestEqual(TEXT("served 299 s past the end of the lifetime"), Reason(Rig.Verify(Token)), FString(TEXT("ok")));
	TestEqual(TEXT("one more failed fetch"), Rig.Transport->Requests.Num(), 4);
	// ... and 301 s past it (432 s) they do not; no fetch within the interval of the failure.
	Rig.AdvanceSeconds(2);
	TestEqual(TEXT("keys unavailable 301 s past the lifetime"), Reason(Rig.Verify(Token)), FString(TEXT("keys_unavailable/keys")));
	TestEqual(TEXT("no fetch within the interval"), Rig.Transport->Requests.Num(), 4);
	Rig.AdvanceSeconds(11);
	TestEqual(TEXT("keys unavailable after the interval"), Reason(Rig.Verify(Token)), FString(TEXT("keys_unavailable/keys")));
	TestEqual(TEXT("tries again after the interval"), Rig.Transport->Requests.Num(), 5);

	// The endpoint is back: the next check fetches and verifies.
	*Status = 200;
	Rig.AdvanceSeconds(11);
	TestEqual(TEXT("recovers"), Reason(Rig.Verify(Token)), FString(TEXT("ok")));
	TestEqual(TEXT("fetched once more"), Rig.Transport->Requests.Num(), 6);

	// A fresh set meets an unknown kid and the refetch fails: keys_unavailable. As in Unity (and Node), a failed refetch
	// for an unknown kid does NOT start the failure interval (only a fetch by a caller past the set's lifetime does);
	// the 10 s since the last fetch start still limits refetches, so an immediate second lookup fetches nothing and
	// the next one after the interval fetches again. The known key keeps serving from the fresh set throughout.
	FString UnknownKidToken;
	for (const int32 C : F.Json.Elements(F.Json.Member(F.Json.Root(), TEXT("cases"))))
	{
		if (F.Json.IsStringEqual(F.Json.Member(C, TEXT("name")), TEXT("header kid unknown"))) F.Json.IsString(F.Json.Member(C, TEXT("token")), UnknownKidToken);
	}
	TestFalse(TEXT("fixture has the unknown-kid token"), UnknownKidToken.IsEmpty());
	*Status = 503;
	Rig.AdvanceSeconds(11);
	TestEqual(TEXT("unknown kid, refetch fails"), Reason(Rig.Verify(UnknownKidToken)), FString(TEXT("keys_unavailable/keys")));
	TestEqual(TEXT("one refetch"), Rig.Transport->Requests.Num(), 7);
	TestEqual(TEXT("unknown kid again at once: no fetch"), Reason(Rig.Verify(UnknownKidToken)), FString(TEXT("token_invalid/unknown_kid")));
	TestEqual(TEXT("still one refetch"), Rig.Transport->Requests.Num(), 7);
	TestEqual(TEXT("the known key still serves"), Reason(Rig.Verify(Token)), FString(TEXT("ok")));
	TestEqual(TEXT("no fetch for it"), Rig.Transport->Requests.Num(), 7);
	Rig.AdvanceSeconds(11);
	TestEqual(TEXT("unknown kid after the interval fetches again"), Reason(Rig.Verify(UnknownKidToken)), FString(TEXT("keys_unavailable/keys")));
	TestEqual(TEXT("second refetch"), Rig.Transport->Requests.Num(), 8);

	// The request: the public keys route, no credential.
	const FSvHttpRequest& Req = Rig.Transport->Requests[0];
	TestEqual(TEXT("url"), Req.Url, FString(TEXT("https://keys.test/rest/player-auth/keys")));
	TestEqual(TEXT("method"), Req.Method, FString(TEXT("GET")));
	TestFalse(TEXT("no Authorization"), Req.Headers.Contains(TEXT("Authorization")));
	TestFalse(TEXT("no X-API-Key"), Req.Headers.Contains(TEXT("X-API-Key")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvPlayerTokenSingleFlightTest, "SplatterVault.Unit.PlayerToken.SingleFlightAndCacheControl", SV_TEST_FLAGS)
bool FSvPlayerTokenSingleFlightTest::RunTest(const FString& Parameters)
{
	FFixture F;
	if (!F.Load(this)) return false;
	FRig Rig(F.FirstNowMs());
	Rig.Transport->bDeferred = true;
	const FString Jwks = F.JwksText;
	TSharedRef<FString> Cache = MakeShared<FString>(TEXT("public, max-age=300"));
	Rig.Transport->Handler = [Jwks, Cache](const FSvHttpRequest&) { return JsonReply(200, Jwks, CacheControl(*Cache)); };
	const FString Token = F.FirstToken();
	// Three verifications while the first fetch is under way share it.
	TSvFuture<FSvPlayerTokenClaims> A = Rig.Verifier->Verify(Token, TEXT("42"));
	TSvFuture<FSvPlayerTokenClaims> B = Rig.Verifier->Verify(Token, TEXT("42"));
	TSvFuture<FSvPlayerTokenClaims> C = Rig.Verifier->Verify(Token, TEXT("42"));
	TestFalse(TEXT("not ready before the answer"), A.IsReady());
	TestEqual(TEXT("one request"), Rig.Transport->Requests.Num(), 1);
	Rig.Transport->Pump();
	TestTrue(TEXT("all answered"), A.IsReady() && B.IsReady() && C.IsReady());
	TestTrue(TEXT("A ok"), A.Get().IsOk());
	TestTrue(TEXT("B ok"), B.Get().IsOk());
	TestTrue(TEXT("C ok"), C.Get().IsOk());
	TestEqual(TEXT("still one request"), Rig.Transport->Requests.Num(), 1);

	// max-age minus Age; no-store still keeps the keys 60 s; the keys never outlive an hour.
	Rig.AdvanceSeconds(299);
	TestTrue(TEXT("fresh at 299 s"), Now(Rig.Verifier->Verify(Token, TEXT("42"))).IsOk());
	TestEqual(TEXT("no refetch while fresh"), Rig.Transport->Requests.Num(), 1);
	Rig.AdvanceSeconds(2);
	Rig.Transport->bDeferred = false;
	TestTrue(TEXT("verifies after expiry (fetches again)"), Now(Rig.Verifier->Verify(Token, TEXT("42"))).IsOk());
	TestEqual(TEXT("refetched past max-age"), Rig.Transport->Requests.Num(), 2);

	*Cache = TEXT("no-store");
	Rig.AdvanceSeconds(400);
	TestTrue(TEXT("no-store fetch"), Now(Rig.Verifier->Verify(Token, TEXT("42"))).IsOk());
	TestEqual(TEXT("fetched"), Rig.Transport->Requests.Num(), 3);
	Rig.AdvanceSeconds(59);
	TestTrue(TEXT("kept 59 s"), Now(Rig.Verifier->Verify(Token, TEXT("42"))).IsOk());
	TestEqual(TEXT("floor of 60 s"), Rig.Transport->Requests.Num(), 3);
	Rig.AdvanceSeconds(2);
	TestTrue(TEXT("after 61 s"), Now(Rig.Verifier->Verify(Token, TEXT("42"))).IsOk());
	TestEqual(TEXT("fetched again"), Rig.Transport->Requests.Num(), 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvPlayerTokenUrlRulesTest, "SplatterVault.Unit.PlayerToken.UrlRulesAndSharing", SV_TEST_FLAGS)
bool FSvPlayerTokenUrlRulesTest::RunTest(const FString& Parameters)
{
	FFixture F;
	if (!F.Load(this)) return false;
	const FString Token = F.FirstToken();
	for (const TCHAR* Bad : {TEXT("http://example.com/rest"), TEXT("ftp://example.com/rest"), TEXT("https://user:pw@example.com/rest"), TEXT("https://example.com/rest?x=1"),
			 TEXT("https://example.com/rest#frag"), TEXT("example.com/rest"), TEXT("https://"), TEXT("http://[::1].evil.com/rest"), TEXT("http://[::1]evil/rest"), TEXT("http://[::1/rest")})
	{
		const TSharedRef<FSvPlayerTokenVerifier> V = FSvPlayerTokenVerifier::Get(Bad);
		const TSvResult<FSvPlayerTokenClaims> R = Now(V->Verify(Token, TEXT("42")));
		TestTrue(FString::Printf(TEXT("'%s' refused as not_configured"), Bad), R.IsError() && R.GetError().Code == SvErrorCodes::NotConfigured);
		TestTrue(FString::Printf(TEXT("'%s' has no keys url"), Bad), V->GetKeysUrl().IsEmpty());
	}
	// Loopback http is allowed; trailing slashes and spaces do not make another verifier.
	const TSharedRef<FSvPlayerTokenVerifier> A = FSvPlayerTokenVerifier::Get(TEXT("http://127.0.0.1:8787/rest"));
	const TSharedRef<FSvPlayerTokenVerifier> B = FSvPlayerTokenVerifier::Get(TEXT("  http://127.0.0.1:8787/rest//  "));
	TestTrue(TEXT("one verifier per normalized base URL"), &A.Get() == &B.Get());
	TestEqual(TEXT("keys url"), A->GetKeysUrl(), FString(TEXT("http://127.0.0.1:8787/rest/player-auth/keys")));
	TestTrue(TEXT("localhost http allowed"), FSvPlayerTokenVerifier::Get(TEXT("http://localhost:3000/rest"))->GetKeysUrl().Len() > 0);
	TestTrue(TEXT("[::1] http allowed"), FSvPlayerTokenVerifier::Get(TEXT("http://[::1]:3000/rest"))->GetKeysUrl().Len() > 0);
	const TSharedRef<FSvPlayerTokenVerifier> Prod = FSvPlayerTokenVerifier::Get(FString());
	TestEqual(TEXT("empty means the default API"), Prod->GetKeysUrl(), FString(TEXT("https://splattervault.com/rest/player-auth/keys")));
	TestFalse(TEXT("another URL, another verifier"), &A.Get() == &Prod.Get());

	// A fake transport given on first use is the one the shared instance keeps; a test starts clean with ResetSharedForTests.
	FSvPlayerTokenVerifier::ResetSharedForTests();
	TSharedRef<FFakeTransport> T = MakeShared<FFakeTransport>();
	const FString Jwks = F.JwksText;
	T->Handler = [Jwks](const FSvHttpRequest&) { return JsonReply(200, Jwks, CacheControl(TEXT("max-age=300"))); };
	const TSharedRef<FSvPlayerTokenVerifier> Shared = FSvPlayerTokenVerifier::Get(KeysBase, T);
	Now(Shared->Verify(Token, TEXT("42")));
	TestEqual(TEXT("the shared instance used the transport"), T->Requests.Num(), 1);
	FSvPlayerTokenVerifier::ResetSharedForTests();
	TestFalse(TEXT("a reset forgets it"), &FSvPlayerTokenVerifier::Get(KeysBase, T).Get() == &Shared.Get());
	FSvPlayerTokenVerifier::ResetSharedForTests();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvPlayerTokenFetchFailuresTest, "SplatterVault.Unit.PlayerToken.FetchFailures", SV_TEST_FLAGS)
bool FSvPlayerTokenFetchFailuresTest::RunTest(const FString& Parameters)
{
	FFixture F;
	if (!F.Load(this)) return false;
	const FString Token = F.FirstToken();
	struct FCase
	{
		const TCHAR* Name;
		TFunction<FSvHttpResponse()> Answer;
	};
	const TArray<FCase> Cases = {
		{TEXT("network error"), []() { return FSvHttpResponse::Failed(ESvTransportFailure::Network); }},
		{TEXT("timeout"), []() { return FSvHttpResponse::Failed(ESvTransportFailure::Timeout); }},
		{TEXT("500"), []() { return ErrorReply(500, TEXT("internal_error")); }},
		{TEXT("302 redirect"), []() { return FSvHttpResponse::Make(302, FString(), TMap<FString, FString>()); }},
		{TEXT("not JSON"), []() { return FSvHttpResponse::Make(200, TEXT("<html>"), TMap<FString, FString>()); }},
		{TEXT("no keys array"), []() { return JsonReply(200, TEXT("{\"keys\":{}}")); }},
	};
	for (const FCase& C : Cases)
	{
		FRig Rig(F.FirstNowMs());
		const TFunction<FSvHttpResponse()> Answer = C.Answer;
		Rig.Transport->Handler = [Answer](const FSvHttpRequest&) { return Answer(); };
		const TSvResult<FSvPlayerTokenClaims> R = Rig.Verify(Token);
		if (TestTrue(FString::Printf(TEXT("%s: refused"), C.Name), R.IsError()))
		{
			TestEqual(FString::Printf(TEXT("%s: code"), C.Name), R.GetError().Code, FString(SvPlayerTokenCodes::KeysUnavailable));
			TestEqual(FString::Printf(TEXT("%s: status"), C.Name), R.GetError().Status, 0);
		}
	}
	// A redirected answer (the HTTP stack followed one) is never trusted, even with a valid key set.
	FRig Redirected(F.FirstNowMs());
	const FString Jwks = F.JwksText;
	Redirected.Transport->Handler = [Jwks](const FSvHttpRequest&)
	{
		FSvHttpResponse R = JsonReply(200, Jwks);
		R.bRedirected = true;
		return R;
	};
	const TSvResult<FSvPlayerTokenClaims> R = Redirected.Verify(Token);
	TestTrue(TEXT("redirected answer: keys_unavailable"), R.IsError() && R.GetError().Code == SvPlayerTokenCodes::KeysUnavailable);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvPlayerTokenTextTest, "SplatterVault.Unit.PlayerToken.JavaScriptText", SV_TEST_FLAGS)
bool FSvPlayerTokenTextTest::RunTest(const FString& Parameters)
{
	using namespace SvTokenText;
	// Number(string) and trim as JavaScript reads them.
	TestEqual(TEXT("empty"), JsStringToNumber(TEXT("")), 0.0);
	TestEqual(TEXT(" 300 "), JsStringToNumber(TEXT(" 300 ")), 300.0);
	TestEqual(TEXT("0x10"), JsStringToNumber(TEXT("0x10")), 16.0);
	TestEqual(TEXT("1e3"), JsStringToNumber(TEXT("1e3")), 1000.0);
	TestTrue(TEXT("12px is NaN"), FMath::IsNaN(JsStringToNumber(TEXT("12px"))));
	TestTrue(TEXT("infinity (lower case) is NaN"), FMath::IsNaN(JsStringToNumber(TEXT("infinity"))));
	TestTrue(TEXT("Infinity"), JsStringToNumber(TEXT("Infinity")) > 1e308);
	TestEqual(TEXT("trim"), JsTrim(FString::Printf(TEXT("%c\t a %c"), TCHAR(0xA0), TCHAR(0xFEFF))), FString(TEXT("a")));
	// base64url as Buffer.from reads it: leftover bits dropped, a last group of one character gives nothing.
	TestEqual(TEXT("decode 'QQ'"), Base64UrlDecode(TEXT("QQ")).Num(), 1);
	TestEqual(TEXT("decode 'QUJD'"), FString(UTF8_TO_TCHAR(reinterpret_cast<const char*>(Base64UrlDecode(TEXT("QUJDRA")).GetData()))).Left(3), FString(TEXT("ABC")));
	TestEqual(TEXT("decode 'Q' is empty"), Base64UrlDecode(TEXT("Q")).Num(), 0);
	TestEqual(TEXT("round trip"), Base64UrlEncode(Base64UrlDecode(TEXT("-_-_"))), FString(TEXT("-_-_")));
	TestFalse(TEXT("non-canonical tail does not round trip"), Base64UrlEncode(Base64UrlDecode(TEXT("QR"))).Equals(TEXT("QR"), ESearchCase::CaseSensitive));
	// UTF-8: every bad sequence is one replacement character.
	const uint8 Bad[] = {'a', 0xFF, 'b', 0xE2, 0x82, 'c', 0xC0, 0xAF, 0xED, 0xA0, 0x80};
	TestEqual(TEXT("replacement"), Utf8Decode(Bad, 11), FString::Printf(TEXT("a%cb%cc%c%c%c%c%c"), TCHAR(0xFFFD), TCHAR(0xFFFD), TCHAR(0xFFFD), TCHAR(0xFFFD), TCHAR(0xFFFD), TCHAR(0xFFFD), TCHAR(0xFFFD)));
	// JSON.parse: depth without recursion, last duplicate wins, no BOM or trailing comma.
	FSvTokenJson J;
	FString Deep;
	for (int32 i = 0; i < 20000; ++i) Deep += TEXT("[");
	for (int32 i = 0; i < 20000; ++i) Deep += TEXT("]");
	TestTrue(TEXT("20000 levels parse"), J.Parse(Deep));
	TestTrue(TEXT("duplicate"), J.Parse(TEXT("{\"a\":1,\"a\":2}")));
	double A = 0;
	J.GetNumber(J.Member(J.Root(), TEXT("a")), A);
	TestEqual(TEXT("last duplicate wins"), A, 2.0);
	TestFalse(TEXT("trailing comma"), J.Parse(TEXT("{\"a\":1,}")));
	TestFalse(TEXT("BOM"), J.Parse(FString::Printf(TEXT("%c{}"), TCHAR(0xFEFF))));
	TestFalse(TEXT("leading zero"), J.Parse(TEXT("[01]")));
	TestFalse(TEXT("NaN"), J.Parse(TEXT("[NaN]")));
	TestFalse(TEXT("trailing text"), J.Parse(TEXT("{} x")));
	// A NUL is data to the decoder and an error to the parser (JSON.parse refuses it outside and inside a string).
	const uint8 Nul[] = {'{', '}', 0, 0};
	TestEqual(TEXT("NUL bytes survive decoding"), SvTokenText::Utf8DecodeChars(Nul, 4).Num(), 4);
	TestFalse(TEXT("trailing NULs are not JSON"), J.Parse(SvTokenText::Utf8DecodeChars(Nul, 4)));
	const uint8 InString[] = {'{', '"', 'a', '"', ':', '"', 'x', 0, 'y', '"', '}'};
	TestFalse(TEXT("a raw NUL in a string is not JSON"), J.Parse(SvTokenText::Utf8DecodeChars(InString, 11)));
	TestTrue(TEXT("case-sensitive names"), J.Parse(TEXT("{\"Iss\":1}")) && !J.Has(J.Root(), TEXT("iss")));
	return true;
}

// ─── against the mock ─────────────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvIntegrationPlayerTokenTest, "SplatterVault.Integration.PlayerTokenAgainstMock", SV_TEST_FLAGS)
bool FSvIntegrationPlayerTokenTest::RunTest(const FString& Parameters)
{
	FString Base = FPlatformMisc::GetEnvironmentVariable(TEXT("SV_MOCK_URL"));
	while (Base.EndsWith(TEXT("/"))) Base.LeftChopInline(1);
	if (Base.IsEmpty())
	{
		AddWarning(TEXT("SV_MOCK_URL is not set: the integration test did not run."));
		return true;
	}
	struct FState
	{
		TSharedPtr<FSplatterVaultClient> Client;
		FString Token;
		FString PlayerId;
	};
	const TSharedRef<FState> S = MakeShared<FState>();
	FSvClientOptions O;
	O.GameId = 4242; // the game the mock serves
	O.BaseUrl = Base;
	O.SecureStore = MakeShared<FSvMemorySecureStore>();
	O.RequestTimeoutSeconds = 20;
	FString Error;
	S->Client = FSplatterVaultClient::Create(O, Error);
	if (!TestTrue(TEXT("client"), S->Client.IsValid())) return false;
	FSvPlayerTokenVerifier::ResetSharedForTests();
	FAutomationTestBase* T = this;
	const TSharedRef<FSteps> Steps = MakeShared<FSteps>(this);
	Steps->Add(TEXT("sign in on the mock"), [T, S](FSteps::FNext Next)
	{
		S->Client->Auth().SignInAsGuest(TEXT("Token Tester")).Next([T, S, Next](const TSvResult<FSvSignInResult>& R)
		{
			if (!R.IsOk())
			{
				T->AddError(FString::Printf(TEXT("sign-in failed: %s"), *R.GetError().ToString()));
				return Next(false);
			}
			S->PlayerId = R.GetValue().Player.Id;
			S->Token = S->Client->Auth().GetPlayerToken();
			Next(!S->Token.IsEmpty());
		});
	});
	Steps->Add(TEXT("verify the mock's token with its keys"), [T, S, Base](FSteps::FNext Next)
	{
		FSvPlayerTokenVerifier::Get(Base)->Verify(S->Token, TEXT("4242")).Next([T, S, Next](const TSvResult<FSvPlayerTokenClaims>& R)
		{
			if (!R.IsOk())
			{
				T->AddError(FString::Printf(TEXT("verify failed: %s"), *R.GetError().ToString()));
				return Next(false);
			}
			const FSvPlayerTokenClaims& C = R.GetValue();
			T->TestEqual(TEXT("iss"), C.Iss, FString(TEXT("splattervault")));
			T->TestEqual(TEXT("aud"), C.Aud, FString(TEXT("sv-player:4242")));
			T->TestEqual(TEXT("game"), C.Game, 4242);
			T->TestTrue(TEXT("sub is the player"), C.Sub.Equals(S->PlayerId, ESearchCase::CaseSensitive));
			T->TestEqual(TEXT("one sign-in method"), C.Amr.Num(), 1);
			T->TestEqual(TEXT("device sign-in"), C.SignInMethod, FString(TEXT("device")));
			T->TestTrue(TEXT("lifetime within the hour"), C.Exp > C.Iat && C.Exp - C.Iat <= 3600);
			Next(true);
		});
	});
	Steps->Add(TEXT("another game's id is refused"), [T, S, Base](FSteps::FNext Next)
	{
		FSvPlayerTokenVerifier::Get(Base)->Verify(S->Token, TEXT("4243")).Next([T, Next](const TSvResult<FSvPlayerTokenClaims>& R)
		{
			T->TestTrue(TEXT("refused"), R.IsError() && R.GetError().Code == SvPlayerTokenCodes::TokenInvalid);
			Next(true);
		});
	});
	Steps->Add(TEXT("a tampered token is refused"), [T, S, Base](FSteps::FNext Next)
	{
		FString Bad = S->Token;
		Bad[Bad.Len() - 3] = Bad[Bad.Len() - 3] == 'A' ? TCHAR('B') : TCHAR('A');
		FSvPlayerTokenVerifier::Get(Base)->Verify(Bad, TEXT("4242")).Next([T, Next](const TSvResult<FSvPlayerTokenClaims>& R)
		{
			T->TestTrue(TEXT("refused"), R.IsError() && R.GetError().Code == SvPlayerTokenCodes::TokenInvalid);
			Next(true);
		});
	});
	Steps->Start();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForSteps(Steps, this, 60.0));
	return true;
}

#endif
