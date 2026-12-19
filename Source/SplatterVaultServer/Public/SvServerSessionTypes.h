// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

// The module header stops a build below UE 5.5 with a clear #error. UHT still makes this header's .gen.cpp on every
// engine the Editor target builds (5.3 and 5.4 too, where the module compiles empty), so the #error is only pulled in
// where the module is supported: these plain data types then compile on 5.3 / 5.4 and nothing else does.
#if SV_SERVER_ENGINE_SUPPORTED
#include "SplatterVaultServerModule.h"
#endif

#include "CoreMinimal.h"
#include "SvTypes.h"
#include "SvServerSessionTypes.generated.h"

/**
 * Models of the keyed client's session, game and server-pool calls (FSplatterVaultServerClient::Sessions(), Games(),
 * ServerPools()), field for field with the Unity SDK's GameSession / CreateSessionRequest / ServerPool models and the
 * Node SDK 0.8.0's generated types. Field names are the API's JSON names in PascalCase.
 *
 * Ids are int64 (exact up to 2^53 - 1). A number or bool the API may leave out or send as null has a Has... flag; a
 * string it may leave out or send as null is empty. Request fields: an empty string, an unset Has... flag or an empty
 * list is left out of the body.
 */

/** A launch-argument value (Unity's object), kept as JSON text: "16", "\"Ranked\"", "true". Use the Set helpers. */
namespace SvLaunchValue
{
	inline FString Text(const FString& Value)
	{
		FString Out = TEXT("\"");
		for (const TCHAR C : Value)
		{
			switch (C)
			{
			case TEXT('"'): Out += TEXT("\\\""); break;
			case TEXT('\\'): Out += TEXT("\\\\"); break;
			case TEXT('\n'): Out += TEXT("\\n"); break;
			case TEXT('\r'): Out += TEXT("\\r"); break;
			case TEXT('\t'): Out += TEXT("\\t"); break;
			default:
				if (C < 0x20) Out += FString::Printf(TEXT("\\u%04x"), (uint32)C);
				else Out.AppendChar(C);
			}
		}
		Out += TEXT("\"");
		return Out;
	}
	inline FString Number(int64 Value) { return FString::Printf(TEXT("%lld"), (long long)Value); }
	inline FString Bool(bool Value) { return Value ? TEXT("true") : TEXT("false"); }
}

// ─── Sessions ─────────────────────────────────────────────────────────────────────────────────────────────────────────

