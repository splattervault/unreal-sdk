// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "SvGameServer.generated.h"

/**
 * What a game server running ON SplatterVault learns from its environment. The wrapper starts the game process with an
 * allowlisted set of variables (CODE, SESSION_ID, MODE, SERVER_NAME, FRIENDLY_NAME, GAME_TYPE, BUILD_CHANNEL,
 * SLAVE_PORT). On a pool server SESSION_ID is empty and CODE is the claiming session's. SplatterVault servers do not
 * set SLAVE_PORT today: bind the port your launch arguments give the game ({{slavePort}} or {{port}} is the session's
 * room port). Blank values count as not set; text fields are then empty strings.
 */
USTRUCT(BlueprintType)
struct SPLATTERVAULT_API FSvSessionEnvironment
{
	GENERATED_BODY()

	/** True when the variables look like a SplatterVault game server's (GAME_TYPE and CODE are both set). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	bool OnSplatterVault = false;

	/** The session's id on a cold session server; 0 (HasSessionId false) on a pool server. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	bool HasSessionId = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	int32 SessionId = 0;

	/** The session's join code (on a pool server: the claiming session's). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	FString Code;

	/** The game type, for example PPG. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	FString GameType;

	/** The session's mode (on a pool server: the pool's, from its boot). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	FString Mode;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	FString ServerName;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	FString FriendlyName;

	/** The build channel name, or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	FString BuildChannel;

	/** True when SLAVE_PORT is set to a positive whole number. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	bool HasSlavePort = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	int32 SlavePort = 0;
};

/** Key-free helpers for a game server running on SplatterVault (no org key). */
struct SPLATTERVAULT_API FSvGameServer
{
	/** The most players a report may carry (Node MAX_REPORTED_PLAYERS). */
	static constexpr int32 MaxReportedPlayers = 100000;

	/** Reads the session variables from the process environment. */
	static FSvSessionEnvironment ReadSessionEnvironment();
	/** Same, reading variables through GetEnv (for tests); GetEnv returns an empty string for an unset variable. */
	static FSvSessionEnvironment ReadSessionEnvironment(const TFunction<FString(const TCHAR*)>& GetEnv);

	/**
	 * Tells an always-on server how many players are in the game: writes {"players":n,"at":"<time>"} to the file named
	 * by SV_STATUS_FILE (a temporary file in the same folder, renamed over the old one). Count is clamped to 0..100000.
	 * Returns true when written; false without SV_STATUS_FILE or on any disk problem. Never crashes or logs errors.
	 */
	static bool ReportPlayerCount(int32 Count);
	static bool ReportPlayerCount(int32 Count, const TFunction<FString(const TCHAR*)>& GetEnv);

	/**
	 * The server identity token of this game server's session (send it to your backend, which verifies it): the file
	 * named by SV_SERVER_TOKEN_FILE first (trimmed), then SV_SERVER_TOKEN, else an empty string. Never logs it.
	 */
	static FString GetServerToken();
	static FString GetServerToken(const TFunction<FString(const TCHAR*)>& GetEnv);
};
