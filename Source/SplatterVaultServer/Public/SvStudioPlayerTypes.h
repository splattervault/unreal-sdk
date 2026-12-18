// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

// See SvServerSessionTypes.h: the module header stops a build below UE 5.5 with a clear #error, and UHT still makes
// this header's .gen.cpp on 5.3 / 5.4, so the #error is only pulled in where the module is supported.
#if SV_SERVER_ENGINE_SUPPORTED
#include "SplatterVaultServerModule.h"
#endif

#include "CoreMinimal.h"
#include "SvTypes.h"
#include "SvServerSessionTypes.h"
#include "SvStudioPlayerTypes.generated.h"

/**
 * Models of the keyed client's player calls (FSplatterVaultServerClient::Players()): studio sign-in, import and erase,
 * player connect, the connection status and player servers. Field for field with the Unity SDK's StudioSignInRequest /
 * PlayerSignIn / PlayerImport* models and PlayerConnectStart / PlayerConnection / StartedPlayerServer /
 * PlayerServerSummary / StopPlayerServerResult (Unity names without the Studio prefix; FSvStudioSignedInPlayer keeps it
 * because the player module already has an FSvSignedInPlayer). Field names are the API's JSON names in PascalCase;
 * ids are int64.
 *
 * A number or bool the API may leave out or send as null has a Has... flag; a string it may leave out or send as null
 * is empty. Request fields: an empty string, an unset Has... flag or an empty list is left out of the body.
 */

