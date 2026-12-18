// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "SvHttp.h"
#include "SvResult.h"
#include "SvServerOperations.h"
#include "SvServerOptions.h"

/** What one call of an operation sends: its path values, query, body, and what this call asks of the sender. */
struct FSvServerCall
{
	/** The operation, an id of SvServerOperations() (such as store.studio.grant). */
	FString OperationId;

	/** The value of each {name} placeholder of the operation's path. Each one is escaped as one path segment. */
	TMap<FString, FString> PathParams;

	/** The query, in this order. An entry with an empty value is unset: it is left out. */
	TArray<TPair<FString, FString>> Query;

	/** The JSON body, or empty for none. */
	FString BodyJson;

	/** A key-optional public operation (GET /regions/areas): send the API key with this call. Ignored by every other operation. */
	bool bWithKey = false;

	/** An IfVersion operation: every op of the body carries ifVersion, so the call may be sent again (after 408, 429, 503 only). */
	bool bEveryOpHasIfVersion = false;

	/** Non-2xx statuses handed to Done as an answer instead of an error (never sent again). A 3xx is never allowed. */
	TArray<int32> AllowedStatuses;
};

/**
 * The keyed sender every org-key call goes through (a port of the Unity SDK's SvServerHttp and the Node SDK 0.8.0's
 * HttpClient): URL, headers, the API key, Idempotency-Key, per-send timeout, retries by the operation's mode, error
 * mapping, redirect refusal, cancel and shutdown.
 *
 * - The API key goes on every keyed operation, never on a public one, and on a key-optional one only with bWithKey.
 * - A redirect (any 3xx, or an answer the HTTP stack followed from another URL) is redirect_not_followed, never retried.
 * - A write that got no answer, a 500, 502 or 504 is sent again only when its mode allows it; its error says OutcomeUnknown.
 * - A store change keeps one Idempotency-Key for all its sends (the caller's, or one made for the call).
 *
 * Done runs exactly once, on the game thread (or inside Send when the call is refused before anything is sent). It
 * holds the API key but never puts it in an error, a log line or ToString. Make it with MakeShared.
 */
class FSvServerHttp : public TSharedFromThis<FSvServerHttp>
{
public:
	/** Reads Options now: later changes to them do not reach the sender. Options that fail Validate refuse every call (not_configured). */
	explicit FSvServerHttp(const FSvServerClientOptions& Options);
	~FSvServerHttp();

	FSvServerHttp(const FSvServerHttp&) = delete;
	FSvServerHttp& operator=(const FSvServerHttp&) = delete;

	/**
	 * Sends Call under its operation's rules. Done gets the 2xx answer (the body is JSON, or empty for 204 / no content)
	 * or an allowed status, else the error. IdempotencyKey: for an IdempotencyKey operation the caller's key (1-128
	 * visible ASCII) or empty for a new one; any other operation must get an empty one (else invalid_argument).
	 */
	void Send(const FSvServerCall& Call, const FSvRequestOptions& Options, const FString& IdempotencyKey,
		TFunction<void(const TSvResult<FSvHttpResponse>&)> Done);

	/** Sends Op (a route the API description does not list) under the same rules. Its path must start with "/". */
	void SendOperation(const FSvOperationSpec& Op, const FSvServerCall& Call, const FSvRequestOptions& Options, const FString& IdempotencyKey,
		TFunction<void(const TSvResult<FSvHttpResponse>&)> Done);

	/**
	 * Shuts the sender down: every call in flight completes now with client_shutdown (once), answers that arrive later
	 * are dropped, waits between retries never fire, and later calls fail with client_shutdown. The destructor kills.
	 */
	void Kill();

	bool IsKilled() const { return bKilled; }

	/** The API, /rest included, without a trailing slash. */
	const FString& GetBaseUrl() const { return BaseUrl; }

	/** The User-Agent every request carries. */
	const FString& GetUserAgent() const { return UserAgent; }

