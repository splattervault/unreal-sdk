// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

// See SvServerSessionTypes.h: the module header stops a build below UE 5.5 with a clear #error, and UHT still makes
// this header's .gen.cpp on 5.3 / 5.4, so the #error is only pulled in where the module is supported.
#if SV_SERVER_ENGINE_SUPPORTED
#include "SplatterVaultServerModule.h"
#endif

#include "CoreMinimal.h"
#include "SvTypes.h"
#include "SvServerRegionBillingTypes.generated.h"

/**
 * Models of the keyed client's region and billing calls (FSplatterVaultServerClient::Regions(), Billing()), field for
 * field with the Unity SDK's RegionAreaInfo / NearestRegionsAnswer / PlayerAreaInfo / ReadyTimesAnswer and
 * CreditBalance / CreditStats / OrgCreditStats / Subscription / UsageStats models. Field names are the API's JSON names
 * in PascalCase; balances and prices are doubles; ids are int64.
 *
 * A number or bool the API may leave out or send as null has a Has... flag; a string it may leave out or send as null
 * is empty. Request fields: an empty string or an unset Has... flag is left out of the query.
 */

/** The limits of the region calls (Node MAX_PLAYER_IPS / MAX_PLAYER_AREA_IPS, Unity MaxPlayerIps / PlayerAreasRequest). */
namespace SvRegionLimits
{
	/** Most addresses Regions().Nearest takes. */
	inline constexpr int32 MaxPlayerIps = 32;
	/** Most addresses Regions().PlayerAreas takes (it needs at least one). */
	inline constexpr int32 MaxPlayerAreaIps = 100;
	/** Most area ids PlayerAreas takes: every area the API has (8, latam included). */
	inline constexpr int32 MaxPlayerAreaList = 8;
}

// ─── Regions ──────────────────────────────────────────────────────────────────────────────────────────────────────────

