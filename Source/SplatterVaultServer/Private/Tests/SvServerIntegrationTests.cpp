// Copyright (c) SplatterVault. Licensed under the MIT License.

// Integration test of the keyed client against the studio API mock in tools/sdk-mock (node tools/sdk-mock/server.mjs
// --port 8787). It sends real calls through the engine HTTP stack (FSvUnrealHttpTransport, the default transport) to
// the region routes the mock serves: GET /regions/areas, POST /regions/player-areas and GET /regions/ready-times.
// The mock also serves the game-server session routes a matchmaker uses (create, list, get, stop, delete while
// pending), which this test does not call yet; it serves no other studio-backend route (billing, server pools, studio
// data, studio store and player-auth/studio all answer 404). It runs only when SV_MOCK_URL names the mock (for example
// http://127.0.0.1:8787/rest); without it the test logs a warning and passes.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SplatterVaultServerClient.h"
#include "Tests/SvServerTestSupport.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"

namespace
{
	/** A fake test key: it works only against the mock (which checks only that some key is sent). */
	const TCHAR* GMockKey = TEXT("sv_org_MockStudioKey_0123456789");

	FString MockBase()
	{
		FString Url = FPlatformMisc::GetEnvironmentVariable(TEXT("SV_MOCK_URL"));
		while (Url.EndsWith(TEXT("/"))) Url.LeftChopInline(1);
		return Url;
	}

	/** The state of one run: set bDone from the game thread when the last call answered. */
	struct FRun
	{
		TSharedPtr<FSplatterVaultServerClient> Client;
		bool bDone = false;
		double StartedAt = 0;
		FString Current = TEXT("start");
	};

	class FWaitForRun : public IAutomationLatentCommand
	{
	public:
		FWaitForRun(TSharedRef<FRun> InRun, FAutomationTestBase* InTest, double InTimeout) : Run(InRun), Test(InTest), Timeout(InTimeout) {}

		virtual bool Update() override
		{
			if (Run->bDone) return true;
			if (FPlatformTime::Seconds() - Run->StartedAt > Timeout)
			{
				Test->AddError(FString::Printf(TEXT("Timed out after %.0f s at: %s"), Timeout, *Run->Current));
				return true;
			}
			return false;
		}

	private:
		TSharedRef<FRun> Run;
		FAutomationTestBase* Test;
		double Timeout;
	};

	const FSvRegionAreaInfo* FindArea(const FSvRegionAreasAnswer& Answer, const TCHAR* Id)
	{
		return Answer.Areas.FindByPredicate([Id](const FSvRegionAreaInfo& A) { return A.Id == Id; });
	}

