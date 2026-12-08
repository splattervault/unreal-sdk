// Copyright (c) SplatterVault. Licensed under the MIT License.

// Sign in with SplatterVault (device flow): the code handed to the game, polling by the rules the engine SDKs share
// (slow_down adds 5 seconds or takes the API's longer interval, failures back off doubling up to 60 s, Retry-After is
// honoured, no poll at the code's end), the ways it ends (declined, ran out, cancelled, replaced, another sign-in, a
// sign-out, shutdown; not a session the API ended), the auth epoch moved when the approved answer is taken and not when
// the code is shown, the refresh token it answers (renewed and restored as a SplatterVault sign-in, never as email),
// and Unlink / RemoveEmail of such a sign-in.

#include "Tests/SvTestSupport.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SvPipeline.h"

using namespace SvTest;

namespace
{
	const TCHAR* Ann = TEXT("3b6a1d22-0000-4000-8000-0000000000a1");
	const TCHAR* Sam = TEXT("3b6a1d22-0000-4000-8000-0000000000c3");
	const TCHAR* DeviceCode = TEXT("svdc1_DEVICECODEDEVICECODEDEVICECODEDEVICECOD");
	const TCHAR* UserCode = TEXT("BCDF-GHJK");
	const TCHAR* Profile = TEXT("{\"player\":{\"id\":\"3b6a1d22-0000-4000-8000-0000000000c3\",\"displayName\":\"Sam\",\"createdAt\":\"2026-11-15T12:00:00.000Z\",\"lastSignedInAt\":null},\"game\":{\"gameKey\":null},\"identities\":[{\"provider\":\"splattervault\",\"linkedAt\":\"2026-11-15T12:00:00.000Z\"}]}");

	FString Answer(const FString& Token, const FString& PlayerId, const FString& Refresh, const FString& Provider)
	{
		const FString Extra = Refresh.IsEmpty() ? FString()
			: FString::Printf(TEXT(",\"refreshToken\":\"%s\",\"refreshExpiresAt\":\"2026-12-15T12:00:00.000Z\""), *Refresh);
		return FString::Printf(TEXT("{\"token\":\"%s\",\"expiresAt\":\"2026-11-15T13:00:00.000Z\",\"player\":{\"id\":\"%s\",\"displayName\":\"Sam\",\"createdAt\":\"2026-11-15T12:00:00.000Z\",\"newPlayer\":true},\"identities\":[{\"provider\":\"%s\",\"linkedAt\":\"2026-11-15T12:00:00.000Z\"}]%s}"),
			*Token, *PlayerId, *Provider, *Extra);
	}

	FString Jwt(FHarness& H, const FString& Player, const FString& Unique, const FString& Amr)
	{
		const int64 Iat = Unix(H.Clock->Wall);
		return MakeToken(Player, Iat, Iat + 3600, Amr, Unique);
	}

	FString StartBody(int32 ExpiresIn, int32 Interval)
	{
		return FString::Printf(TEXT("{\"deviceCode\":\"%s\",\"userCode\":\"%s\",\"verificationUri\":\"https://splattervault.com/activate\",\"verificationUriComplete\":\"https://splattervault.com/activate?code=%s\",\"expiresIn\":%d,\"interval\":%d}"),
			DeviceCode, UserCode, UserCode, ExpiresIn, Interval);
	}

	/** The stored refresh token (empty when none) and the player it is stored for. */
	FString StoredRefresh(FHarness& H, const TCHAR* Field = TEXT("token"))
	{
		FString Json, Why;
		if (H.Store->Get(H.Client->GetStoragePrefix() + TEXT("refresh_token"), Json, Why) != ESvStoreRead::Found) return FString();
		return SvJson::GetString(SvJson::ParseObject(Json), Field);
	}

	/** A memory store that keeps every value ever written, to show a value was never stored. */
	class FRecordingStore : public FSvMemorySecureStore
	{
	public:
		TArray<FString> Written;

		virtual bool Set(const FString& Key, const FString& Value, FString& OutError) override
		{
			Written.Add(Key + TEXT("=") + Value);
			return FSvMemorySecureStore::Set(Key, Value, OutError);
		}

		bool NeverHeld(const FString& Secret) const
		{
			for (const FString& W : Written)
			{
				if (W.Contains(Secret)) return false;
			}
			return true;
		}
	};

	/**
	 * The API side: the device flow (each poll answers the next entry of Polls, the last one repeating: approve,
	 * pending, slow, slow20, busy (503 with Retry-After 30), bad_gateway, offline, or an error code), email sign-in
	 * for Ann, Steam, refresh and sign-out, recording what was sent.
	 */
	struct FSvWorld
	{
		TArray<FString> Polls;
		int32 PollCount = 0;
		int32 StartCount = 0;
		int32 ExpiresIn = 600;
		int32 Interval = 5;
		/** The amr of a refreshed SplatterVault sign-in's token. */
		FString RefreshAmr = TEXT("splattervault");
		/** The studio switched Sign in with SplatterVault off: SplatterVault refreshes answer 403 sign_in_paused. */
		bool bPaused = false;
		int32 Refreshes = 0;
		TArray<FString> PollDeviceCodes;
		TArray<FString> RefreshSent;
		TArray<FString> SignedOut;

