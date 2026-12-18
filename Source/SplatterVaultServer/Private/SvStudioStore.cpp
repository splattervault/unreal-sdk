// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvStudioStore.h"

#include "SvConstants.h"
#include "SvServerCalls.h"
#include "SvServerHttp.h"
#include "SvStudioStoreJson.h"

using namespace SvServerCalls;

// The player ref and the instance id go through the sender as path values: it escapes each as one segment and refuses an
// empty value, "." and ".." (invalid_argument, nothing sent), as Unity's sender does. No other client-side limit: Unity
// preview.9 and Node 0.8.0 leave the line, row and amount ranges to the API (a refusal there applies nothing).

namespace
{
	constexpr const TCHAR* GHistoryOp = TEXT("store.studio.getPlayerHistory");

	/** Text is one JSON object (the "custom" data and import rows: JObject in Unity, an object in Node). */
	bool IsJsonObject(const FString& Text)
	{
		return SvServerJson::IsJsonValue(Text) && Text.TrimStart().StartsWith(TEXT("{"));
	}

	/** Each codeMap id at most once (exact, case-sensitive: "gd" and "GD" are two ids). */
	bool CheckCodeMap(const TArray<FSvStoreCodeMapEntry>& Entries, FString& OutError)
	{
		for (int32 I = 0; I < Entries.Num(); ++I)
		{
			for (int32 J = 0; J < I; ++J)
			{
				if (Entries[J].Id.Equals(Entries[I].Id, ESearchCase::CaseSensitive))
				{
					OutError = FString::Printf(TEXT("codeMap[%d] repeats the id of codeMap[%d] (each id once)"), I, J);
					return false;
				}
			}
		}
		return true;
	}

	/** Each entry of List is one JSON object; else OutError names the first that is not. */
	bool CheckObjects(const TArray<FString>& List, const FString& Name, FString& OutError)
	{
		for (int32 I = 0; I < List.Num(); ++I)
		{
			if (!IsJsonObject(List[I]))
			{
				OutError = FString::Printf(TEXT("%s[%d] must be a JSON object (JSON text)"), *Name, I);
				return false;
			}
		}
		return true;
	}

	FSvServerCall ForPlayer(const TCHAR* OperationId, const FString& Player, const FString& BodyJson = FString())
	{
		return At(OperationId, TEXT("player"), Player, BodyJson);
	}

	FSvServerCall HistoryCall(const FString& Player, const FString& Before)
	{
		FSvServerCall C = ForPlayer(GHistoryOp, Player);
		C.Query.Emplace(TEXT("before"), Before); // empty: left out (the newest page)
		return C;
	}

	/**
	 * One HistoryPages walk (Unity's StudioStoreHistoryPager): reads a page, hands it over, reads the next from its Next.
	 * Ends after a page with no Next; a page whose Next repeats the cursor it was asked with is handed over, then the walk
	 * fails with invalid_response. Held by the read in flight; the sender is held weakly, so a walk never keeps a
	 * destroyed client's sender alive (its future then completes with client_shutdown).
	 */
	struct FHistoryPager : TSharedFromThis<FHistoryPager>
	{
		TWeakPtr<FSvServerHttp> Http;
		FString Player;
		TFunction<bool(const FSvStudioStoreHistoryPage&)> OnPage;
		FSvRequestOptions Options;
		TSharedRef<TPromiseBox<FSvVoid>> Box = MakeShared<TPromiseBox<FSvVoid>>();

		void Fail(const FSvError& Error) { Box->Set(TSvResult<FSvVoid>::Fail(Error)); }

		TMap<FString, FString> PathParams() const
		{
			TMap<FString, FString> P;
			P.Add(TEXT("player"), Player);
			return P;
		}

		void Step(const FString& Before)
		{
			if (Box->IsSet()) return;
			if (Options.Cancel.IsValid() && Options.Cancel->IsCancelled())
			{
				Fail(Stamp(FSvError(0, SvErrorCodes::Aborted, TEXT("The SplatterVault call was cancelled.")), GHistoryOp, PathParams()));
				return;
			}
			const TSharedPtr<FSvServerHttp> H = Http.Pin();
			if (!H.IsValid())
			{
				Fail(FSvError(0, SvErrorCodes::Shutdown, TEXT("The SplatterVault client was shut down before an answer arrived.")));
				return;
			}
			const TSharedRef<FHistoryPager> Self = AsShared();
			SendObject<FSvStudioStoreHistoryPage>(H.ToSharedRef(), HistoryCall(Player, Before), Options)
				.Next([Self, Before](const TSvResult<FSvStudioStoreHistoryPage>& R) { Self->OnRead(R, Before); });
		}

