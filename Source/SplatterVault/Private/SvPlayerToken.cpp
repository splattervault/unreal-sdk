// Copyright (c) SplatterVault. Licensed under the MIT License.

// The offline player token verifier: Node's PlayerTokenVerifier / JwksCache (0.8.0) as Unity's preview.9 ports carry
// them (rule for rule; where the two differ Unity's rule is the one here). Everything runs on the game thread.

#include "SvPlayerToken.h"

#include "Misc/ScopeLock.h"
#include "SvConstants.h"
#include "SvEd25519.h"
#include "SvPipeline.h"
#include "SvPlayerTokenText.h"
#include "SplatterVaultClient.h"

#include <limits>

namespace
{
	constexpr int32 MaxTokenLength = 2048;
	constexpr int32 MaxGameKeyLength = 255;
	constexpr double MinKeysLifetimeMs = 60000.0;
	constexpr double MaxKeysLifetimeMs = 3600000.0;
	constexpr double FallbackMaxAgeMs = 60000.0;

	FSvError Invalid(const TCHAR* Reason, const FString& Message)
	{
		FSvError E(0, SvPlayerTokenCodes::TokenInvalid, Message);
		E.DetailsJson = FString::Printf(TEXT("{\"reason\":\"%s\"}"), Reason);
		return E;
	}

	bool IsLoopbackHost(const FString& Host)
	{
		const FString H = Host.ToLower();
		if (H == TEXT("localhost") || H == TEXT("[::1]") || H == TEXT("::1")) return true;
		TArray<FString> Octets;
		H.ParseIntoArray(Octets, TEXT("."), false);
		if (Octets.Num() != 4 || Octets[0] != TEXT("127")) return false;
		for (const FString& O : Octets)
		{
			if (O.Len() < 1 || O.Len() > 3) return false;
			for (const TCHAR C : O)
			{
				if (C < '0' || C > '9') return false;
			}
		}
		return true;
	}

	bool RefuseHost(FString& OutError)
	{
		OutError = TEXT("BaseUrl must be an absolute https URL");
		return false;
	}

