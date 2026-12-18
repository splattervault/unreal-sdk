// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "SvHttp.h"
#include "SvTypes.h"

/**
 * Error mapping of the keyed sender (Unity SvApiException.FromResponse + SvServerHttp.ErrorFromAnswer; Node
 * readErrorBody / errorFromAnswer / parseRetryAfter / parseRateLimitReset). Nothing here ever sees the API key.
 */
namespace SvServerErrors
{
	/**
	 * The error for a non-2xx, non-redirect answer. Reads both answer shapes ({ error, message, details, buyUrl } and the
	 * framework's { name, message, errors }), the per-address rate limiter's { success: false, error: "<sentence>" } (no
	 * code, the sentence is the message), the platform ban { banned: true, type, scopes, reason } (code banned),
	 * Retry-After, and a 429's X-RateLimit-Reset when it names no Retry-After. RequestId is set from x-request-id.
	 */
	FSvError FromAnswer(const FSvHttpResponse& Answer, const FDateTime& Now);

	/** The error for no answer: timeout or network_error (status 0). */
	FSvError NoAnswer(bool bTimeout, double TimeoutSeconds);

	/** The error for a redirect (any 3xx but 304, or an answer the HTTP stack followed): redirect_not_followed. */
	FSvError Redirect(const FSvHttpResponse& Answer);

	/** The error for a 2xx whose body is not JSON: invalid_response (the page is never quoted). */
	FSvError InvalidResponse(const FSvHttpResponse& Answer);

	/** A resent ifVersion write that met version_conflict: outcome_unknown (409), everything else as read. */
	FSvError OutcomeUnknownFrom(const FSvError& Conflict);

	/** Retry-After as seconds: whole seconds (capped at 86400) or an HTTP date. False when absent or unreadable. */
	bool ParseRetryAfter(const FString& Header, const FDateTime& Now, double& OutSeconds);

	/** Seconds until an X-RateLimit-Reset (epoch seconds, 1 to 12 digits), 0 to 86400. False when absent or unreadable. */
	bool ParseRateLimitReset(const FString& Header, const FDateTime& Now, double& OutSeconds);

	/** The text is one JSON value (object, array, string, number, bool or null). */
	bool IsJson(const FString& Text);

	/** Answers that prove the request was not applied (refused before it ran): 408, 429, 503. */
	inline bool ProvesNotApplied(int32 Status) { return Status == 408 || Status == 429 || Status == 503; }

	/** Answers after which a write may or may not have been applied (like no answer at all): 500, 502, 504. */
	inline bool IsOutcomeUnknownStatus(int32 Status) { return Status == 500 || Status == 502 || Status == 504; }
}
