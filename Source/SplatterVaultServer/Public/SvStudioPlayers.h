// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "SplatterVaultServerModule.h"

#include "CoreMinimal.h"
#include "SvResult.h"
#include "SvServerOptions.h"
#include "SvStudioPlayerTypes.h"

class FSvServerHttp;

/** Limits the player-connect and player-server calls check before sending (the API's own). */
namespace SvPlayerLimits
{
	inline constexpr int32 MinStateLength = 16;
	inline constexpr int32 MaxStateLength = 512;
	inline constexpr int32 MaxNameLength = 64;
	inline constexpr int32 MinMonthlyLimit = 25;
	inline constexpr int32 MaxMonthlyLimit = 100000;
	inline constexpr int32 MinIdleTimeoutMinutes = 5;
	inline constexpr int32 MaxIdleTimeoutMinutes = 1440;
}

/**
 * Connecting a player's SplatterVault account to your game (Client->Players().Connect()). The code and the link carry
 * secrets: they are never put in an error or a log. Every future completes on the game thread. A value over its limit
 * fails with invalid_argument and nothing is sent.
 */
class SPLATTERVAULTSERVER_API FSvServerPlayerConnect
{
public:
	explicit FSvServerPlayerConnect(const TSharedRef<FSvServerHttp>& InHttp);

	/** Owned by FSvServerPlayers: never copied. A reference to it lives only as long as the client. */
	FSvServerPlayerConnect(const FSvServerPlayerConnect&) = delete;
	FSvServerPlayerConnect& operator=(const FSvServerPlayerConnect&) = delete;

	/**
	 * Makes a link for one of your players to connect their SplatterVault account and approve a monthly limit. Send the
	 * player's browser to AuthorizeUrl (it works once, for ExpiresIn seconds). They come back to RedirectUri (one
	 * registered for the game) with code and state: check that state is the one tied to this player's browser session,
	 * then call Exchange within 60 seconds. Never sent again by the SDK. POST /studio/player-connect.
	 */
	TSvFuture<FSvPlayerConnectStart> Start(const FSvPlayerConnectStartRequest& Body, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Trades the code the player came back with for the connection: the player is connected. The code works once,
	 * within 60 seconds; RedirectUri must be the one you started with. Never sent again by the SDK.
	 * POST /studio/player-connect/exchange.
	 */
	TSvFuture<FSvPlayerConnection> Exchange(const FSvPlayerConnectExchangeRequest& Body, const FSvRequestOptions& Options = FSvRequestOptions());

private:
	TSharedRef<FSvServerHttp> Http;
};

/**
 * A connected player's servers, paid from their own SplatterVault account (Client->Players().Servers()). Refusals to
 * handle: 402 insufficient_credits (send the player to the error's BuyUrl), not_connected, spending_off,
 * spending_limit_reached, too_many_servers. Every future completes on the game thread.
 */
class SPLATTERVAULTSERVER_API FSvServerPlayerServers
{
public:
	explicit FSvServerPlayerServers(const TSharedRef<FSvServerHttp>& InHttp);

	/** Owned by FSvServerPlayers: never copied. A reference to it lives only as long as the client. */
	FSvServerPlayerServers(const FSvServerPlayerServers&) = delete;
	FSvServerPlayerServers& operator=(const FSvServerPlayerServers&) = delete;

	/**
	 * Starts a server for a connected player. GameId and ServerSizeId are required; LaunchArgs may only hold the
	 * arguments the game lets players set (any other flag is 400 bad_launch_args). At most 2 running servers per player
	 * and game. Never sent again by the SDK (a repeat would start a second server). POST /studio/players/{playerId}/servers.
	 */
	TSvFuture<FSvStartedPlayerServer> Start(const FString& PlayerId, const FSvPlayerServerStartRequest& Body, const FSvRequestOptions& Options = FSvRequestOptions());

	/** The player's servers you started for GameId: every running one and the newest 20. GET /studio/players/{playerId}/servers. */
	TSvFuture<TArray<FSvPlayerServerSummary>> List(const FString& PlayerId, int64 GameId, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Stops a server you started for the player (a server still starting is cancelled). Never sent again by the SDK.
	 * POST /studio/players/{playerId}/servers/{sessionId}/stop.
	 */
	TSvFuture<FSvStopPlayerServerResult> Stop(const FString& PlayerId, int64 SessionId, const FSvRequestOptions& Options = FSvRequestOptions());

private:
	TSharedRef<FSvServerHttp> Http;
};

/**
 * Studio player sign-in from your backend: sign players in with your own ids, import players, erase players, and the
 * player-connect and player-server calls. For a studio backend or an always-on server with an ORGANIZATION key, never
 * a game client: the key that signs players in must not ship in a build players have. Reach it with Client->Players().
 * Every future completes on the game thread.
 */
class SPLATTERVAULTSERVER_API FSvServerPlayers
{
public:
	explicit FSvServerPlayers(const TSharedRef<FSvServerHttp>& InHttp);

	/** Owned by the client: never copied. A reference to it lives only as long as the client. */
	FSvServerPlayers(const FSvServerPlayers&) = delete;
	FSvServerPlayers& operator=(const FSvServerPlayers&) = delete;

	/** Connect a player's SplatterVault account: Start, then Exchange on their return. */
	FSvServerPlayerConnect& Connect() { return ConnectApi; }

	/** Servers for a connected player, paid from their SplatterVault account: Start, List, Stop. */
	FSvServerPlayerServers& Servers() { return ServersApi; }

	/**
	 * Signs a player in with your own id for them (ExternalId, 1 to 128 visible ASCII characters) and answers a player
	 * token (about an hour) to hand to that player's game client. The same ExternalId is always the same player. The key
	 * needs org:issue_player_tokens; the game's "studio" sign-in must be on. Never sent again by the SDK (a sign-in that
	 * got no answer says OutcomeUnknown). POST /player-auth/studio.
	 */
	TSvFuture<FSvPlayerSignIn> SignIn(const FSvSignInRequest& Body, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Imports players from other systems (at most 1,000 rows, 1 MB): their identities, emails, bcrypt password hashes
	 * and names. DryRun writes nothing; the same rows again change nothing, so the SDK sends this call again after a
	 * failure that may pass. Each send may take up to 120 s. The key needs org:import_players. POST /player-auth/studio/import.
	 */
	TSvFuture<FSvPlayerImportReport> Import(const FSvPlayerImportRequest& Body, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Erases a player and everything every studio service keeps about them (identities, data in every game, store
	 * holdings). It cannot be undone; their tokens stop working. Completes when erased (204). Never sent again by the
	 * SDK. The key needs org:issue_player_tokens. DELETE /player-auth/studio/players/{playerId}.
	 */
	TSvFuture<FSvVoid> Erase(const FString& PlayerId, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Whether a player is connected, their spending this month and whether a server can start now (CanStart). BuyUrl
	 * is a page where the player buys credits, and NeedsCredits is true when their credits are low: show them the link
	 * before they try to start. A player who is not connected is Connected false, not an error.
	 * GET /studio/players/{playerId}/connection.
	 */
	TSvFuture<FSvPlayerConnection> Connection(const FString& PlayerId, int64 GameId, const FSvRequestOptions& Options = FSvRequestOptions());

private:
	TSharedRef<FSvServerHttp> Http;
	FSvServerPlayerConnect ConnectApi;
	FSvServerPlayerServers ServersApi;
};