/** One region of FSvNearestRegionsAnswer::Regions. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvNearestRegion
{
	GENERATED_BODY()

	/** The region code to send as a session's region, such as "NYC3". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	FString Slug;

	/** The region's name to show, such as "New York 3". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	FString Name;

	/** The region's area id, such as "us-east"; empty for a region in none. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	FString Area;
};

/** The answer of Regions().Nearest (POST /regions/nearest): the regions ranked for a group of players, best first. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvNearestRegionsAnswer
{
	GENERATED_BODY()

	/** Every region "AUTO" may pick, best first. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	TArray<FSvNearestRegion> Regions;

	/** "players" (ranked for the players placed), "requester" (none placed: ranked for your server's address) or "none". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	FString Basis;

	/** How many of the addresses sent were placed. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	int32 PlayersLocated = 0;
};

/** Where one player's address was placed (Unity PlayerAreaInfo). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerAreaInfo
{
	GENERATED_BODY()

	/** The address as sent. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	FString Ip;

	/** False when the address could not be placed (private, reserved or unknown). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	bool Located = false;

	/** The area to queue the player in. An unplaced address gets the first area listed (us-east when none). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	FString Area;

	/** The area's nearest region code to the player, such as "NYC3"; empty when not located. In latam it is a Vultr city. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	FString Region;

	/** Two-letter country code; empty when not located. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	FString CountryCode;

	/**
	 * True when the address belongs to a network on SplatterVault's list of VPN providers, hosting and cloud networks and
	 * some Tor networks. It is a hint, not proof: some home and business connections on those networks answer true; false
	 * only means the network is not on the list or the address cannot be checked (a private address, for one); and the
	 * list may change. Do not block or kick a player on it alone. It is reported on its own, whatever Located says. A
	 * player on a VPN is placed by the VPN's exit, so their area may not be where they are. Send each player's own
	 * address, never a proxy's, relay's or load balancer's: those answer true, in the proxy's area. False from an older
	 * API that does not send it.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	bool Vpn = false;
};

/** The answer of Regions().PlayerAreas (POST /regions/player-areas): one entry per address, in request order. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerAreasAnswer
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	TArray<FSvPlayerAreaInfo> Players;
};

/** What Regions().ReadyTimes answers for: the game (GameKey or GameTypeConfigId), and how. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvReadyTimesGame
{
	GENERATED_BODY()

	/** The game's id (this or GameKey): a positive number. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Regions")
	bool HasGameTypeConfigId = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Regions")
	int64 GameTypeConfigId = 0;

	/** The game's key (this or GameTypeConfigId). Empty: not given; blank text is refused. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Regions")
	FString GameKey;

	/** The scope the session would be created in (an organization key reads its own): a positive number. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Regions")
	bool HasOrganizationId = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Regions")
	int64 OrganizationId = 0;

	/** The server size: a positive number; unset for the game's default size. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Regions")
	bool HasServerSizeId = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Regions")
	int64 ServerSizeId = 0;

	/** HasLive with Live false skips the "server waiting now" check, for a session that starts later. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Regions")
	bool HasLive = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Regions")
	bool Live = true;
};

/** One region of FSvReadyTimesAnswer::Regions. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvRegionReadyTime
{
	GENERATED_BODY()

	/** The region code, such as "NYC3". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	FString Region;

	/** The region's area id, or empty for a region in none. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	FString Area;

	/** At least FSvReadyTimesAnswer::MinSessions of the game's sessions became ready here in the window. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	bool EnoughData = false;

	/** Median seconds from start to ready (unrounded); unset without enough data. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	bool HasMedianSeconds = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	double MedianSeconds = 0;

	/** Median of the sessions served from a warm server; unset without enough data. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	bool HasWarmMedianSeconds = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	double WarmMedianSeconds = 0;

	/** Median of the cold-started sessions; unset without enough data. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	bool HasColdMedianSeconds = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	double ColdMedianSeconds = 0;

	/** A server your next session here would start on is running and free right now. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	bool ServerWaitingNow = false;

	/** Only on a region without enough data that is not DigitalOcean's: a typical seconds to ready (an estimate). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	bool HasEstimatedSeconds = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	double EstimatedSeconds = 0;

	/** True exactly when EstimatedSeconds is there; HasEstimated says the API sent the field. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	bool HasEstimated = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	bool Estimated = false;
};

/** The answer of Regions().ReadyTimes (GET /regions/ready-times). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvReadyTimesAnswer
{
	GENERATED_BODY()

	/** The window the medians cover, in days (14). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	double WindowDays = 0;

	/** The fewest sessions a region needs before its medians are reported (5). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	double MinSessions = 0;

	/** When the history figures were computed (ISO 8601); empty when none could be yet. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	FString ComputedAt;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	TArray<FSvRegionReadyTime> Regions;
};

/** The query of Regions().Areas (GET /regions/areas). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvAreasQuery
{
	GENERATED_BODY()

	/** Your game's key (or id), for that game's own regions (such as Vultr cities switched on for it). Empty: not given; blank text is refused. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Regions")
	FString GameKey;

	/** "sessions" (the default when empty) or "pools": the areas a server pool's region may name instead (never sent with the key). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Regions")
	FString For;

	/** Has no effect; kept for source compatibility. The key is sent with a GameKey for sessions, never for pools. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Regions")
	bool bWithKey = false;
};

/** One region area, such as US East, with the regions it may use. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvRegionAreaInfo
{
	GENERATED_BODY()

	/** What to send as a session's region or a pool's region for the best region of this area: "us-east". Treat as any string. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	FString Id;

	/** The area's name to show, such as "US East". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	FString Label;

	/** The region codes the area may use, in its own order. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	TArray<FString> Regions;
};

/** The answer of Regions().Areas: the areas, in display order. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvRegionAreasAnswer
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Regions")
	TArray<FSvRegionAreaInfo> Areas;
};

// ─── Billing ──────────────────────────────────────────────────────────────────────────────────────────────────────────

/** The credit balance (GET /credits; Unity CreditBalance). For an organization key Id is 0 and the dates are empty. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvCreditBalance
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	int64 Id = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double Balance = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double SubscriptionBalance = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double AdHocBalance = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	bool SubscriptionCreditsFrozen = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	bool IsInGracePeriod = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double TotalPurchased = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double TotalUsed = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	bool AlertsEnabled = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double AlertThreshold = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	FString LastAlertSent;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	FString CreatedAt;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	FString UpdatedAt;

	/** Credits that can be spent now, as the API works it out; unset on an answer without it. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	bool HasAvailableBalance = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double AvailableBalance = 0;

	/** When the grace period of frozen subscription credits ends (ISO 8601); empty otherwise. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	FString GraceExpiresAt;

	/** Credits that can be spent now: the API's AvailableBalance when it sent one, else worked out here. */
	double GetAvailableBalance() const
	{
		if (HasAvailableBalance) return AvailableBalance;
		return SubscriptionCreditsFrozen ? AdHocBalance : SubscriptionBalance + AdHocBalance;
	}

	/** Hours of server time the available balance buys at CreditsPerMinute (0 when that is not positive). */
	double GetBalanceInHours(double CreditsPerMinute) const
	{
		return CreditsPerMinute <= 0 ? 0 : GetAvailableBalance() / CreditsPerMinute / 60.0;
	}

	bool HasEnoughCredits(double Minutes, double CreditsPerMinute) const
	{
		return GetAvailableBalance() >= Minutes * CreditsPerMinute;
	}
};

