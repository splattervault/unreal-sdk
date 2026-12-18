// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

// See SvServerSessionTypes.h: the module header stops a build below UE 5.5 with a clear #error, and UHT still makes
// this header's .gen.cpp on 5.3 / 5.4, so the #error is only pulled in where the module is supported.
#if SV_SERVER_ENGINE_SUPPORTED
#include "SplatterVaultServerModule.h"
#endif

#include "CoreMinimal.h"
#include "SvTypes.h"
#include "SvStudioDataTypes.h"
#include "SvStudioPlayerTypes.h"
#include "SvStudioStoreTypes.generated.h"

/**
 * Models of the keyed client's studio store calls (FSplatterVaultServerClient::Store()): virtual currencies and items,
 * players' holdings, and server-side changes. Field for field with the Unity SDK's StudioStoreModels.cs (preview.9).
 * Field names are the API's JSON names in PascalCase; amounts, quantities, balances and caps are int64 (a balance can
 * exceed 2^31) and are read and sent exactly.
 *
 * Not shared with the player module's store models (FSvStoreHoldings, FSvStoreTxnResult, FSvStoreHistoryPage,
 * FSvStoreCatalog, FSvStoreSettings): the studio answers carry more (status, updatedAt, actorType, reason). Where a
 * Unity name is already taken by the player module the studio model is named FSvStudioStore... .
 *
 * "custom" data, import refs and import rows are arbitrary JSON objects, kept as JSON text (a field named ...Json, or a
 * TArray of JSON object texts). A value the API leaves out or sends as null is empty text.
 *
 * A number or bool the API may leave out or send as null has a Has... flag. In a request an unset Has... flag and an empty
 * string are left out of the body.
 */