	/** A URL the keys are fetched from, without trailing slashes: absolute, https (http only for loopback hosts, or when allowed), no user info, query or fragment. */
	bool CheckServiceUrl(const FString& Value, bool bAllowInsecureHttp, FString& OutUrl, FString& OutError)
	{
		const FString Trimmed = Value.TrimStartAndEnd();
		bool bHttps = false;
		FString Rest;
		if (Trimmed.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase))
		{
			bHttps = true;
			Rest = Trimmed.Mid(8);
		}
		else if (Trimmed.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase))
		{
			Rest = Trimmed.Mid(7);
		}
		else
		{
			OutError = TEXT("BaseUrl must be an absolute https URL");
			return false;
		}
		int32 AuthorityEnd = Rest.Len();
		for (int32 i = 0; i < Rest.Len(); ++i)
		{
			if (Rest[i] == '/' || Rest[i] == '?' || Rest[i] == '#')
			{
				AuthorityEnd = i;
				break;
			}
		}
		const FString Authority = Rest.Left(AuthorityEnd);
		if (Authority.Contains(TEXT("@")))
		{
			OutError = TEXT("BaseUrl must not hold a user name or password");
			return false;
		}
		if (Trimmed.Contains(TEXT("?")) || Trimmed.Contains(TEXT("#")))
		{
			OutError = TEXT("BaseUrl must not have a query or a fragment");
			return false;
		}
		FString Host = Authority;
		if (Host.StartsWith(TEXT("[")))
		{
			int32 Close = INDEX_NONE;
			if (!Host.FindChar(']', Close)) return RefuseHost(OutError);
			// After the bracket only a port may follow (http://[::1].evil.com is another host).
			if (Close + 1 < Host.Len() && Host[Close + 1] != ':') return RefuseHost(OutError);
			Host = Host.Left(Close + 1);
		}
		else
		{
			int32 Colon = INDEX_NONE;
			if (Host.FindChar(':', Colon)) Host = Host.Left(Colon);
		}
		if (Host.IsEmpty())
		{
			OutError = TEXT("BaseUrl must be an absolute https URL");
			return false;
		}
		if (!bHttps && !IsLoopbackHost(Host) && !bAllowInsecureHttp)
		{
			OutError = TEXT("BaseUrl must use https: plain http is allowed only for loopback hosts (localhost, 127.0.0.1, [::1])");
			return false;
		}
		FString Url = Trimmed;
		while (Url.EndsWith(TEXT("/"))) Url.LeftChopInline(1);
		OutUrl = Url;
		return true;
	}

	bool IsAsciiDigits(const FString& S)
	{
		if (S.IsEmpty()) return false;
		for (const TCHAR C : S)
		{
			if (C < '0' || C > '9') return false;
		}
		return true;
	}

	/**
	 * How long an answer may be used without fetching again, in ms, from its Cache-Control and Age: max-age minus Age; 0
	 * for no-store / no-cache; Fallback when the answer names no lifetime. Read as JavaScript reads it (Node's freshnessMs).
	 */
	double FreshnessMs(const FString& CacheControl, const FString& Age, double Fallback)
	{
		if (SvTokenText::JsTrim(CacheControl).Len() == 0) return Fallback;
		TArray<FString> Directives;
		CacheControl.ToLower().ParseIntoArray(Directives, TEXT(","), false);
		for (FString& D : Directives) D = SvTokenText::JsTrim(D);
		for (const FString& D : Directives)
		{
			if (D.Equals(TEXT("no-store"), ESearchCase::CaseSensitive) || D.Equals(TEXT("no-cache"), ESearchCase::CaseSensitive) || D.StartsWith(TEXT("no-cache="), ESearchCase::CaseSensitive)) return 0;
		}
		const FString* MaxAge = nullptr;
		for (const FString& D : Directives)
		{
			if (D.StartsWith(TEXT("max-age="), ESearchCase::CaseSensitive))
			{
				MaxAge = &D;
				break;
			}
		}
		if (!MaxAge) return Fallback;
		FString Value = MaxAge->Mid(8);
		if (Value.StartsWith(TEXT("\""))) Value.RightChopInline(1);
		if (Value.EndsWith(TEXT("\""))) Value.LeftChopInline(1);
		const double Seconds = SvTokenText::JsStringToNumber(Value);
		if (!FMath::IsFinite(Seconds) || Seconds < 0) return 0;
		double AgeSeconds = 0;
		const FString TrimmedAge = SvTokenText::JsTrim(Age);
		if (TrimmedAge.Len() > 0 && IsAsciiDigits(TrimmedAge)) AgeSeconds = SvTokenText::JsStringToNumber(TrimmedAge);
		return FMath::Max(0.0, Seconds - AgeSeconds) * 1000.0;
	}

	/** Null when the claims hang together as the API issues them, else the first problem (Node's claimsProblem). */
	FString ClaimsProblem(const FSvTokenJson& J, int32 C)
	{
		FString Sub;
		if (!J.IsString(J.Member(C, TEXT("sub")), Sub) || !SvTokenText::IsLowerUuid(Sub)) return TEXT("sub");
		FString Scope, Kind;
		int64 ScopeId = 0;
		if (!J.IsString(J.Member(C, TEXT("scope")), Scope) || !SvTokenText::TryParseScope(Scope, Kind, ScopeId) || ScopeId > 2147483647LL) return TEXT("scope");
		int32 Game = 0;
		if (!J.IsPositiveInt32(J.Member(C, TEXT("game")), Game)) return TEXT("game");
		FString Gk;
		if (!J.IsString(J.Member(C, TEXT("gk")), Gk) || Gk.Len() > MaxGameKeyLength) return TEXT("gk");
		const int32 OrgNode = J.Member(C, TEXT("org"));
		const bool bOrgNull = J.Type(OrgNode) == FSvTokenJson::EType::Null;
		int32 OrgId = 0;
		if (!bOrgNull && !J.IsPositiveInt32(OrgNode, OrgId)) return TEXT("org");
		const bool bOrgScope = Kind.Equals(TEXT("org"), ESearchCase::CaseSensitive);
		if (bOrgScope ? (bOrgNull || int64(OrgId) != ScopeId) : (!bOrgNull || int64(Game) != ScopeId)) return TEXT("scope/org/game");
		// One sign-in method. Its value is not limited to today's list: a method SplatterVault adds later must not make
		// genuine tokens fail in a server that has not updated this SDK.
		const int32 AmrNode = J.Member(C, TEXT("amr"));
		FString Method;
		if (J.Type(AmrNode) != FSvTokenJson::EType::Array || J.Elements(AmrNode).Num() != 1 || !J.IsString(J.Elements(AmrNode)[0], Method) ||
			!SvTokenText::IsSignInMethod(Method))
		{
			return TEXT("amr");
		}
		if (J.Has(C, TEXT("app")))
		{
			FString App;
			if (Method.Equals(TEXT("studio"), ESearchCase::CaseSensitive) || !J.IsString(J.Member(C, TEXT("app")), App) || !SvTokenText::IsAppId(App)) return TEXT("app");
		}
		return FString();
	}

	/** A token part as Node's decodeJsonPart reads it; false unless it is a JSON object. */
	bool DecodeJsonPart(const FString& Part, FSvTokenJson& Out)
	{
		const TArray<uint8> Bytes = SvTokenText::Base64UrlDecode(Part);
		if (!Out.Parse(SvTokenText::Utf8DecodeChars(Bytes.GetData(), Bytes.Num()))) return false;
		return Out.Type(Out.Root()) == FSvTokenJson::EType::Object;
	}
}

