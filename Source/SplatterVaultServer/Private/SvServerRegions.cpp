// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerRegions.h"

#include "SvServerCalls.h"
#include "SvServerHttp.h"
#include "SvServerRegionBillingJson.h"

using namespace SvServerCalls;

namespace
{
	using FQuery = TArray<TPair<FString, FString>>;

	bool IsBlank(const FString& Text)
	{
		return Text.TrimStartAndEnd().IsEmpty();
	}

	FSvServerCall Call(const TCHAR* OperationId, const FString& BodyJson = FString(), FQuery Query = FQuery())
	{
		FSvServerCall C;
		C.OperationId = OperationId;
		C.BodyJson = BodyJson;
		C.Query = MoveTemp(Query);
		return C;
	}

	/** The body of Nearest, or why it is refused (Node regions.nearest, Unity GetNearestRegionsAsync). */
	bool NearestBody(const TArray<FString>& Ips, FString& OutJson, FString& OutError)
	{
		if (Ips.Num() > SvRegionLimits::MaxPlayerIps)
		{
			OutError = FString::Printf(TEXT("playerIps holds at most %d addresses (got %d)"), SvRegionLimits::MaxPlayerIps, Ips.Num());
			return false;
		}
		for (const FString& Ip : Ips)
		{
			if (IsBlank(Ip))
			{
				OutError = TEXT("playerIps must hold IP address strings, not blank text");
				return false;
			}
		}
		SvServerJson::FObjectWriter W;
		W.StringArrayIfSet(TEXT("playerIps"), Ips);
		OutJson = W.Close();
		return true;
	}

	/** The body of PlayerAreas, or why it is refused (Node regions.playerAreas; Unity PlayerAreasRequest.Validate). */
	bool PlayerAreasBody(const TArray<FString>& Ips, const TArray<FString>& Areas, FString& OutJson, FString& OutError)
	{
		if (Ips.Num() < 1 || Ips.Num() > SvRegionLimits::MaxPlayerAreaIps)
		{
			OutError = FString::Printf(TEXT("playerIps holds 1 to %d addresses (got %d)"), SvRegionLimits::MaxPlayerAreaIps, Ips.Num());
			return false;
		}
		for (const FString& Ip : Ips)
		{
			if (IsBlank(Ip))
			{
				OutError = TEXT("playerIps must not hold a blank address");
				return false;
			}
		}
		if (Areas.Num() > SvRegionLimits::MaxPlayerAreaList)
		{
			OutError = FString::Printf(TEXT("areas holds 1 to %d area ids (got %d)"), SvRegionLimits::MaxPlayerAreaList, Areas.Num());
			return false;
		}
		for (const FString& Area : Areas)
		{
			if (IsBlank(Area))
			{
				OutError = TEXT("areas must not hold a blank area id");
				return false;
			}
		}
		SvServerJson::FObjectWriter W;
		W.StringArrayIfSet(TEXT("playerIps"), Ips);
		W.StringArrayIfSet(TEXT("areas"), Areas);
		OutJson = W.Close();
		return true;
	}

	bool CheckId(bool bHas, int64 Value, const TCHAR* Name, FString& OutError)
	{
		if (bHas && Value < 1)
		{
			OutError = FString::Printf(TEXT("%s must be a positive integer"), Name);
			return false;
		}
		return true;
	}

	FString OptionalId(bool bHas, int64 Value)
	{
		return bHas ? Id(Value) : FString();
	}
}

FSvServerRegions::FSvServerRegions(const TSharedRef<FSvServerHttp>& InHttp)
	: Http(InHttp)
{
}

TSvFuture<FSvNearestRegionsAnswer> FSvServerRegions::Nearest(const TArray<FString>& PlayerIps, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("regions.nearest");
	FString Json, Error;
	if (!NearestBody(PlayerIps, Json, Error)) return Failed<FSvNearestRegionsAnswer>(Refused(Error, Op));
	return SendObject<FSvNearestRegionsAnswer>(Http, Call(Op, Json), Options);
}

TSvFuture<FSvPlayerAreasAnswer> FSvServerRegions::PlayerAreas(const TArray<FString>& PlayerIps, const TArray<FString>& AreaIds, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("regions.playerAreas");
	FString Json, Error;
	if (!PlayerAreasBody(PlayerIps, AreaIds, Json, Error)) return Failed<FSvPlayerAreasAnswer>(Refused(Error, Op));
	return SendObject<FSvPlayerAreasAnswer>(Http, Call(Op, Json), Options);
}