		TFunction<FSvHttpResponse(const FSvHttpRequest&)> Handler(FHarness& H)
		{
			return [this, &H](const FSvHttpRequest& R)
			{
				if (R.Url.EndsWith(TEXT("/player-auth/splattervault/activation")))
				{
					++StartCount;
					return JsonReply(200, StartBody(ExpiresIn, Interval));
				}
				if (R.Url.EndsWith(TEXT("/player-auth/splattervault/activation/poll")))
				{
					PollDeviceCodes.Add(SvJson::GetString(BodyOf(R), TEXT("deviceCode")));
					const FString Next = Polls.Num() == 0 ? FString(TEXT("pending")) : Polls[FMath::Min(PollCount, Polls.Num() - 1)];
					++PollCount;
					if (Next == TEXT("approve")) return JsonReply(200, Answer(Jwt(H, Sam, TEXT("sv"), TEXT("splattervault")), Sam, TEXT("svpr1_SV"), TEXT("splattervault")));
					if (Next == TEXT("pending")) return ErrorReply(400, TEXT("authorization_pending"));
					if (Next == TEXT("slow")) return ErrorReply(400, TEXT("slow_down"));
					if (Next == TEXT("slow20")) return JsonReply(400, TEXT("{\"error\":\"slow_down\",\"message\":\"x\",\"interval\":20}"));
					if (Next == TEXT("busy")) return ErrorReply(503, TEXT("player_sign_in_disabled"), TEXT("30"));
					if (Next == TEXT("bad_gateway")) return ErrorReply(502, TEXT("bad_gateway"));
					if (Next == TEXT("offline")) return FSvHttpResponse::Failed(ESvTransportFailure::Network);
					return ErrorReply(400, Next);
				}
				if (R.Url.EndsWith(TEXT("/player-auth/email/password")))
				{
					return JsonReply(200, Answer(Jwt(H, Ann, TEXT("a"), TEXT("email")), Ann, TEXT("svpr1_ANN"), TEXT("email")));
				}
				if (R.Url.EndsWith(TEXT("/player-auth/steam"))) return JsonReply(200, Answer(Jwt(H, Ann, TEXT("s"), TEXT("steam")), Ann, FString(), TEXT("steam")));
				if (R.Url.EndsWith(TEXT("/player-auth/refresh")))
				{
					const FString Sent = SvJson::GetString(BodyOf(R), TEXT("refreshToken"));
					RefreshSent.Add(Sent);
					const bool bAnn = Sent.StartsWith(TEXT("svpr1_ANN"), ESearchCase::CaseSensitive);
					if (bPaused && !bAnn)
					{
						return JsonReply(403, TEXT("{\"error\":\"sign_in_paused\",\"message\":\"Sign in with SplatterVault is paused for this game. Try again later.\"}"));
					}
					++Refreshes;
					const FString Player = bAnn ? FString(Ann) : FString(Sam);
					const FString Amr = bAnn ? FString(TEXT("email")) : RefreshAmr;
					const FString Rotated = FString::Printf(TEXT("%s_R%d"), bAnn ? TEXT("svpr1_ANN") : TEXT("svpr1_SV"), Refreshes);
					return JsonReply(200, Answer(Jwt(H, Player, FString::Printf(TEXT("r%d"), Refreshes), Amr), Player, Rotated, Amr));
				}
				if (R.Url.EndsWith(TEXT("/player-auth/sign-out")))
				{
					SignedOut.Add(SvJson::GetString(BodyOf(R), TEXT("refreshToken")));
					return FSvHttpResponse::Make(204, FString());
				}
				return JsonReply(200, Profile);
			};
		}
	};

	void ShowNothing(const FSvActivationCode&)
	{
	}
}

