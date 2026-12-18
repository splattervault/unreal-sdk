// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "SplatterVaultServerModule.h"

#include "CoreMinimal.h"
#include "SvResult.h"
#include "SvServerOptions.h"
#include "SvStudioStoreTypes.h"

class FSvServerHttp;

/**
 * Your organization's store from your backend (Client->Store(), the Node SDK's sv.store): virtual currencies and items,
 * players' holdings, and server-side changes (grant, consume, purchase, update an item, reverse), each applied exactly
 * once per Idempotency-Key. For an always-on server, a studio backend or editor tools with an ORGANIZATION key, never a
 * match room or a game client. Every future completes on the game thread.
 *
 * PLAYER: their SplatterVault id (uuid) or another system's id for them: steam:<SteamID>, meta:<org-scoped id>,
 * studio:<your id>, xsolla:<Login project id>:<user id>, playfab:<title id>:<PlayFabId>, supabase:<project ref>:<user id>.
 * The SDK escapes it as ONE path segment (":" "/" "?" "#" "%" and spaces included); an empty ref, "." or ".." is refused
 * with invalid_argument and nothing is sent.
 *
 * IDEMPOTENCY. Every change (Grant, Consume, Purchase, UpdateItem, Reverse) sends an Idempotency-Key: the SDK makes one per
 * call (32 hex characters) and sends that same key on each of its own resends; set FSvIdempotentRequestOptions::
 * IdempotencyKey (1-128 visible ASCII characters) to choose it. A repeat answers the first result with Replayed true.
 * When a change fails, the key it was sent with is on FSvError::IdempotencyKey. After no answer, a timeout, a 500, 502 or
 * 504 the change may or may not have happened (FSvError::OutcomeUnknown true): send it again WITH THAT KEY (never with a
 * new one) and the API applies it at most once. Cancelling a change already sent may still leave it applied.
 *
 * The SDK resends a change itself only after an answer that may pass (Node's rules: 3 sends at most); the Meta purchase
 * check is never resent; the reads and the imports are (the same rows again change nothing).
 */
class SPLATTERVAULTSERVER_API FSvServerStore
{
public:
	explicit FSvServerStore(const TSharedRef<FSvServerHttp>& InHttp);

	/** Owned by the client: never copied. A reference to it lives only as long as the client. */
	FSvServerStore(const FSvServerStore&) = delete;
	FSvServerStore& operator=(const FSvServerStore&) = delete;

	/** The whole catalog (archived entries too) and the store's settings. Needs org:view_economy or org:grant_economy. GET /store/studio/catalog. */
	TSvFuture<FSvStudioStoreCatalog> GetCatalog(const FSvRequestOptions& Options = FSvRequestOptions());

