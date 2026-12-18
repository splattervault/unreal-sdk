// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerOptions.h"
#include "Tests/SvServerTestSupport.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const TCHAR* GTestKey = TEXT("sv_org_TESTKEY0123456789");

	FSvServerClientOptions Good(const TCHAR* Url = TEXT("https://splattervault.com/rest"))
	{
		FSvServerClientOptions O;
		O.ApiKey = GTestKey;
		O.BaseUrl = Url;
		return O;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerOptionsRefusesTest, "SplatterVault.Server.Unit.Options.RefusesBadKeyAndUrl", SV_SERVER_TEST_FLAGS)
bool FSvServerOptionsRefusesTest::RunTest(const FString& Parameters)
{
	FString Err;
	TestTrue(TEXT("a good key and the default URL pass"), FSvServerClientOptions::Validate(Good(), Err));
	TestTrue(TEXT("a subdomain passes"), FSvServerClientOptions::Validate(Good(TEXT("https://api.splattervault.com/rest")), Err));
	TestTrue(TEXT("a trailing slash passes"), FSvServerClientOptions::Validate(Good(TEXT("https://splattervault.com/rest/")), Err));
	TestEqual(TEXT("the trailing slash is dropped"), FSvServerClientOptions::NormalizedBaseUrl(Good(TEXT("https://splattervault.com/rest//"))), FString(TEXT("https://splattervault.com/rest")));
	// Loopback is a development case: http is allowed there, but the host rule still needs the development switch.
	const TCHAR* LoopbackUrls[] = {TEXT("http://127.0.0.1:8787/rest"), TEXT("http://localhost:3000/rest"), TEXT("http://[::1]:8787/rest"), TEXT("http://[::1]/rest")};
	for (const TCHAR* Url : LoopbackUrls)
	{
		FSvServerClientOptions O = Good(Url);
		TestFalse(FString::Printf(TEXT("loopback is refused without the development switch: %s"), Url), FSvServerClientOptions::Validate(O, Err));
		O.bAllowAnyHostForDevelopment = true;
		TestTrue(FString::Printf(TEXT("loopback http passes with the development switch (no insecure switch needed): %s"), Url), FSvServerClientOptions::Validate(O, Err));
	}

	// Keys.
	const TCHAR TooLongFill = 'a';
	TArray<FString> BadKeys = {
		FString(), TEXT("has space"), TEXT(" lead"), TEXT("trail "), TEXT("tab\tkey"), TEXT("line\nbreak"), TEXT("cr\rkey"),
		FString(TEXT("caf\u00e9key")), FString(TEXT("nul")) + FString::Chr(0x7F), FString::ChrN(513, TooLongFill)};
	for (const FString& Key : BadKeys)
	{
		FSvServerClientOptions O = Good();
		O.ApiKey = Key;
		FString E;
		TestFalse(FString::Printf(TEXT("a bad key is refused (%d chars)"), Key.Len()), FSvServerClientOptions::Validate(O, E));
		TestFalse(TEXT("the error never holds a non-empty key"), !Key.IsEmpty() && E.Contains(Key));
	}
	{
		FSvServerClientOptions O = Good();
		O.ApiKey = FString::ChrN(512, TooLongFill);
		TestTrue(TEXT("a 512 character key passes"), FSvServerClientOptions::Validate(O, Err));
	}

	// Addresses.
	const TCHAR* BadUrls[] = {
		TEXT("http://splattervault.com/rest"), TEXT("https://evil.example/rest"), TEXT("https://u:p@splattervault.com/rest"),
		TEXT("https://splattervault.com/rest?x=1"), TEXT("https://splattervault.com/rest#frag"), TEXT("https://splattervault.com@evil.com/rest"),
		TEXT("https://splattervault.com.evil.com/rest"), TEXT("https://evilsplattervault.com/rest"), TEXT("https://splattervault.com.evil.com"),
		TEXT("https://notsplattervault.com/rest"), TEXT("https://.splattervault.com/rest"), TEXT("https://splattervault.com./rest"),
		TEXT("https://splattervault.com:abc/rest"), TEXT("https://splattervault.com:/rest"), TEXT("https://splattervault.com\\@evil.com/rest"),
		TEXT("https://splattervault.com%2eevil.com/rest"), TEXT("https://splatter vault.com/rest"), TEXT("ftp://splattervault.com/rest"),
		TEXT("splattervault.com/rest"), TEXT("//splattervault.com/rest"), TEXT(""), TEXT("   "),
		TEXT("http://localhost.evil.com/rest"), TEXT("http://127.0.0.1.evil.com/rest"), TEXT("http://localhost@evil.com/rest"),
		TEXT("http://127.0.0.2/rest"), TEXT("http://[::1]evil.com/rest"), TEXT("http://[::1]x:80/rest"), TEXT("http://[::1/rest"),
		TEXT("http://[::2]/rest"), TEXT("http://evil.example/rest")};
	for (const TCHAR* Url : BadUrls)
	{
		FString E;
		TestFalse(FString::Printf(TEXT("the address is refused: %s"), Url), FSvServerClientOptions::Validate(Good(Url), E));
		TestFalse(TEXT("the error never holds the key"), E.Contains(GTestKey));
		TestFalse(TEXT("the error never holds the address"), FString(Url).Len() > 12 && E.Contains(Url));
	}

	// The development switches.
	{
		FSvServerClientOptions O = Good(TEXT("https://staging.example.test/rest"));
		TestFalse(TEXT("another host is refused by default"), FSvServerClientOptions::Validate(O, Err));
		O.bAllowAnyHostForDevelopment = true;
		TestTrue(TEXT("another host passes with the development switch"), FSvServerClientOptions::Validate(O, Err));
		O.BaseUrl = TEXT("http://staging.example.test/rest");
		TestFalse(TEXT("http on another host still needs its own switch"), FSvServerClientOptions::Validate(O, Err));
		O.bAllowInsecureHttpForDevelopment = true;
		TestTrue(TEXT("http on another host passes with both switches"), FSvServerClientOptions::Validate(O, Err));
		O.BaseUrl = TEXT("https://u:p@staging.example.test/rest");
		TestFalse(TEXT("user info is refused even with both switches"), FSvServerClientOptions::Validate(O, Err));
		O.BaseUrl = TEXT("https://staging.example.test/rest?x=1");
		TestFalse(TEXT("a query is refused even with both switches"), FSvServerClientOptions::Validate(O, Err));
		FSvServerClientOptions P = Good(TEXT("http://splattervault.com/rest"));
		P.bAllowInsecureHttpForDevelopment = true;
		TestTrue(TEXT("http on splattervault.com passes only with the insecure switch"), FSvServerClientOptions::Validate(P, Err));
	}

	// Numbers.
	{
		FSvServerClientOptions O = Good();
		const double Bad[] = {0.0, -1.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN(), 2147484.0};
		for (double V : Bad)
		{
			O.TimeoutSeconds = V;
			TestFalse(FString::Printf(TEXT("TimeoutSeconds %g is refused"), V), FSvServerClientOptions::Validate(O, Err));
		}
		O.TimeoutSeconds = 2147483.647;
		TestTrue(TEXT("the longest timeout passes"), FSvServerClientOptions::Validate(O, Err));
		O.TimeoutSeconds = 0.001;
		TestTrue(TEXT("a 1 ms timeout passes"), FSvServerClientOptions::Validate(O, Err));

		FSvServerClientOptions R = Good();
		R.Retry.MaxAttempts = 0;
		TestFalse(TEXT("0 attempts is refused"), FSvServerClientOptions::Validate(R, Err));
		R.Retry.MaxAttempts = 22;
		TestFalse(TEXT("22 attempts is refused"), FSvServerClientOptions::Validate(R, Err));
		R.Retry.MaxAttempts = 1;
		TestTrue(TEXT("1 attempt (retries off) passes"), FSvServerClientOptions::Validate(R, Err));
		R = Good();
		R.Retry.BaseDelaySeconds = -0.1;
		TestFalse(TEXT("a negative delay is refused"), FSvServerClientOptions::Validate(R, Err));
		R = Good();
		R.Retry.MaxBackoffSeconds = std::numeric_limits<double>::quiet_NaN();
		TestFalse(TEXT("a NaN delay is refused"), FSvServerClientOptions::Validate(R, Err));
		R = Good();
		R.Retry.Jitter = 1.5;
		TestFalse(TEXT("a jitter above 1 is refused"), FSvServerClientOptions::Validate(R, Err));
		R = Good();
		R.UserAgentPrefix = TEXT("my game\r\nX-Evil: 1");
		TestFalse(TEXT("a User-Agent prefix with a line break is refused"), FSvServerClientOptions::Validate(R, Err));
		R.UserAgentPrefix = TEXT("my-game/1.2");
		TestTrue(TEXT("a plain User-Agent prefix passes"), FSvServerClientOptions::Validate(R, Err));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerOptionsNodeRetryTest, "SplatterVault.Server.Unit.Options.NodeRetryDefaults", SV_SERVER_TEST_FLAGS)
bool FSvServerOptionsNodeRetryTest::RunTest(const FString& Parameters)
{
	const FSvRetryPolicy P = FSvServerClientOptions::NodeRetryPolicy();
	TestEqual(TEXT("3 sends"), P.MaxAttempts, 3);
	TestEqual(TEXT("0.5 s base"), P.BaseDelaySeconds, 0.5);
	TestEqual(TEXT("8 s cap"), P.MaxBackoffSeconds, 8.0);
	TestEqual(TEXT("10 s Retry-After cap"), P.MaxRetryAfterSeconds, 10.0);
	TestEqual(TEXT("full jitter"), P.Jitter, 1.0);

	const FSvServerClientOptions O;
	TestEqual(TEXT("timeout 30 s"), O.TimeoutSeconds, 30.0);
	TestEqual(TEXT("default URL"), O.BaseUrl, FString(TEXT("https://splattervault.com/rest")));
	TestFalse(TEXT("any host off"), O.bAllowAnyHostForDevelopment);
	TestFalse(TEXT("insecure http off"), O.bAllowInsecureHttpForDevelopment);
	TestEqual(TEXT("the options default to the Node policy"), O.Retry.MaxBackoffSeconds, 8.0);
	TestEqual(TEXT("the options default to 3 sends"), O.Retry.MaxAttempts, 3);

	// Waits double from 0.5 s up to the 8 s cap (no jitter), then stay there; the player policy would stop at 4 s.
	FSvRetryPolicy NoJitter = P;
	NoJitter.Jitter = 0;
	TestEqual(TEXT("wait 1"), NoJitter.Backoff(1), 0.5);
	TestEqual(TEXT("wait 2"), NoJitter.Backoff(2), 1.0);
	TestEqual(TEXT("wait 3"), NoJitter.Backoff(3), 2.0);
	TestEqual(TEXT("wait 4"), NoJitter.Backoff(4), 4.0);
	TestEqual(TEXT("wait 5"), NoJitter.Backoff(5), 8.0);
	TestEqual(TEXT("wait 6 stays at 8 s"), NoJitter.Backoff(6), 8.0);

	// Jitter spreads each wait between half and all of it (Node's backoffMs).
	FSvRetryPolicy Fixed = P;
	Fixed.Random = []() { return 0.0; };
	TestEqual(TEXT("lowest jitter is half"), Fixed.Backoff(3), 1.0);
	Fixed.Random = []() { return 1.0; };
	TestEqual(TEXT("highest jitter is all"), Fixed.Backoff(3), 2.0);

	// A Retry-After over 10 s is not waited out.
	FSvError Over;
	Over.Status = 429;
	Over.HasRetryAfter = true;
	Over.RetryAfterSeconds = 11.f;
	double Delay = 0;
	TestFalse(TEXT("an 11 s Retry-After is not waited out"), P.ShouldRetry(Over, 1, Delay));
	Over.RetryAfterSeconds = 10.f;
	TestTrue(TEXT("a 10 s Retry-After is waited out"), P.ShouldRetry(Over, 1, Delay));
	TestEqual(TEXT("the wait is the Retry-After"), Delay, 10.0);
	TestFalse(TEXT("no third retry (3 sends in all)"), P.ShouldRetry(Over, 3, Delay));

	FString Err;
	FSvServerClientOptions Valid;
	Valid.ApiKey = TEXT("k");
	TestTrue(TEXT("the defaults validate"), FSvServerClientOptions::Validate(Valid, Err));
	return true;
}

#endif
#endif
