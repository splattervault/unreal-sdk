// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "SvGameServer.h"
#include "SvGameServerTls.h"
#include "SvGameServerLibrary.generated.h"

/** Blueprint nodes for a game server running on SplatterVault. They need no org key. */
UCLASS()
class SPLATTERVAULT_API USvGameServerLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** The session variables the SplatterVault wrapper gives this game process (see FSvSessionEnvironment). */
	UFUNCTION(BlueprintPure, Category = "SplatterVault|Server")
	static FSvSessionEnvironment ReadSessionEnvironment();

	/** Tells an always-on server how many players are in the game (clamped to 0..100000). False when not written. */
	UFUNCTION(BlueprintCallable, Category = "SplatterVault|Server")
	static bool ReportPlayerCount(int32 Count);

	/** The server identity token of this session (file SV_SERVER_TOKEN_FILE first, then SV_SERVER_TOKEN), or empty. */
	UFUNCTION(BlueprintCallable, Category = "SplatterVault|Server")
	static FString GetServerToken();

	/**
	 * The TLS certificate and key file paths SplatterVault gave this server (SV_TLS_CERT_FILE, SV_TLS_KEY_FILE) for a
	 * game with Browser players (secure WebSockets). False when this server has none. The engine's WebSocket server
	 * takes these paths.
	 */
	UFUNCTION(BlueprintCallable, Category = "SplatterVault|Server")
	static bool GetTlsFiles(FSvTlsFiles& Files);

	/**
	 * Loads and checks the TLS pair (one re-read on a mismatch). False with Error.Code tls_not_configured,
	 * tls_unreadable or tls_invalid when it cannot.
	 */
	UFUNCTION(BlueprintCallable, Category = "SplatterVault|Server")
	static bool TryLoadTls(FSvTlsMaterial& Material, FSvError& Error);
};