	/** A player's balances and items. GET /store/studio/players/{player}. */
	TSvFuture<FSvStudioStoreHoldings> GetPlayer(const FString& Player, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * One page (50) of a player's store history, newest first. Pass the answer's Next as Query.Before for older ones (Next
	 * is empty on the last page). See HistoryPages to walk every page. GET /store/studio/players/{player}/history.
	 */
	TSvFuture<FSvStudioStoreHistoryPage> GetHistory(const FString& Player, const FSvStoreHistoryQuery& Query = FSvStoreHistoryQuery(),
		const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Every page of a player's store history, newest first, from Query.Before (default: the newest), one call per page,
	 * handing each to OnPage on the game thread (Node's historyPages, Unity's HistoryPagesAsync pager). Stops when OnPage
	 * returns false (the future is then a success: you chose to stop) or a page has no Next (the last page). A failed call
	 * fails the future with its error (no later page is read); a page whose Next repeats the cursor it was asked with is
	 * still handed over, then the future fails with invalid_response (a walk is never ended quietly on a lost cursor).
	 * Cancel in Options completes the future with aborted; destroying the client, with client_shutdown. OnPage is required.
	 */
	TSvFuture<FSvVoid> HistoryPages(const FString& Player, const FSvStoreHistoryQuery& Query, TFunction<bool(const FSvStudioStoreHistoryPage&)> OnPage,
		const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Gives a player items and currency: 1 to 50 lines, each an item (Sku, Quantity, CustomJson) or a currency (Currency,
	 * Amount). Bundles give their contents; currency caps and maxOwned apply. Needs org:grant_economy. Applied once per
	 * key (see the class remarks). POST /store/studio/players/{player}/grants.
	 */
	TSvFuture<FSvStudioStoreTxnResult> Grant(const FString& Player, const FSvStoreGrantRequest& Request,
		const FSvIdempotentRequestOptions& Options = FSvIdempotentRequestOptions());

	/**
	 * Uses up or takes a player's items and currency: by sku (oldest first), by instance id, or a currency amount, never
	 * below zero (insufficient_items / insufficient_funds otherwise). Applied once per key.
	 * POST /store/studio/players/{player}/consume.
	 */
	TSvFuture<FSvStudioStoreTxnResult> Consume(const FString& Player, const FSvStoreStudioConsumeRequest& Request,
		const FSvIdempotentRequestOptions& Options = FSvIdempotentRequestOptions());

	/**
	 * Buys an item with the player's virtual currency, from the server (the item's player-purchase switch does not apply).
	 * Set ExpectedPrice to refuse a changed price (price_changed). Applied once per key.
	 * POST /store/studio/players/{player}/purchases.
	 */
	TSvFuture<FSvStudioStoreTxnResult> Purchase(const FString& Player, const FSvStoreStudioPurchaseRequest& Request,
		const FSvIdempotentRequestOptions& Options = FSvIdempotentRequestOptions());

	/**
	 * Sets the custom data of one of a player's items (a JSON object of at most 1 KB), or clears it (ClearCustom: sent as
	 * JSON null). InstanceId is escaped as one path segment. Applied once per key.
	 * PATCH /store/studio/players/{player}/items/{instanceId}.
	 */
	TSvFuture<FSvStudioStoreTxnResult> UpdateItem(const FString& Player, const FString& InstanceId, const FSvStoreItemUpdateRequest& Request,
		const FSvIdempotentRequestOptions& Options = FSvIdempotentRequestOptions());

	/**
	 * Reverses an earlier change, named by its Txn id or by the OriginalKey (the Idempotency-Key it was sent with): takes
	 * back what the player still holds and gives back what it took; what was spent already is in Shortfall. Once per change
	 * (already_reversed). Applied once per key. POST /store/studio/players/{player}/reversals.
	 */
	TSvFuture<FSvStudioStoreTxnResult> Reverse(const FString& Player, const FSvStoreReversalRequest& Request,
		const FSvIdempotentRequestOptions& Options = FSvIdempotentRequestOptions());

	/**
	 * Checks the player's Meta Quest purchases and grants what is new (the player must have Meta linked). Never sent again
	 * by the SDK. POST /store/studio/players/{player}/platform-purchases/meta.
	 */
	TSvFuture<FSvMetaPurchaseSyncAnswer> SyncMetaPurchases(const FString& Player, const FSvStudioMetaPurchaseSyncRequest& Request,
		const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Imports a catalog: Format "playfab", "xsolla" or "sv", 1 to 1,000 rows. Re-running a file changes nothing, so the SDK
	 * sends it again after a failure that may pass. Needs org:manage_economy. Each send may take up to 120 s.
	 * POST /store/studio/imports/catalog.
	 */
	TSvFuture<FSvStoreImportReport> ImportCatalog(const FSvStoreCatalogImportRequest& Request, const FSvRequestOptions& Options = FSvRequestOptions());

	/**
	 * Imports players' balances and items: 1 to 1,000 rows; each player once per Source, so the same rows again change
	 * nothing and the SDK sends it again after a failure that may pass. Needs org:manage_economy. Each send may take up to
	 * 120 s. POST /store/studio/imports/holdings.
	 */
	TSvFuture<FSvStoreImportReport> ImportHoldings(const FSvStoreHoldingsImportRequest& Request, const FSvRequestOptions& Options = FSvRequestOptions());

private:
	TSharedRef<FSvServerHttp> Http;
};