/** One credit transaction of FSvCreditStats::RecentTransactions. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvCreditTransaction
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	int64 Id = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double Amount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	FString Type;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	FString Description;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	FString CreatedAt;
};

/** Credit usage statistics (GET /credits/stats; Unity CreditStats). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvCreditStats
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double Balance = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double SubscriptionBalance = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double AdHocBalance = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	bool SubscriptionCreditsFrozen = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	bool CanStartSession = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double TotalPurchased = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double TotalUsed = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double MonthlyUsage = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	TArray<FSvCreditTransaction> RecentTransactions;
};

/** The credit pack auto-buy purchases. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvAutoBuyPack
{
	GENERATED_BODY()

	/** Credits in the pack. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double Credits = 0;

	/** Price in US dollars. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double Price = 0;
};

/** An organization's credits (GET /org/credits, /organizations/{orgId}/credits; Unity OrgCreditStats). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvOrgCreditStats
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double Balance = 0;

	/** Credits the organization can spend now (subscription credits left out while frozen); unset on an API too old to send it. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	bool HasAvailableBalance = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double AvailableBalance = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double SubscriptionBalance = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double AdHocBalance = 0;

	/** True while the subscription credits cannot be spent (for example, the subscription payment failed). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	bool SubscriptionCreditsFrozen = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double TotalPurchased = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double TotalUsed = 0;

	/** Whether the organization has a subscription (the API's hasSubscription). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	bool HasSubscription = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	bool AutoBuyEnabled = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	bool HasAutoBuyThreshold = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double AutoBuyThreshold = 0;

	/** The pack auto-buy purchases when the balance drops to AutoBuyThreshold. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	bool HasAutoBuyPack = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	FSvAutoBuyPack AutoBuyPack;

	/** Credits the organization can spend now: the API's AvailableBalance when it sent one, else worked out here. */
	double GetAvailableBalance() const
	{
		if (HasAvailableBalance) return AvailableBalance;
		return SubscriptionCreditsFrozen ? AdHocBalance : SubscriptionBalance + AdHocBalance;
	}
};

/** One subscription (Unity Subscription, Node PlanSubscription). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlanSubscription
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	int64 Id = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	FString Tier;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	FString Status;

	/** End of the current period (ISO 8601); empty when not sent. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	FString PeriodEnd;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	int64 MonthlyCredits = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	int32 CurrentInstances = 0;
};

/**
 * The answer of Billing().GetSubscriptions and GetOrgSubscriptionById ({ current, all }). HistoryJson and InvoicesJson
 * hold the Stripe history and invoices arrays exactly as sent (JSON text), only with bIncludeStripeHistory; else empty.
 */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvSubscriptionOverview
{
	GENERATED_BODY()

	/** The current subscription; HasCurrent false when there is none. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	bool HasCurrent = false;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	FSvPlanSubscription Current;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	TArray<FSvPlanSubscription> All;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	FString HistoryJson;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	FString InvoicesJson;
};

/** Usage in the current billing period (GET /subscriptions/usage; Unity UsageStats). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvUsageStats
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	int32 CurrentInstances = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	int32 MaxInstances = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double CreditBalance = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	double CreditHours = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	int64 MonthlyCredits = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	int32 TotalSessions = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Billing")
	int32 ActiveSessionsThisMonth = 0;
};