	/** Fails the test and finishes the run when R is an error. */
	template <typename T>
	bool Ok(FAutomationTestBase* Test, const TSharedRef<FRun>& Run, const TSvResult<T>& R)
	{
		if (R.IsOk()) return true;
		Test->AddError(FString::Printf(TEXT("%s failed: %s"), *Run->Current, *R.GetError().ToString()));
		Run->bDone = true;
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerMockRoutesTest, "SplatterVault.Server.Integration.MockRoutes", SV_SERVER_TEST_FLAGS)
bool FSvServerMockRoutesTest::RunTest(const FString& Parameters)
{
	const FString Base = MockBase();
	if (Base.IsEmpty())
	{
		AddWarning(TEXT("SV_MOCK_URL is not set: the integration test did not run."));
		return true;
	}

	FSvServerClientOptions Options;
	Options.ApiKey = GMockKey;
	Options.BaseUrl = Base;
	Options.bAllowAnyHostForDevelopment = true;
	// Options.Transport stays empty: the default FSvUnrealHttpTransport.
	FSvError Error;
	const TSharedPtr<FSplatterVaultServerClient> Client = FSplatterVaultServerClient::Create(Options, Error);
	if (!TestTrue(FString::Printf(TEXT("client created (%s)"), *Error.ToString()), Client.IsValid())) return false;

	const TSharedRef<FRun> Run = MakeShared<FRun>();
	Run->Client = Client;
	Run->StartedAt = FPlatformTime::Seconds();
	FAutomationTestBase* T = this;
	TSharedRef<FRun> S = Run;

	// Chain: Areas (public, no game) -> Areas (game key) -> Areas (pools) -> PlayerAreas -> PlayerArea -> ReadyTimes (key)
	// -> ReadyTimes (id). Each step runs from the previous answer, on the game thread.
	S->Current = TEXT("Regions().Areas (public)");
	Client->Regions().Areas().Next([T, S](const TSvResult<FSvRegionAreasAnswer>& R)
	{
		if (!Ok(T, S, R)) return;
		const FSvRegionAreaInfo* UsEast = FindArea(R.GetValue(), TEXT("us-east"));
		T->TestEqual(TEXT("seven public areas"), R.GetValue().Areas.Num(), 7);
		if (T->TestNotNull(TEXT("us-east is listed"), UsEast))
		{
			T->TestTrue(TEXT("us-east lists NYC3"), UsEast->Regions.Contains(TEXT("NYC3")));
			T->TestFalse(TEXT("the game's Vultr city is not in the public listing"), UsEast->Regions.Contains(TEXT("VMIA")));
			T->TestEqual(TEXT("us-east label"), UsEast->Label, FString(TEXT("US East")));
		}

		S->Current = TEXT("Regions().Areas (game key)");
		FSvAreasQuery Query;
		Query.GameKey = TEXT("org_SvMockGame_1763164800000_5eed0001");
		S->Client->Regions().Areas(Query).Next([T, S](const TSvResult<FSvRegionAreasAnswer>& R2)
		{
			if (!Ok(T, S, R2)) return;
			const FSvRegionAreaInfo* UsEast2 = FindArea(R2.GetValue(), TEXT("us-east"));
			if (T->TestNotNull(TEXT("us-east is listed (game key)"), UsEast2))
			{
				T->TestTrue(TEXT("the key adds the game's Vultr city VMIA"), UsEast2->Regions.Contains(TEXT("VMIA")));
			}
			T->TestNotNull(TEXT("the game's latam area is listed"), FindArea(R2.GetValue(), TEXT("latam")));

			S->Current = TEXT("Regions().Areas (pools)");
			FSvAreasQuery Pools;
			Pools.For = TEXT("pools");
			S->Client->Regions().Areas(Pools).Next([T, S](const TSvResult<FSvRegionAreasAnswer>& R3)
			{
				if (!Ok(T, S, R3)) return;
				T->TestEqual(TEXT("seven pool areas"), R3.GetValue().Areas.Num(), 7);

				S->Current = TEXT("Regions().PlayerAreas");
				TArray<FString> Ips;
				Ips.Add(TEXT("203.0.113.7"));
				Ips.Add(TEXT("198.51.100.9"));
				Ips.Add(TEXT("192.0.2.1"));
				S->Client->Regions().PlayerAreas(Ips).Next([T, S](const TSvResult<FSvPlayerAreasAnswer>& R4)
				{
					if (!Ok(T, S, R4)) return;
					const TArray<FSvPlayerAreaInfo>& P = R4.GetValue().Players;
					if (T->TestEqual(TEXT("one entry per address"), P.Num(), 3))
					{
						T->TestEqual(TEXT("first address, in order"), P[0].Ip, FString(TEXT("203.0.113.7")));
						T->TestTrue(TEXT("first is located"), P[0].Located);
						T->TestEqual(TEXT("first area"), P[0].Area, FString(TEXT("us-east")));
						T->TestEqual(TEXT("first country"), P[0].CountryCode, FString(TEXT("US")));
						T->TestFalse(TEXT("first region is named"), P[0].Region.IsEmpty());
						T->TestEqual(TEXT("second area"), P[1].Area, FString(TEXT("europe")));
						T->TestEqual(TEXT("second country"), P[1].CountryCode, FString(TEXT("DE")));
						T->TestFalse(TEXT("third is not located"), P[2].Located);
						T->TestTrue(TEXT("third has no region"), P[2].Region.IsEmpty());
						T->TestTrue(TEXT("third has no country"), P[2].CountryCode.IsEmpty());
						T->TestFalse(TEXT("first is not a vpn"), P[0].Vpn);
						T->TestFalse(TEXT("second is not a vpn"), P[1].Vpn);
						T->TestFalse(TEXT("third is not a vpn"), P[2].Vpn);
					}

					S->Current = TEXT("Regions().PlayerArea (areas limited)");
					TArray<FString> Only;
					Only.Add(TEXT("europe"));
					S->Client->Regions().PlayerArea(TEXT("203.0.113.7"), Only).Next([T, S](const TSvResult<FSvPlayerAreaInfo>& R5)
					{
						if (!Ok(T, S, R5)) return;
						T->TestTrue(TEXT("located"), R5.GetValue().Located);
						T->TestEqual(TEXT("the one listed area is chosen"), R5.GetValue().Area, FString(TEXT("europe")));
						T->TestFalse(TEXT("not a vpn"), R5.GetValue().Vpn);

						S->Current = TEXT("Regions().ReadyTimes (game key)");
						FSvReadyTimesGame Game;
						Game.GameKey = TEXT("org_SvMockGame_1763164800000_5eed0001");
						S->Client->Regions().ReadyTimes(Game).Next([T, S](const TSvResult<FSvReadyTimesAnswer>& R6)
						{
							if (!Ok(T, S, R6)) return;
							const FSvReadyTimesAnswer& A = R6.GetValue();
							T->TestEqual(TEXT("window days"), A.WindowDays, 14.0);
							T->TestEqual(TEXT("min sessions"), A.MinSessions, 5.0);
							T->TestEqual(TEXT("six regions"), A.Regions.Num(), 6);
							const FSvRegionReadyTime* Nyc = A.Regions.FindByPredicate([](const FSvRegionReadyTime& X) { return X.Region == TEXT("NYC3"); });
							if (T->TestNotNull(TEXT("NYC3 is listed"), Nyc))
							{
								T->TestTrue(TEXT("NYC3 has enough data"), Nyc->EnoughData);
								T->TestTrue(TEXT("NYC3 has a median"), Nyc->HasMedianSeconds && FMath::IsNearlyEqual(Nyc->MedianSeconds, 12.4));
							}
							const FSvRegionReadyTime* Vmia = A.Regions.FindByPredicate([](const FSvRegionReadyTime& X) { return X.Region == TEXT("VMIA"); });
							if (T->TestNotNull(TEXT("VMIA is listed"), Vmia))
							{
								T->TestTrue(TEXT("VMIA carries its estimate"), Vmia->HasEstimatedSeconds && FMath::IsNearlyEqual(Vmia->EstimatedSeconds, 150.0) && Vmia->Estimated);
							}

							S->Current = TEXT("Regions().ReadyTimes (game id)");
							FSvReadyTimesGame ById;
							ById.HasGameTypeConfigId = true;
							ById.GameTypeConfigId = 4242;
							S->Client->Regions().ReadyTimes(ById).Next([T, S](const TSvResult<FSvReadyTimesAnswer>& R7)
							{
								if (Ok(T, S, R7)) T->TestEqual(TEXT("six regions by id"), R7.GetValue().Regions.Num(), 6);

								// A game the mock does not know: the API's refusal comes back as an error, not a crash.
								S->Current = TEXT("Regions().ReadyTimes (unknown game)");
								FSvReadyTimesGame Unknown;
								Unknown.HasGameTypeConfigId = true;
								Unknown.GameTypeConfigId = 999;
								S->Client->Regions().ReadyTimes(Unknown).Next([T, S](const TSvResult<FSvReadyTimesAnswer>& R8)
								{
									T->TestTrue(TEXT("unknown game is a 404"), R8.IsError() && R8.GetError().Status == 404);
									S->bDone = true;
								});
							});
						});
					});
				});
			});
		});
	});

	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRun(Run, this, 60.0));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
#endif // SV_SERVER_ENGINE_SUPPORTED