// ─── state ────────────────────────────────────────────────────────────────────────────────────────────────────────

struct FSvPlayerTokenVerifier::FImpl : public TSharedFromThis<FImpl>
{
	struct FKey
	{
		FString Alg;
		uint8 Public[32] = {};
	};

	struct FSet
	{
		TMap<FString, TSharedRef<FKey>> Keys;
		double FreshUntil = 0;
		double StaleUntil = 0;

		TSharedPtr<FKey> Get(const FString& Kid) const
		{
			const TSharedRef<FKey>* Found = Keys.Find(Kid);
			return Found ? TSharedPtr<FKey>(*Found) : nullptr;
		}
	};

	using FFetchDone = TFunction<void(const TSharedPtr<FSet>&, const FString&)>;

	struct FFetch
	{
		bool bRecordsFailure = false;
		TArray<FFetchDone> Waiters;
	};

	struct FKeyAnswer
	{
		/** The keys could not be fetched (Error says why). */
		bool bFailed = false;
		FString Error;
		/** Null: the (refreshed) set has no such key. */
		TSharedPtr<FKey> Key;
	};

	FString KeysUrl;
	FString ConfigError;
	TSharedPtr<ISvHttpTransport> Transport;
	FSvPlayerTokenVerifierOptions Options;
	double MinRefetchMs = 10000;
	double StaleMs = 300000;
	double SkewSeconds = 30;
	int32 MaxLifetime = 3600;

	TSharedPtr<FSet> Cached;
	TSharedPtr<FFetch> Inflight;
	double LastFetchStart = -std::numeric_limits<double>::infinity();
	double LastFailure = -std::numeric_limits<double>::infinity();

	double NowMs() const
	{
		if (Options.NowMs) return double(Options.NowMs());
		return (FDateTime::UtcNow() - FDateTime::FromUnixTimestamp(0)).GetTotalMilliseconds();
	}

	static FKeyAnswer Failed(const FString& Why)
	{
		FKeyAnswer A;
		A.bFailed = true;
		A.Error = Why;
		return A;
	}

	static FKeyAnswer Found(const TSharedPtr<FKey>& Key)
	{
		FKeyAnswer A;
		A.Key = Key;
		return A;
	}

