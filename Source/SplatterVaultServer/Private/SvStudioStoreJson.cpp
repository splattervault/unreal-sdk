// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvStudioStoreJson.h"
#include "SvStudioDataJson.h"
#include "SvStudioPlayerJson.h"

using SvServerJson::FObjectReader;

namespace
{
	/** [<JSON text>, ...]: each element as is (the method checks each is a JSON object first). */
	void RawArrayIfSet(SvServerJson::FObjectWriter& W, const TCHAR* Name, const TArray<FString>& Values)
	{
		if (Values.Num() == 0) return;
		W.RawJson(Name, TEXT("[") + FString::Join(Values, TEXT(",")) + TEXT("]"));
	}

	/** { id: "code", ... } in the list's order (ids case-sensitive), left out when empty. */
	void CodeMapIfSet(SvServerJson::FObjectWriter& W, const TArray<FSvStoreCodeMapEntry>& Entries)
	{
		if (Entries.Num() == 0) return;
		W.BeginObject(TEXT("codeMap"));
		for (const FSvStoreCodeMapEntry& E : Entries) W.String(*E.Id, E.Code);
		W.EndObject();
	}
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioStoreSettings& Out)
{
	FObjectReader O(R, Node);
	O.Bool(TEXT("enabled"), Out.Enabled);
	O.Bool(TEXT("playerPurchases"), Out.PlayerPurchases);
	O.Bool(TEXT("playerConsume"), Out.PlayerConsume);
	O.String(TEXT("updatedAt"), Out.UpdatedAt);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioStoreCurrency& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("code"), Out.Code);
	O.String(TEXT("name"), Out.Name);
	O.Int64(TEXT("cap"), Out.HasCap, Out.Cap);
	O.String(TEXT("status"), Out.Status);
	O.String(TEXT("updatedAt"), Out.UpdatedAt);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStorePrice& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("currency"), Out.Currency);
	O.Int64(TEXT("amount"), Out.Amount);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreBundleLine& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("sku"), Out.Sku);
	O.String(TEXT("currency"), Out.Currency);
	O.Int64(TEXT("quantity"), Out.Quantity);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioStoreItem& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("sku"), Out.Sku);
	O.String(TEXT("name"), Out.Name);
	O.String(TEXT("kind"), Out.Kind);
	O.Bool(TEXT("stackable"), Out.Stackable);
	O.Int64(TEXT("maxOwned"), Out.HasMaxOwned, Out.MaxOwned);
	O.Bool(TEXT("playerPurchasable"), Out.PlayerPurchasable);
	O.Bool(TEXT("playerConsumable"), Out.PlayerConsumable);
	O.Array(TEXT("prices"), Out.Prices);
	O.Array(TEXT("contents"), Out.Contents);
	O.StringArray(TEXT("tags"), Out.Tags);
	O.RawJson(TEXT("custom"), Out.CustomJson);
	O.RawJson(TEXT("importRefs"), Out.ImportRefsJson);
	O.String(TEXT("status"), Out.Status);
	O.String(TEXT("updatedAt"), Out.UpdatedAt);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioStoreCatalog& Out)
{
	FObjectReader O(R, Node);
	O.Object(TEXT("settings"), Out.Settings);
	O.Array(TEXT("currencies"), Out.Currencies);
	O.Array(TEXT("items"), Out.Items);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreHoldingsPlayer& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("id"), Out.Id);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreBalance& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("currency"), Out.Currency);
	O.Int64(TEXT("amount"), Out.Amount);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreItemInstance& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("instanceId"), Out.InstanceId);
	O.String(TEXT("sku"), Out.Sku);
	O.Int64(TEXT("quantity"), Out.Quantity);
	O.RawJson(TEXT("custom"), Out.CustomJson);
	O.String(TEXT("acquiredAt"), Out.AcquiredAt);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioStoreHoldings& Out)
{
	FObjectReader O(R, Node);
	O.Object(TEXT("player"), Out.Player);
	O.Array(TEXT("balances"), Out.Balances);
	O.Array(TEXT("items"), Out.Items);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreLedgerChange& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("currency"), Out.Currency);
	O.String(TEXT("sku"), Out.Sku);
	O.String(TEXT("instanceId"), Out.InstanceId);
	O.Int64(TEXT("delta"), Out.Delta);
	O.Int64(TEXT("after"), Out.After);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreShortfall& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("currency"), Out.Currency);
	O.String(TEXT("sku"), Out.Sku);
	O.Int64(TEXT("missing"), Out.Missing);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreTxn& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("id"), Out.Id);
	O.String(TEXT("kind"), Out.Kind);
	O.String(TEXT("createdAt"), Out.CreatedAt);
	O.String(TEXT("reason"), Out.Reason);
	O.String(TEXT("reverses"), Out.Reverses);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioStoreTxnResult& Out)
{
	FObjectReader O(R, Node);
	O.Object(TEXT("txn"), Out.Txn);
	O.Array(TEXT("changes"), Out.Changes);
	O.Array(TEXT("balances"), Out.Balances);
	O.Array(TEXT("items"), Out.Items);
	O.Array(TEXT("shortfall"), Out.Shortfall);
	O.Bool(TEXT("replayed"), Out.Replayed);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreHistoryEntry& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("id"), Out.Id);
	O.String(TEXT("kind"), Out.Kind);
	O.String(TEXT("createdAt"), Out.CreatedAt);
	O.String(TEXT("reverses"), Out.Reverses);
	O.Array(TEXT("changes"), Out.Changes);
	O.Array(TEXT("shortfall"), Out.Shortfall);
	O.String(TEXT("actorType"), Out.ActorType);
	O.String(TEXT("reason"), Out.Reason);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioStoreHistoryPage& Out)
{
	FObjectReader O(R, Node);
	O.Array(TEXT("txns"), Out.Txns);
	O.String(TEXT("next"), Out.Next);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvMetaPurchaseSyncAnswer& Out)
{
	FObjectReader O(R, Node);
	O.Int32(TEXT("granted"), Out.Granted);
	O.Int32(TEXT("alreadyGranted"), Out.AlreadyGranted);
	O.Int32(TEXT("unmapped"), Out.Unmapped);
	O.Int32(TEXT("consumePending"), Out.ConsumePending);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreImportResult& Out)
{
	FObjectReader O(R, Node);
	O.Int32(TEXT("line"), Out.Line);
	O.String(TEXT("status"), Out.Status);
	O.String(TEXT("playerId"), Out.PlayerId);
	O.String(TEXT("sku"), Out.Sku);
	O.String(TEXT("currency"), Out.Currency);
	O.String(TEXT("message"), Out.Message);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStoreImportReport& Out)
{
	FObjectReader O(R, Node);
	O.Bool(TEXT("dryRun"), Out.DryRun);
	O.Object(TEXT("counts"), Out.Counts);
	O.Array(TEXT("results"), Out.Results);
	return O.Ok();
}