/** One player-visible port of a session (Unity SessionConnectionPort). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvSessionConnectionPort
{
	GENERATED_BODY()

	/** Port id from the game config, such as "game" or "query". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Id;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Label;

	/** The port number players use (for the "game" entry, the same as PrimaryPort). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	int32 Port = 0;

	/** "tcp", "udp", "both", or empty when the game does not say. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Protocol;

	/** Browser games: the wss:// address of this port, on the primary entry only; else empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Url;
};

/** The game's connection instructions with live values filled in (Unity SessionConnectionInstructions). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvSessionConnectionInstructions
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Summary;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	TArray<FString> Steps;
};

/** How players join a session (Unity SessionConnectionInfo, Node SessionConnection). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvSessionConnection
{
	GENERATED_BODY()

	/** Address players connect to (host name or IP), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Host;

	/**
	 * The port players join on: the session's room port for games launched with {{slavePort}} or {{port}}, else the
	 * game's configured "game" port. Unset while it is not known (a room-port game before the server registered the
	 * room) and when the game declares no port.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasPrimaryPort = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	int32 PrimaryPort = 0;

	/** Every port the game shows to players. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	TArray<FSvSessionConnectionPort> Ports;

	/** Password players type to join (the session code), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Password;

	/** Game build version, when known. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Version;

	/** Platform hint from the game's connection instructions, when set. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Platform;

	/** "direct_ip", "launch_url", "server_browser" or "code_only". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString ConnectionMode;

	/** Deep link that launches the game client straight into this server, or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString LaunchUrl;

	/** Whether to show host and port to players. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool ShowHost = false;

	/** Whether to show the password or code to players. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool ShowPassword = false;

	/** Session join code. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Code;

	/** Server name, for games where players find the server in an in-game list. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString ServerName;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasInstructions = false;

	/** The game's connection instructions, when HasInstructions. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FSvSessionConnectionInstructions Instructions;

	/**
	 * Browser games: the secure WebSocket address players connect to (wss://<server IP>:<PrimaryPort>), sent only while
	 * the server holds a valid certificate, for a game with Browser players (secure WebSockets) on; else empty. Read it
	 * with SvConnectionUrl: it is never built from Host and PrimaryPort (the certificate is for the address SplatterVault gives).
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Url;

	/** When the server's current certificate expires (ISO 8601, UTC), sent with Url; else empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString TlsExpiresAt;
};

/** Server size details on a session (Unity ServerSizeInfo). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvServerSizeInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	int64 Id = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString FriendlyName;

	/**
	 * The rate the payer is billed, in credits per minute: for a server an organization pays for, after the
	 * organization's discount on this game (ListCreditsPerMinute is the rate before it).
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	double CreditsPerMinute = 0;

	/** The size's rate before the paying organization's discount; sent only when an organization pays for the server. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasListCreditsPerMinute = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	double ListCreditsPerMinute = 0;

	/**
	 * The paying organization's discount on this game, in percent (0 when it has none); sent only when an organization
	 * pays for the server.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasDiscountPercent = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	double DiscountPercent = 0;
};

/** A game-server session (Unity GameSession, Node ServerSession). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvServerSession
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	int64 Id = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Code;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString ServerName;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Hostname;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString FriendlyName;

	/** "Pending", "Active", "Scheduled", "Not Active", ... */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Status;

	/** Resolved game type name. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString GameType;

	/** Where the server runs: always a region code such as "NYC3", never an area. Read it once the session is Active. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Region;

	/** The area the session was created with (such as "us-east"), else empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString RequestedArea;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Mode;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString ScheduledStartTime;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString ScheduledEndTime;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString ServerStart;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString ServerStoppedAt;

	/** The server's IP address, once it is up. Players join JoinHost(). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString SlaveIp;

	/** The room port the server gave this session (8100 and up), once the server registered the room. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasSlavePort = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	int32 SlavePort = 0;

	/** False until the server has an address (connection null or absent). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasConnection = false;

	/** How players join this session, when HasConnection. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FSvSessionConnection Connection;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasCreatedById = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	int64 CreatedById = 0;

	/** "Credit", "Subscription", ... */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString ServerType;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasServerSizeId = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	int64 ServerSizeId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasBuildId = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	int64 BuildId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasVolumeId = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	int64 VolumeId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool CreditsDeducted = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasOrganizationId = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	int64 OrganizationId = 0;

	/** Such as GAME_CRASH or IDLE_TIMEOUT once the session stopped, else empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString StopReason;

	/** The stop reason's details object as JSON text (its keys are the API's), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString StopReasonDetailsJson;

	/** Idle timeout set at creation (minutes); unset: never idle-stopped. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasIdleTimeoutMinutes = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	int32 IdleTimeoutMinutes = 0;

	/** Start of the current no-connection period (ISO 8601, UTC), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString IdleSince;

	/** When the server last reported connection activity (ISO 8601, UTC), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString LastPeerSampleAt;

	/** "starting", "active", "empty" or "unknown"; empty when the session is not monitored. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString IdleMonitorState;

	/** False when the API does not report readiness (older servers) or sends null. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasReady = false;

	/** The game server said it is ready for players (its ready signal, or a match started). Stays true after a stop. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool Ready = false;

	/** When the game server first said it was ready (ISO 8601, UTC), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString ReadyAt;

	/** When the game server is expected to be ready by (server up + 5 minutes, ISO 8601, UTC), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString ReadyDeadlineAt;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasServerSize = false;

	/** Server size details, when the API includes them. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FSvServerSizeInfo ServerSize;

	bool IsReady() const { return HasReady && Ready; }
	bool IsActive() const { return Status == TEXT("Active"); }
	bool IsPending() const { return Status == TEXT("Pending"); }
	bool IsScheduled() const { return Status == TEXT("Scheduled"); }
	bool IsStopped() const { return Status == TEXT("Not Active"); }
	bool IsIdleTimedOut() const { return StopReason == TEXT("IDLE_TIMEOUT"); }

	/** The address players join: Connection.Host, else SlaveIp (empty while the server has no address). */
	FString JoinHost() const { return HasConnection && !Connection.Host.IsEmpty() ? Connection.Host : SlaveIp; }

	/**
	 * The port players join on: Connection.PrimaryPort with connection details, else SlavePort. False while it is not
	 * known yet (read the session again a little later) or the game declares no port.
	 */
	bool JoinPort(int32& OutPort) const
	{
		const bool bHas = HasConnection ? Connection.HasPrimaryPort : HasSlavePort;
		OutPort = bHas ? (HasConnection ? Connection.PrimaryPort : SlavePort) : 0;
		return bHas;
	}
};