	/** The usable keys of a JWKS, by kid. Keys of another kind (or malformed ones) are skipped, never fatal. False: no keys array. */
	static bool ImportJwks(const FString& Text, TMap<FString, TSharedRef<FKey>>& Out)
	{
		FSvTokenJson J;
		if (!J.Parse(Text) || J.Type(J.Root()) != FSvTokenJson::EType::Object) return false;
		const int32 List = J.Member(J.Root(), TEXT("keys"));
		if (J.Type(List) != FSvTokenJson::EType::Array) return false;
		for (const int32 K : J.Elements(List))
		{
			if (J.Type(K) != FSvTokenJson::EType::Object) continue;
			// Dispatch on kind: only OKP / Ed25519 / EdDSA exists today; another kind would be one more case here.
			if (!J.IsStringEqual(J.Member(K, TEXT("kty")), TEXT("OKP")) || !J.IsStringEqual(J.Member(K, TEXT("crv")), TEXT("Ed25519"))) continue;
			if (J.Has(K, TEXT("alg")) && !J.IsStringEqual(J.Member(K, TEXT("alg")), TEXT("EdDSA"))) continue;
			if (J.Has(K, TEXT("use")) && !J.IsStringEqual(J.Member(K, TEXT("use")), TEXT("sig"))) continue;
			FString Kid, X;
			if (!J.IsString(J.Member(K, TEXT("kid")), Kid) || !SvTokenText::IsKid(Kid)) continue;
			if (!J.IsString(J.Member(K, TEXT("x")), X) || X.Len() != 43 || !SvTokenText::IsBase64Url(X)) continue;
			const TArray<uint8> Raw = SvTokenText::Base64UrlDecode(X);
			if (Raw.Num() != 32 || !SvTokenText::Base64UrlEncode(Raw).Equals(X, ESearchCase::CaseSensitive)) continue;
			const TSharedRef<FKey> Key = MakeShared<FKey>();
			Key->Alg = TEXT("EdDSA");
			FMemory::Memcpy(Key->Public, Raw.GetData(), 32);
			Out.Add(Kid, Key);
		}
		return true;
	}

	/** Fetches the key set once (no cache logic). */
	void FetchSet(FFetchDone Done)
	{
		FSvHttpRequest Request;
		Request.Method = TEXT("GET");
		Request.Url = KeysUrl;
		Request.TimeoutSeconds = Options.FetchTimeoutSeconds;
		Request.Headers.Add(TEXT("Accept"), TEXT("application/json"));
		Request.Headers.Add(TEXT("Cache-Control"), TEXT("no-cache"));
		Request.Headers.Add(TEXT("User-Agent"), Options.UserAgent.IsEmpty() ? FString::Printf(TEXT("splattervault-unreal/%s"), SPLATTERVAULT_SDK_VERSION) : Options.UserAgent);
		// The keys route is public: never a key or a player's token.
		const TSharedRef<FImpl> Self = AsShared();
		Transport->Send(Request, [Self, Done](const FSvHttpResponse& Res)
		{
			if (Res.Failure != ESvTransportFailure::None)
			{
				Done(nullptr, FString::Printf(TEXT("could not fetch the player token keys: %s"), Res.Failure == ESvTransportFailure::Timeout ? TEXT("the request timed out") : TEXT("a network error")));
				return;
			}
			// Keys from wherever a redirect points would be trusted to sign player tokens, so a redirected answer is refused.
			// Detected on UE 5.5+ only: on 5.3-5.4 the engine follows redirects and bRedirected is never set (accepted limitation).
			if (Res.bRedirected)
			{
				Done(nullptr, TEXT("the player token keys answered from another URL (a redirect), which is refused"));
				return;
			}
			if (Res.Status != 200)
			{
				FString Code;
				FSvTokenJson Body;
				FString Error;
				if (Body.Parse(Res.Body) && Body.Type(Body.Root()) == FSvTokenJson::EType::Object && Body.IsString(Body.Member(Body.Root(), TEXT("error")), Error)) Code = TEXT(" ") + Error;
				const FString Redirect = Res.Status >= 300 && Res.Status < 400 ? TEXT(" (a redirect response, which is refused)") : TEXT("");
				Done(nullptr, FString::Printf(TEXT("the player token keys answered HTTP %d%s%s"), Res.Status, *Code, *Redirect));
				return;
			}
			const TSharedRef<FSet> Set = MakeShared<FSet>();
			if (!ImportJwks(Res.Body, Set->Keys))
			{
				Done(nullptr, TEXT("the player token keys answer is not a JWKS"));
				return;
			}
			const double FetchedAt = Self->NowMs();
			// Kept at least max(minRefetchInterval, 60 s), even for no-store (else every verification would fetch), and
			// at most an hour (a key SplatterVault stops publishing is not trusted much longer, whatever the answer said).
			const double Floor = FMath::Max(Self->MinRefetchMs, MinKeysLifetimeMs);
			const double Named = FreshnessMs(Res.GetHeader(TEXT("Cache-Control")), Res.GetHeader(TEXT("Age")), FallbackMaxAgeMs);
			const double Lifetime = FMath::Min(FMath::Max(Named, Floor), MaxKeysLifetimeMs);
			Set->FreshUntil = FetchedAt + Lifetime;
			Set->StaleUntil = FetchedAt + Lifetime + Self->StaleMs;
			Self->Cached = Set;
			Done(Set, FString());
		});
	}