/** A studio sign-in (POST /player-auth/studio): the game (GameId or GameKey, exactly one) and your own id for the player. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvSignInRequest
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	bool HasGameId = false;

	/** The game's id (one of this or GameKey). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	int64 GameId = 0;

	/** The game's key, as the game console shows it (one of this or GameId); at most 255 characters. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString GameKey;

	/** Your own id for the player: 1 to 128 visible ASCII characters. The same id is always the same player. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString ExternalId;

	/** Trimmed; kept when 1 to 64 characters with nothing unprintable, else ignored (no name): never refused. Empty: not sent. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString DisplayName;
};

/** The player of an FSvPlayerSignIn. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioSignedInPlayer
{
	GENERATED_BODY()

	/** The player's SplatterVault id (a uuid). Store it: every player route and the studio routes name players by it. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString Id;

	/** The player's name, or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString DisplayName;

	/** ISO 8601. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString CreatedAt;

	/** True when this sign-in created the player. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	bool NewPlayer = false;
};

/** One way a player signs in. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerIdentity
{
	GENERATED_BODY()

	/** "xsolla", "meta", "steam", "studio", "playfab", "supabase", "email", "device" or "splattervault" (more may be added). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString Provider;

	/** ISO 8601. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString LinkedAt;
};

/** A signed-in player: the player token to hand to that player's game client, when it stops working, the player and how they sign in. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerSignIn
{
	GENERATED_BODY()

	/**
	 * The player token (a JWT signed with Ed25519, about an hour). The game client sends it as Authorization: Bearer
	 * <token> to the player routes; game servers and studio backends can verify it offline
	 * (FSplatterVaultServerClient::VerifyPlayerToken). It is the player's credential: hand it only to that player.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString Token;

	/** When the token stops working (ISO 8601): sign in again before then. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString ExpiresAt;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FSvStudioSignedInPlayer Player;

	/** The ways the player signs in. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	TArray<FSvPlayerIdentity> Identities;
};

/** The app of each system, for the rows of an import that do not name their own. Empty: not sent. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerImportProviderApps
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString Xsolla;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString Playfab;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString Supabase;
};

/** One account of an import row in another system. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerImportIdentity
{
	GENERATED_BODY()

	/** "xsolla", "playfab", "supabase", "steam", "meta" or "studio". */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString Provider;

	/** The player's id in that system. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString ProviderId;

	/** The app in that system, when not the request's ProviderApps one. Empty: not sent. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString ProviderApp;
};

/** One player of an import. Empty fields are not sent. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerImportRow
{
	GENERATED_BODY()

	/** The player's accounts in other systems. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	TArray<FSvPlayerImportIdentity> Identities;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString Email;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	bool HasEmailVerified = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	bool EmailVerified = false;

	/** A bcrypt hash of the player's password. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString PasswordHash;

	/** Trimmed; kept when 1 to 64 characters with nothing unprintable, else ignored (no name): never refused. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString DisplayName;

	/** Your own reference, answered back in the row's result (never stored). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString Ref;
};

/** A player import (POST /player-auth/studio/import): the game (GameId or GameKey, exactly one) and 1 to 1,000 rows (at most 1 MB). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerImportRequest
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	bool HasGameId = false;

	/** The game's id (one of this or GameKey). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	int64 GameId = 0;

	/** The game's key (one of this or GameId). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString GameKey;

	/** True: check and report, change nothing. Always sent. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	bool DryRun = false;

	/** Create a player for a row nobody holds yet (the API's default: true). Sent only when HasCreateMissingPlayers. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	bool HasCreateMissingPlayers = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	bool CreateMissingPlayers = true;

	/** The app of each system, for rows that do not name their own. Sent only when HasProviderApps. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	bool HasProviderApps = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FSvPlayerImportProviderApps ProviderApps;

	/** Your id for a file sent in several requests (with Batch). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString JobId;

	/** The request's 0-based place in its file (with JobId). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	bool HasBatch = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	int32 Batch = 0;

	/** Required true when a row names a Meta id: you have a written service-provider agreement with SplatterVault, as Meta requires. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	bool HasMetaAgreement = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	bool MetaAgreement = false;

	/** The players, 1 to 1,000. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	TArray<FSvPlayerImportRow> Rows;
};

/** How many rows of an import had each outcome. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvImportCounts
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	int32 Rows = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	int32 Created = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	int32 Updated = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	int32 Unchanged = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	int32 Conflict = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	int32 Invalid = 0;
};

/** The outcome of one row of an import. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerImportResult
{
	GENERATED_BODY()

	/** The row's line (1-based). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	int32 Line = 0;

	/** "created", "updated" and "unchanged" were applied (or would be, in a dry run); "conflict" and "invalid" were not. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString Status;

	/** The player's SplatterVault id (created, updated, unchanged): map your old ids with it. Empty otherwise. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString PlayerId;

	/** The row's Ref. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString Ref;

	/** Why the row was not applied, when it was not. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString Message;
};

/** The answer of an import: what was (or, in a dry run, would be) done, row by row. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerImportReport
{
	GENERATED_BODY()

	/** The import's id (a uuid). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString ImportId;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	bool DryRun = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FSvImportCounts Counts;

	/** One entry per row. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	TArray<FSvPlayerImportResult> Results;
};

/**
 * Starts a player connecting their SplatterVault account to your game (POST /studio/player-connect). Limits are checked
 * before sending (nothing is sent on a violation): GameId positive; PlayerId, PlayerDisplayName (at most 64 characters
 * once trimmed) and RedirectUri not blank; State 16 to 512 characters; SuggestedMonthlyLimit 25 to 100000 credits.
 * The State is a secret of the link: it is never put in an error or a log.
 */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerConnectStartRequest
{
	GENERATED_BODY()

	/** Your game's id. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	int64 GameId = 0;

	/** The player's SplatterVault player id (the sub of their player token). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString PlayerId;

	/** The player's name in your game, shown on the approval page. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString PlayerDisplayName;

	/** One of the return addresses registered for the game. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString RedirectUri;

	/** Required. A random value for each link, tied to the player's own browser session; it comes back unchanged on the return. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString State;

	/** Prefills the limit the player chooses, in credits (the API's default: 500). Sent only when set. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	bool HasSuggestedMonthlyLimit = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	int32 SuggestedMonthlyLimit = 0;
};

/** The answer of a connect start: send the player's browser to AuthorizeUrl. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerConnectStart
{
	GENERATED_BODY()

	/** The SplatterVault page where the player approves. Works once, for ExpiresIn seconds. It carries a secret: never log it. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString AuthorizeUrl;

	/** Seconds the link works (10 minutes). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	int32 ExpiresIn = 0;
};

/** Trades the code the player came back with for the connection (POST /studio/player-connect/exchange). The Code is a secret: never logged. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerConnectExchangeRequest
{
	GENERATED_BODY()

	/** The code from the player's return to your RedirectUri. It works once, within 60 seconds. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString Code;

	/** The same RedirectUri you started with. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString RedirectUri;
};

/** A player's spending on SplatterVault servers this month, in credits. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerSpending
{
	GENERATED_BODY()

	/** False when the player turned starting servers on their account off. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	bool Enabled = false;

	/** The monthly limit the player chose; unset when they set none. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	bool HasMonthlyLimit = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	double MonthlyLimit = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	double SpentThisMonth = 0.0;

	/** What is left of the monthly limit this month. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	double Remaining = 0.0;
};

/** A player's connection to your game: the answer of the code exchange and of Players().Connection(). The player's balance is never told. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerConnection
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString PlayerId;

	/** False for a player who never connected or disconnected (not an error). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	bool Connected = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FSvPlayerSpending Spending;

	/** True when a server can start now. Only in the Connection() answer, not the exchange's. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	bool CanStart = false;

	/** A SplatterVault page where the player buys credits and is sent back to your game's registered address; set when NeedsCredits is true, else empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString BuyUrl;

	/** True when the player cannot start a server because their credits do not cover it: offer BuyUrl. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	bool NeedsCredits = false;
};

/**
 * Starts a server for a connected player (POST /studio/players/{playerId}/servers). Limits are checked before sending
 * (nothing is sent on a violation): GameId and ServerSizeId positive; RequestedArea and FriendlyName not blank when set
 * (FriendlyName at most 64 characters once trimmed); LaunchArgs without a blank flag; IdleTimeoutMinutes 5 to 1440.
 */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerServerStartRequest
{
	GENERATED_BODY()

	/** Your game's id. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	int64 GameId = 0;

	/** One of the game's server sizes. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	int64 ServerSizeId = 0;

	/** An area id such as "us-east". Empty: the usual default area. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString RequestedArea;

	/** The server's name (empty: the game's name followed by lobby). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	FString FriendlyName;

	/** Only the launch arguments the game lets players set, as { "--flag": "value" }. Any other flag is 400 bad_launch_args. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	TMap<FString, FString> LaunchArgs;

	/** Stop the server once nobody has been connected for this many minutes (the API's default: 30). Sent only when set. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	bool HasIdleTimeoutMinutes = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Players")
	int32 IdleTimeoutMinutes = 0;
};

/** The answer of a player-server start. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStartedPlayerServer
{
	GENERATED_BODY()

	/** The server's session id: use it to stop the server. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	int64 Id = 0;

	/** The join code players type in, when there is one. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString Code;

	/** "Pending" while a new server starts, then "Active". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString Status;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString FriendlyName;

	/** How players join; unset while a new server has no address yet (poll Players().Servers().List()). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	bool HasConnection = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FSvSessionConnection Connection;
};

/** One server of Players().Servers().List(). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerServerSummary
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	int64 Id = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString Code;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString Status;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString FriendlyName;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString CreatedAt;

	/** When it stopped; empty while it runs. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString StoppedAt;

	/** Why it stopped; empty while it runs. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString StopReason;

	/** How players join; unset while a new server starts and once it stopped. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	bool HasConnection = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FSvSessionConnection Connection;
};

/** The answer of a player-server stop. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStopPlayerServerResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	int64 Id = 0;

	/** The server's status after the stop, such as "Not Active" (a server still starting is cancelled). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Players")
	FString Status;
};