/** Config file values of one template ({ field key: value }). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvConfigFileValues
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	TMap<FString, FString> Values;
};

/** The body of Sessions().Create (POST /credits/sessions): Unity CreateSessionRequest, Node CreateCreditSessionRequest. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvCreateCreditSessionRequest
{
	GENERATED_BODY()

	/** The game's key (as the game console shows it). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	FString GameTypeConfigKey;

	/**
	 * A region code ("NYC3"), "AUTO" (the region nearest PlayerIps) or an area id ("us-east": the best available region
	 * of that area, never outside it). Default "NYC3", as Unity's.
	 */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	FString Region = TEXT("NYC3");

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	FString FriendlyName;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	FString ServerName;

	/** The game mode the room is launched with. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	FString Mode;

	/**
	 * Launch-argument overrides: flag ("-maxPlayers") to a JSON value as text ("16", "\"Ranked\"", "true"); see
	 * SetVariable. Sent as "environmentVariables". A value that is not one JSON value refuses the call (invalid_argument).
	 */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	TMap<FString, FString> EnvironmentVariablesJson;

	/** ISO 8601. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	FString ScheduledStartTime;

	/** ISO 8601 (auto-stop). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	FString ScheduledEndTime;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool HasServerSizeId = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	int64 ServerSizeId = 0;

	/** Bill to this organization's credits. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool HasOrganizationId = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	int64 OrganizationId = 0;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool HasBuildId = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	int64 BuildId = 0;

	/** Use the build deployed to this channel ("stable", "beta"). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	FString Channel;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool HasVolumeId = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	int64 VolumeId = 0;

	/** Config file values: template id to { field key: value } (each value one line). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	TMap<FString, FSvConfigFileValues> ConfigFileOverrides;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool HasPresetId = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	int64 PresetId = 0;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool HasReservedIpId = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	int64 ReservedIpId = 0;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool HasIsLive = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool IsLive = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool HasShareConnectionInfo = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool ShareConnectionInfo = false;

	/** Unset: the game's default. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool HasAutoDestroyOnProcessExit = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool AutoDestroyOnProcessExit = false;

	/** 5 to 1440 (checked by the API); unset: never idle-stopped. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool HasIdleTimeoutMinutes = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	int32 IdleTimeoutMinutes = 0;

	/** Region "AUTO" or an area: the players' IP addresses (at most 32; never stored). Left out when empty. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	TArray<FString> PlayerIps;

	/** The server size for this game's matches ("medium"), when the game offers sizes. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	FString MatchSize;

	void SetVariable(const FString& Flag, const FString& Value) { EnvironmentVariablesJson.Add(Flag, SvLaunchValue::Text(Value)); }
	/** A string literal (without this, a TCHAR pointer would pick the bool overload). */
	void SetVariable(const FString& Flag, const TCHAR* Value) { SetVariable(Flag, FString(Value)); }
	void SetVariable(const FString& Flag, int64 Value) { EnvironmentVariablesJson.Add(Flag, SvLaunchValue::Number(Value)); }
	void SetVariable(const FString& Flag, bool Value) { EnvironmentVariablesJson.Add(Flag, SvLaunchValue::Bool(Value)); }
};

