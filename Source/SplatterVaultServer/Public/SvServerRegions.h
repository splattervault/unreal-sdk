// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "SplatterVaultServerModule.h"

#include "CoreMinimal.h"
#include "SvResult.h"
#include "SvServerOptions.h"
#include "SvServerRegionBillingTypes.h"

class FSvServerHttp;

/**
 * The regions SplatterVault runs game servers in, and the areas (such as us-east) that group them. Reach it with
 * Client->Regions(). Every future completes on the game thread. A value over its limit fails with invalid_argument and
 * nothing is sent.
 */
class SPLATTERVAULTSERVER_API FSvServerRegions
{
public:
	explicit FSvServerRegions(const TSharedRef<FSvServerHttp>& InHttp);

	/** Owned by the client: never copied. A reference to it lives only as long as the client. */
	FSvServerRegions(const FSvServerRegions&) = delete;
	FSvServerRegions& operator=(const FSvServerRegions&) = delete;

	/**
	 * Ranks the regions for a group of players, best first, by the rule of a session create's region "AUTO": the
	 * smallest mean distance to the players (by GeoIP), ties broken by the distance to the farthest. PlayerIps: the
	 * players' public addresses as your backend sees them (IPv4 or IPv6, at most SvRegionLimits::MaxPlayerIps = 32; used
	 * to rank, never stored); none: ranked from your server's own address (Basis says which).
	 *
	 * A public route: sent WITHOUT your API key. Rate limited to 120 requests a minute per calling address. POST /regions/nearest.
	 */
	TSvFuture<FSvNearestRegionsAnswer> Nearest(const TArray<FString>& PlayerIps = TArray<FString>(), const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Places players in the areas (us-east, europe, ...) by GeoIP, to queue them by area before you start a match.
	 * PlayerIps: 1 to SvRegionLimits::MaxPlayerAreaIps = 100 public addresses (never stored). Areas: 1 to 8 area ids to
	 * choose among (see Areas()); none: all of them. One entry per address, in the order sent.
	 *
	 * Needs your API key. Rate limited to 500 requests a minute per caller: batch up to 100 addresses in one call.
	 * POST /regions/player-areas.
	 */
	TSvFuture<FSvPlayerAreasAnswer> PlayerAreas(const TArray<FString>& PlayerIps, const TArray<FString>& AreaIds = TArray<FString>(),
		const FSvRequestOptions& Options = FSvRequestOptions());

	/** PlayerAreas for one address: that player's entry. POST /regions/player-areas. */
	TSvFuture<FSvPlayerAreaInfo> PlayerArea(const FString& PlayerIp, const TArray<FString>& AreaIds = TArray<FString>(),
		const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Typical time from starting a session to the game being ready, per region, for one game: show it next to each region
	 * in a picker. Needs your API key; the game must be one your key may start sessions on (else 404). Never cached; rate
	 * limited to 60 requests a minute per caller. GET /regions/ready-times.
	 */
	TSvFuture<FSvReadyTimesAnswer> ReadyTimes(const FSvReadyTimesGame& Game, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * The areas a session create's region may name, each with its id, label and region codes, in display order. A public
	 * route (rate limited to 120 requests a minute per address); the key is sent only with a Query.GameKey, for sessions
	 * (never for pools). GET /regions/areas.
	 */
	TSvFuture<FSvRegionAreasAnswer> Areas(const FSvAreasQuery& Query = FSvAreasQuery(), const FSvRequestOptions& Options = FSvRequestOptions());

private:
	TSharedRef<FSvServerHttp> Http;
};