		void OnRead(const TSvResult<FSvStudioStoreHistoryPage>& R, const FString& Before)
		{
			if (Box->IsSet()) return;
			if (R.IsError())
			{
				Fail(R.GetError());
				return;
			}
			const FSvStudioStoreHistoryPage& Page = R.GetValue();
			const bool bContinue = OnPage(Page);
			if (!bContinue || Page.Next.IsEmpty())
			{
				Box->Set(TSvResult<FSvVoid>::Ok(FSvVoid()));
				return;
			}
			if (Page.Next == Before)
			{
				// The same cursor again would be asked for forever.
				Fail(Stamp(FSvError(0, SvErrorCodes::InvalidResponse, TEXT("The API gave the same store history cursor again.")), GHistoryOp, PathParams()));
				return;
			}
			Step(Page.Next);
		}
	};
}

FSvServerStore::FSvServerStore(const TSharedRef<FSvServerHttp>& InHttp)
	: Http(InHttp)
{
}

TSvFuture<FSvStudioStoreCatalog> FSvServerStore::GetCatalog(const FSvRequestOptions& Options)
{
	FSvServerCall C;
	C.OperationId = TEXT("store.studio.getCatalog");
	return SendObject<FSvStudioStoreCatalog>(Http, C, Options);
}

TSvFuture<FSvStudioStoreHoldings> FSvServerStore::GetPlayer(const FString& Player, const FSvRequestOptions& Options)
{
	return SendObject<FSvStudioStoreHoldings>(Http, ForPlayer(TEXT("store.studio.getPlayer"), Player), Options);
}

TSvFuture<FSvStudioStoreHistoryPage> FSvServerStore::GetHistory(const FString& Player, const FSvStoreHistoryQuery& Query, const FSvRequestOptions& Options)
{
	return SendObject<FSvStudioStoreHistoryPage>(Http, HistoryCall(Player, Query.Before), Options);
}

TSvFuture<FSvVoid> FSvServerStore::HistoryPages(const FString& Player, const FSvStoreHistoryQuery& Query, TFunction<bool(const FSvStudioStoreHistoryPage&)> OnPage,
	const FSvRequestOptions& Options)
{
	if (!OnPage) return Failed<FSvVoid>(Refused(TEXT("OnPage is required"), GHistoryOp));
	const TSharedRef<FHistoryPager> Pager = MakeShared<FHistoryPager>();
	Pager->Http = Http;
	Pager->Player = Player;
	Pager->OnPage = MoveTemp(OnPage);
	Pager->Options = Options;
	TSvFuture<FSvVoid> Future = Pager->Box->GetFuture();
	Pager->Step(Query.Before);
	return Future;
}

TSvFuture<FSvStudioStoreTxnResult> FSvServerStore::Grant(const FString& Player, const FSvStoreGrantRequest& Request, const FSvIdempotentRequestOptions& Options)
{
	const TCHAR* Op = TEXT("store.studio.grant");
	FSvServerCall C = ForPlayer(Op, Player);
	for (int32 I = 0; I < Request.Lines.Num(); ++I)
	{
		const FString& Custom = Request.Lines[I].CustomJson;
		if (!Custom.IsEmpty() && !IsJsonObject(Custom))
		{
			return Failed<FSvStudioStoreTxnResult>(Refused(FString::Printf(TEXT("lines[%d] custom must be a JSON object (JSON text)"), I), Op, C.PathParams));
		}
	}
	C.BodyJson = SvServerJson::WriteBody(Request);
	return SendObject<FSvStudioStoreTxnResult>(Http, C, Options);
}

TSvFuture<FSvStudioStoreTxnResult> FSvServerStore::Consume(const FString& Player, const FSvStoreStudioConsumeRequest& Request, const FSvIdempotentRequestOptions& Options)
{
	return SendObject<FSvStudioStoreTxnResult>(Http, ForPlayer(TEXT("store.studio.consume"), Player, SvServerJson::WriteBody(Request)), Options);
}

TSvFuture<FSvStudioStoreTxnResult> FSvServerStore::Purchase(const FString& Player, const FSvStoreStudioPurchaseRequest& Request, const FSvIdempotentRequestOptions& Options)
{
	return SendObject<FSvStudioStoreTxnResult>(Http, ForPlayer(TEXT("store.studio.purchase"), Player, SvServerJson::WriteBody(Request)), Options);
}