/** The body of Sessions().Subscription().Create (POST /subscriptions/sessions): the same fields. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvCreateSubscriptionSessionRequest : public FSvCreateCreditSessionRequest
{
	GENERATED_BODY()
};

/** Filters of Sessions().List and Subscription().List (GET /credits/sessions, /subscriptions/sessions). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvSessionListFilter
{
	GENERATED_BODY()

	/** An organization's sessions; 0 is personal sessions only. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool HasOrganizationId = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	int64 OrganizationId = 0;

	/** Comma-separated statuses, such as "Active,Pending". Empty: not sent. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	FString Status;
};

/** Filters of Sessions().ListMine (GET /game-sessions/my-sessions). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvMySessionsFilter
{
	GENERATED_BODY()

	/** Only this game type. Empty: not sent. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	FString GameType;

	/** Only this status, such as "Active". Empty: not sent. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	FString Status;
};

/** The query of Sessions().Get (GET /game-sessions/{id}). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvGetSessionQuery
{
	GENERATED_BODY()

	/** True: leave out the session's matches (slim=true). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool Slim = false;
};

/** The body of Reschedule (PUT /.../sessions/{id}/schedule). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvRescheduleSessionRequest
{
	GENERATED_BODY()

	/** ISO 8601; empty: unchanged (left out). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	FString ScheduledStartTime;

	/** ISO 8601; empty: unchanged (left out), unless ClearScheduledEndTime. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	FString ScheduledEndTime;

	/** Removes the end time: sends "scheduledEndTime": null. Never together with ScheduledEndTime (invalid_argument). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool ClearScheduledEndTime = false;
};

/** The answer of Sessions().Stop (POST /credits/sessions/{id}/stop): Unity StopSessionResult, Node StopCreditSessionAnswer. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStopSessionResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FSvServerSession Session;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	double TotalHours = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	double TotalCost = 0;
};

/** The answer of CancelSchedule (Node CancelScheduleAnswer, Unity CancelScheduleResult). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvCancelScheduleResult
{
	GENERATED_BODY()

	/** The API's sentence, such as "Scheduled session canceled". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Message;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FSvServerSession Session;
};

/** The answer of Sessions().DeletePending (DELETE /subscriptions/sessions/{id}): Node DeleteSessionAnswer, Unity DeleteSessionResult. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvDeleteSessionResult
{
	GENERATED_BODY()

	/** The API's confirmation sentence. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Message;

	/** The deleted session, now Not Active. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FSvServerSession Session;
};

/** Options of Sessions().WaitUntilReady (Unity WaitUntilReadyOptions, Node WaitUntilReadyOptions). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvWaitUntilReadyOptions
{
	GENERATED_BODY()

	/** How long to wait in all, 1 to 2147483647 ms (default 300,000: five minutes). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	int32 TimeoutMs = 300000;

	/** The first wait between two reads, 250 to 60,000 ms (default 2,000); it grows by half each time, up to 10 s (or IntervalMs when longer). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	int32 IntervalMs = 2000;

	/**
	 * True (default): wait until the GAME says it is ready (Ready), not just until the server is up (Active). A game
	 * that sends no ready signal is returned once its ReadyDeadlineAt has passed, with Ready false. False: return as
	 * soon as the session is Active.
	 */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool WaitForGameReady = true;

	/** True: also wait until the connection has a host and a PrimaryPort (the port players join on). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool WaitForConnection = false;

	/**
	 * True: also wait until the connection has its wss:// url (implies WaitForConnection). Only a game with Browser
	 * players (secure WebSockets) gets one: for any other game the wait ends in wait_timeout.
	 */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Sessions")
	bool RequireSecureUrl = false;

	/** Called with each session read (on the game thread), for example to show progress. */
	TFunction<void(const FSvServerSession&)> OnPoll;
};