// ─── the flow, and the refresh token it answers ───────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvSplatterVaultSignInTest, "SplatterVault.Unit.SplatterVaultSignIn", SV_TEST_FLAGS)
bool FSvSplatterVaultSignInTest::RunTest(const FString& Parameters)
{
	TSharedRef<FRecordingStore> Recording = MakeShared<FRecordingStore>();
	FHarness H(Recording);
	FSvWorld W;
	W.Polls = {TEXT("pending"), TEXT("slow"), TEXT("approve")};
	H.Transport->Handler = W.Handler(H);
	TArray<FSvActivationCode> Codes;
	int32 SignedIn = 0;
	H.Client->Auth().OnSignedIn.AddLambda([&SignedIn](const FSvSignInResult&) { ++SignedIn; });

	const TSvResult<FSvSignInResult> R = Now(H.Client->Auth().SignInWithSplatterVault([&Codes](const FSvActivationCode& Code) { Codes.Add(Code); }));
	TestTrue(TEXT("signed in"), R.IsOk());
	TestEqual(TEXT("one code handed to the game"), Codes.Num(), 1);
	if (Codes.Num() == 1)
	{
		TestEqual(TEXT("user code"), Codes[0].UserCode, FString(UserCode));
		TestEqual(TEXT("verification uri"), Codes[0].VerificationUri, FString(TEXT("https://splattervault.com/activate")));
		TestEqual(TEXT("verification uri complete"), Codes[0].VerificationUriComplete, FString(TEXT("https://splattervault.com/activate?code=BCDF-GHJK")));
		TestEqual(TEXT("expires in"), Codes[0].ExpiresIn, 600);
	}
	TestEqual(TEXT("one start"), W.StartCount, 1);
	TestEqual(TEXT("three polls"), W.PollCount, 3);
	int64 GameId = 0;
	TestTrue(TEXT("the start names the game"), H.Transport->Requests.Num() > 0 && SvJson::GetInt64(BodyOf(H.Transport->Requests[0]), TEXT("gameId"), GameId) && GameId == 4242);
	TestTrue(TEXT("every poll sends the device code"), W.PollDeviceCodes.Num() == 3 && W.PollDeviceCodes[0] == DeviceCode && W.PollDeviceCodes[2] == DeviceCode);
	TestTrue(TEXT("waits: the interval, again, then 5 s more after slow_down"), H.Clock->Delays == TArray<double>({5.0, 5.0, 10.0}));
	if (R.IsOk())
	{
		TestEqual(TEXT("method"), R.GetValue().Method, FString(SvProviders::SplatterVault));
		TestTrue(TEXT("renewable and saved"), R.GetValue().Renewable && R.GetValue().SavedToDevice);
	}
	TestEqual(TEXT("the player"), H.Client->Auth().GetPlayerId(), FString(Sam));
	TestEqual(TEXT("GetMethod"), H.Client->Auth().GetMethod(), FString(SvProviders::SplatterVault));
	TestEqual(TEXT("refresh token stored"), StoredRefresh(H), FString(TEXT("svpr1_SV")));
	TestEqual(TEXT("stored with its player"), StoredRefresh(H, TEXT("player")), FString(Sam));
	TestEqual(TEXT("last sign-in"), H.Client->Auth().GetLastSignInMethod().GetValue(), FString(SvProviders::SplatterVault));
	TestEqual(TEXT("signed-in event once"), SignedIn, 1);

	// The token runs out: renewed with the refresh token, and the sign-in stays a SplatterVault one.
	H.Clock->Advance(4000);
	TestTrue(TEXT("a request after expiry"), Now(H.Client->Auth().GetMe()).IsOk());
	TestTrue(TEXT("one refresh, with the stored token"), W.RefreshSent.Num() == 1 && W.RefreshSent[0] == TEXT("svpr1_SV"));
	TestEqual(TEXT("still splattervault after a refresh"), H.Client->Auth().GetMethod(), FString(SvProviders::SplatterVault));
	TestEqual(TEXT("rotated token stored"), StoredRefresh(H), FString(TEXT("svpr1_SV_R1")));
	TestEqual(TEXT("last sign-in still splattervault"), H.Client->Auth().GetLastSignInMethod().GetValue(), FString(SvProviders::SplatterVault));

	// The next launch: Restore signs the SplatterVault player back in with the refresh token.
	H.Restart();
	const TSvResult<bool> Restored = Now(H.Client->Auth().Restore());
	TestTrue(TEXT("restored"), Restored.IsOk() && Restored.GetValue());
	TestEqual(TEXT("restored player"), H.Client->Auth().GetPlayerId(), FString(Sam));
	TestEqual(TEXT("restored as splattervault"), H.Client->Auth().GetMethod(), FString(SvProviders::SplatterVault));
	TestTrue(TEXT("restore spent the stored token"), W.RefreshSent.Num() == 2 && W.RefreshSent[1] == TEXT("svpr1_SV_R1"));

	// A refreshed token whose amr names no refresh-token method is taken as email (what an older API answers).
	W.RefreshAmr = TEXT("device");
	TestTrue(TEXT("refresh"), Now(H.Client->Auth().Refresh()).IsOk());
	TestEqual(TEXT("no refresh method in the amr: email"), H.Client->Auth().GetMethod(), FString(SvProviders::Email));

	// Unlinking splattervault is sent like any provider. This sign-in is an email one now: its refresh token stays.
	const int32 Sent = H.Transport->Requests.Num();
	TestTrue(TEXT("unlink splattervault: sent"), Now(H.Client->Auth().Unlink(SvProviders::SplatterVault)).IsOk());
	TestTrue(TEXT("unlink splattervault: one DELETE of the link"), H.Transport->Requests.Num() == Sent + 1 &&
		H.Transport->Requests.Last().Method == TEXT("DELETE") && H.Transport->Requests.Last().Url.EndsWith(TEXT("/player-auth/link/splattervault")));
	TestFalse(TEXT("unlink splattervault from an email sign-in: its refresh token stays"), StoredRefresh(H).IsEmpty());

	TestTrue(TEXT("the device code is never stored"), Recording->NeverHeld(DeviceCode));
	TestTrue(TEXT("logs never carry the device code or the refresh token"), H.LogsFreeOf(DeviceCode) && H.LogsFreeOf(TEXT("svpr1_SV")));
	return true;
}