	/** Joins the fetch under way, or starts one (started at Now). bRecordsFailure: its failure starts the no-fetch interval. */
	void StartOrJoin(double Now, bool bRecordsFailure, FFetchDone Waiter)
	{
		if (Inflight.IsValid())
		{
			if (bRecordsFailure) Inflight->bRecordsFailure = true;
			Inflight->Waiters.Add(MoveTemp(Waiter));
			return;
		}
		LastFetchStart = Now;
		const TSharedRef<FFetch> Fetch = MakeShared<FFetch>();
		Fetch->bRecordsFailure = bRecordsFailure;
		Fetch->Waiters.Add(MoveTemp(Waiter));
		Inflight = Fetch;
		const TSharedRef<FImpl> Self = AsShared();
		FetchSet([Self, Fetch](const TSharedPtr<FSet>& Set, const FString& Error)
		{
			if (Self->Inflight == Fetch) Self->Inflight.Reset();
			// In the same step as clearing the fetch, so nobody starts another before the failure counts.
			if (!Set.IsValid() && Fetch->bRecordsFailure) Self->LastFailure = Self->NowMs();
			TArray<FFetchDone> Waiters = MoveTemp(Fetch->Waiters);
			Fetch->Waiters.Reset();
			for (FFetchDone& W : Waiters) W(Set, Error);
		});
	}

	/** The key of Kid: from the set, after a fetch when the set is past its lifetime or lacks it (Node's JwksCache.keyFor). */
	void KeyFor(const FString& Kid, TFunction<void(const FKeyAnswer&)> Done)
	{
		const TSharedRef<FImpl> Self = AsShared();
		const double Now = NowMs();
		const TSharedPtr<FSet> Set = Cached;
		if (Set.IsValid() && Now < Set->FreshUntil)
		{
			if (const TSharedPtr<FKey> Key = Set->Get(Kid))
			{
				Done(Found(Key));
				return;
			}
			if (Now - LastFetchStart < MinRefetchMs)
			{
				Done(Found(nullptr));
				return;
			}
			// A failed refetch for an unknown kid in a fresh set fails this verification (keys_unavailable), as in Node.
			StartOrJoin(Now, false, [Kid, Done](const TSharedPtr<FSet>& Fetched, const FString& Error)
			{
				Done(Fetched.IsValid() ? Found(Fetched->Get(Kid)) : Failed(Error));
			});
			return;
		}
		// Past its lifetime (or never fetched): fetch again, unless a fetch failed a moment ago. Then the old set serves
		// while it may, else the failure stands without another fetch (no fetch per verification while the API is down).
		if (Now - LastFailure < MinRefetchMs)
		{
			if (Set.IsValid() && Now < Set->StaleUntil) Done(Found(Set->Get(Kid)));
			else Done(Failed(TEXT("the player token keys could not be fetched a moment ago; not trying again yet")));
			return;
		}
		StartOrJoin(Now, true, [Self, Kid, Done](const TSharedPtr<FSet>& Fetched, const FString& Error)
		{
			if (Fetched.IsValid())
			{
				Done(Found(Fetched->Get(Kid)));
				return;
			}
			const double FailedAt = Self->NowMs();
			const TSharedPtr<FSet> Stale = Self->Cached;
			if (Stale.IsValid() && FailedAt < Stale->StaleUntil) Done(Found(Stale->Get(Kid)));
			else Done(Failed(Error));
		});
	}