TSvFuture<FSvStudioStoreTxnResult> FSvServerStore::UpdateItem(const FString& Player, const FString& InstanceId, const FSvStoreItemUpdateRequest& Request,
	const FSvIdempotentRequestOptions& Options)
{
	const TCHAR* Op = TEXT("store.studio.updateItem");
	FSvServerCall C = ForPlayer(Op, Player);
	C.PathParams.Add(TEXT("instanceId"), InstanceId);
	if (!Request.CustomJson.IsEmpty() && Request.ClearCustom)
	{
		return Failed<FSvStudioStoreTxnResult>(Refused(TEXT("Give a CustomJson or ClearCustom, not both."), Op, C.PathParams));
	}
	if (Request.CustomJson.IsEmpty() && !Request.ClearCustom)
	{
		// Unity sends a null custom (clearing the data) for an empty request; here clearing is asked for by name.
		return Failed<FSvStudioStoreTxnResult>(Refused(TEXT("Give a CustomJson (a JSON object) or ClearCustom to clear the item's data."), Op, C.PathParams));
	}
	if (!Request.CustomJson.IsEmpty() && !IsJsonObject(Request.CustomJson))
	{
		return Failed<FSvStudioStoreTxnResult>(Refused(TEXT("custom must be a JSON object (JSON text)"), Op, C.PathParams));
	}
	C.BodyJson = SvServerJson::WriteBody(Request);
	return SendObject<FSvStudioStoreTxnResult>(Http, C, Options);
}

TSvFuture<FSvStudioStoreTxnResult> FSvServerStore::Reverse(const FString& Player, const FSvStoreReversalRequest& Request, const FSvIdempotentRequestOptions& Options)
{
	return SendObject<FSvStudioStoreTxnResult>(Http, ForPlayer(TEXT("store.studio.reverse"), Player, SvServerJson::WriteBody(Request)), Options);
}

TSvFuture<FSvMetaPurchaseSyncAnswer> FSvServerStore::SyncMetaPurchases(const FString& Player, const FSvStudioMetaPurchaseSyncRequest& Request, const FSvRequestOptions& Options)
{
	return SendObject<FSvMetaPurchaseSyncAnswer>(Http, ForPlayer(TEXT("store.studio.syncMetaPurchases"), Player, SvServerJson::WriteBody(Request)), Options);
}

TSvFuture<FSvStoreImportReport> FSvServerStore::ImportCatalog(const FSvStoreCatalogImportRequest& Request, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("store.studio.importCatalog");
	FString Error;
	if (!CheckCodeMap(Request.CodeMap, Error) || !CheckObjects(Request.Rows, TEXT("rows"), Error)) return Failed<FSvStoreImportReport>(Refused(Error, Op));
	FSvServerCall C;
	C.OperationId = Op;
	C.BodyJson = SvServerJson::WriteBody(Request);
	return SendObject<FSvStoreImportReport>(Http, C, Options);
}

TSvFuture<FSvStoreImportReport> FSvServerStore::ImportHoldings(const FSvStoreHoldingsImportRequest& Request, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("store.studio.importHoldings");
	FString Error;
	if (!CheckCodeMap(Request.CodeMap, Error)) return Failed<FSvStoreImportReport>(Refused(Error, Op));
	for (int32 I = 0; I < Request.Rows.Num(); ++I)
	{
		const FSvStoreHoldingsRow& Row = Request.Rows[I];
		if (Row.HasPlayer && Row.Player.Provider.IsEmpty() && !Row.Player.PlayerId.IsEmpty() && !Row.PlayerId.IsEmpty())
		{
			return Failed<FSvStoreImportReport>(Refused(FString::Printf(TEXT("rows[%d] names the player twice: give PlayerId or a Player ref, not both"), I), Op));
		}
		if (!CheckObjects(Row.Items, FString::Printf(TEXT("rows[%d].items"), I), Error) ||
			!CheckObjects(Row.PlayfabItems, FString::Printf(TEXT("rows[%d].playfabItems"), I), Error))
		{
			return Failed<FSvStoreImportReport>(Refused(Error, Op));
		}
	}
	FSvServerCall C;
	C.OperationId = Op;
	C.BodyJson = SvServerJson::WriteBody(Request);
	return SendObject<FSvStoreImportReport>(Http, C, Options);
}
#endif
