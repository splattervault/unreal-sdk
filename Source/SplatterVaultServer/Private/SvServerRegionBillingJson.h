// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "SvServerJson.h"
#include "SvServerRegionBillingTypes.h"

// The region and billing models from the API's JSON (see SvServerJson.h for the rules). Global overloads: the
// SvServerJson templates find them by argument-dependent lookup.

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvNearestRegion& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvNearestRegionsAnswer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerAreaInfo& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerAreasAnswer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvRegionReadyTime& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvReadyTimesAnswer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvRegionAreaInfo& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvRegionAreasAnswer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvCreditBalance& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvCreditTransaction& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvCreditStats& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvAutoBuyPack& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvOrgCreditStats& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlanSubscription& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvSubscriptionOverview& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvUsageStats& Out);