// ─── Request bodies: the order of the Unity models' fields ──────────────────────────────────────────────────────────

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreGrantLine& V)
{
	W.StringIfSet(TEXT("sku"), V.Sku);
	W.Int64If(TEXT("quantity"), V.HasQuantity, V.Quantity);
	if (!V.CustomJson.IsEmpty()) W.RawJson(TEXT("custom"), V.CustomJson);
	W.StringIfSet(TEXT("currency"), V.Currency);
	W.Int64If(TEXT("amount"), V.HasAmount, V.Amount);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreGrantRequest& V)
{
	W.ObjectArrayIfSet(TEXT("lines"), V.Lines);
	W.StringIfSet(TEXT("reason"), V.Reason);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreConsumeLine& V)
{
	W.StringIfSet(TEXT("sku"), V.Sku);
	W.StringIfSet(TEXT("instanceId"), V.InstanceId);
	W.Int64If(TEXT("quantity"), V.HasQuantity, V.Quantity);
	W.StringIfSet(TEXT("currency"), V.Currency);
	W.Int64If(TEXT("amount"), V.HasAmount, V.Amount);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreStudioConsumeRequest& V)
{
	W.ObjectArrayIfSet(TEXT("lines"), V.Lines);
	W.StringIfSet(TEXT("reason"), V.Reason);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreStudioPurchaseRequest& V)
{
	W.StringIfSet(TEXT("sku"), V.Sku);
	W.StringIfSet(TEXT("currency"), V.Currency);
	W.Int64If(TEXT("quantity"), V.HasQuantity, V.Quantity);
	W.Int64If(TEXT("expectedPrice"), V.HasExpectedPrice, V.ExpectedPrice);
	W.StringIfSet(TEXT("reason"), V.Reason);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreItemUpdateRequest& V)
{
	if (!V.CustomJson.IsEmpty()) W.RawJson(TEXT("custom"), V.CustomJson);
	else W.Null(TEXT("custom"));
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreReversalRequest& V)
{
	W.StringIfSet(TEXT("txn"), V.Txn);
	W.StringIfSet(TEXT("originalKey"), V.OriginalKey);
	W.StringIfSet(TEXT("reason"), V.Reason);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStudioMetaPurchaseSyncRequest& V)
{
	W.Int64(TEXT("gameId"), V.GameId);
	W.StringIfSet(TEXT("appId"), V.AppId);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreCatalogImportRequest& V)
{
	W.Bool(TEXT("dryRun"), V.DryRun);
	W.StringIfSet(TEXT("format"), V.Format);
	W.BoolIf(TEXT("overwrite"), V.HasOverwrite, V.Overwrite);
	CodeMapIfSet(W, V.CodeMap);
	RawArrayIfSet(W, TEXT("rows"), V.Rows);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreHoldingsRow& V)
{
	// A ref by SplatterVault id (ById) has no provider: it is the row's playerId, never "player": {}.
	const bool bRefById = V.HasPlayer && V.Player.Provider.IsEmpty() && !V.Player.PlayerId.IsEmpty();
	if (V.HasPlayer && !bRefById) W.Object(TEXT("player"), V.Player);
	W.StringIfSet(TEXT("playerId"), bRefById ? V.Player.PlayerId : V.PlayerId);
	W.StringIfSet(TEXT("displayName"), V.DisplayName);
	if (V.Balances.Num() > 0)
	{
		W.BeginObject(TEXT("balances"));
		for (const TPair<FString, int64>& B : V.Balances) W.Int64(*B.Key, B.Value);
		W.EndObject();
	}
	RawArrayIfSet(W, TEXT("items"), V.Items);
	RawArrayIfSet(W, TEXT("playfabItems"), V.PlayfabItems);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStoreHoldingsImportRequest& V)
{
	W.Int64(TEXT("gameId"), V.GameId);
	W.Bool(TEXT("dryRun"), V.DryRun);
	W.BoolIf(TEXT("createMissingPlayers"), V.HasCreateMissingPlayers, V.CreateMissingPlayers);
	W.StringIfSet(TEXT("source"), V.Source);
	CodeMapIfSet(W, V.CodeMap);
	W.BoolIf(TEXT("metaAgreement"), V.HasMetaAgreement, V.MetaAgreement);
	W.ObjectArrayIfSet(TEXT("rows"), V.Rows);
}
#endif
