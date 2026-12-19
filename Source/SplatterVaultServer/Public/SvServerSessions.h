// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "SplatterVaultServerModule.h"

#include "CoreMinimal.h"
#include "SvResult.h"
#include "SvServerOptions.h"
#include "SvServerSessionTypes.h"

class FSvServerHttp;

/**
 * Subscription-billed game-server sessions (/subscriptions/sessions): the same calls as FSvServerSessions, for accounts
 * with a server subscription. Most studios use credit sessions. Reach it with Client->Sessions().Subscription().
 *
 * These routes refuse in the platform's shape (Code empty; ErrorName such as CONFLICT and the status say what
 * happened) and never answer 429. Every future completes on the game thread.
 */
class SPLATTERVAULTSERVER_API FSvServerSubscriptionSessions
{
public:
	explicit FSvServerSubscriptionSessions(const TSharedRef<FSvServerHttp>& InHttp);

	/** Owned by the client (or by FSvServerSessions): never copied. A reference to it lives only as long as the client. */
	FSvServerSubscriptionSessions(const FSvServerSubscriptionSessions&) = delete;
	FSvServerSubscriptionSessions& operator=(const FSvServerSubscriptionSessions&) = delete;

	/** Starts a dedicated server, billed to the subscription. Never sent again by the SDK (a repeat would start a second server). POST /subscriptions/sessions. */
	TSvFuture<FSvServerSession> Create(const FSvCreateSubscriptionSessionRequest& Body, const FSvRequestOptions& Options = FSvRequestOptions());

	/** The subscription sessions, optionally of one organization and of some statuses. GET /subscriptions/sessions. */
	TSvFuture<TArray<FSvServerSession>> List(const FSvSessionListFilter& Filter = FSvSessionListFilter(), const FSvRequestOptions& Options = FSvRequestOptions());

	/** Stops a subscription session. POST /subscriptions/sessions/{sessionId}/stop. */
	TSvFuture<FSvServerSession> Stop(int64 SessionId, const FSvRequestOptions& Options = FSvRequestOptions());

	/** Sets a session's friendly name (at most 255 characters). PUT /subscriptions/sessions/{sessionId}/friendly-name. */
	TSvFuture<FSvServerSession> Rename(int64 SessionId, const FString& FriendlyName, const FSvRequestOptions& Options = FSvRequestOptions());

	/** Moves a scheduled session's start and end, or sets (or clears) an active session's end. PUT /subscriptions/sessions/{sessionId}/schedule. */
	TSvFuture<FSvServerSession> Reschedule(int64 SessionId, const FSvRescheduleSessionRequest& Body, const FSvRequestOptions& Options = FSvRequestOptions());

	/** Cancels a scheduled session (it becomes Not Active). POST /subscriptions/sessions/{sessionId}/cancel-schedule. */
	TSvFuture<FSvCancelScheduleResult> CancelSchedule(int64 SessionId, const FSvRequestOptions& Options = FSvRequestOptions());

private:
	TSharedRef<FSvServerHttp> Http;
};

/**
 * Game-server sessions: dedicated servers SplatterVault starts for your matches, billed in credits (your organization's
 * credits with an organization API key). Reach it with Client->Sessions().
 *
 * These routes refuse in the platform's shape (Code empty; ErrorName such as CONFLICT and the status say what
 * happened) and never answer 429. Every future completes on the game thread.
 */
class SPLATTERVAULTSERVER_API FSvServerSessions
{
public:
	explicit FSvServerSessions(const TSharedRef<FSvServerHttp>& InHttp);

	/** Owned by the client (or by FSvServerSessions): never copied. A reference to it lives only as long as the client. */
	FSvServerSessions(const FSvServerSessions&) = delete;
	FSvServerSessions& operator=(const FSvServerSessions&) = delete;

	/** Subscription-billed sessions. */
	FSvServerSubscriptionSessions& Subscription() { return SubscriptionSessions; }

	/**
	 * Starts a dedicated server for a match (status Pending until it is up; wait with WaitUntilReady). Credits are billed
	 * per minute while it runs. Never sent again by the SDK: a repeat would start a second server, so after a network
	 * error look for it with List before trying again. POST /credits/sessions.
	 */
	TSvFuture<FSvServerSession> Create(const FSvCreateCreditSessionRequest& Body, const FSvRequestOptions& Options = FSvRequestOptions());

	/** The credit sessions, optionally of one organization (0: personal only) and of some statuses ("Active,Pending"). GET /credits/sessions. */
	TSvFuture<TArray<FSvServerSession>> List(const FSvSessionListFilter& Filter = FSvSessionListFilter(), const FSvRequestOptions& Options = FSvRequestOptions());

