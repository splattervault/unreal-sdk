// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "SplatterVaultServerModule.h"

#include "CoreMinimal.h"
#include "SvHttp.h"
#include "SvRetryPolicy.h"

/**
 * How the keyed (studio backend) client sends its requests: the API address, how long one send may take, when a
 * failed request is sent again, and the HTTP transport. The defaults are the Node SDK's. The API key is never part
 * of these options' text: nothing here logs it.
 */
struct SPLATTERVAULTSERVER_API FSvServerClientOptions
{
	/** The organization API key: 1 to 512 visible ASCII characters (0x21 to 0x7E). */
	FString ApiKey;

	/**
	 * The API, /rest included. A trailing slash is ignored. The host must be splattervault.com or a subdomain: any other
	 * host, loopback (localhost, 127.0.0.1, [::1]) included, needs bAllowAnyHostForDevelopment. https only, except that
	 * loopback may use plain http without bAllowInsecureHttpForDevelopment (another host's http needs that flag). No
	 * user name, password, query or fragment.
	 */
	FString BaseUrl = TEXT("https://splattervault.com/rest");

	/** DEVELOPMENT ONLY: allows a host that is not splattervault.com or one of its subdomains (a staging or mock server). */
	bool bAllowAnyHostForDevelopment = false;

	/** DEVELOPMENT ONLY: allows plain http on a host other than localhost, 127.0.0.1 and [::1]. The key then travels unencrypted. */
	bool bAllowInsecureHttpForDevelopment = false;

	/** How long one send may take, the answer included: more than 0 and at most 2147483.647 seconds. */
	double TimeoutSeconds = 30;

	/** When a failed request is sent again. Default: the Node SDK's (3 sends, 0.5 s doubling up to 8 s, a Retry-After of up to 10 s waited out). */
	FSvRetryPolicy Retry = NodeRetryPolicy();

	/** Put before "splattervault-unreal/<version>" in the User-Agent, with a space between. Printable ASCII only. */
	FString UserAgentPrefix;

	/** Sends the HTTP requests. Null: Unreal's HTTP module. */
	TSharedPtr<ISvHttpTransport> Transport;

	/** The wall clock, for Retry-After dates (tests). Null: the real clock. */
	TFunction<FDateTime()> Clock;

	/**
	 * Waits Seconds, then runs the callback (tests). It drives both the waits between retries and each send's own
	 * timeout (the sender stops a send that has not answered after its timeout). Null: the real timer (FTSTicker).
	 */
	TFunction<void(double, TFunction<void()>)> Delay;

	/** The Node SDK's DEFAULT_RETRY: 3 sends, 0.5 s doubling up to 8 s, Retry-After up to 10 s, jitter from half to all of the wait. */
	static FSvRetryPolicy NodeRetryPolicy();

	/**
	 * Checks the key, the address and the numbers. False sets OutError to a sentence that never contains the key or
	 * the address (it could hold a password). The client refuses to start (not_configured) when this is false.
	 */
	static bool Validate(const FSvServerClientOptions& Options, FString& OutError);

	/** BaseUrl with surrounding white space and trailing slashes dropped (what the client sends to). Call after Validate succeeded. */
	static FString NormalizedBaseUrl(const FSvServerClientOptions& Options);
};

/** What one call may change about its own send. */
struct SPLATTERVAULTSERVER_API FSvRequestOptions
{
	/** This send's timeout (seconds), instead of the operation's or the client's. */
	TOptional<double> TimeoutSeconds;

	/** Retries after the first send for this call (0 turns retries off), instead of the client's policy. */
	TOptional<int32> MaxRetries;

	/** Extra request headers. The SDK's own (X-API-Key, Content-Type, Idempotency-Key) cannot be overridden. */
	TMap<FString, FString> Headers;

	/** Cancel() completes the call at once with the error "aborted". */
	TSharedPtr<FSvCancelHandle> Cancel;
};

/** A call that changes the store: it may carry the Idempotency-Key the API applies at most once. */
struct SPLATTERVAULTSERVER_API FSvIdempotentRequestOptions : public FSvRequestOptions
{
	/** Empty: the SDK makes one and keeps it for every resend of this call. */
	FString IdempotencyKey;
};
