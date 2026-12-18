// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "SvHttp.h"
#include "SvResult.h"
#include "SvPlayerToken.generated.h"

/** Fixed values of SplatterVault player tokens (the same as the Node and Unity SDKs). */
namespace SvPlayerTokenConstants
{
	/** Every player token's issuer. */
	inline constexpr const TCHAR* Issuer = TEXT("splattervault");
	/** Every player token's audience is this prefix and the game id: "sv-player:42". */
	inline constexpr const TCHAR* AudiencePrefix = TEXT("sv-player:");
	/** The clock skew the API allows when it checks a player token, and this verifier's default. */
	inline constexpr int32 ClockSkewSeconds = 30;
	/** The longest lifetime (exp - iat) of a player token the API issues. */
	inline constexpr int32 MaxLifetimeSeconds = 3600;
	/** How long an expired key set may still serve while fetching a new one fails (the API's 5-minute guidance). */
	inline constexpr int32 StaleIfErrorSeconds = 300;
}

/** Error codes of the offline player token verifier (FSvError::Status is 0 for all of them). */
namespace SvPlayerTokenCodes
{
	/** Not a genuine, well-formed token for this game. FSvError::DetailsJson is {"reason":"..."} for your logs. */
	inline constexpr const TCHAR* TokenInvalid = TEXT("token_invalid");
	/** A genuine token past its exp plus the clock tolerance: the player signs in or refreshes again. */
	inline constexpr const TCHAR* TokenExpired = TEXT("token_expired");
	/** The public keys could not be fetched, so the token could not be checked: try again shortly. */
	inline constexpr const TCHAR* KeysUnavailable = TEXT("keys_unavailable");
}

/** What a verified player token says. Only SplatterVault can have signed it. Field names are the token's claim names. */
USTRUCT(BlueprintType)
struct SPLATTERVAULT_API FSvPlayerTokenClaims
{
	GENERATED_BODY()

	/** Always "splattervault". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	FString Iss;

	/** "sv-player:<game id>": the game the token is for. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	FString Aud;

	/** The player's SplatterVault id (uuid): the same player in every game of your organization. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	FString Sub;

	/** Whose players: "org:<organization id>", or "game:<game id>" for a personal game. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	FString Scope;

	/** The game id the token was issued for. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	int32 Game = 0;

	/** The game's key when issued ("" when it had none). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	FString Gk;

	/** The game's organization is set (false: a personal game, Org is 0). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	bool HasOrg = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	int32 Org = 0;

	/** How the player signed in: exactly one method (xsolla, meta, steam, studio, playfab, supabase, email, device, splattervault; a later one is accepted too). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	TArray<FString> Amr;

	/** The token carried app (false for a studio sign-in). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	bool HasApp = false;

	/** The platform app the sign-in proof was checked against (Xsolla project, Meta or Steam app). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	FString App;

	/** Issued at (seconds since the epoch). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	int64 Iat = 0;

	/** Expires at (seconds since the epoch): about an hour after Iat. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	int64 Exp = 0;

	/** The token's unique id. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	FString Jti;

	/** Convenience: the player's id (the same as Sub). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	FString PlayerId;

	/** Convenience: the one sign-in method (Amr[0]). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|PlayerToken")
	FString SignInMethod;
};

/**
 * How a verifier is set up. Everything has the default of the Node and Unity SDKs; tests change them.
 */
struct SPLATTERVAULT_API FSvPlayerTokenVerifierOptions
{
	/** Test seam: the clock, in ms since the epoch (default: the system clock). */
	TFunction<int64()> NowMs;
	/** The shortest time between two key fetches caused by an unknown kid or a failed fetch, 0 to 3,600,000 ms. */
	int32 MinRefetchIntervalMs = 10000;
	/** How long past its lifetime the last key set may serve while fetching a new one fails, 0 to 3600 s. */
	double StaleIfErrorSeconds = SvPlayerTokenConstants::StaleIfErrorSeconds;
	/** How long fetching the keys may take (seconds). */
	double FetchTimeoutSeconds = 10.0;
	/** Clock tolerance for iat and exp, 0 to 300 s. */
	double ClockToleranceSeconds = SvPlayerTokenConstants::ClockSkewSeconds;
	/** The longest exp - iat accepted, 1 to 3600 s. */
	int32 MaxLifetimeSeconds = SvPlayerTokenConstants::MaxLifetimeSeconds;
	/** DEVELOPMENT ONLY: allow a plain-http base URL on a host other than localhost / 127.x.x.x / [::1]. */
	bool bAllowInsecureHttp = false;
	/** Sent as User-Agent when fetching the keys (default: splattervault-unreal/<version>). */
	FString UserAgent;
};

/**
 * Verifies SplatterVault player tokens offline, against the public keys from GET <BaseUrl>/player-auth/keys (Ed25519,
 * no API key; kept as long as the answer's Cache-Control allows, fetched again when a token names an unknown key, used
 * for up to 300 s past their lifetime while a fetch fails). For a game server deciding whether to admit a player:
 * verifying your own token in a game client protects nothing.
 *
 * It checks what the API itself checks (the signature, iss, the claims' shapes, aud = sv-player:<game>, iat and exp
 * with a 30-second tolerance, no nbf) and that the token is for your game. Offline it cannot know what happened after
 * the token was issued: a player erased since still verifies until the token expires (within the hour).
 *
 * Verify completes on the game thread. Errors (Status 0): token_invalid (DetailsJson {"reason":...}), token_expired,
 * keys_unavailable, invalid_argument (a game id that is not a positive number), not_configured (a refused base URL).
 */
class SPLATTERVAULT_API FSvPlayerTokenVerifier : public TSharedFromThis<FSvPlayerTokenVerifier>
{
public:
	/**
	 * The verifier for BaseUrl (the API, /rest included; empty: https://splattervault.com/rest): one per normalized
	 * base URL, shared process-wide, so its key cache lives as long as the game server. Transport (default: Unreal's
	 * HTTP) is used when the instance is first made. https only (http for localhost, 127.x.x.x and [::1]); no user
	 * name, query or fragment. A redirected key-set answer is refused (keys_unavailable) on UE 5.5+; on UE 5.3-5.4 the
	 * engine's HTTP stack follows redirects and the SDK cannot detect it.
	 */
	static TSharedRef<FSvPlayerTokenVerifier> Get(const FString& BaseUrl, TSharedPtr<ISvHttpTransport> Transport = nullptr);

	/** The claims of a valid player token for GameId (a positive whole number as text). */
	TSvFuture<FSvPlayerTokenClaims> Verify(const FString& Token, const FString& GameId);

	/** The claims of a valid player token for one of GameIds. */
	TSvFuture<FSvPlayerTokenClaims> VerifyForGames(const FString& Token, const TArray<int32>& GameIds);

	/** A verifier that is not in the shared map, with its own options (clock, intervals) and transport. Tests use it to inject a clock. */
	static TSharedRef<FSvPlayerTokenVerifier> Create(const FString& BaseUrl, TSharedPtr<ISvHttpTransport> Transport, const FSvPlayerTokenVerifierOptions& Options);

	/** For tests: forgets every shared verifier. */
	static void ResetSharedForTests();

	/** The JWKS URL this verifier fetches (empty when its base URL was refused). */
	const FString& GetKeysUrl() const { return KeysUrl; }

private:
	struct FImpl;
	FSvPlayerTokenVerifier(TSharedRef<FImpl> InImpl, FString InKeysUrl);

	TSharedRef<FImpl> Impl;
	FString KeysUrl;
};