/** The store's settings, in FSvStudioStoreCatalog. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioStoreSettings
{
	GENERATED_BODY()

	/** Whether the store is on. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	bool Enabled = false;

	/** Whether players may buy items themselves. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	bool PlayerPurchases = false;

	/** Whether players may use up their own items. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	bool PlayerConsume = false;

	/** When the settings last changed (ISO 8601), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString UpdatedAt;
};

/** A virtual currency in FSvStudioStoreCatalog. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioStoreCurrency
{
	GENERATED_BODY()

	/** 2 to 8 capital letters and digits. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Code;

	/** The display name. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Name;

	/** False: no cap. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	bool HasCap = false;

	/** The most a player can hold (when HasCap). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	int64 Cap = 0;

	/** "active" or "archived". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Status;

	/** When it last changed (ISO 8601). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString UpdatedAt;
};

/** A price of an item: an amount of one currency. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStorePrice
{
	GENERATED_BODY()

	/** The currency code. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Currency;

	/** The amount, 0 or more. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	int64 Amount = 0;
};

/** One line of a bundle: a sku or a currency, and how many. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreBundleLine
{
	GENERATED_BODY()

	/** The item's sku (this or Currency). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Sku;

	/** The currency code (this or Sku). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Currency;

	/** How many. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	int64 Quantity = 0;
};

/** An item or bundle in FSvStudioStoreCatalog. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioStoreItem
{
	GENERATED_BODY()

	/** 1 to 64 letters, digits and _ . : - */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Sku;

	/** The display name. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Name;

	/** "item" or "bundle". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Kind;

	/** Whether copies stack into one instance. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	bool Stackable = false;

	/** False: no limit. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	bool HasMaxOwned = false;

	/** The most a player can own (when HasMaxOwned). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	int64 MaxOwned = 0;

	/** Whether players may buy it themselves. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	bool PlayerPurchasable = false;

	/** Whether players may use it up themselves. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	bool PlayerConsumable = false;

	/** What it costs. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FSvStorePrice> Prices;

	/** A bundle's contents (empty for an item). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreBundleLine> Contents;

	/** Your tags. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FString> Tags;

	/** Your own data on the item (a JSON object as text), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString CustomJson;

	/** Where an imported item came from (a JSON object as text), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString ImportRefsJson;

	/** "active" or "archived". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Status;

	/** When it last changed (ISO 8601). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString UpdatedAt;
};

/** The answer of Store().GetCatalog: the whole catalog (archived entries too) and the settings. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioStoreCatalog
{
	GENERATED_BODY()

	/** The store's settings. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FSvStudioStoreSettings Settings;

	/** The currencies. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FSvStudioStoreCurrency> Currencies;

	/** The items and bundles. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FSvStudioStoreItem> Items;
};

/** The player of FSvStudioStoreHoldings. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreHoldingsPlayer
{
	GENERATED_BODY()

	/** The player's SplatterVault id. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Id;
};

/** A balance in one currency. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreBalance
{
	GENERATED_BODY()

	/** The currency code. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Currency;

	/** How much. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	int64 Amount = 0;
};

/** A player's item: one unique item, or the stack of a stackable one. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreItemInstance
{
	GENERATED_BODY()

	/** The instance id. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString InstanceId;

	/** The item's sku. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Sku;

	/** How many (1 for a unique item). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	int64 Quantity = 0;

	/** Your own data on this item (a JSON object as text, at most 1 KB), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString CustomJson;

	/** When the player got it (ISO 8601). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString AcquiredAt;
};

/** The answer of Store().GetPlayer: a player's balances and items. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioStoreHoldings
{
	GENERATED_BODY()

	/** The player. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FSvStoreHoldingsPlayer Player;

	/** The balances. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreBalance> Balances;

	/** The items. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreItemInstance> Items;
};

/** One change in the ledger: a currency or a sku, the delta and the amount after. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreLedgerChange
{
	GENERATED_BODY()

	/** The currency code (this or Sku). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Currency;

	/** The item's sku (this or Currency). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Sku;

	/** The item instance, for items. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString InstanceId;

	/** The change (negative for a take). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	int64 Delta = 0;

	/** The balance or stack after it (1 or 0 for a unique item). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	int64 After = 0;
};

/** What a reversal could not take back (already spent or used up). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreShortfall
{
	GENERATED_BODY()

	/** The currency code (this or Sku). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Currency;

	/** The item's sku (this or Currency). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Sku;

	/** How much was missing. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	int64 Missing = 0;
};

/** The transaction of an FSvStudioStoreTxnResult. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreTxn
{
	GENERATED_BODY()

	/** The change's id. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Id;

	/** "grant", "consume", "purchase", "platform_purchase", "reversal", "adjust", "update_item", "import" or "erase". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Kind;

	/** When it happened (ISO 8601). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString CreatedAt;

	/** The reason given, or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Reason;

	/** The change a reversal took back, or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Reverses;
};

/** The answer of every store change (Grant, Consume, Purchase, UpdateItem, Reverse). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioStoreTxnResult
{
	GENERATED_BODY()

	/** The transaction. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FSvStoreTxn Txn;

	/** What changed. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreLedgerChange> Changes;

	/** The balances this change touched, after it. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreBalance> Balances;

	/** The items this change touched that still exist, after it. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreItemInstance> Items;

	/** Reversals only (else empty): what could not be taken back. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreShortfall> Shortfall;

	/** True when this is the stored answer of an earlier request with the same Idempotency-Key. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	bool Replayed = false;
};

/** One transaction of a player's history. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreHistoryEntry
{
	GENERATED_BODY()

	/** The transaction id. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Id;

	/** The kind, as in FSvStoreTxn::Kind. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Kind;

	/** When it happened (ISO 8601). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString CreatedAt;

	/** The change a reversal took back, or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Reverses;

	/** What changed. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreLedgerChange> Changes;

	/** What a reversal could not take back. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreShortfall> Shortfall;

	/** Who made it: "player", "org_key", "person", "staff", "platform", "import" or "system". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString ActorType;

	/** The reason given, or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Reason;
};

/** One page (50) of a player's store history, newest first. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioStoreHistoryPage
{
	GENERATED_BODY()

	/** The transactions. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreHistoryEntry> Txns;

	/** Pass as Before for the next, older page; empty on the last page. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Next;
};

/** Where Store().GetHistory / HistoryPages start. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreHistoryQuery
{
	GENERATED_BODY()

	/** A page's Next, for the page after it (older); empty for the newest page. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Before;
};

/** One line of a grant: an item (Sku, Quantity, CustomJson) or a currency (Currency, Amount), not both. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreGrantLine
{
	GENERATED_BODY()

	/** The item's sku. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Sku;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool HasQuantity = false;

	/** How many (1 to 1,000,000), for an item line. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	int64 Quantity = 0;

	/** Your own data on each new item (a JSON object as text, at most 1 KB), for an item line; empty: none. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString CustomJson;

	/** The currency code, for a currency line. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Currency;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool HasAmount = false;

	/** How much (1 to 1,000,000), for a currency line. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	int64 Amount = 0;

	/** An item line. */
	static FSvStoreGrantLine ItemLine(const FString& InSku, int64 InQuantity)
	{
		FSvStoreGrantLine L;
		L.Sku = InSku;
		L.HasQuantity = true;
		L.Quantity = InQuantity;
		return L;
	}

	/** A currency line. */
	static FSvStoreGrantLine CurrencyLine(const FString& InCurrency, int64 InAmount)
	{
		FSvStoreGrantLine L;
		L.Currency = InCurrency;
		L.HasAmount = true;
		L.Amount = InAmount;
		return L;
	}
};

