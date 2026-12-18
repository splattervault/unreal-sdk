// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvStudioPlayers.h"

#include "SvServerCalls.h"
#include "SvServerHttp.h"
#include "SvStudioPlayerJson.h"

using namespace SvServerCalls;

namespace
{
	using FQuery = TArray<TPair<FString, FString>>;

	bool IsBlank(const FString& Text)
	{
		return Text.TrimStartAndEnd().IsEmpty();
	}

	/**
	 * The messages below name the limit, never the value: a code, a state or a link is a secret and must not reach an
	 * error or a log.
	 */
	bool CheckPlayerId(const FString& PlayerId, FString& OutError)
	{
		if (IsBlank(PlayerId))
		{
			OutError = TEXT("playerId must be the player's SplatterVault player id (a non-empty string)");
			return false;
		}
		return true;
	}

	bool CheckGameId(int64 GameId, FString& OutError)
	{
		if (GameId <= 0)
		{
			OutError = TEXT("gameId must be your game's id (a positive number)");
			return false;
		}
		return true;
	}

	bool CheckName(const FString& Name, const TCHAR* Field, FString& OutError)
	{
		if (IsBlank(Name))
		{
			OutError = FString(Field) + TEXT(" is required");
			return false;
		}
		if (Name.TrimStartAndEnd().Len() > SvPlayerLimits::MaxNameLength)
		{
			OutError = FString::Printf(TEXT("%s is at most %d characters"), Field, SvPlayerLimits::MaxNameLength);
			return false;
		}
		return true;
	}

	FSvServerCall PlayerCall(const TCHAR* OperationId, const FString& PlayerId)
	{
		return At(OperationId, TEXT("playerId"), PlayerId);
	}

	bool ConnectStartBody(const FSvPlayerConnectStartRequest& V, FString& OutJson, FString& OutError)
	{
		if (!CheckGameId(V.GameId, OutError)) return false;
		if (IsBlank(V.PlayerId)) { OutError = TEXT("playerId is required"); return false; }
		if (!CheckName(V.PlayerDisplayName, TEXT("playerDisplayName"), OutError)) return false;
		if (IsBlank(V.RedirectUri)) { OutError = TEXT("redirectUri is required"); return false; }
		if (IsBlank(V.State)) { OutError = TEXT("state is required"); return false; }
		if (V.State.Len() < SvPlayerLimits::MinStateLength || V.State.Len() > SvPlayerLimits::MaxStateLength)
		{
			OutError = FString::Printf(TEXT("state is %d to %d characters: a random value for each link, tied to the player's browser session"),
				SvPlayerLimits::MinStateLength, SvPlayerLimits::MaxStateLength);
			return false;
		}
		if (V.HasSuggestedMonthlyLimit && (V.SuggestedMonthlyLimit < SvPlayerLimits::MinMonthlyLimit || V.SuggestedMonthlyLimit > SvPlayerLimits::MaxMonthlyLimit))
		{
			OutError = FString::Printf(TEXT("suggestedMonthlyLimit is %d to %d credits (or leave it unset)"), SvPlayerLimits::MinMonthlyLimit, SvPlayerLimits::MaxMonthlyLimit);
			return false;
		}
		OutJson = SvServerJson::WriteBody(V);
		return true;
	}

	bool ServerStartBody(const FSvPlayerServerStartRequest& V, FString& OutJson, FString& OutError)
	{
		if (!CheckGameId(V.GameId, OutError)) return false;
		if (V.ServerSizeId <= 0)
		{
			OutError = TEXT("serverSizeId must be one of the game's server sizes (a positive number)");
			return false;
		}
		if (!V.RequestedArea.IsEmpty() && IsBlank(V.RequestedArea))
		{
			OutError = TEXT("requestedArea must be an area id such as \"us-east\" (or leave it empty)");
			return false;
		}
		if (!V.FriendlyName.IsEmpty() && !CheckName(V.FriendlyName, TEXT("friendlyName"), OutError)) return false;
		for (const TPair<FString, FString>& Arg : V.LaunchArgs)
		{
			if (IsBlank(Arg.Key))
			{
				OutError = TEXT("launchArgs must not hold a blank flag");
				return false;
			}
		}
		if (V.HasIdleTimeoutMinutes && (V.IdleTimeoutMinutes < SvPlayerLimits::MinIdleTimeoutMinutes || V.IdleTimeoutMinutes > SvPlayerLimits::MaxIdleTimeoutMinutes))
		{
			OutError = FString::Printf(TEXT("idleTimeoutMinutes is %d to %d (or leave it unset)"), SvPlayerLimits::MinIdleTimeoutMinutes, SvPlayerLimits::MaxIdleTimeoutMinutes);
			return false;
		}
		OutJson = SvServerJson::WriteBody(V);
		return true;
	}
}

// ─── Connect ────────────────────────────────────────────────────────────────────────────────────────────────────────

FSvServerPlayerConnect::FSvServerPlayerConnect(const TSharedRef<FSvServerHttp>& InHttp)
	: Http(InHttp)
{
}

TSvFuture<FSvPlayerConnectStart> FSvServerPlayerConnect::Start(const FSvPlayerConnectStartRequest& Body, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("playerServers.connect.start");
	FString Json, Error;
	if (!ConnectStartBody(Body, Json, Error)) return Failed<FSvPlayerConnectStart>(Refused(Error, Op));
	FSvServerCall C;
	C.OperationId = Op;
	C.BodyJson = Json;
	return SendObject<FSvPlayerConnectStart>(Http, C, Options);
}

