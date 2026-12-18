// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "SplatterVaultServerModule.h"

#include "CoreMinimal.h"
#include "SvPlayerToken.h"
#include "SvResult.h"
#include "SvServerBilling.h"
#include "SvServerOptions.h"
#include "SvServerRegions.h"
#include "SvServerSessions.h"
#include "SvStudioData.h"
#include "SvStudioPlayers.h"
#include "SvStudioStore.h"

class FSvServerHttp;

/**
 * The keyed (organization API key) client for game servers and studio backends: the Node SDK 0.8.0's SplatterVault
 * class. Never ship it in a game client: the key is your organization's.
 *
 * @code
 * FSvServerClientOptions Options;
 * Options.ApiKey = Key; // from your server's environment (STUDIO_API_KEY), never from packaged config
 * FSvError Error;
 * TSharedPtr<FSplatterVaultServerClient> Sv = FSplatterVaultServerClient::Create(Options, Error);
 * FSvCreateCreditSessionRequest Body;
 * Body.GameTypeConfigKey = TEXT("my-game");
 * Body.Region = TEXT("AUTO");
 * Sv->Sessions().Create(Body).Next([Sv](const TSvResult<FSvServerSession>& R)
 * {
 *     if (R.IsOk()) Sv->Sessions().WaitUntilReady(R.GetValue().Id, FSvWaitUntilReadyOptions());
 * });
 * @endcode
 *
 * Every future completes once, on the game thread. Destroying the client completes the calls still in flight with
 * client_shutdown. The key never appears in a log line, an error or ToString.
 */
class SPLATTERVAULTSERVER_API FSplatterVaultServerClient : public TSharedFromThis<FSplatterVaultServerClient>
{
public:
	/**
	 * A client for Options (read now: later changes do not reach it). Null with OutError (Code not_configured, Status 0)
	 * when FSvServerClientOptions::Validate refuses them; the message never holds the key or the address.
	 */
	static TSharedPtr<FSplatterVaultServerClient> Create(const FSvServerClientOptions& Options, FSvError& OutError);

	/** Shuts the sender down: calls in flight complete with client_shutdown. */
	~FSplatterVaultServerClient();

	FSplatterVaultServerClient(const FSplatterVaultServerClient&) = delete;
	FSplatterVaultServerClient& operator=(const FSplatterVaultServerClient&) = delete;

	// The accessors answer references to sub-objects the client owns: they live only as long as the client (keep the
	// TSharedPtr, not the reference). The sub-objects cannot be copied.

	/** Game-server sessions (credit-billed; Sessions().Subscription() for subscription-billed). */
	FSvServerSessions& Sessions() { return SessionsApi; }

	/** Game types: the launch arguments a session may set. */
	FSvServerGames& Games() { return GamesApi; }

	/** Warm server pools. */
	FSvServerPools& ServerPools() { return PoolsApi; }

	/** Regions and areas: nearest region, player areas, ready times. */
	FSvServerRegions& Regions() { return RegionsApi; }

	/** Credits and subscriptions. */
	FSvServerBilling& Billing() { return BillingApi; }

	/** Studio players: sign-in, import, erase; Players().Connect() and Players().Servers() for a connected player's servers. */
	FSvServerPlayers& Players() { return PlayersApi; }

	/** Studio player data: each player's stores and the game's own data, with versions (IfVersion). */
	FSvServerPlayerData& PlayerData() { return PlayerDataApi; }

	/** The studio store: catalog, players' holdings and history, and changes applied once per Idempotency-Key. */
	FSvServerStore& Store() { return StoreApi; }

	/**
	 * Verifies a player token offline for GameId (a positive whole number as text), against the API's public keys
	 * (FSvPlayerTokenVerifier for this client's base URL and transport; no API key is sent). For a game server deciding
	 * whether to admit a player.
	 */
	TSvFuture<FSvPlayerTokenClaims> VerifyPlayerToken(const FString& Token, const FString& GameId);

	/** Names the API address only (never the key). */
	FString ToString() const;

private:
	explicit FSplatterVaultServerClient(const FSvServerClientOptions& Options);

	/**
	 * Each sub-object holds the shared sender: adding one is a member here, its line in the constructor and an accessor.
	 * ORDER MATTERS: members are built in declaration order, and every API member is built from Http, so each one must be
	 * declared AFTER Http (a member declared before it would get an unset sender).
	 */
	TSharedRef<FSvServerHttp> Http;
	FString BaseUrl;
	TSharedPtr<ISvHttpTransport> Transport;
	FSvServerSessions SessionsApi;
	FSvServerGames GamesApi;
	FSvServerPools PoolsApi;
	FSvServerRegions RegionsApi;
	FSvServerBilling BillingApi;
	FSvServerPlayers PlayersApi;
	FSvServerPlayerData PlayerDataApi;
	FSvServerStore StoreApi;
};