	void Verify(const FString& Token, const TArray<int32>& Games, TSvCallback<FSvPlayerTokenClaims> Done)
	{
		if (Token.Len() == 0 || Token.Len() > MaxTokenLength)
		{
			Done(TSvResult<FSvPlayerTokenClaims>::Fail(Invalid(TEXT("malformed"), TEXT("not a player token"))));
			return;
		}
		TArray<FString> Parts;
		Token.ParseIntoArray(Parts, TEXT("."), false);
		bool bShape = Parts.Num() == 3;
		for (int32 i = 0; bShape && i < Parts.Num(); ++i) bShape = SvTokenText::IsBase64Url(Parts[i]);
		if (!bShape)
		{
			Done(TSvResult<FSvPlayerTokenClaims>::Fail(Invalid(TEXT("malformed"), TEXT("not a player token"))));
			return;
		}
		const FString H = Parts[0], P = Parts[1], S = Parts[2];

		FSvTokenJson Header;
		if (!DecodeJsonPart(H, Header) || !Header.IsStringEqual(Header.Member(Header.Root(), TEXT("alg")), TEXT("EdDSA")))
		{
			Done(TSvResult<FSvPlayerTokenClaims>::Fail(Invalid(TEXT("header"), TEXT("the token is not signed with EdDSA"))));
			return;
		}
		const int32 HRoot = Header.Root();
		if (Header.Has(HRoot, TEXT("typ")) && !Header.IsStringEqual(Header.Member(HRoot, TEXT("typ")), TEXT("JWT")))
		{
			Done(TSvResult<FSvPlayerTokenClaims>::Fail(Invalid(TEXT("header"), TEXT("the token's typ is not JWT"))));
			return;
		}
		if (Header.Has(HRoot, TEXT("crit")) || Header.Has(HRoot, TEXT("jku")) || Header.Has(HRoot, TEXT("jwk")) || Header.Has(HRoot, TEXT("x5u")))
		{
			Done(TSvResult<FSvPlayerTokenClaims>::Fail(Invalid(TEXT("header"), TEXT("the token's header names keys or extensions it may not"))));
			return;
		}
		FString Kid;
		if (!Header.IsString(Header.Member(HRoot, TEXT("kid")), Kid) || !SvTokenText::IsKid(Kid))
		{
			Done(TSvResult<FSvPlayerTokenClaims>::Fail(Invalid(TEXT("header"), TEXT("the token names no valid kid"))));
			return;
		}
		const FString Alg = TEXT("EdDSA");

		const TSharedRef<FImpl> Self = AsShared();
		KeyFor(Kid, [Self, H, P, S, Alg, Games, Done](const FKeyAnswer& Answer)
		{
			if (Answer.bFailed)
			{
				FSvError E(0, SvPlayerTokenCodes::KeysUnavailable, Answer.Error + TEXT("; the token could not be checked"));
				E.DetailsJson = TEXT("{\"reason\":\"keys\"}");
				Done(TSvResult<FSvPlayerTokenClaims>::Fail(E));
				return;
			}
			Done(Self->Finish(Answer.Key, H, P, S, Alg, Games));
		});
	}

