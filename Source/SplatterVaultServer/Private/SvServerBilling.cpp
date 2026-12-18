// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerBilling.h"

#include "SvServerCalls.h"
#include "SvServerHttp.h"
#include "SvServerRegionBillingJson.h"

using namespace SvServerCalls;

namespace
{
	/** A GET of OperationId with an optional organizationId query (0: none, left out). */
	FSvServerCall OrgQueryCall(const TCHAR* OperationId, int64 OrganizationId)
	{
		FSvServerCall C;
		C.OperationId = OperationId;
		C.Query.Emplace(TEXT("organizationId"), OrganizationId != 0 ? Id(OrganizationId) : FString());
		return C;
	}

	FSvServerCall Plain(const TCHAR* OperationId)
	{
		FSvServerCall C;
		C.OperationId = OperationId;
		return C;
	}
}

FSvServerBilling::FSvServerBilling(const TSharedRef<FSvServerHttp>& InHttp)
	: Http(InHttp)
{
}

TSvFuture<FSvCreditBalance> FSvServerBilling::GetCredits(const FSvRequestOptions& Options)
{
	return SendObject<FSvCreditBalance>(Http, Plain(TEXT("billing.getCredits")), Options);
}

TSvFuture<FSvCreditStats> FSvServerBilling::GetCreditStats(int64 OrganizationId, const FSvRequestOptions& Options)
{
	return SendObject<FSvCreditStats>(Http, OrgQueryCall(TEXT("billing.getCreditStats"), OrganizationId), Options);
}

TSvFuture<FSvOrgCreditStats> FSvServerBilling::GetOrgCredits(int64 OrganizationId, const FSvRequestOptions& Options)
{
	return SendObject<FSvOrgCreditStats>(Http, OrgQueryCall(TEXT("billing.getKeyOrgCredits"), OrganizationId), Options);
}

TSvFuture<TArray<FSvPlanSubscription>> FSvServerBilling::GetOrgSubscriptions(int64 OrganizationId, const FSvRequestOptions& Options)
{
	return SendArray<FSvPlanSubscription>(Http, OrgQueryCall(TEXT("billing.getKeyOrgSubscriptions"), OrganizationId), Options);
}

TSvFuture<FSvOrgCreditStats> FSvServerBilling::GetOrgCreditsById(int64 OrgId, const FSvRequestOptions& Options)
{
	return SendObject<FSvOrgCreditStats>(Http, At(TEXT("billing.getOrgCredits"), TEXT("orgId"), Id(OrgId)), Options);
}

TSvFuture<FSvSubscriptionOverview> FSvServerBilling::GetOrgSubscriptionById(int64 OrgId, const FSvRequestOptions& Options)
{
	return SendObject<FSvSubscriptionOverview>(Http, At(TEXT("billing.getOrgSubscription"), TEXT("orgId"), Id(OrgId)), Options);
}

TSvFuture<FSvSubscriptionOverview> FSvServerBilling::GetSubscriptions(bool bIncludeStripeHistory, const FSvRequestOptions& Options)
{
	FSvServerCall C = Plain(TEXT("billing.getSubscriptions"));
	C.Query.Emplace(TEXT("includeStripeHistory"), bIncludeStripeHistory ? FString(TEXT("true")) : FString());
	return SendObject<FSvSubscriptionOverview>(Http, C, Options);
}

TSvFuture<FSvUsageStats> FSvServerBilling::GetUsage(const FSvRequestOptions& Options)
{
	return SendObject<FSvUsageStats>(Http, Plain(TEXT("billing.getUsage")), Options);
}
#endif