/** What Sessions().WaitUntilReady answers: the ready session, and where players join it. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvReadySession
{
	GENERATED_BODY()

	/** The session as last read (Status Active). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FSvServerSession Session;

	/** The address players join (Session.JoinHost()), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString JoinHost;

	/** The join port is known (always true with WaitForConnection). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasJoinPort = false;

	/** The port players join on (Session.JoinPort()). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	int32 JoinPort = 0;

	/** The wss:// url browsers connect to (SvConnectionUrl), or empty (always set with RequireSecureUrl). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString Url;
};

/**
 * What a session_ended or wait_timeout error of WaitUntilReady carries (in FSvError::DetailsJson; read it with
 * SvSessionWaitDetails): Unity's SessionWaitException / Node's SessionWaitError fields.
 */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvSessionWaitDetails
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	int64 SessionId = 0;

	/** The last status read (Pending, Active, Not Active, Scheduled, ...), or empty when none was read. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString SessionStatus;

	/** The stop reason when it ended (GAME_CRASH, IDLE_TIMEOUT, ...), else empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FString StopReason;

	/** A session was read before the wait gave up. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	bool HasSession = false;

	/** The last session read, when HasSession. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Sessions")
	FSvServerSession Session;
};

// ─── Games ────────────────────────────────────────────────────────────────────────────────────────────────────────────

/** An option of a select-type launch argument (Unity SelectOption). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvLaunchArgumentOption
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	FString Label;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	FString Value;
};

/** A launch argument a session may set (Unity StructuredLaunchArg, Node LaunchArgument). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvLaunchArgument
{
	GENERATED_BODY()

	/** The argument flag ("-maxPlayers"): the key of EnvironmentVariablesJson / ArgOverridesJson. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	FString Flag;

	/** Default value or interpolation template ("{{maxPlayers}}"), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	FString Value;

	/** "text", "number", "boolean", "select" or "hidden". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	FString Type;

	/** Shown in session creation UI. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	bool UserConfigurable = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	FString Label;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	FString Description;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	bool Required = false;

	/** The options of a "select". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	TArray<FSvLaunchArgumentOption> Options;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	bool HasMin = false;

	/** Minimum of a "number". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	double Min = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	bool HasMax = false;

	/** Maximum of a "number". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	double Max = 0;

	/** Value when enabled, for a "boolean". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	FString TrueValue;

	/** Value when disabled, for a "boolean" (empty: the flag is left out). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	FString FalseValue;

	/** Regex pattern of a "text". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	FString Pattern;

	/** Semantic hint: "mode", "password", "serverName". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	FString Semantic;

	/** Left out for public sessions. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Games")
	bool ExcludeWhenPublic = false;
};

// ─── Server pools ─────────────────────────────────────────────────────────────────────────────────────────────────────

/** Who a claimed session is shared with (read only). Sent only when one list holds an id. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPoolClaimShareTargets
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	TArray<int64> GroupIds;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	TArray<int64> TeamIds;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	TArray<int64> UserIds;

	bool IsEmpty() const { return GroupIds.Num() == 0 && TeamIds.Num() == 0 && UserIds.Num() == 0; }
};

/**
 * The body of ServerPools().Claim (POST /server-pools/{id}/claim): Unity ClaimPoolServerRequest, Node PoolClaimRequest.
 * Every field is optional: an empty request claims a server with the pool's own settings.
 */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPoolClaimRequest
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	FString FriendlyName;

	/** The API uses "default" when this is left out. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	FString Mode;

	/** Launch-argument overrides (flag to JSON text, see SetArg), sent as "argOverrides"; always checked against the game's schema. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	TMap<FString, FString> ArgOverridesJson;

	/** 5 to 1440; the server then goes back to its pool after that long with no connections. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	bool HasIdleTimeoutMinutes = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	int32 IdleTimeoutMinutes = 0;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	bool HasAutoDestroyOnProcessExit = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	bool AutoDestroyOnProcessExit = false;

	/** Auto-stop time (ISO 8601). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	FString ScheduledEndTime;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	bool HasPresetId = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	int64 PresetId = 0;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	TMap<FString, FSvConfigFileValues> ConfigFileOverrides;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	bool HasIsLive = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	bool IsLive = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	bool HasShareConnectionInfo = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	bool ShareConnectionInfo = false;

	/** A stream link shown with a live session. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	FString StreamUrl;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	FSvPoolClaimShareTargets ShareTargets;

	/** For a person claiming from an organization's pool: the organization the preset check runs in. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	bool HasOrganizationId = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	int64 OrganizationId = 0;

	/** How long (seconds) the server stays reserved while the claim runs (API default 3600); never limits a match. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	bool HasTtlSeconds = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	int32 TtlSeconds = 0;

	void SetArg(const FString& Flag, const FString& Value) { ArgOverridesJson.Add(Flag, SvLaunchValue::Text(Value)); }
	/** A string literal (without this, a TCHAR pointer would pick the bool overload). */
	void SetArg(const FString& Flag, const TCHAR* Value) { SetArg(Flag, FString(Value)); }
	void SetArg(const FString& Flag, int64 Value) { ArgOverridesJson.Add(Flag, SvLaunchValue::Number(Value)); }
	void SetArg(const FString& Flag, bool Value) { ArgOverridesJson.Add(Flag, SvLaunchValue::Bool(Value)); }
};