// ─── how it ends ──────────────────────────────────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvSplatterVaultSignInEndsTest, "SplatterVault.Unit.SplatterVaultSignInEnds", SV_TEST_FLAGS)
bool FSvSplatterVaultSignInEndsTest::RunTest(const FString& Parameters)
{
	// Declined: access_denied (the API's 400), nobody signed in, no more polls.
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("pending"), TEXT("access_denied")};
		H.Transport->Handler = W.Handler(H);
		const TSvResult<FSvSignInResult> R = Now(H.Client->Auth().SignInWithSplatterVault(&ShowNothing));
		TestTrue(TEXT("declined: access_denied"), R.IsError() && R.GetError().Is(TEXT("access_denied")) && R.GetError().Status == 400);
		TestFalse(TEXT("declined: nobody signed in"), H.Client->Auth().IsSignedIn());
		TestTrue(TEXT("declined: nothing stored"), StoredRefresh(H).IsEmpty());
		TestEqual(TEXT("declined: no more polls"), W.PollCount, 2);
	}
	// The API says the code expired (or was already used).
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("expired_token")};
		H.Transport->Handler = W.Handler(H);
		const TSvResult<FSvSignInResult> R = Now(H.Client->Auth().SignInWithSplatterVault(&ShowNothing));
		TestTrue(TEXT("expired: expired_token"), R.IsError() && R.GetError().Is(TEXT("expired_token")) && R.GetError().Status == 400);
	}
	// The code runs out on the device: no poll that would land at its end (the API could only answer slow_down); the
	// flow waits until then and ends with expired_token (status 0).
	{
		FHarness H;
		FSvWorld W;
		W.ExpiresIn = 12;
		H.Transport->Handler = W.Handler(H);
		const TSvResult<FSvSignInResult> R = Now(H.Client->Auth().SignInWithSplatterVault(&ShowNothing));
		TestTrue(TEXT("ran out: expired_token on the device"), R.IsError() && R.GetError().Is(TEXT("expired_token")) && R.GetError().Status == 0);
		TestEqual(TEXT("ran out: polls at 5 and 10 s, none at 12 s"), W.PollCount, 2);
		TestTrue(TEXT("ran out: the last wait ends at the code's end"), H.Clock->Delays == TArray<double>({5.0, 5.0, 2.0}));
	}
	// No answer, 408, 429, 5xx: asked again after a wait that doubles from the interval (Retry-After when longer),
	// back to the interval after an answer; never ended by them.
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("offline"), TEXT("busy"), TEXT("pending"), TEXT("approve")};
		H.Transport->Handler = W.Handler(H);
		const TSvResult<FSvSignInResult> R = Now(H.Client->Auth().SignInWithSplatterVault(&ShowNothing));
		TestTrue(TEXT("transient: signed in"), R.IsOk());
		TestEqual(TEXT("transient: each poll sent once"), W.PollCount, 4);
		TestTrue(TEXT("transient: waits 5, 10 (doubled), Retry-After 30, then 5"), H.Clock->Delays == TArray<double>({5.0, 10.0, 30.0, 5.0}));
	}
	// Failures in a row: 10, 20, 40, then at most 60 s.
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("offline"), TEXT("offline"), TEXT("bad_gateway"), TEXT("offline"), TEXT("offline"), TEXT("pending"), TEXT("approve")};
		H.Transport->Handler = W.Handler(H);
		TestTrue(TEXT("backoff: signed in"), Now(H.Client->Auth().SignInWithSplatterVault(&ShowNothing)).IsOk());
		TestTrue(TEXT("backoff: 5, 10, 20, 40, 60, 60, 5"), H.Clock->Delays == TArray<double>({5.0, 10.0, 20.0, 40.0, 60.0, 60.0, 5.0}));
	}
	// A Retry-After that reaches past the code's end: no more polls.
	{
		FHarness H;
		FSvWorld W;
		W.ExpiresIn = 30;
		W.Polls = {TEXT("busy")};
		H.Transport->Handler = W.Handler(H);
		const TSvResult<FSvSignInResult> R = Now(H.Client->Auth().SignInWithSplatterVault(&ShowNothing));
		TestTrue(TEXT("Retry-After past the end: expired_token on the device"), R.IsError() && R.GetError().Is(TEXT("expired_token")) && R.GetError().Status == 0);
		TestEqual(TEXT("Retry-After past the end: one poll"), W.PollCount, 1);
		TestTrue(TEXT("Retry-After past the end: waits 5, then until the end"), H.Clock->Delays == TArray<double>({5.0, 25.0}));
	}
	// slow_down: 5 seconds more, or the longer interval the API names ({ error, message, interval }), from now on.
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("slow20"), TEXT("pending"), TEXT("slow"), TEXT("approve")};
		H.Transport->Handler = W.Handler(H);
		TestTrue(TEXT("slow_down 20: signed in"), Now(H.Client->Auth().SignInWithSplatterVault(&ShowNothing)).IsOk());
		TestTrue(TEXT("slow_down 20: waits 5, 20, 20, then 25"), H.Clock->Delays == TArray<double>({5.0, 20.0, 20.0, 25.0}));
	}
	// Cancelled while the code is shown: completes at once; the approval that was on its way is nobody's (signed out).
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("approve")};
		H.Transport->Handler = W.Handler(H);
		H.Transport->bDeferred = true;
		TSharedRef<FSvCancelHandle> Cancel = MakeShared<FSvCancelHandle>();
		TSvFuture<FSvSignInResult> F = H.Client->Auth().SignInWithSplatterVault(&ShowNothing, Cancel);
		H.Transport->PumpOne(TEXT("/player-auth/splattervault/activation")); // the code arrives; the first poll is sent
		TestEqual(TEXT("cancel: a poll in flight"), H.Transport->Queued(), 1);
		TestFalse(TEXT("cancel: still waiting"), F.IsReady());
		Cancel->Cancel();
		TestTrue(TEXT("cancel: completes at once with cancelled"), F.IsReady() && F.Get().GetError().Is(SvErrorCodes::Cancelled));
		H.Transport->Pump();
		TestFalse(TEXT("cancel: nobody signed in"), H.Client->Auth().IsSignedIn());
		TestTrue(TEXT("cancel: the late approval's refresh token is signed out"), W.SignedOut.Contains(TEXT("svpr1_SV")));
		TestTrue(TEXT("cancel: nothing stored"), StoredRefresh(H).IsEmpty());
		Cancel->Cancel(); // again: nothing happens
	}
	// Cancelled before it starts: nothing is sent.
	{
		FHarness H;
		FSvWorld W;
		H.Transport->Handler = W.Handler(H);
		TSharedRef<FSvCancelHandle> Early = MakeShared<FSvCancelHandle>();
		Early->Cancel();
		const TSvResult<FSvSignInResult> R = Now(H.Client->Auth().SignInWithSplatterVault(&ShowNothing, Early));
		TestTrue(TEXT("cancelled first: cancelled"), R.IsError() && R.GetError().Is(SvErrorCodes::Cancelled));
		TestEqual(TEXT("cancelled first: nothing sent"), H.Transport->Requests.Num(), 0);
	}
	// Cancelled from inside OnCode: no poll is sent.
	{
		FHarness H;
		FSvWorld W;
		H.Transport->Handler = W.Handler(H);
		TSharedRef<FSvCancelHandle> Cancel = MakeShared<FSvCancelHandle>();
		const TSvResult<FSvSignInResult> R = Now(H.Client->Auth().SignInWithSplatterVault([Cancel](const FSvActivationCode&) { Cancel->Cancel(); }, Cancel));
		TestTrue(TEXT("cancelled in OnCode: cancelled"), R.IsError() && R.GetError().Is(SvErrorCodes::Cancelled));
		TestEqual(TEXT("cancelled in OnCode: no poll"), W.PollCount, 0);
	}
	// A newer SignInWithSplatterVault ends the one still waiting.
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("pending"), TEXT("approve")};
		H.Transport->Handler = W.Handler(H);
		H.Transport->bDeferred = true;
		TSvFuture<FSvSignInResult> First = H.Client->Auth().SignInWithSplatterVault(&ShowNothing);
		H.Transport->PumpOne(TEXT("/player-auth/splattervault/activation"));
		TSvFuture<FSvSignInResult> Second = H.Client->Auth().SignInWithSplatterVault(&ShowNothing);
		TestTrue(TEXT("replaced: the first ends with sign_in_changed"), First.IsReady() && First.Get().GetError().Is(SvErrorCodes::SignInChanged));
		H.Transport->Pump();
		TestTrue(TEXT("replaced: the second signs in"), Second.IsReady() && Second.Get().IsOk() && H.Client->Auth().GetPlayerId() == Sam);
	}
	// Another game sign-in started while the code is shown wins: the approval is not used and its token is signed out.
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("approve")};
		H.Transport->Handler = W.Handler(H);
		H.Transport->bDeferred = true;
		TSvFuture<FSvSignInResult> F = H.Client->Auth().SignInWithSplatterVault(&ShowNothing);
		H.Transport->PumpOne(TEXT("/player-auth/splattervault/activation"));
		TSvFuture<FSvSignInResult> Steam = H.Client->Auth().SignInWithSteam(TEXT("abcd"));
		TestTrue(TEXT("another sign-in: sign_in_changed at once, with the poll still on its way"), F.IsReady() && F.Get().GetError().Is(SvErrorCodes::SignInChanged));
		H.Transport->Pump();
		TestTrue(TEXT("another sign-in: Steam wins"), Steam.IsReady() && Steam.Get().IsOk() && H.Client->Auth().GetMethod() == SvProviders::Steam);
		TestTrue(TEXT("another sign-in: the approval's refresh token is signed out"), W.SignedOut.Contains(TEXT("svpr1_SV")));
		TestTrue(TEXT("another sign-in: nothing stored"), StoredRefresh(H).IsEmpty());
	}
	// A sign-out while the code is shown ends it at once, also with a poll on its way.
	{
		FHarness H;
		FSvWorld W;
		H.Transport->Handler = W.Handler(H);
		H.Transport->bDeferred = true;
		TSvFuture<FSvSignInResult> F = H.Client->Auth().SignInWithSplatterVault(&ShowNothing);
		H.Transport->PumpOne(TEXT("/player-auth/splattervault/activation"));
		H.Client->Auth().SignOut();
		TestTrue(TEXT("sign-out: sign_in_changed at once"), F.IsReady() && F.Get().GetError().Is(SvErrorCodes::SignInChanged));
		H.Transport->Pump();
		TestEqual(TEXT("sign-out: no poll after it"), W.PollCount, 1);
	}
	// A game sign-in or a sign-out while the flow waits between two polls ends it at once, not when its wait is over.
	for (int32 Variant = 0; Variant < 2; ++Variant)
	{
		TArray<TFunction<void()>> Held;
		FHarness H;
		H.Options.Delay = [&Held](double, TFunction<void()> Then) { Held.Add(MoveTemp(Then)); };
		H.Restart();
		FSvWorld W;
		W.Polls = {TEXT("approve")};
		H.Transport->Handler = W.Handler(H);
		TSvFuture<FSvSignInResult> F = H.Client->Auth().SignInWithSplatterVault(&ShowNothing);
		TestTrue(TEXT("waiting: in its first wait"), Held.Num() == 1 && !F.IsReady());
		if (Variant == 0)
		{
			TSvFuture<FSvSignInResult> Steam = H.Client->Auth().SignInWithSteam(TEXT("abcd"));
			TestTrue(TEXT("waiting: the Steam sign-in stands"), Steam.IsReady() && Steam.Get().IsOk() && H.Client->Auth().GetMethod() == SvProviders::Steam);
		}
		else
		{
			H.Client->Auth().SignOut();
		}
		TestTrue(TEXT("waiting: sign_in_changed at once"), F.IsReady() && F.Get().GetError().Is(SvErrorCodes::SignInChanged));
		if (Held.Num() > 0)
		{
			TFunction<void()> First = Held[0];
			First(); // the wait ends: nothing is left to do
		}
		TestEqual(TEXT("waiting: no poll"), W.PollCount, 0);
	}
	// Shutdown while the code is shown: client_shutdown at once; a late answer changes nothing.
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("approve")};
		H.Transport->Handler = W.Handler(H);
		H.Transport->bDeferred = true;
		TSvFuture<FSvSignInResult> F = H.Client->Auth().SignInWithSplatterVault(&ShowNothing);
		H.Transport->PumpOne(TEXT("/player-auth/splattervault/activation"));
		H.Client->Shutdown();
		TestTrue(TEXT("shutdown: client_shutdown"), F.IsReady() && F.Get().GetError().Is(SvErrorCodes::Shutdown));
		H.Transport->Pump();
		TestFalse(TEXT("shutdown: nobody signed in"), H.Client->Auth().IsSignedIn());
	}
	// The poll's pipeline option: a 4xx / 5xx comes back as a response (the flow reads it), a redirect stays an error.
	{
		FHarness H;
		FSvPipeline& P = H.Client->GetPipeline();
		H.Transport->Handler = [](const FSvHttpRequest& R)
		{
			if (R.Url.EndsWith(TEXT("/moved"))) return FSvHttpResponse::Make(307, FString());
			return JsonReply(400, TEXT("{\"error\":\"slow_down\",\"message\":\"x\",\"interval\":10}"));
		};
		FSvCall Call = FSvCall::Post(TEXT("/player-auth/splattervault/activation/poll"), TEXT("{}"), ESvRetry::Never);
		Call.bAllowErrorAnswers = true;
		TOptional<TSvResult<FSvHttpResponse>> Seen;
		P.Send(Call, FString(), [&Seen](const TSvResult<FSvHttpResponse>& R) { Seen = R; });
		TestTrue(TEXT("error answers: a 400 is handed back as a response"), Seen.IsSet() && Seen->IsOk() && Seen->GetValue().Status == 400);
		Call.Path = TEXT("/moved");
		Seen.Reset();
		P.Send(Call, FString(), [&Seen](const TSvResult<FSvHttpResponse>& R) { Seen = R; });
		TestTrue(TEXT("error answers: a redirect is still refused"), Seen.IsSet() && Seen->IsError() && Seen->GetError().Is(SvErrorCodes::RedirectRefused));
		Call.bAllowErrorAnswers = false;
		Call.Path = TEXT("/player-auth/splattervault/activation/poll");
		Seen.Reset();
		P.Send(Call, FString(), [&Seen](const TSvResult<FSvHttpResponse>& R) { Seen = R; });
		TestTrue(TEXT("without the option a 400 is an error"), Seen.IsSet() && Seen->IsError() && Seen->GetError().Is(TEXT("slow_down")));
	}
	// Refusals of the start (Sign in with SplatterVault off for the game) end it: never sent again.
	{
		FHarness H;
		H.Transport->Handler = [](const FSvHttpRequest&) { return ErrorReply(404, TEXT("provider_not_enabled")); };
		const TSvResult<FSvSignInResult> R = Now(H.Client->Auth().SignInWithSplatterVault(&ShowNothing));
		TestTrue(TEXT("off: provider_not_enabled"), R.IsError() && R.GetError().Is(TEXT("provider_not_enabled")));
		TestEqual(TEXT("off: sent once"), H.Transport->Requests.Num(), 1);
	}
	// A start answer without a device code is not used.
	{
		FHarness H;
		H.Transport->Handler = [](const FSvHttpRequest&) { return JsonReply(200, TEXT("{\"userCode\":\"BCDF-GHJK\"}")); };
		int32 Shown = 0;
		const TSvResult<FSvSignInResult> R = Now(H.Client->Auth().SignInWithSplatterVault([&Shown](const FSvActivationCode&) { ++Shown; }));
		TestTrue(TEXT("unreadable start: invalid_response"), R.IsError() && R.GetError().Is(SvErrorCodes::InvalidResponse));
		TestEqual(TEXT("unreadable start: no code shown"), Shown, 0);
	}
	return true;
}

