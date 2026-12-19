// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerOperations.h"

namespace
{
	// The rows of the Node SDK's src/operations.ts (v0.8.0 plus sessions.deletePending, unreleased), in its order. bRead
	// is true for every GET and for the POSTs Node marks read: true (Unity: Read = read || GET). Timeouts: 60 = SLOW,
	// 120 = IMPORT.
	const FSvOperationSpec GOperations[] = {
	{TEXT("sessions.createCredit"), TEXT("POST"), TEXT("/credits/sessions"), ESvServerRetry::Never, 60, false, false, false},
	{TEXT("sessions.listCredit"), TEXT("GET"), TEXT("/credits/sessions"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("sessions.stopCredit"), TEXT("POST"), TEXT("/credits/sessions/{sessionId}/stop"), ESvServerRetry::Never, 60, false, false, false},
	{TEXT("sessions.renameCredit"), TEXT("PUT"), TEXT("/credits/sessions/{sessionId}/friendly-name"), ESvServerRetry::Never, 0, false, false, false},
	{TEXT("sessions.rescheduleCredit"), TEXT("PUT"), TEXT("/credits/sessions/{sessionId}/schedule"), ESvServerRetry::Never, 0, false, false, false},
	{TEXT("sessions.cancelScheduledCredit"), TEXT("POST"), TEXT("/credits/sessions/{sessionId}/cancel-schedule"), ESvServerRetry::Never, 0, false, false, false},
	{TEXT("sessions.createSubscription"), TEXT("POST"), TEXT("/subscriptions/sessions"), ESvServerRetry::Never, 60, false, false, false},
	{TEXT("sessions.listSubscription"), TEXT("GET"), TEXT("/subscriptions/sessions"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("sessions.stopSubscription"), TEXT("POST"), TEXT("/subscriptions/sessions/{sessionId}/stop"), ESvServerRetry::Never, 60, false, false, false},
	{TEXT("sessions.renameSubscription"), TEXT("PUT"), TEXT("/subscriptions/sessions/{sessionId}/friendly-name"), ESvServerRetry::Never, 0, false, false, false},
	{TEXT("sessions.rescheduleSubscription"), TEXT("PUT"), TEXT("/subscriptions/sessions/{sessionId}/schedule"), ESvServerRetry::Never, 0, false, false, false},
	{TEXT("sessions.cancelScheduledSubscription"), TEXT("POST"), TEXT("/subscriptions/sessions/{sessionId}/cancel-schedule"), ESvServerRetry::Never, 0, false, false, false},
	{TEXT("sessions.deletePending"), TEXT("DELETE"), TEXT("/subscriptions/sessions/{sessionId}"), ESvServerRetry::Never, 60, false, false, false},
	{TEXT("sessions.listMine"), TEXT("GET"), TEXT("/game-sessions/my-sessions"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("sessions.get"), TEXT("GET"), TEXT("/game-sessions/{id}"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("games.getConfigurableArgs"), TEXT("GET"), TEXT("/game-types/{id}/configurable-args"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("serverPools.claim"), TEXT("POST"), TEXT("/server-pools/{id}/claim"), ESvServerRetry::Never, 60, false, false, false},
	{TEXT("serverPools.list"), TEXT("GET"), TEXT("/server-pools"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("regions.nearest"), TEXT("POST"), TEXT("/regions/nearest"), ESvServerRetry::Safe, 0, true, true, false},
	{TEXT("regions.playerAreas"), TEXT("POST"), TEXT("/regions/player-areas"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("regions.readyTimes"), TEXT("GET"), TEXT("/regions/ready-times"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("regions.areas"), TEXT("GET"), TEXT("/regions/areas"), ESvServerRetry::Safe, 0, true, true, true},
	{TEXT("billing.getCredits"), TEXT("GET"), TEXT("/credits"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("billing.getCreditStats"), TEXT("GET"), TEXT("/credits/stats"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("billing.getKeyOrgCredits"), TEXT("GET"), TEXT("/org/credits"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("billing.getKeyOrgSubscriptions"), TEXT("GET"), TEXT("/org/subscription"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("billing.getOrgCredits"), TEXT("GET"), TEXT("/organizations/{orgId}/credits"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("billing.getOrgSubscription"), TEXT("GET"), TEXT("/organizations/{orgId}/subscription"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("billing.getSubscriptions"), TEXT("GET"), TEXT("/subscriptions"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("billing.getUsage"), TEXT("GET"), TEXT("/subscriptions/usage"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("playerAuth.studio.signIn"), TEXT("POST"), TEXT("/player-auth/studio"), ESvServerRetry::Never, 0, false, false, false},
	{TEXT("playerAuth.studio.importPlayers"), TEXT("POST"), TEXT("/player-auth/studio/import"), ESvServerRetry::Safe, 120, false, false, false},
	{TEXT("playerAuth.studio.erasePlayer"), TEXT("DELETE"), TEXT("/player-auth/studio/players/{playerId}"), ESvServerRetry::Never, 0, false, false, false},
	{TEXT("playerServers.connect.start"), TEXT("POST"), TEXT("/studio/player-connect"), ESvServerRetry::Never, 0, false, false, false},
	{TEXT("playerServers.connect.exchange"), TEXT("POST"), TEXT("/studio/player-connect/exchange"), ESvServerRetry::Never, 0, false, false, false},
	{TEXT("playerServers.connection"), TEXT("GET"), TEXT("/studio/players/{playerId}/connection"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("playerServers.start"), TEXT("POST"), TEXT("/studio/players/{playerId}/servers"), ESvServerRetry::Never, 60, false, false, false},
	{TEXT("playerServers.list"), TEXT("GET"), TEXT("/studio/players/{playerId}/servers"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("playerServers.stop"), TEXT("POST"), TEXT("/studio/players/{playerId}/servers/{sessionId}/stop"), ESvServerRetry::Never, 60, false, false, false},
	{TEXT("studioData.resolvePlayers"), TEXT("POST"), TEXT("/studio-data/games/{gameId}/players/resolve"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("studioData.getPlayerData"), TEXT("GET"), TEXT("/studio-data/games/{gameId}/players/{playerId}/data"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("studioData.updatePlayerData"), TEXT("PATCH"), TEXT("/studio-data/games/{gameId}/players/{playerId}/data"), ESvServerRetry::IfVersion, 0, false, false, false},
	{TEXT("studioData.clearPlayerData"), TEXT("DELETE"), TEXT("/studio-data/games/{gameId}/players/{playerId}/data"), ESvServerRetry::Safe, 0, false, false, false},
	{TEXT("studioData.getPlayersData"), TEXT("POST"), TEXT("/studio-data/games/{gameId}/data/get"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("studioData.writePlayersData"), TEXT("POST"), TEXT("/studio-data/games/{gameId}/data/write"), ESvServerRetry::IfVersion, 0, false, false, false},
	{TEXT("studioData.getGameData"), TEXT("GET"), TEXT("/studio-data/games/{gameId}/game-data"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("studioData.updateGameData"), TEXT("PATCH"), TEXT("/studio-data/games/{gameId}/game-data"), ESvServerRetry::IfVersion, 0, false, false, false},
	{TEXT("studioData.importData"), TEXT("POST"), TEXT("/studio-data/games/{gameId}/import"), ESvServerRetry::Safe, 120, false, false, false},
	{TEXT("studioData.listErasedPlayers"), TEXT("GET"), TEXT("/studio-data/erased-players"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("store.studio.getCatalog"), TEXT("GET"), TEXT("/store/studio/catalog"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("store.studio.getPlayer"), TEXT("GET"), TEXT("/store/studio/players/{player}"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("store.studio.getPlayerHistory"), TEXT("GET"), TEXT("/store/studio/players/{player}/history"), ESvServerRetry::Safe, 0, true, false, false},
	{TEXT("store.studio.grant"), TEXT("POST"), TEXT("/store/studio/players/{player}/grants"), ESvServerRetry::IdempotencyKey, 0, false, false, false},
	{TEXT("store.studio.consume"), TEXT("POST"), TEXT("/store/studio/players/{player}/consume"), ESvServerRetry::IdempotencyKey, 0, false, false, false},
	{TEXT("store.studio.purchase"), TEXT("POST"), TEXT("/store/studio/players/{player}/purchases"), ESvServerRetry::IdempotencyKey, 0, false, false, false},
	{TEXT("store.studio.updateItem"), TEXT("PATCH"), TEXT("/store/studio/players/{player}/items/{instanceId}"), ESvServerRetry::IdempotencyKey, 0, false, false, false},
	{TEXT("store.studio.reverse"), TEXT("POST"), TEXT("/store/studio/players/{player}/reversals"), ESvServerRetry::IdempotencyKey, 0, false, false, false},
	{TEXT("store.studio.syncMetaPurchases"), TEXT("POST"), TEXT("/store/studio/players/{player}/platform-purchases/meta"), ESvServerRetry::Never, 0, false, false, false},
	{TEXT("store.studio.importCatalog"), TEXT("POST"), TEXT("/store/studio/imports/catalog"), ESvServerRetry::Safe, 120, false, false, false},
	{TEXT("store.studio.importHoldings"), TEXT("POST"), TEXT("/store/studio/imports/holdings"), ESvServerRetry::Safe, 120, false, false, false},
	};
}

TConstArrayView<FSvOperationSpec> SvServerOperations()
{
	return MakeArrayView(GOperations);
}

const FSvOperationSpec* SvFindOperation(const FString& Id)
{
	for (const FSvOperationSpec& Op : GOperations)
	{
		if (Id.Equals(Op.Id, ESearchCase::CaseSensitive)) return &Op;
	}
	return nullptr;
}
#endif