/** The answer of ServerPools().Claim: Unity PoolClaimResponse, Node PoolClaimAnswer. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPoolClaimResult
{
	GENERATED_BODY()

	/** The new session (stopping it returns the server to its pool). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	int64 SessionId = 0;

	/** The warm server instance that was claimed. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	int64 ServerInstanceId = 0;

	/** False while the server has no address. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	bool HasConnection = false;

	/** How players connect; a room-port game's PrimaryPort (and Url) is unset here: wait with WaitUntilReady. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	FSvSessionConnection Connection;
};

/** Filters of ServerPools().List (GET /server-pools). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvServerPoolListFilter
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	bool HasOrganizationId = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Pools")
	int64 OrganizationId = 0;
};

/** A server pool: warm servers of one game in one region or area (Unity ServerPool, Node ServerPool). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvServerPool
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	int64 Id = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	FString Description;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	bool HasOwnerUserId = false;

	/** Who created the pool. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	int64 OwnerUserId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	bool HasOwnerOrganizationId = false;

	/** The organization that owns (and pays for) the pool; unset for a personal pool. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	int64 OwnerOrganizationId = 0;

	/** The pool's game. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	int64 GameTypeConfigId = 0;

	/** A region code, or an area id such as "us-east". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	FString Region;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	bool HasServerSizeId = false;

	/** Its servers' size; unset: the game's default size. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	int64 ServerSizeId = 0;

	/** "draft", "active", "paused", "budget_exhausted" or "archived". Only an active pool can be claimed from. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	FString Status;

	/** "live" or "dry_run". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	FString ProvisioningMode;

	/** "fixed" or "autoscale". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	FString SizingMode;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	bool HasFixedCount = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	int32 FixedCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	bool HasMinInstances = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	int32 MinInstances = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	bool HasMaxInstances = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	int32 MaxInstances = 0;

	/** A session create for this game, size and region or area takes a warm server from this pool by itself. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	bool AutoClaim = false;

	/** Other accounts may claim this pool's warm servers. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	bool Shared = false;

	/** Warm servers keep the game running. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	bool WarmStart = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	bool HasBuildId = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	int64 BuildId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	bool HasLiveBurnPerMinute = false;

	/** Credits per minute the pool's running servers cost right now. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	double LiveBurnPerMinute = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	FString CreatedAt;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	FString UpdatedAt;
};

/** What a 409 from ServerPools().Claim means (Node PoolClaimConflict). */
UENUM(BlueprintType)
enum class ESvPoolClaimConflictKind : uint8
{
	/** No server of the pool is idle now: start a session with Sessions().Create instead, or wait. */
	NoWarmServer,
	/** The claim met contention: nothing was claimed, and trying it again shortly is safe. */
	Busy
};

/** SvPoolClaimConflict's answer. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPoolClaimConflict
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	ESvPoolClaimConflictKind Kind = ESvPoolClaimConflictKind::NoWarmServer;

	/** Node's name of it: "no_warm_server" or "busy". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Pools")
	FString Name;
};

/** Error codes of Sessions().WaitUntilReady (Status 0; the details are in FSvError::DetailsJson, see SvSessionWaitDetails). */
namespace SvSessionWaitCodes
{
	/** The session ended (status "Not Active") before it was ready: see StopReason (such as GAME_CRASH). */
	inline constexpr const TCHAR* SessionEnded = TEXT("session_ended");
	/** It was not ready within TimeoutMs; the details hold the last state read. */
	inline constexpr const TCHAR* WaitTimeout = TEXT("wait_timeout");
}

#if SV_SERVER_ENGINE_SUPPORTED
/**
 * Tells the two kinds of 409 from ServerPools().Claim apart (Node poolClaimConflict): false for any other error. The API
 * answers every claim conflict as { name: "CONFLICT", message } and only the message tells them apart: one that ends in
 * "retry" ("Pool claim is busy — retry") is Busy; any other (also an unknown one) is NoWarmServer, the safe reading.
 */
SPLATTERVAULTSERVER_API bool SvPoolClaimConflict(const FSvError& Error, FSvPoolClaimConflict& Out);

/**
 * The wss:// URL browsers connect to (Node connectionUrl): the session's Connection.Url, or empty when it has none
 * (yet). Never built from Host and PrimaryPort: a URL SplatterVault did not give would fail the browser's certificate check.
 */
SPLATTERVAULTSERVER_API FString SvConnectionUrl(const FSvServerSession& Session);
SPLATTERVAULTSERVER_API FString SvConnectionUrl(const FSvSessionConnection& Connection);

/** The details of a session_ended or wait_timeout error of WaitUntilReady: false for any other error. */
SPLATTERVAULTSERVER_API bool SvSessionWaitDetails(const FSvError& Error, FSvSessionWaitDetails& Out);
#endif