TSvFuture<FSvPlayerConnection> FSvServerPlayerConnect::Exchange(const FSvPlayerConnectExchangeRequest& Body, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("playerServers.connect.exchange");
	if (IsBlank(Body.Code)) return Failed<FSvPlayerConnection>(Refused(TEXT("code is required"), Op));
	if (IsBlank(Body.RedirectUri)) return Failed<FSvPlayerConnection>(Refused(TEXT("redirectUri is required"), Op));
	FSvServerCall C;
	C.OperationId = Op;
	C.BodyJson = SvServerJson::WriteBody(Body);
	return SendObject<FSvPlayerConnection>(Http, C, Options);
}

// ─── Servers ────────────────────────────────────────────────────────────────────────────────────────────────────────

FSvServerPlayerServers::FSvServerPlayerServers(const TSharedRef<FSvServerHttp>& InHttp)
	: Http(InHttp)
{
}

TSvFuture<FSvStartedPlayerServer> FSvServerPlayerServers::Start(const FString& PlayerId, const FSvPlayerServerStartRequest& Body, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("playerServers.start");
	FSvServerCall C = PlayerCall(Op, PlayerId);
	FString Json, Error;
	if (!ServerStartBody(Body, Json, Error) || !CheckPlayerId(PlayerId, Error)) return Failed<FSvStartedPlayerServer>(Refused(Error, Op, C.PathParams));
	C.BodyJson = Json;
	return SendObject<FSvStartedPlayerServer>(Http, C, Options);
}

TSvFuture<TArray<FSvPlayerServerSummary>> FSvServerPlayerServers::List(const FString& PlayerId, int64 GameId, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("playerServers.list");
	FSvServerCall C = PlayerCall(Op, PlayerId);
	FString Error;
	if (!CheckGameId(GameId, Error) || !CheckPlayerId(PlayerId, Error)) return Failed<TArray<FSvPlayerServerSummary>>(Refused(Error, Op, C.PathParams));
	C.Query.Emplace(TEXT("gameId"), Id(GameId));
	return SendArray<FSvPlayerServerSummary>(Http, C, Options);
}

TSvFuture<FSvStopPlayerServerResult> FSvServerPlayerServers::Stop(const FString& PlayerId, int64 SessionId, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("playerServers.stop");
	FSvServerCall C = PlayerCall(Op, PlayerId);
	C.PathParams.Add(TEXT("sessionId"), Id(SessionId));
	FString Error;
	if (SessionId <= 0)
	{
		Error = TEXT("sessionId must be the server's id from the start (a positive number)");
	}
	else
	{
		CheckPlayerId(PlayerId, Error);
	}
	if (!Error.IsEmpty()) return Failed<FSvStopPlayerServerResult>(Refused(Error, Op, C.PathParams));
	// An empty object, as the Unity SDK sends.
	C.BodyJson = TEXT("{}");
	return SendObject<FSvStopPlayerServerResult>(Http, C, Options);
}

// ─── Players ────────────────────────────────────────────────────────────────────────────────────────────────────────

FSvServerPlayers::FSvServerPlayers(const TSharedRef<FSvServerHttp>& InHttp)
	: Http(InHttp)
	, ConnectApi(InHttp)
	, ServersApi(InHttp)
{
}

TSvFuture<FSvPlayerSignIn> FSvServerPlayers::SignIn(const FSvSignInRequest& Body, const FSvRequestOptions& Options)
{
	FSvServerCall C;
	C.OperationId = TEXT("playerAuth.studio.signIn");
	C.BodyJson = SvServerJson::WriteBody(Body);
	return SendObject<FSvPlayerSignIn>(Http, C, Options);
}

TSvFuture<FSvPlayerImportReport> FSvServerPlayers::Import(const FSvPlayerImportRequest& Body, const FSvRequestOptions& Options)
{
	FSvServerCall C;
	C.OperationId = TEXT("playerAuth.studio.importPlayers");
	C.BodyJson = SvServerJson::WriteBody(Body);
	return SendObject<FSvPlayerImportReport>(Http, C, Options);
}

TSvFuture<FSvVoid> FSvServerPlayers::Erase(const FString& PlayerId, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("playerAuth.studio.erasePlayer");
	FSvServerCall C = PlayerCall(Op, PlayerId);
	FString Error;
	if (!CheckPlayerId(PlayerId, Error)) return Failed<FSvVoid>(Refused(Error, Op, C.PathParams));
	return SendNoContent(Http, C, Options);
}

TSvFuture<FSvPlayerConnection> FSvServerPlayers::Connection(const FString& PlayerId, int64 GameId, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("playerServers.connection");
	FSvServerCall C = PlayerCall(Op, PlayerId);
	FString Error;
	if (!CheckGameId(GameId, Error) || !CheckPlayerId(PlayerId, Error)) return Failed<FSvPlayerConnection>(Refused(Error, Op, C.PathParams));
	C.Query.Emplace(TEXT("gameId"), Id(GameId));
	return SendObject<FSvPlayerConnection>(Http, C, Options);
}
#endif
