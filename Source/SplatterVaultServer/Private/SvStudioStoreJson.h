// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "SvServerJson.h"
#include "SvStudioStoreTypes.h"

// The studio store models from and to the API's JSON (see SvServerJson.h for the rules). Global overloads: the
// SvServerJson templates find them by argument-dependent lookup. Amounts are int64, read and written exactly; "custom"
// data, import refs and import rows are kept as exact JSON text.

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioStoreSettings& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioStoreCurrency& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStorePrice& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreBundleLine& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioStoreItem& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioStoreCatalog& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreHoldingsPlayer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreBalance& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreItemInstance& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioStoreHoldings& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreLedgerChange& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreShortfall& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreTxn& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioStoreTxnResult& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreHistoryEntry& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioStoreHistoryPage& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvMetaPurchaseSyncAnswer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreImportResult& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreImportReport& Out);

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreGrantLine& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreGrantRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreConsumeLine& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreStudioConsumeRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreStudioPurchaseRequest& V);
/** Always writes "custom": the object, or null when ClearCustom (the method refuses neither / both before sending). */
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreItemUpdateRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreReversalRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStudioMetaPurchaseSyncRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreCatalogImportRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreHoldingsRow& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreHoldingsImportRequest& V);