// ─── the auth epoch moves when the approval is taken, not when the code is shown ─────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvSplatterVaultSignInEpochTest, "SplatterVault.Unit.SplatterVaultSignInEpoch", SV_TEST_FLAGS)
bool FSvSplatterVaultSignInEpochTest::RunTest(const FString& Parameters)
{
	// The signed-in email player renews while the code is shown: that renewal is used (nothing is signed out).
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("approve")};
		H.Transport->Handler = W.Handler(H);
		Now(H.Client->Auth().SignInWithPassword(TEXT("ann@example.com"), TEXT("password1")));
		H.Transport->bDeferred = true;
		TSvFuture<FSvSignInResult> Flow = H.Client->Auth().SignInWithSplatterVault(&ShowNothing);
		TSvFuture<FSvSignInResult> Renew = H.Client->Auth().Refresh();
		H.Transport->PumpOne(TEXT("/player-auth/splattervault/activation")); // the code is shown; the first poll is sent
		H.Transport->PumpOne(TEXT("/player-auth/refresh"));
		TestTrue(TEXT("a renewal while the code is shown is used"), Renew.IsReady() && Renew.Get().IsOk());
		TestEqual(TEXT("Ann still signed in"), H.Client->Auth().GetPlayerId(), FString(Ann));
		TestEqual(TEXT("Ann's rotated token kept"), StoredRefresh(H), FString(TEXT("svpr1_ANN_R1")));
		TestEqual(TEXT("nothing signed out"), W.SignedOut.Num(), 0);
		H.Transport->Pump();
		TestTrue(TEXT("then the approval is taken"), Flow.IsReady() && Flow.Get().IsOk() && H.Client->Auth().GetPlayerId() == Sam);
		TestEqual(TEXT("the SplatterVault refresh token is stored"), StoredRefresh(H), FString(TEXT("svpr1_SV")));
	}
	// A renewal still in flight when the approval is taken is not used, and its rotated token is signed out.
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("approve")};
		H.Transport->Handler = W.Handler(H);
		Now(H.Client->Auth().SignInWithPassword(TEXT("ann@example.com"), TEXT("password1")));
		H.Transport->bDeferred = true;
		TSvFuture<FSvSignInResult> Flow = H.Client->Auth().SignInWithSplatterVault(&ShowNothing);
		H.Transport->PumpOne(TEXT("/player-auth/splattervault/activation"));
		TSvFuture<FSvSignInResult> Renew = H.Client->Auth().Refresh();
		H.Transport->PumpOne(TEXT("/activation/poll")); // approved: taken now
		TestTrue(TEXT("approval taken"), Flow.IsReady() && Flow.Get().IsOk());
		H.Transport->Pump(); // Ann's renewal answers late
		TestTrue(TEXT("the late renewal is not used"), Renew.IsReady() && Renew.Get().GetError().Is(SvErrorCodes::SignInChanged));
		TestEqual(TEXT("the SplatterVault player stays"), H.Client->Auth().GetPlayerId(), FString(Sam));
		TestEqual(TEXT("its refresh token stays stored"), StoredRefresh(H), FString(TEXT("svpr1_SV")));
		TestTrue(TEXT("the late renewal's token is signed out"), W.SignedOut.Contains(TEXT("svpr1_ANN_R1")));
	}
	return true;
}

