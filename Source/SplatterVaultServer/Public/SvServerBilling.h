// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "SplatterVaultServerModule.h"

#include "CoreMinimal.h"
#include "SvResult.h"
#include "SvServerOptions.h"
#include "SvServerRegionBillingTypes.h"

class FSvServerHttp;

/**
 * Credits and subscriptions. With an organization API key these are the key's organization's (the key needs a
 * permission to read them, such as org:view). Like the session routes, these never answer 429. Reach it with
 * Client->Billing(). Every future completes on the game thread.
 */
class SPLATTERVAULTSERVER_API FSvServerBilling
{
public:
	explicit FSvServerBilling(const TSharedRef<FSvServerHttp>& InHttp);

	/** Owned by the client: never copied. A reference to it lives only as long as the client. */
	FSvServerBilling(const FSvServerBilling&) = delete;
	FSvServerBilling& operator=(const FSvServerBilling&) = delete;

	/** The credit balance: the organization's for an organization key (Id 0, no dates). GET /credits. */
	TSvFuture<FSvCreditBalance> GetCredits(const FSvRequestOptions& Options = FSvRequestOptions());

	/** Credit usage statistics; OrganizationId (not 0) for an organization's. GET /credits/stats. */
	TSvFuture<FSvCreditStats> GetCreditStats(int64 OrganizationId = 0, const FSvRequestOptions& Options = FSvRequestOptions());

	/** The credits of the organization the key belongs to; OrganizationId (not 0) is for a person's key. GET /org/credits. */
	TSvFuture<FSvOrgCreditStats> GetOrgCredits(int64 OrganizationId = 0, const FSvRequestOptions& Options = FSvRequestOptions());

	/** Every subscription of the organization the key belongs to, newest first; OrganizationId (not 0) is for a person's key. GET /org/subscription. */
	TSvFuture<TArray<FSvPlanSubscription>> GetOrgSubscriptions(int64 OrganizationId = 0, const FSvRequestOptions& Options = FSvRequestOptions());

	/** The credits of organization OrgId (the key's own organization). GET /organizations/{orgId}/credits. */
	TSvFuture<FSvOrgCreditStats> GetOrgCreditsById(int64 OrgId, const FSvRequestOptions& Options = FSvRequestOptions());

	/** The current and past subscriptions of organization OrgId (the key's own organization). GET /organizations/{orgId}/subscription. */
	TSvFuture<FSvSubscriptionOverview> GetOrgSubscriptionById(int64 OrgId, const FSvRequestOptions& Options = FSvRequestOptions());

	/** The current subscription and the others; bIncludeStripeHistory adds the history and invoices (as JSON text). GET /subscriptions. */
	TSvFuture<FSvSubscriptionOverview> GetSubscriptions(bool bIncludeStripeHistory = false, const FSvRequestOptions& Options = FSvRequestOptions());

	/** Usage in the current billing period: instances, credit hours, sessions. GET /subscriptions/usage. */
	TSvFuture<FSvUsageStats> GetUsage(const FSvRequestOptions& Options = FSvRequestOptions());

private:
	TSharedRef<FSvServerHttp> Http;
};