	/** One session with its connection details. Query.Slim leaves out its matches. GET /game-sessions/{id}. */
	TSvFuture<FSvServerSession> Get(int64 SessionId, const FSvGetSessionQuery& Query = FSvGetSessionQuery(), const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Waits until a session is ready for players: reads it (Get, slim) with a growing interval, from IntervalMs up to
	 * 10 s. "Ready" is status Active and, by default, the game's own ready signal (Ready); a game with no ready signal is
	 * answered once its ReadyDeadlineAt passes. WaitForConnection also waits for the host and port players join on, and
	 * RequireSecureUrl for the wss:// url.
	 *
	 * Fails with session_ended as soon as the session is Not Active, or wait_timeout after TimeoutMs (FSvError::DetailsJson
	 * holds the last state: read it with SvSessionWaitDetails). A read that fails transiently is tolerated twice in a
	 * row; any other refusal (such as 404) fails at once. Options.Cancel stops the wait with aborted. Numbers out of
	 * range fail with invalid_argument before anything is read.
	 */
	TSvFuture<FSvReadySession> WaitUntilReady(int64 SessionId, const FSvWaitUntilReadyOptions& WaitOptions = FSvWaitUntilReadyOptions(),
		const FSvRequestOptions& Options = FSvRequestOptions());

	/** The sessions this key (or account) created, optionally of one game type and status. GET /game-sessions/my-sessions. */
	TSvFuture<TArray<FSvServerSession>> ListMine(const FSvMySessionsFilter& Filter = FSvMySessionsFilter(), const FSvRequestOptions& Options = FSvRequestOptions());

	/** Stops a credit session and bills it: the session, its hours and its cost. POST /credits/sessions/{sessionId}/stop. */
	TSvFuture<FSvStopSessionResult> Stop(int64 SessionId, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Deletes a session that has not started yet: status Pending (its server is still starting) or Scheduled, of any type
	 * (credit or subscription). Stop refuses such a session with 400 ("Can only stop active sessions"). The session ends
	 * Not Active and SplatterVault releases its server; nothing ran for a Scheduled session. For a Scheduled session,
	 * CancelSchedule (or Subscription().CancelSchedule) is the alternative.
	 * Fails with 400 ("Can only delete pending or scheduled sessions") when the session is no longer Pending or Scheduled:
	 * read it (Get) to see why. Active: stop it instead. Not Active: it already ended (for example an earlier delete
	 * whose answer was lost). 403 when the caller may not stop it (an organization key needs Stop own sessions,
	 * org:stop_own_sessions, for its own sessions, or Stop sessions, org:stop_sessions) and 404 for an unknown id.
	 * Never sent again by the SDK, like Stop: after a lost answer the error has OutcomeUnknown.
	 * DELETE /subscriptions/sessions/{sessionId} (sessions.deletePending).
	 */
	TSvFuture<FSvDeleteSessionResult> DeletePending(int64 SessionId, const FSvRequestOptions& Options = FSvRequestOptions());

	/** Sets a session's friendly name (at most 255 characters). PUT /credits/sessions/{sessionId}/friendly-name. */
	TSvFuture<FSvServerSession> Rename(int64 SessionId, const FString& FriendlyName, const FSvRequestOptions& Options = FSvRequestOptions());

	/** Moves a scheduled session's start and end, or sets (or clears) an active session's end. PUT /credits/sessions/{sessionId}/schedule. */
	TSvFuture<FSvServerSession> Reschedule(int64 SessionId, const FSvRescheduleSessionRequest& Body, const FSvRequestOptions& Options = FSvRequestOptions());

	/** Cancels a scheduled credit session (it becomes Not Active). POST /credits/sessions/{sessionId}/cancel-schedule. */
	TSvFuture<FSvCancelScheduleResult> CancelSchedule(int64 SessionId, const FSvRequestOptions& Options = FSvRequestOptions());

private:
	TSharedRef<FSvServerHttp> Http;
	FSvServerSubscriptionSessions SubscriptionSessions;
};

/** Game types (the games SplatterVault hosts servers for). Reach it with Client->Games(). */
class SPLATTERVAULTSERVER_API FSvServerGames
{
public:
	explicit FSvServerGames(const TSharedRef<FSvServerHttp>& InHttp);

	/** Owned by the client (or by FSvServerSessions): never copied. A reference to it lives only as long as the client. */
	FSvServerGames(const FSvServerGames&) = delete;
	FSvServerGames& operator=(const FSvServerGames&) = delete;

	/** The launch arguments a session of this game may set, by the game's key (or its id as text). GET /game-types/{id}/configurable-args. */
	TSvFuture<TArray<FSvLaunchArgument>> GetConfigurableArgs(const FString& Game, const FSvRequestOptions& Options = FSvRequestOptions());

private:
	TSharedRef<FSvServerHttp> Http;
};

/** Warm server pools: servers already running, claimed for a match in seconds. Reach it with Client->ServerPools(). */
class SPLATTERVAULTSERVER_API FSvServerPools
{
public:
	explicit FSvServerPools(const TSharedRef<FSvServerHttp>& InHttp);

	/** Owned by the client (or by FSvServerSessions): never copied. A reference to it lives only as long as the client. */
	FSvServerPools(const FSvServerPools&) = delete;
	FSvServerPools& operator=(const FSvServerPools&) = delete;

	/** Your organization's server pools (an organization key needs org:view_pools), newest first. GET /server-pools. */
	TSvFuture<TArray<FSvServerPool>> List(const FSvServerPoolListFilter& Filter = FSvServerPoolListFilter(), const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Claims a warm server from pool PoolId for a match: the new session's id, the pool instance and its connection.
	 * A room-port game's PrimaryPort (and a browser game's Url) is unset in this answer: wait with
	 * Sessions().WaitUntilReady (WaitForConnection). Never sent again by the SDK (a repeat could claim a second server).
	 * A 409 claimed nothing: SvPoolClaimConflict tells "no warm server" from "busy, try again shortly".
	 * POST /server-pools/{id}/claim.
	 */
	TSvFuture<FSvPoolClaimResult> Claim(int64 PoolId, const FSvPoolClaimRequest& Body = FSvPoolClaimRequest(), const FSvRequestOptions& Options = FSvRequestOptions());

private:
	TSharedRef<FSvServerHttp> Http;
};
