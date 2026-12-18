// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "SplatterVaultServerModule.h"

#include "CoreMinimal.h"
#include "SvResult.h"
#include "SvServerOptions.h"
#include "SvStudioDataTypes.h"

class FSvServerHttp;

/** The limits the player-data calls check before sending (the API's own, as Unity documents them). */
namespace SvStudioDataLimits
{
	/** Refs of one Resolve. */
	inline constexpr int32 MaxResolveRefs = 100;
	/** Ops of one Update or UpdateGameData, and of one player in a WriteMany. */
	inline constexpr int32 MaxOpsPerPlayer = 100;
	/** Ops in all of one WriteMany. */
	inline constexpr int32 MaxWriteManyOps = 1000;
	/** Players of one GetMany, and writes of one WriteMany. */
	inline constexpr int32 MaxPlayers = 100;
	/** Keys of one GetMany. */
	inline constexpr int32 MaxGetManyKeys = 50;
	/** Keys of one Get or GetGameData. */
	inline constexpr int32 MaxReadKeys = 100;
	/** Rows of one Import. */
	inline constexpr int32 MaxImportRows = 1000;
}

/**
 * Player data from your backend (Client->PlayerData(), the Node SDK's sv.playerData): each player's stores ("player",
 * "readonly", "internal") and the game's own data ("public", "internal"), with versions for safe concurrent changes
 * (IfVersion). For an always-on server, a studio backend or editor tools with an ORGANIZATION key, never a match room or
 * a game client. Every future completes on the game thread. A value over a limit fails with invalid_argument and nothing
 * is sent.
 *
 * Writes are all or nothing. The SDK sends a write again only when every op carries IfVersion, and only after an answer
 * that proves nothing was applied (408, 429, 503). After no answer, a timeout, a 500, 502 or 504 the write may or may
 * not have been applied: the error has OutcomeUnknown true and the write is not sent again. Then read the key again: if
 * its version moved and the value is the one you wrote, your write was applied; do not simply apply your change again
 * on top of it. Cancelling a write already sent may still leave it applied. Data writes have no idempotency key.
 */
class SPLATTERVAULTSERVER_API FSvServerPlayerData
{
public:
	explicit FSvServerPlayerData(const TSharedRef<FSvServerHttp>& InHttp);

	/** Owned by the client: never copied. A reference to it lives only as long as the client. */
	FSvServerPlayerData(const FSvServerPlayerData&) = delete;
	FSvServerPlayerData& operator=(const FSvServerPlayerData&) = delete;

	/**
	 * SplatterVault player ids for the ids other systems know your players by (1 to 100 refs). A ref with PlayerId set is
	 * sent as that bare id; any other needs Provider and ProviderId. The answer's Id is empty for refs nobody holds. A
	 * lookup only: nobody is created. POST /studio-data/games/{gameId}/players/resolve.
	 */
	TSvFuture<FSvResolvePlayersAnswer> Resolve(int64 GameId, const TArray<FSvStudioPlayerRef>& Refs, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * One player's data in a game, by store and key. The default query reads everything.
	 * GET /studio-data/games/{gameId}/players/{playerId}/data.
	 */
	TSvFuture<FSvStudioPlayerDataAnswer> Get(int64 GameId, const FString& PlayerId, const FSvStudioDataReadQuery& Query = FSvStudioDataReadQuery(),
		const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Changes one player's data: 1 to 100 ops (set, delete, inc), all or nothing. A failed IfVersion is version_conflict
	 * with the current versions in the error's details. Sent again by the SDK only when every op has an IfVersion (see the
	 * class remarks). PATCH /studio-data/games/{gameId}/players/{playerId}/data.
	 */
	TSvFuture<FSvStudioDataOpResults> Update(int64 GameId, const FString& PlayerId, const TArray<FSvStudioDataOp>& Ops, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Deletes all of one player's data in a game; the player stays. Completes when done, also when there was nothing. Safe
	 * to send again, so the SDK does. DELETE /studio-data/games/{gameId}/players/{playerId}/data.
	 */
	TSvFuture<FSvVoid> Clear(int64 GameId, const FString& PlayerId, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Several players' data: 1 to 100 players and at most 50 keys; the answer's NotFound lists ids of no live player.
	 * A non-empty Stores or Keys filters; HasStores / HasKeys set with an empty list is refused. POST /studio-data/games/{gameId}/data/get.
	 */
	TSvFuture<FSvPlayersDataAnswer> GetMany(int64 GameId, const FSvPlayersDataRequest& Request, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Changes several players' data atomically: 1 to 100 players, 1 to 100 ops each and at most 1,000 ops in all, all or
	 * nothing across every player. Sent again by the SDK only when every op of every player has an IfVersion.
	 * POST /studio-data/games/{gameId}/data/write.
	 */
	TSvFuture<FSvPlayersWriteAnswer> WriteMany(int64 GameId, const FSvPlayersWriteRequest& Request, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * The game's own data: "public" (players can read it) and "internal" (only your backend).
	 * GET /studio-data/games/{gameId}/game-data.
	 */
	TSvFuture<FSvStudioGameDataAnswer> GetGameData(int64 GameId, const FSvStudioDataReadQuery& Query = FSvStudioDataReadQuery(),
		const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Changes the game's data: set and delete, 1 to 100 ops, values at most 256 KiB. Players read "public" within 30
	 * seconds. Sent again by the SDK only when every op has an IfVersion. PATCH /studio-data/games/{gameId}/game-data.
	 */
	TSvFuture<FSvStudioDataOpResults> UpdateGameData(int64 GameId, const TArray<FSvStudioGameDataOp>& Ops, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Imports player and game data: 1 to 1,000 rows (8 MiB at most). DryRun true writes nothing. The same rows again
	 * change nothing, so the SDK sends it again after a failure that may pass. Each send may take up to 120 s.
	 * POST /studio-data/games/{gameId}/import.
	 */
	TSvFuture<FSvDataImportReport> Import(int64 GameId, const FSvDataImportRequest& Request, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * One page (oldest first, 500 at most) of your organization's erased players, for deleting what you keep about them.
	 * Store the answer's Next and pass it back as the cursor; More true means call again now. Give Since or SinceTime,
	 * not both (for the very first call only: a Cursor takes precedence). GET /studio-data/erased-players.
	 */
	TSvFuture<FSvErasedPlayersPage> ListErasedPlayers(const FSvErasedPlayersQuery& Query = FSvErasedPlayersQuery(), const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Every page of erased players from the cursor (or since time), one call per page, handing each to OnPage on the game
	 * thread. Stops when OnPage returns false (the future is then a success: you chose to stop) or a page says More false.
	 * Save each page's Next once you have handled it, and start there next time (poll every few minutes). A failed call
	 * fails the future with its error (no later page is read); a page that says More but gives no new cursor is still
	 * handed over, then the future fails with invalid_response (a walk is never ended quietly on a lost cursor). Cancel
	 * in Options completes the future with aborted. OnPage is required.
	 */
	TSvFuture<FSvVoid> ErasedPlayerPages(const FSvErasedPlayersQuery& Query, TFunction<bool(const FSvErasedPlayersPage&)> OnPage,
		const FSvRequestOptions& Options = FSvRequestOptions());

private:
	TSharedRef<FSvServerHttp> Http;
};