// ─── the player's account, and a session the API ends while the code is shown ─────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvSplatterVaultSignInAccountTest, "SplatterVault.Unit.SplatterVaultSignInAccount", SV_TEST_FLAGS)
bool FSvSplatterVaultSignInAccountTest::RunTest(const FString& Parameters)
{
	// Unlink splattervault while signed in with it: sent as the player, and this device's refresh token (which the API
	// has just ended) is deleted; the player token lasts until it runs out.
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("approve")};
		H.Transport->Handler = W.Handler(H);
		TestTrue(TEXT("unlink: signed in"), Now(H.Client->Auth().SignInWithSplatterVault(&ShowNothing)).IsOk());
		TestEqual(TEXT("unlink: refresh token stored"), StoredRefresh(H), FString(TEXT("svpr1_SV")));
		TestTrue(TEXT("unlink: ok"), Now(H.Client->Auth().Unlink(SvProviders::SplatterVault)).IsOk());
		const FSvHttpRequest& Last = H.Transport->Requests.Last();
		TestTrue(TEXT("unlink: a DELETE of the link, as the player"), Last.Method == TEXT("DELETE") &&
			Last.Url.EndsWith(TEXT("/player-auth/link/splattervault")) && Last.Headers.Contains(TEXT("Authorization")));
		TestTrue(TEXT("unlink: the refresh token is deleted"), StoredRefresh(H).IsEmpty());
		TestTrue(TEXT("unlink: still signed in until the token runs out"), H.Client->Auth().IsSignedIn());
	}
	// The player's last way in: the API refuses (409 last_identity), nothing changes here.
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("approve")};
		TFunction<FSvHttpResponse(const FSvHttpRequest&)> Api = W.Handler(H);
		H.Transport->Handler = [Api](const FSvHttpRequest& R)
		{
			if (R.Url.EndsWith(TEXT("/player-auth/link/splattervault"))) return ErrorReply(409, TEXT("last_identity"));
			return Api(R);
		};
		TestTrue(TEXT("last identity: signed in"), Now(H.Client->Auth().SignInWithSplatterVault(&ShowNothing)).IsOk());
		const TSvResult<FSvPlayerProfile> R = Now(H.Client->Auth().Unlink(SvProviders::SplatterVault));
		TestTrue(TEXT("last identity: refused"), R.IsError() && R.GetError().Is(TEXT("last_identity")) && R.GetError().Status == 409);
		TestEqual(TEXT("last identity: the refresh token stays"), StoredRefresh(H), FString(TEXT("svpr1_SV")));
	}
	// RemoveEmail of a SplatterVault sign-in: the API ends every refresh-token sign-in of the player, this one too.
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("approve")};
		H.Transport->Handler = W.Handler(H);
		TestTrue(TEXT("remove email: signed in"), Now(H.Client->Auth().SignInWithSplatterVault(&ShowNothing)).IsOk());
		TestTrue(TEXT("remove email: ok"), Now(H.Client->Auth().RemoveEmail(TEXT("password1"))).IsOk());
		TestTrue(TEXT("remove email: the refresh token is deleted"), StoredRefresh(H).IsEmpty());
	}
	// Another player signs in while RemoveEmail is on its way: that player's refresh token stays.
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("approve")};
		H.Transport->Handler = W.Handler(H);
		TestTrue(TEXT("remove email race: signed in"), Now(H.Client->Auth().SignInWithSplatterVault(&ShowNothing)).IsOk());
		H.Transport->bDeferred = true;
		TSvFuture<FSvPlayerProfile> Removed = H.Client->Auth().RemoveEmail(TEXT("password1"));
		TSvFuture<FSvSignInResult> AnnIn = H.Client->Auth().SignInWithPassword(TEXT("ann@example.com"), TEXT("password1"));
		H.Transport->PumpOne(TEXT("/player-auth/email/password"));
		TestTrue(TEXT("remove email race: Ann signed in"), AnnIn.IsReady() && AnnIn.Get().IsOk());
		H.Transport->Pump();
		TestTrue(TEXT("remove email race: removed"), Removed.IsReady() && Removed.Get().IsOk());
		TestEqual(TEXT("remove email race: Ann's refresh token stays"), StoredRefresh(H), FString(TEXT("svpr1_ANN")));
	}
	// The API ends the signed-in player's session while the code is shown (token_invalid): the flow keeps waiting
	// (only the game's own sign-in, sign-out or erase ends it) and then signs the approved player in.
	{
		FHarness H;
		FSvWorld W;
		W.Polls = {TEXT("approve")};
		TFunction<FSvHttpResponse(const FSvHttpRequest&)> Api = W.Handler(H);
		H.Transport->Handler = [Api](const FSvHttpRequest& R)
		{
			if (R.Url.EndsWith(TEXT("/player-auth/me"))) return ErrorReply(401, TEXT("token_invalid"));
			return Api(R);
		};
		TestTrue(TEXT("API ended: Ann signed in"), Now(H.Client->Auth().SignInWithPassword(TEXT("ann@example.com"), TEXT("password1"))).IsOk());
		H.Transport->bDeferred = true;
		TSvFuture<FSvSignInResult> Flow = H.Client->Auth().SignInWithSplatterVault(&ShowNothing);
		H.Transport->PumpOne(TEXT("/player-auth/splattervault/activation")); // the code is shown; the first poll is sent
		TSvFuture<FSvPlayerProfile> Me = H.Client->Auth().GetMe();
		H.Transport->PumpOne(TEXT("/player-auth/me")); // the API refuses Ann's token
		TestTrue(TEXT("API ended: the request failed"), Me.IsReady() && Me.Get().IsError());
		TestFalse(TEXT("API ended: Ann is signed out"), H.Client->Auth().IsSignedIn());
		TestFalse(TEXT("API ended: the flow still waits"), Flow.IsReady());
		H.Transport->Pump();
		TestTrue(TEXT("API ended: then the approval is taken"), Flow.IsReady() && Flow.Get().IsOk() && H.Client->Auth().GetPlayerId() == Sam);
	}
	return true;
}