/** The request of Store().Grant. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreGrantRequest
{
	GENERATED_BODY()

	/** 1 to 50 lines. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreGrantLine> Lines;

	/** Kept in the ledger, shown in the console (at most 200 characters). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Reason;
};

/** One line of a consume: a sku and quantity (oldest first), an instance (and a quantity for a stack), or a currency and amount. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreConsumeLine
{
	GENERATED_BODY()

	/** The item's sku (with Quantity). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Sku;

	/** The instance to use up. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString InstanceId;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool HasQuantity = false;

	/** How many (1 to 1,000,000); needed with a sku or for a stack's instance. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	int64 Quantity = 0;

	/** The currency code (with Amount). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Currency;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool HasAmount = false;

	/** How much (1 to 1,000,000), for a currency line. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	int64 Amount = 0;
};

/** The request of Store().Consume. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreStudioConsumeRequest
{
	GENERATED_BODY()

	/** 1 to 50 lines. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreConsumeLine> Lines;

	/** Kept in the ledger (at most 200 characters). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Reason;
};

/** The request of Store().Purchase (Node's StoreStudioPurchaseRequest). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreStudioPurchaseRequest
{
	GENERATED_BODY()

	/** The item to buy. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Sku;

	/** The currency to pay in. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Currency;

	/** False: the API's default quantity. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool HasQuantity = false;

	/** How many (1 to 100). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	int32 Quantity = 0;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool HasExpectedPrice = false;

	/** The unit price the player saw: a changed price is refused (price_changed). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	int64 ExpectedPrice = 0;

	/** Kept in the ledger (at most 200 characters). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Reason;
};

/**
 * The request of Store().UpdateItem: set CustomJson (a JSON object as text, at most 1 KB), or ClearCustom to clear the
 * item's data (sent as JSON null). One of the two is required, not both: an empty request never clears by accident.
 */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreItemUpdateRequest
{
	GENERATED_BODY()

	/** The item's new custom data (a JSON object as text). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString CustomJson;

	/** Clears the item's custom data ("custom": null). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool ClearCustom = false;
};

/** The request of Store().Reverse: name the change by Txn or by OriginalKey. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreReversalRequest
{
	GENERATED_BODY()

	/** The change's id. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Txn;

	/** The Idempotency-Key the change was sent with. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString OriginalKey;

	/** Kept in the ledger (at most 200 characters). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Reason;
};

/** The request of Store().SyncMetaPurchases. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioMetaPurchaseSyncRequest
{
	GENERATED_BODY()

	/** The game the player plays. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	int64 GameId = 0;

	/** The Meta app, when the game has several (at most 64 visible ASCII characters). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString AppId;
};

/** The answer of Store().SyncMetaPurchases. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvMetaPurchaseSyncAnswer
{
	GENERATED_BODY()

	/** Purchases granted now. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	int32 Granted = 0;

	/** Purchases granted before. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	int32 AlreadyGranted = 0;

	/** Purchases of products the store does not map to an item. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	int32 Unmapped = 0;

	/** Consumables granted whose consume at Meta is still to happen (retried). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	int32 ConsumePending = 0;
};

/**
 * One entry of an import's codeMap: another system's currency id and the SplatterVault currency code it maps to. A list,
 * not a TMap: the API matches ids case-sensitively ("gd" and "GD" are two ids), and Unreal's FString-keyed TMap treats
 * them as one. Written as one JSON object in the list's order; an exact duplicate Id is refused before sending.
 */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreCodeMapEntry
{
	GENERATED_BODY()

	/** The other system's currency id (case-sensitive). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Id;

	/** The SplatterVault currency code. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Code;

	static FSvStoreCodeMapEntry Make(const FString& InId, const FString& InCode)
	{
		FSvStoreCodeMapEntry E;
		E.Id = InId;
		E.Code = InCode;
		return E;
	}
};

/** The request of Store().ImportCatalog. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreCatalogImportRequest
{
	GENERATED_BODY()

	/** True writes nothing. Always sent. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool DryRun = false;

	/** "playfab", "xsolla" or "sv". */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Format;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool HasOverwrite = false;

	/** Whether to overwrite items that exist. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool Overwrite = false;

	/** The other system's currency ids mapped to SplatterVault currency codes (ids case-sensitive, each once); left out when empty. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreCodeMapEntry> CodeMap;

	/** 1 to 1,000 rows, each one currency or item in the format's own shape (a JSON object as text). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	TArray<FString> Rows;
};

/** One row of FSvStoreHoldingsImportRequest: a player (Player or PlayerId) and what they hold. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreHoldingsRow
{
	GENERATED_BODY()

	/** Player is sent. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool HasPlayer = false;

	/**
	 * The player by an id another system knows them by (Provider, ProviderId, ProviderApp). A ref made with ById (PlayerId
	 * set, Provider empty) is sent as the row's playerId; setting the row's PlayerId as well is refused before sending.
	 */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FSvStudioPlayerRef Player;

	/** Or the SplatterVault player id. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString PlayerId;

	/** For a player the import creates: kept when 1 to 64 printable characters, else ignored. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString DisplayName;

	/**
	 * { CODE: amount }: the player's balance in each currency; left out when empty. A TMap is safe here (unlike codeMap):
	 * the API accepts only upper-case currency codes (STORE_CURRENCY_CODE_RE), so two codes that differ only by case cannot
	 * both be valid.
	 */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	TMap<FString, int64> Balances;

	/** { sku, quantity, custom? } each (a JSON object as text). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	TArray<FString> Items;

	/** PlayFab inventory items, as exported (a JSON object as text each). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	TArray<FString> PlayfabItems;
};

/** The request of Store().ImportHoldings. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreHoldingsImportRequest
{
	GENERATED_BODY()

	/** One of the organization's games: new players are recorded as first seen there. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	int64 GameId = 0;

	/** True writes nothing. Always sent. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool DryRun = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool HasCreateMissingPlayers = false;

	/** Whether to create players that do not exist yet. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool CreateMissingPlayers = false;

	/** 1 to 32 lower-case letters, digits, _ or -: where the holdings come from. Each player is imported once per source. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	FString Source;

	/** The other system's currency ids mapped to SplatterVault currency codes (ids case-sensitive, each once); left out when empty. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreCodeMapEntry> CodeMap;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool HasMetaAgreement = false;

	/** Required true when a row names a Meta id. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	bool MetaAgreement = false;

	/** 1 to 1,000 rows. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreHoldingsRow> Rows;
};

/** The outcome of one row of an import (FSvStoreImportReport). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreImportResult
{
	GENERATED_BODY()

	/** The row's line number. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	int32 Line = 0;

	/** "created", "updated", "unchanged", "conflict" or "invalid". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Status;

	/** The player, when the row is a player's. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString PlayerId;

	/** The sku, for an item. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Sku;

	/** The currency code, for a currency. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Currency;

	/** Why a row was not applied, or a note. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FString Message;
};

/** The answer of Store().ImportCatalog and ImportHoldings. Counts are FSvImportCounts, as for a player import. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStoreImportReport
{
	GENERATED_BODY()

	/** Whether nothing was written. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	bool DryRun = false;

	/** How many rows had each outcome. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	FSvImportCounts Counts;

	/** One entry per row. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|Store")
	TArray<FSvStoreImportResult> Results;
};