	/** Everything after the key is known: the signature, then the claims. */
	TSvResult<FSvPlayerTokenClaims> Finish(const TSharedPtr<FKey>& Key, const FString& H, const FString& P, const FString& S, const FString& Alg, const TArray<int32>& Games) const
	{
		using FResult = TSvResult<FSvPlayerTokenClaims>;
		if (!Key.IsValid()) return FResult::Fail(Invalid(TEXT("unknown_kid"), TEXT("the token names a key SplatterVault does not publish")));

		const TArray<uint8> Signature = SvTokenText::Base64UrlDecode(S);
		if (Signature.Num() != 64 || !SvTokenText::Base64UrlEncode(Signature).Equals(S, ESearchCase::CaseSensitive)) return FResult::Fail(Invalid(TEXT("signature"), TEXT("the signature is malformed")));
		// The key's kind decides the algorithm, and it must be the one the header names.
		bool bOk = false;
		if (Key->Alg.Equals(Alg, ESearchCase::CaseSensitive))
		{
			FTCHARToUTF8 Input(*(H + TEXT(".") + P)); // both parts are ASCII
			bOk = SvEd25519::Verify(Signature.GetData(), reinterpret_cast<const uint8*>(Input.Get()), Input.Length(), Key->Public);
		}
		if (!bOk) return FResult::Fail(Invalid(TEXT("signature"), TEXT("the signature does not verify")));

		FSvTokenJson J;
		if (!DecodeJsonPart(P, J)) return FResult::Fail(Invalid(TEXT("claims"), TEXT("the claims are not a JSON object")));
		const int32 C = J.Root();
		FString Aud;
		if (!J.IsStringEqual(J.Member(C, TEXT("iss")), SvPlayerTokenConstants::Issuer) || !J.IsString(J.Member(C, TEXT("aud")), Aud))
		{
			return FResult::Fail(Invalid(TEXT("issuer"), TEXT("not a SplatterVault player token")));
		}
		if (J.Has(C, TEXT("nbf"))) return FResult::Fail(Invalid(TEXT("claims"), TEXT("player tokens carry no nbf")));
		double Iat = 0, Exp = 0;
		if (!J.GetNumber(J.Member(C, TEXT("iat")), Iat) || !SvTokenText::IsSafeInteger(Iat) || !J.GetNumber(J.Member(C, TEXT("exp")), Exp) || !SvTokenText::IsSafeInteger(Exp))
		{
			return FResult::Fail(Invalid(TEXT("claims"), TEXT("iat and exp must be integers")));
		}
		if (Exp <= Iat || Exp - Iat > double(MaxLifetime)) return FResult::Fail(Invalid(TEXT("lifetime"), TEXT("the token's lifetime is not one the API issues")));
		const double NowSeconds = FMath::FloorToDouble(NowMs() / 1000.0);
		if (Iat > NowSeconds + SkewSeconds) return FResult::Fail(Invalid(TEXT("not_yet_valid"), TEXT("the token was issued in the future (check the server clock)")));
		FString Jti;
		if (!J.IsString(J.Member(C, TEXT("jti")), Jti) || !SvTokenText::IsJti(Jti)) return FResult::Fail(Invalid(TEXT("claims"), TEXT("the token has no valid jti")));
		const FString Problem = ClaimsProblem(J, C);
		if (!Problem.IsEmpty()) return FResult::Fail(Invalid(TEXT("claims"), FString::Printf(TEXT("the token's %s claim is not valid"), *Problem)));
		int32 Game = 0;
		J.IsPositiveInt32(J.Member(C, TEXT("game")), Game);
		if (!Aud.Equals(SvPlayerTokenConstants::AudiencePrefix + FString::FromInt(Game), ESearchCase::CaseSensitive)) return FResult::Fail(Invalid(TEXT("claims"), TEXT("aud does not name the token's game")));
		if (!Games.Contains(Game)) return FResult::Fail(Invalid(TEXT("audience"), TEXT("the token is for another game")));
		if (NowSeconds > Exp + SkewSeconds)
		{
			FSvError E(0, SvPlayerTokenCodes::TokenExpired, TEXT("Token expired"));
			E.DetailsJson = TEXT("{\"reason\":\"expired\"}");
			return FResult::Fail(E);
		}

		FSvPlayerTokenClaims Claims;
		Claims.Iss = SvPlayerTokenConstants::Issuer;
		Claims.Aud = Aud;
		J.IsString(J.Member(C, TEXT("sub")), Claims.Sub);
		J.IsString(J.Member(C, TEXT("scope")), Claims.Scope);
		Claims.Game = Game;
		J.IsString(J.Member(C, TEXT("gk")), Claims.Gk);
		Claims.HasOrg = J.IsPositiveInt32(J.Member(C, TEXT("org")), Claims.Org);
		FString Method;
		J.IsString(J.Elements(J.Member(C, TEXT("amr")))[0], Method);
		Claims.Amr.Add(Method);
		Claims.HasApp = J.IsString(J.Member(C, TEXT("app")), Claims.App);
		Claims.Iat = int64(Iat);
		Claims.Exp = int64(Exp);
		Claims.Jti = Jti;
		Claims.PlayerId = Claims.Sub;
		Claims.SignInMethod = Method;
		return FResult::Ok(Claims);
	}
};

// ─── public ───────────────────────────────────────────────────────────────────────────────────────────────────────

namespace
{
	FCriticalSection SharedLock;

	TMap<FString, TSharedRef<FSvPlayerTokenVerifier>>& SharedMap()
	{
		static TMap<FString, TSharedRef<FSvPlayerTokenVerifier>> Map;
		return Map;
	}
}

FSvPlayerTokenVerifier::FSvPlayerTokenVerifier(TSharedRef<FImpl> InImpl, FString InKeysUrl)
	: Impl(MoveTemp(InImpl))
	, KeysUrl(MoveTemp(InKeysUrl))
{
}