	/** Now, on the sender's clock (the system clock unless a test set one). */
	FDateTime Now() const;

	/** The client's default timeout for one send (seconds): FSvServerClientOptions::TimeoutSeconds. */
	double GetTimeoutSeconds() const { return TimeoutSeconds; }

	/**
	 * Runs Then after Seconds on the sender's timer (the options' Delay, else FTSTicker), for waits between calls such
	 * as WaitUntilReady's polls. After Kill it never runs (a default-timer wait is dropped, with what it holds).
	 */
	void After(double Seconds, TFunction<void()> Then) { Wait(Seconds, MoveTemp(Then)); }

	/** Names the API address only (never the key). */
	FString ToString() const;

	/** Calls in flight (tests). */
	int32 NumInFlight() const { return InFlight.Num(); }

	/** The state of the last call started (tests: it must be released once the call finished, waits pending or not). */
	TWeakPtr<void> GetLastCallForTests() const { return LastCall; }

	/**
	 * One path value as a single segment: UTF-8, every byte outside RFC 3986's unreserved set (A-Z a-z 0-9 - . _ ~)
	 * percent-encoded with upper-case hex. False for a lone UTF-16 surrogate (no UTF-8 for it).
	 */
	static bool EscapeSegment(const FString& Value, FString& Out);

	/** Fills each {name} with its escaped value. False with OutError for a missing or empty value, "." or "..". */
	static bool FillPath(const FString& Template, const TMap<FString, FString>& Values, FString& OutPath, FString& OutError);

	/** The query string ("?a=1&b=2", or empty) of the entries with a value, in order, keys and values escaped. */
	static bool QueryString(const TArray<TPair<FString, FString>>& Query, FString& OutQuery, FString& OutError);

	/** A new Idempotency-Key: 32 lower-case hex characters. */
	static FString NewIdempotencyKey();

	/** 1 to 128 visible ASCII characters (0x21 to 0x7E). */
	static bool IsValidIdempotencyKey(const FString& Key);

private:
	struct FCallState;

	void Start(TSharedRef<FCallState> State);
	void SendAttempt(TSharedRef<FCallState> State);
	void OnAnswer(TSharedRef<FCallState> State, uint32 AttemptId, const FSvHttpResponse& Response);
	void OnAttemptTimeout(TSharedRef<FCallState> State, uint32 AttemptId);
	void HandleFailure(TSharedRef<FCallState> State, FSvError Error);
	void Finish(const TSharedRef<FCallState>& State, const TSvResult<FSvHttpResponse>& Result);
	void Abort(TSharedRef<FCallState> State, const TCHAR* Code);
	/** Runs Then after Seconds. Returns the default timer's id (0 with an injected Delay), for CancelTimer. */
	uint64 Wait(double Seconds, TFunction<void()> Then);
	/** Removes the call's pending default-timer wait (its timeout or its retry wait), if any. */
	void CancelTimer(FCallState& State);
	/**
	 * Unreal's curl transport logs every request header but Authorization at LogHttp Verbose: X-API-Key included. Before
	 * a keyed send, LogHttp is lowered to Log at most (one warning the first time this sender lowers it).
	 */
	void ClampHttpLogging();

	FString ApiKey;
	FString BaseUrl;
	FString UserAgent;
	FString ConfigError;
	bool bConfigured = false;
	double TimeoutSeconds = 30;
	FSvRetryPolicy Retry;
	TSharedRef<ISvHttpTransport> Transport;
	TFunction<FDateTime()> Clock;
	TFunction<void(double, TFunction<void()>)> DelayFn;

	/** The default timer's waits (FTSTicker), removed on Kill. */
	struct FTimers;
	TSharedRef<FTimers> Timers;

	TArray<TSharedRef<FCallState>> InFlight;
	bool bKilled = false;
	bool bWarnedHttpLog = false;
	TWeakPtr<FCallState> LastCall;
};