TSvFuture<FSvPlayerAreaInfo> FSvServerRegions::PlayerArea(const FString& PlayerIp, const TArray<FString>& AreaIds, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("regions.playerAreas");
	TArray<FString> Ips;
	Ips.Add(PlayerIp);
	FString Json, Error;
	if (!PlayerAreasBody(Ips, AreaIds, Json, Error)) return Failed<FSvPlayerAreaInfo>(Refused(Error, Op));
	// The one entry of the answer (Unity: no entry is an error, here invalid_response).
	return Send<FSvPlayerAreaInfo>(Http, Call(Op, Json), Options, [](const FString& Body, FSvPlayerAreaInfo& Out)
	{
		FSvPlayerAreasAnswer Answer;
		if (!SvServerJson::ReadText(Body, Answer) || Answer.Players.Num() == 0) return false;
		Out = MoveTemp(Answer.Players[0]);
		return true;
	}, TEXT("an object with one player entry"));
}

TSvFuture<FSvReadyTimesAnswer> FSvServerRegions::ReadyTimes(const FSvReadyTimesGame& Game, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("regions.readyTimes");
	FString Error;
	if (Game.GameKey.IsEmpty() && !Game.HasGameTypeConfigId)
	{
		Error = TEXT("name the game: GameKey or GameTypeConfigId");
	}
	else if (!Game.GameKey.IsEmpty() && IsBlank(Game.GameKey))
	{
		Error = TEXT("gameKey must be your game's key (a non-empty string)");
	}
	else
	{
		CheckId(Game.HasGameTypeConfigId, Game.GameTypeConfigId, TEXT("gameTypeConfigId"), Error)
			&& CheckId(Game.HasOrganizationId, Game.OrganizationId, TEXT("organizationId"), Error)
			&& CheckId(Game.HasServerSizeId, Game.ServerSizeId, TEXT("serverSizeId"), Error);
	}
	if (!Error.IsEmpty()) return Failed<FSvReadyTimesAnswer>(Refused(Error, Op));

	FQuery Q;
	Q.Emplace(TEXT("gameTypeConfigId"), OptionalId(Game.HasGameTypeConfigId, Game.GameTypeConfigId));
	Q.Emplace(TEXT("gameKey"), Game.GameKey);
	Q.Emplace(TEXT("organizationId"), OptionalId(Game.HasOrganizationId, Game.OrganizationId));
	Q.Emplace(TEXT("serverSizeId"), OptionalId(Game.HasServerSizeId, Game.ServerSizeId));
	Q.Emplace(TEXT("live"), Game.HasLive ? FString(Game.Live ? TEXT("true") : TEXT("false")) : FString());
	return SendObject<FSvReadyTimesAnswer>(Http, Call(Op, FString(), MoveTemp(Q)), Options);
}

TSvFuture<FSvRegionAreasAnswer> FSvServerRegions::Areas(const FSvAreasQuery& Query, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("regions.areas");
	FString Error;
	if (!Query.GameKey.IsEmpty() && IsBlank(Query.GameKey))
	{
		Error = TEXT("gameKey must be your game's key (a non-empty string)");
	}
	else if (!Query.For.IsEmpty() && Query.For != TEXT("sessions") && Query.For != TEXT("pools"))
	{
		Error = TEXT("for must be \"sessions\" or \"pools\"");
	}
	if (!Error.IsEmpty()) return Failed<FSvRegionAreasAnswer>(Refused(Error, Op));

	const bool bPools = Query.For == TEXT("pools");
	FQuery Q;
	Q.Emplace(TEXT("gameKey"), Query.GameKey);
	Q.Emplace(TEXT("for"), bPools ? FString(TEXT("pools")) : FString());
	FSvServerCall C = Call(Op, FString(), MoveTemp(Q));
	// The key only changes a game's list (a private game's own regions): sent only with a game key and never for pools,
	// whatever Query.bWithKey says (Node and Unity).
	C.bWithKey = !bPools && !Query.GameKey.IsEmpty();
	return SendObject<FSvRegionAreasAnswer>(Http, C, Options);
}
#endif