// ─── renewals paused by the studio (403 sign_in_paused): not final ───────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvSplatterVaultSignInPausedTest, "SplatterVault.Unit.SplatterVaultSignInPaused", SV_TEST_FLAGS)
bool FSvSplatterVaultSignInPausedTest::RunTest(const FString& Parameters)
{
	FHarness H;
	FSvWorld W;
	W.Polls = {TEXT("approve")};
	H.Transport->Handler = W.Handler(H);
	TestTrue(TEXT("paused: signed in"), Now(H.Client->Auth().SignInWithSplatterVault(&ShowNothing)).IsOk());
	int32 Required = 0;
	H.Client->Auth().OnSignInRequired.AddLambda([&Required](const FSvSignInRequired&) { ++Required; });
	int32 SignedOut = 0;
	H.Client->Auth().OnSignedOut.AddLambda([&SignedOut]() { ++SignedOut; });

	// The studio switches Sign in with SplatterVault off for now.
	W.bPaused = true;
	const TSvResult<FSvSignInResult> R = Now(H.Client->Auth().Refresh());
	TestTrue(TEXT("paused: Refresh answers sign_in_paused (403)"), R.IsError() && R.GetError().Is(SvErrorCodes::SignInPaused) && R.GetError().Status == 403);
	TestEqual(TEXT("paused: the refresh token is kept"), StoredRefresh(H), FString(TEXT("svpr1_SV")));
	TestTrue(TEXT("paused: still signed in"), H.Client->Auth().IsSignedIn());
	// Due for renewal, not yet expired: the request goes through with the current token.
	H.Clock->Advance(3540);
	TestTrue(TEXT("paused: a request due for renewal still works"), Now(H.Client->Auth().GetMe()).IsOk());
	// Expired while paused: the request fails with sign_in_paused; nothing is dropped, the game is not told.
	H.Clock->Advance(300);
	const TSvResult<FSvPlayerProfile> Me = Now(H.Client->Auth().GetMe());
	TestTrue(TEXT("paused: after expiry the request answers sign_in_paused"), Me.IsError() && Me.GetError().Is(SvErrorCodes::SignInPaused));
	TestEqual(TEXT("paused: still kept"), StoredRefresh(H), FString(TEXT("svpr1_SV")));
	TestEqual(TEXT("paused: no On Sign In Required"), Required, 0);
	TestEqual(TEXT("paused: not signed out"), SignedOut, 0);
	TestEqual(TEXT("paused: last sign-in kept"), H.Client->Auth().GetLastSignInMethod().GetValue(), FString(SvProviders::SplatterVault));

	// Switched back on: the same refresh token renews.
	W.bPaused = false;
	TestTrue(TEXT("resumed: the request renews and goes through"), Now(H.Client->Auth().GetMe()).IsOk());
	TestTrue(TEXT("resumed: with the kept refresh token"), W.RefreshSent.Num() > 0 && W.RefreshSent.Last() == TEXT("svpr1_SV"));
	TestEqual(TEXT("resumed: the rotated token is stored"), StoredRefresh(H), FString(TEXT("svpr1_SV_R1")));
	TestEqual(TEXT("resumed: still splattervault"), H.Client->Auth().GetMethod(), FString(SvProviders::SplatterVault));

	// Restore while paused: sign_in_paused, the refresh token kept; a later Restore signs the player in.
	W.bPaused = true;
	H.Restart();
	const TSvResult<bool> Paused = Now(H.Client->Auth().Restore());
	TestTrue(TEXT("restore paused: sign_in_paused"), Paused.IsError() && Paused.GetError().Is(SvErrorCodes::SignInPaused));
	TestFalse(TEXT("restore paused: not signed in"), H.Client->Auth().IsSignedIn());
	TestEqual(TEXT("restore paused: the refresh token is kept"), StoredRefresh(H), FString(TEXT("svpr1_SV_R1")));
	W.bPaused = false;
	const TSvResult<bool> Restored = Now(H.Client->Auth().Restore());
	TestTrue(TEXT("restore resumed: signed in"), Restored.IsOk() && Restored.GetValue());
	TestEqual(TEXT("restore resumed: as splattervault"), H.Client->Auth().GetMethod(), FString(SvProviders::SplatterVault));
	return true;
}

#endif
