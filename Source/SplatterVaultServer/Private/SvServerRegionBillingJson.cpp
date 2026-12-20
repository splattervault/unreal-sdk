// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerRegionBillingJson.h"

using SvServerJson::FObjectReader;

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvNearestRegion& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("slug"), Out.Slug);
	O.String(TEXT("name"), Out.Name);
	O.String(TEXT("area"), Out.Area);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvNearestRegionsAnswer& Out)
{
	FObjectReader O(R, Node);
	O.Array(TEXT("regions"), Out.Regions);
	O.String(TEXT("basis"), Out.Basis);
	O.Int32(TEXT("playersLocated"), Out.PlayersLocated);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerAreaInfo& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("ip"), Out.Ip);
	O.Bool(TEXT("located"), Out.Located);
	O.String(TEXT("area"), Out.Area);
	O.String(TEXT("region"), Out.Region);
	O.String(TEXT("countryCode"), Out.CountryCode);
	O.Bool(TEXT("vpn"), Out.Vpn);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerAreasAnswer& Out)
{
	FObjectReader O(R, Node);
	O.Array(TEXT("players"), Out.Players);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvRegionReadyTime& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("region"), Out.Region);
	O.String(TEXT("area"), Out.Area);
	O.Bool(TEXT("enoughData"), Out.EnoughData);
	O.Double(TEXT("medianSeconds"), Out.HasMedianSeconds, Out.MedianSeconds);
	O.Double(TEXT("warmMedianSeconds"), Out.HasWarmMedianSeconds, Out.WarmMedianSeconds);
	O.Double(TEXT("coldMedianSeconds"), Out.HasColdMedianSeconds, Out.ColdMedianSeconds);
	O.Bool(TEXT("serverWaitingNow"), Out.ServerWaitingNow);
	O.Double(TEXT("estimatedSeconds"), Out.HasEstimatedSeconds, Out.EstimatedSeconds);
	O.Bool(TEXT("estimated"), Out.HasEstimated, Out.Estimated);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvReadyTimesAnswer& Out)
{
	FObjectReader O(R, Node);
	O.Double(TEXT("windowDays"), Out.WindowDays);
	O.Double(TEXT("minSessions"), Out.MinSessions);
	O.String(TEXT("computedAt"), Out.ComputedAt);
	O.Array(TEXT("regions"), Out.Regions);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvRegionAreaInfo& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("id"), Out.Id);
	O.String(TEXT("label"), Out.Label);
	O.StringArray(TEXT("regions"), Out.Regions);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvRegionAreasAnswer& Out)
{
	FObjectReader O(R, Node);
	O.Array(TEXT("areas"), Out.Areas);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvCreditBalance& Out)
{
	FObjectReader O(R, Node);
	O.Int64(TEXT("id"), Out.Id);
	O.Double(TEXT("balance"), Out.Balance);
	O.Double(TEXT("subscriptionBalance"), Out.SubscriptionBalance);
	O.Double(TEXT("adHocBalance"), Out.AdHocBalance);
	O.Bool(TEXT("subscriptionCreditsFrozen"), Out.SubscriptionCreditsFrozen);
	O.Bool(TEXT("isInGracePeriod"), Out.IsInGracePeriod);
	O.Double(TEXT("totalPurchased"), Out.TotalPurchased);
	O.Double(TEXT("totalUsed"), Out.TotalUsed);
	O.Bool(TEXT("alertsEnabled"), Out.AlertsEnabled);
	O.Double(TEXT("alertThreshold"), Out.AlertThreshold);
	O.String(TEXT("lastAlertSent"), Out.LastAlertSent);
	O.String(TEXT("createdAt"), Out.CreatedAt);
	O.String(TEXT("updatedAt"), Out.UpdatedAt);
	O.Double(TEXT("availableBalance"), Out.HasAvailableBalance, Out.AvailableBalance);
	O.String(TEXT("graceExpiresAt"), Out.GraceExpiresAt);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvCreditTransaction& Out)
{
	FObjectReader O(R, Node);
	O.Int64(TEXT("id"), Out.Id);
	O.Double(TEXT("amount"), Out.Amount);
	O.String(TEXT("type"), Out.Type);
	O.String(TEXT("description"), Out.Description);
	O.String(TEXT("createdAt"), Out.CreatedAt);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvCreditStats& Out)
{
	FObjectReader O(R, Node);
	O.Double(TEXT("balance"), Out.Balance);
	O.Double(TEXT("subscriptionBalance"), Out.SubscriptionBalance);
	O.Double(TEXT("adHocBalance"), Out.AdHocBalance);
	O.Bool(TEXT("subscriptionCreditsFrozen"), Out.SubscriptionCreditsFrozen);
	O.Bool(TEXT("canStartSession"), Out.CanStartSession);
	O.Double(TEXT("totalPurchased"), Out.TotalPurchased);
	O.Double(TEXT("totalUsed"), Out.TotalUsed);
	O.Double(TEXT("monthlyUsage"), Out.MonthlyUsage);
	O.Array(TEXT("recentTransactions"), Out.RecentTransactions);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvAutoBuyPack& Out)
{
	FObjectReader O(R, Node);
	O.Double(TEXT("credits"), Out.Credits);
	O.Double(TEXT("price"), Out.Price);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvOrgCreditStats& Out)
{
	FObjectReader O(R, Node);
	O.Double(TEXT("balance"), Out.Balance);
	O.Double(TEXT("availableBalance"), Out.HasAvailableBalance, Out.AvailableBalance);
	O.Double(TEXT("subscriptionBalance"), Out.SubscriptionBalance);
	O.Double(TEXT("adHocBalance"), Out.AdHocBalance);
	O.Bool(TEXT("subscriptionCreditsFrozen"), Out.SubscriptionCreditsFrozen);
	O.Double(TEXT("totalPurchased"), Out.TotalPurchased);
	O.Double(TEXT("totalUsed"), Out.TotalUsed);
	O.Bool(TEXT("hasSubscription"), Out.HasSubscription);
	O.Bool(TEXT("autoBuyEnabled"), Out.AutoBuyEnabled);
	O.Double(TEXT("autoBuyThreshold"), Out.HasAutoBuyThreshold, Out.AutoBuyThreshold);
	O.Object(TEXT("autoBuyPack"), Out.HasAutoBuyPack, Out.AutoBuyPack);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlanSubscription& Out)
{
	FObjectReader O(R, Node);
	O.Int64(TEXT("id"), Out.Id);
	O.String(TEXT("tier"), Out.Tier);
	O.String(TEXT("status"), Out.Status);
	O.String(TEXT("periodEnd"), Out.PeriodEnd);
	O.Int64(TEXT("monthlyCredits"), Out.MonthlyCredits);
	O.Int32(TEXT("currentInstances"), Out.CurrentInstances);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvSubscriptionOverview& Out)
{
	FObjectReader O(R, Node);
	O.Object(TEXT("current"), Out.HasCurrent, Out.Current);
	O.Array(TEXT("all"), Out.All);
	// Unity keeps them as sent (an ISO date stays the text the API sent): the exact JSON text.
	O.RawJson(TEXT("history"), Out.HistoryJson);
	O.RawJson(TEXT("invoices"), Out.InvoicesJson);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvUsageStats& Out)
{
	FObjectReader O(R, Node);
	O.Int32(TEXT("currentInstances"), Out.CurrentInstances);
	O.Int32(TEXT("maxInstances"), Out.MaxInstances);
	O.Double(TEXT("creditBalance"), Out.CreditBalance);
	O.Double(TEXT("creditHours"), Out.CreditHours);
	O.Int64(TEXT("monthlyCredits"), Out.MonthlyCredits);
	O.Int32(TEXT("totalSessions"), Out.TotalSessions);
	O.Int32(TEXT("activeSessionsThisMonth"), Out.ActiveSessionsThisMonth);
	return O.Ok();
}
#endif