TSharedRef<FSvPlayerTokenVerifier> FSvPlayerTokenVerifier::Create(const FString& BaseUrl, TSharedPtr<ISvHttpTransport> Transport, const FSvPlayerTokenVerifierOptions& Options)
{
	const TSharedRef<FImpl> Impl = MakeShared<FImpl>();
	Impl->Options = Options;
	Impl->MinRefetchMs = double(FMath::Clamp<int32>(Options.MinRefetchIntervalMs, 0, 3600000));
	Impl->StaleMs = (FMath::IsFinite(Options.StaleIfErrorSeconds) ? FMath::Clamp(Options.StaleIfErrorSeconds, 0.0, 3600.0) : double(SvPlayerTokenConstants::StaleIfErrorSeconds)) * 1000.0;
	Impl->SkewSeconds = FMath::IsFinite(Options.ClockToleranceSeconds) ? FMath::Clamp(Options.ClockToleranceSeconds, 0.0, 300.0) : double(SvPlayerTokenConstants::ClockSkewSeconds);
	Impl->MaxLifetime = FMath::Clamp<int32>(Options.MaxLifetimeSeconds, 1, 3600);
	Impl->Transport = Transport.IsValid() ? Transport : TSharedPtr<ISvHttpTransport>(MakeShared<FSvUnrealHttpTransport>());
	FString Url, Error;
	const FString Base = BaseUrl.TrimStartAndEnd().IsEmpty() ? FString(FSplatterVaultClient::DefaultBaseUrl) : BaseUrl;
	if (CheckServiceUrl(Base, Options.bAllowInsecureHttp, Url, Error)) Impl->KeysUrl = Url + TEXT("/player-auth/keys");
	else Impl->ConfigError = Error;
	const FString KeysUrl = Impl->KeysUrl;
	return MakeShareable(new FSvPlayerTokenVerifier(Impl, KeysUrl));
}

TSharedRef<FSvPlayerTokenVerifier> FSvPlayerTokenVerifier::Get(const FString& BaseUrl, TSharedPtr<ISvHttpTransport> Transport)
{
	const FString Base = BaseUrl.TrimStartAndEnd().IsEmpty() ? FString(FSplatterVaultClient::DefaultBaseUrl) : BaseUrl;
	FString Url, Error;
	const FString MapKey = CheckServiceUrl(Base, false, Url, Error) ? Url : FString(TEXT("!")) + Base.TrimStartAndEnd();
	FScopeLock Lock(&SharedLock);
	if (const TSharedRef<FSvPlayerTokenVerifier>* Found = SharedMap().Find(MapKey)) return *Found;
	const TSharedRef<FSvPlayerTokenVerifier> Made = Create(BaseUrl, Transport, FSvPlayerTokenVerifierOptions());
	SharedMap().Add(MapKey, Made);
	return Made;
}

void FSvPlayerTokenVerifier::ResetSharedForTests()
{
	FScopeLock Lock(&SharedLock);
	SharedMap().Empty();
}

TSvFuture<FSvPlayerTokenClaims> FSvPlayerTokenVerifier::Verify(const FString& Token, const FString& GameId)
{
	int32 Game = 0;
	if (GameId.Len() >= 1 && GameId.Len() <= 10 && GameId[0] >= '1' && GameId[0] <= '9' && IsAsciiDigits(GameId))
	{
		const int64 Value = FCString::Atoi64(*GameId);
		if (Value <= 2147483647LL) Game = int32(Value);
	}
	if (Game <= 0) return SvFailed<FSvPlayerTokenClaims>(FSvError(0, SvErrorCodes::InvalidArgument, TEXT("GameId must be a positive whole number: the game whose player tokens to accept.")));
	return VerifyForGames(Token, TArray<int32>{Game});
}

TSvFuture<FSvPlayerTokenClaims> FSvPlayerTokenVerifier::VerifyForGames(const FString& Token, const TArray<int32>& GameIds)
{
	bool bGamesOk = GameIds.Num() > 0;
	for (const int32 G : GameIds) bGamesOk = bGamesOk && G > 0;
	if (!bGamesOk) return SvFailed<FSvPlayerTokenClaims>(FSvError(0, SvErrorCodes::InvalidArgument, TEXT("GameIds must name at least one game, each a positive whole number.")));
	if (!Impl->ConfigError.IsEmpty()) return SvFailed<FSvPlayerTokenClaims>(FSvError(0, SvErrorCodes::NotConfigured, Impl->ConfigError));
	const TSharedRef<FImpl> Run = Impl;
	return SvAsync<FSvPlayerTokenClaims>([Run, Token, GameIds](TSvCallback<FSvPlayerTokenClaims> Done) { Run->Verify(Token, GameIds, MoveTemp(Done)); });
}
