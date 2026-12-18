// Copyright (c) SplatterVault. Licensed under the MIT License.
//
// SplatterVault server quick start (C++): a game server or studio backend creates the keyed client from the
// organization API key, starts a credit-billed game server, waits until it is ready, and checks a player's token.
// Copy what you need into YOUR SERVER code. The plugin's automation tests compile this file, so it stays correct.
//
// The key rules (see the README):
//  - The keyed client is in the SplatterVaultServer module, built for Server and Editor targets only (UE 5.5+).
//    Never put it in a game client.
//  - The key comes from the environment (STUDIO_API_KEY) or a secret file your host provides: never from an .ini
//    file, a packaged config file, source code, or the command line (the engine writes its command line to the log).
//  - Use one least-privilege key per purpose, and none at all on a match room (the game process a session runs).
//  - The key is never logged by the SDK: do not log it yourself either.

#pragma once

#if SV_SERVER_ENGINE_SUPPORTED

#include "SplatterVaultServerClient.h"

#include "HAL/PlatformMisc.h"

namespace SvServerSample
{
	/**
	 * Makes the keyed client. The key is read from the environment variable STUDIO_API_KEY only (GetEnv returns an
	 * empty string for one that is not set); never from the command line, which the engine logs. Null with OutError
	 * (not_configured) when there is no key or the options are refused. BaseUrl is empty for the default
	 * (https://splattervault.com/rest).
	 */
	inline TSharedPtr<FSplatterVaultServerClient> MakeClient(const TFunction<FString(const TCHAR*)>& GetEnv, const FString& BaseUrl, FSvError& OutError)
	{
		FSvServerClientOptions Options;
		Options.ApiKey = GetEnv(TEXT("STUDIO_API_KEY"));
		if (!BaseUrl.IsEmpty()) Options.BaseUrl = BaseUrl;
		return FSplatterVaultServerClient::Create(Options, OutError); // Validate runs inside: an empty key gives not_configured
	}

	/** The same, from this process's environment. */
	inline TSharedPtr<FSplatterVaultServerClient> MakeClientFromProcess(FSvError& OutError)
	{
		return MakeClient([](const TCHAR* Name) { return FPlatformMisc::GetEnvironmentVariable(Name); }, FString(), OutError);
	}

	/**
	 * Starts a credit session, waits until the game says it is ready, then checks PlayerToken for GameId (offline: no
	 * key is sent for that). Done(true) when every step worked. Log lines go to OnLine (never the key or a token).
	 * Keep Sv alive until Done runs: destroying the client completes calls in flight with client_shutdown.
	 */
	inline void RunServerQuickStart(TSharedRef<FSplatterVaultServerClient> Sv, const FString& GameTypeConfigKey, const FString& PlayerToken, const FString& GameId,
		TFunction<void(const FString&)> OnLine, TFunction<void(bool)> Done)
	{
		auto Fail = [OnLine, Done](const TCHAR* Step, const FSvError& Error)
		{
			// Branch on Error.Code (for example SvErrorCodes::OutcomeUnknown); show Error.ToString().
			OnLine(FString::Printf(TEXT("%s failed: %s"), Step, *Error.ToString()));
			Done(false);
		};

		// 1. Start a server for a match. Credits are billed per minute while it runs. The SDK never sends this one
		//    again by itself (a repeat would start a second server).
		FSvCreateCreditSessionRequest Body;
		Body.GameTypeConfigKey = GameTypeConfigKey;
		Body.Region = TEXT("NYC3");
		Body.FriendlyName = TEXT("Quick Start");
		Sv->Sessions().Create(Body).Next([Sv, PlayerToken, GameId, OnLine, Done, Fail](const TSvResult<FSvServerSession>& Created)
		{
			if (Created.IsError()) return Fail(TEXT("Create session"), Created.GetError());
			const int64 SessionId = Created.GetValue().Id;
			OnLine(FString::Printf(TEXT("Session %lld is %s"), SessionId, *Created.GetValue().Status));

			// 2. Wait until the GAME is ready (the default), and until players have an address to join.
			FSvWaitUntilReadyOptions Wait;
			Wait.WaitForConnection = true;
			Sv->Sessions().WaitUntilReady(SessionId, Wait).Next([Sv, PlayerToken, GameId, OnLine, Done, Fail](const TSvResult<FSvReadySession>& Ready)
			{
				if (Ready.IsError()) return Fail(TEXT("Wait until ready"), Ready.GetError()); // session_ended, wait_timeout, ...
				OnLine(FString::Printf(TEXT("Ready: players join %s:%d"), *Ready.GetValue().JoinHost, Ready.GetValue().JoinPort));

				// 3. Check a player's token before admitting them (offline, against SplatterVault's public keys).
				Sv->VerifyPlayerToken(PlayerToken, GameId).Next([OnLine, Done, Fail](const TSvResult<FSvPlayerTokenClaims>& Claims)
				{
					if (Claims.IsError()) return Fail(TEXT("Verify player token"), Claims.GetError()); // token_invalid, token_expired, keys_unavailable
					OnLine(FString::Printf(TEXT("Player %s signed in with %s"), *Claims.GetValue().PlayerId, *Claims.GetValue().SignInMethod));
					Done(true);
				});
			});
		});
	}
}

#endif // SV_SERVER_ENGINE_SUPPORTED
