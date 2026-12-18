// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvStudioData.h"

#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonWriter.h"
#include "SvConstants.h"
#include "SvServerCalls.h"
#include "SvServerHttp.h"
#include "SvStudioDataJson.h"

using namespace SvServerCalls;

namespace
{
	constexpr const TCHAR* GListErasedOp = TEXT("studioData.listErasedPlayers");

	bool IsBlank(const FString& Text)
	{
		return Text.TrimStartAndEnd().IsEmpty();
	}

	/** The messages name the limit, never the value (a value may be a player's data). */
	bool CheckGameId(int64 GameId, FString& OutError)
	{
		if (GameId <= 0)
		{
			OutError = TEXT("gameId must be one of your organization's games (a positive number)");
			return false;
		}
		return true;
	}

	bool CheckPlayerId(const FString& PlayerId, const TCHAR* Field, FString& OutError)
	{
		if (IsBlank(PlayerId))
		{
			OutError = FString(Field) + TEXT(" must be the player's SplatterVault player id (a non-empty string)");
			return false;
		}
		return true;
	}

	bool CheckCount(int32 Count, int32 Min, int32 Max, const TCHAR* What, FString& OutError)
	{
		if (Count < Min || Count > Max)
		{
			OutError = FString::Printf(TEXT("%s must hold %d to %d entries (got %d)"), What, Min, Max, Count);
			return false;
		}
		return true;
	}

	/** One op's fields: a lowercase op name, store and key named, a set value one JSON value, an inc with By. */
	bool CheckOp(const FString& Op, const FString& Store, const FString& Key, const FString& ValueJson, bool bAllowInc, bool bHasBy, int32 Index, FString& OutError)
	{
		const bool bSet = Op.Equals(TEXT("set"), ESearchCase::CaseSensitive);
		const bool bDelete = Op.Equals(TEXT("delete"), ESearchCase::CaseSensitive);
		const bool bInc = bAllowInc && Op.Equals(TEXT("inc"), ESearchCase::CaseSensitive);
		if (!bSet && !bDelete && !bInc)
		{
			OutError = FString::Printf(TEXT("ops[%d] op must be %s (lowercase)"), Index, bAllowInc ? TEXT("set, delete or inc") : TEXT("set or delete"));
			return false;
		}
		if (IsBlank(Store) || IsBlank(Key))
		{
			OutError = FString::Printf(TEXT("ops[%d] needs op, store and key"), Index);
			return false;
		}
		if (bSet && IsBlank(ValueJson))
		{
			OutError = FString::Printf(TEXT("ops[%d] is a set op and needs a value (JSON text)"), Index);
			return false;
		}
		if (bInc && !bHasBy)
		{
			OutError = FString::Printf(TEXT("ops[%d] is an inc op and needs By (HasBy)"), Index);
			return false;
		}
		if (!ValueJson.IsEmpty() && !SvServerJson::IsJsonValue(ValueJson))
		{
			OutError = FString::Printf(TEXT("ops[%d] value must be one JSON value (JSON text)"), Index);
			return false;
		}
		return true;
	}

	bool CheckPlayerOps(const TArray<FSvStudioDataOp>& Ops, FString& OutError)
	{
		if (!CheckCount(Ops.Num(), 1, SvStudioDataLimits::MaxOpsPerPlayer, TEXT("ops"), OutError)) return false;
		for (int32 I = 0; I < Ops.Num(); ++I)
		{
			if (!CheckOp(Ops[I].Op, Ops[I].Store, Ops[I].Key, Ops[I].ValueJson, true, Ops[I].HasBy, I, OutError)) return false;
		}
		return true;
	}

	/** Every op names an ifVersion (and there is at least one): the call may be sent again after 408, 429 or 503. */
	bool EveryOpVersioned(const TArray<FSvStudioDataOp>& Ops)
	{
		if (Ops.Num() == 0) return false;
		for (const FSvStudioDataOp& Op : Ops)
		{
			if (!Op.HasIfVersion) return false;
		}
		return true;
	}

	/** A JSON string literal. */
	FString Quote(const FString& Text)
	{
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> W = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		W->WriteArrayStart();
		W->WriteValue(Text);
		W->WriteArrayEnd();
		W->Close();
		// ["text"] -> "text"
		return Out.Mid(1, Out.Len() - 2);
	}

	FSvServerCall GameCall(const TCHAR* OperationId, int64 GameId, const FString& BodyJson = FString())
	{
		return At(OperationId, TEXT("gameId"), Id(GameId), BodyJson);
	}

	FSvServerCall PlayerCall(const TCHAR* OperationId, int64 GameId, const FString& PlayerId, const FString& BodyJson = FString())
	{
		FSvServerCall C = GameCall(OperationId, GameId, BodyJson);
		C.PathParams.Add(TEXT("playerId"), PlayerId);
		return C;
	}

	/** A filter list: a non-empty list filters (flag or not); a flag set with an empty list is refused (Unity's NonEmpty: it would read everything). */
	bool CheckFilter(bool bHas, const TArray<FString>& List, const TCHAR* Name, FString& OutError)
	{
		if (bHas && List.Num() == 0)
		{
			OutError = FString(Name) + TEXT(" must not be empty: leave it out to read every one, or name at least one.");
			return false;
		}
		return true;
	}

	/** stores / keys (comma-joined) and keysOnly of a read, after the limits. */
	bool ReadQuery(const FSvStudioDataReadQuery& Query, FSvServerCall& Call, FString& OutError)
	{
		if (!CheckFilter(Query.HasStores, Query.Stores, TEXT("stores"), OutError) || !CheckFilter(Query.HasKeys, Query.Keys, TEXT("keys"), OutError)) return false;
		if (Query.Keys.Num() > SvStudioDataLimits::MaxReadKeys)
		{
			OutError = FString::Printf(TEXT("keys must hold at most %d entries (got %d)"), SvStudioDataLimits::MaxReadKeys, Query.Keys.Num());
			return false;
		}
		for (const TArray<FString>* List : {&Query.Stores, &Query.Keys})
		{
			for (const FString& Item : *List)
			{
				// A comma would split one name into two on the way.
				if (IsBlank(Item) || Item.Contains(TEXT(",")))
				{
					OutError = TEXT("stores and keys must name a store or key each (no blank entry, no comma)");
					return false;
				}
			}
		}
		Call.Query.Emplace(TEXT("stores"), FString::Join(Query.Stores, TEXT(",")));
		Call.Query.Emplace(TEXT("keys"), FString::Join(Query.Keys, TEXT(",")));
		if (Query.HasKeysOnly) Call.Query.Emplace(TEXT("keysOnly"), Query.KeysOnly ? TEXT("true") : TEXT("false"));
		return true;
	}

	/** The query of a ListErasedPlayers call: the cursor, or for the first call the since time (as text). */
	bool ErasedQuery(const FSvErasedPlayersQuery& Query, FSvServerCall& Call, FString& OutError)
	{
		if (!Query.Cursor.IsEmpty())
		{
			Call.Query.Emplace(TEXT("cursor"), Query.Cursor);
			return true;
		}
		if (!Query.Since.IsEmpty() && Query.HasSinceTime)
		{
			OutError = TEXT("Give Since or SinceTime, not both.");
			return false;
		}
		const FString Since = !Query.Since.IsEmpty() ? Query.Since : (Query.HasSinceTime ? Query.SinceTime.ToIso8601() : FString());
		Call.Query.Emplace(TEXT("since"), Since);
		return true;
	}

	TSvFuture<FSvErasedPlayersPage> ListPage(const TSharedRef<FSvServerHttp>& Http, const FSvErasedPlayersQuery& Query, const FSvRequestOptions& Options)
	{
		FSvServerCall C;
		C.OperationId = GListErasedOp;
		FString Error;
		if (!ErasedQuery(Query, C, Error)) return Failed<FSvErasedPlayersPage>(Refused(Error, GListErasedOp));
		return SendObject<FSvErasedPlayersPage>(Http, C, Options);
	}

	/**
	 * One ErasedPlayerPages walk: reads a page, hands it over, reads the next from its cursor. Held by the read in flight;
	 * the sender is held weakly, so a walk never keeps a destroyed client's sender alive.
	 */
	struct FErasedPager : TSharedFromThis<FErasedPager>
	{
		TWeakPtr<FSvServerHttp> Http;
		TFunction<bool(const FSvErasedPlayersPage&)> OnPage;
		FSvRequestOptions Options;
		TSharedRef<TPromiseBox<FSvVoid>> Box = MakeShared<TPromiseBox<FSvVoid>>();

		void Fail(const FSvError& Error) { Box->Set(TSvResult<FSvVoid>::Fail(Error)); }

		void Step(const FSvErasedPlayersQuery& Query)
		{
			if (Box->IsSet()) return;
			if (Options.Cancel.IsValid() && Options.Cancel->IsCancelled())
			{
				Fail(Stamp(FSvError(0, SvErrorCodes::Aborted, TEXT("The SplatterVault call was cancelled.")), GListErasedOp, TMap<FString, FString>()));
				return;
			}
			const TSharedPtr<FSvServerHttp> H = Http.Pin();
			if (!H.IsValid())
			{
				Fail(FSvError(0, SvErrorCodes::Shutdown, TEXT("The SplatterVault client was shut down before an answer arrived.")));
				return;
			}
			const TSharedRef<FErasedPager> Self = AsShared();
			const FString Cursor = Query.Cursor;
			ListPage(H.ToSharedRef(), Query, Options).Next([Self, Cursor](const TSvResult<FSvErasedPlayersPage>& R) { Self->OnRead(R, Cursor); });
		}

		void OnRead(const TSvResult<FSvErasedPlayersPage>& R, const FString& Cursor)
		{
			if (Box->IsSet()) return;
			if (R.IsError())
			{
				Fail(R.GetError());
				return;
			}
			const FSvErasedPlayersPage& Page = R.GetValue();
			const bool bContinue = OnPage(Page);
			if (!bContinue || !Page.More)
			{
				Box->Set(TSvResult<FSvVoid>::Ok(FSvVoid()));
				return;
			}
			if (Page.Next.IsEmpty() || Page.Next == Cursor)
			{
				// "More" with no new cursor would be asked for again forever, or end the walk as if it were finished.
				Fail(Stamp(FSvError(0, SvErrorCodes::InvalidResponse, TEXT("The API said there are more erased players but gave no new cursor.")),
					GListErasedOp, TMap<FString, FString>()));
				return;
			}
			FSvErasedPlayersQuery Next;
			Next.Cursor = Page.Next;
			Step(Next);
		}
	};
}

FSvServerPlayerData::FSvServerPlayerData(const TSharedRef<FSvServerHttp>& InHttp)
	: Http(InHttp)
{
}

TSvFuture<FSvResolvePlayersAnswer> FSvServerPlayerData::Resolve(int64 GameId, const TArray<FSvStudioPlayerRef>& Refs, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("studioData.resolvePlayers");
	FSvServerCall C = GameCall(Op, GameId);
	FString Error;
	if (!CheckGameId(GameId, Error) || !CheckCount(Refs.Num(), 1, SvStudioDataLimits::MaxResolveRefs, TEXT("refs"), Error))
	{
		return Failed<FSvResolvePlayersAnswer>(Refused(Error, Op, C.PathParams));
	}
	TArray<FString> Items;
	for (int32 I = 0; I < Refs.Num(); ++I)
	{
		const FSvStudioPlayerRef& Ref = Refs[I];
		if (!Ref.PlayerId.IsEmpty())
		{
			if (IsBlank(Ref.PlayerId)) return Failed<FSvResolvePlayersAnswer>(Refused(FString::Printf(TEXT("refs[%d] has a blank PlayerId"), I), Op, C.PathParams));
			Items.Add(Quote(Ref.PlayerId));
		}
		else
		{
			if (IsBlank(Ref.Provider) || IsBlank(Ref.ProviderId))
			{
				return Failed<FSvResolvePlayersAnswer>(Refused(FString::Printf(TEXT("refs[%d] needs a PlayerId, or a Provider and ProviderId"), I), Op, C.PathParams));
			}
			Items.Add(SvServerJson::WriteBody(Ref));
		}
	}
	SvServerJson::FObjectWriter W;
	W.RawJson(TEXT("refs"), TEXT("[") + FString::Join(Items, TEXT(",")) + TEXT("]"));
	C.BodyJson = W.Close();
	return SendObject<FSvResolvePlayersAnswer>(Http, C, Options);
}

TSvFuture<FSvStudioPlayerDataAnswer> FSvServerPlayerData::Get(int64 GameId, const FString& PlayerId, const FSvStudioDataReadQuery& Query, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("studioData.getPlayerData");
	FSvServerCall C = PlayerCall(Op, GameId, PlayerId);
	FString Error;
	if (!CheckGameId(GameId, Error) || !CheckPlayerId(PlayerId, TEXT("playerId"), Error) || !ReadQuery(Query, C, Error))
	{
		return Failed<FSvStudioPlayerDataAnswer>(Refused(Error, Op, C.PathParams));
	}
	return SendObject<FSvStudioPlayerDataAnswer>(Http, C, Options);
}

TSvFuture<FSvStudioDataOpResults> FSvServerPlayerData::Update(int64 GameId, const FString& PlayerId, const TArray<FSvStudioDataOp>& Ops, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("studioData.updatePlayerData");
	FSvServerCall C = PlayerCall(Op, GameId, PlayerId);
	FString Error;
	if (!CheckGameId(GameId, Error) || !CheckPlayerId(PlayerId, TEXT("playerId"), Error) || !CheckPlayerOps(Ops, Error))
	{
		return Failed<FSvStudioDataOpResults>(Refused(Error, Op, C.PathParams));
	}
	SvServerJson::FObjectWriter W;
	W.ObjectArrayIfSet(TEXT("ops"), Ops);
	C.BodyJson = W.Close();
	C.bEveryOpHasIfVersion = EveryOpVersioned(Ops);
	return SendObject<FSvStudioDataOpResults>(Http, C, Options);
}

TSvFuture<FSvVoid> FSvServerPlayerData::Clear(int64 GameId, const FString& PlayerId, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("studioData.clearPlayerData");
	FSvServerCall C = PlayerCall(Op, GameId, PlayerId);
	FString Error;
	if (!CheckGameId(GameId, Error) || !CheckPlayerId(PlayerId, TEXT("playerId"), Error)) return Failed<FSvVoid>(Refused(Error, Op, C.PathParams));
	return SendNoContent(Http, C, Options);
}

TSvFuture<FSvPlayersDataAnswer> FSvServerPlayerData::GetMany(int64 GameId, const FSvPlayersDataRequest& Request, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("studioData.getPlayersData");
	FSvServerCall C = GameCall(Op, GameId);
	FString Error;
	if (!CheckGameId(GameId, Error) || !CheckCount(Request.Players.Num(), 1, SvStudioDataLimits::MaxPlayers, TEXT("players"), Error))
	{
		return Failed<FSvPlayersDataAnswer>(Refused(Error, Op, C.PathParams));
	}
	if (!CheckFilter(Request.HasStores, Request.Stores, TEXT("stores"), Error) || !CheckFilter(Request.HasKeys, Request.Keys, TEXT("keys"), Error))
	{
		return Failed<FSvPlayersDataAnswer>(Refused(Error, Op, C.PathParams));
	}
	if (Request.Keys.Num() > SvStudioDataLimits::MaxGetManyKeys)
	{
		return Failed<FSvPlayersDataAnswer>(Refused(FString::Printf(TEXT("keys must hold at most %d entries (got %d)"), SvStudioDataLimits::MaxGetManyKeys, Request.Keys.Num()), Op, C.PathParams));
	}
	for (const FString& Player : Request.Players)
	{
		if (!CheckPlayerId(Player, TEXT("players[]"), Error)) return Failed<FSvPlayersDataAnswer>(Refused(Error, Op, C.PathParams));
	}
	C.BodyJson = SvServerJson::WriteBody(Request);
	return SendObject<FSvPlayersDataAnswer>(Http, C, Options);
}

TSvFuture<FSvPlayersWriteAnswer> FSvServerPlayerData::WriteMany(int64 GameId, const FSvPlayersWriteRequest& Request, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("studioData.writePlayersData");
	FSvServerCall C = GameCall(Op, GameId);
	FString Error;
	if (!CheckGameId(GameId, Error) || !CheckCount(Request.Writes.Num(), 1, SvStudioDataLimits::MaxPlayers, TEXT("writes"), Error))
	{
		return Failed<FSvPlayersWriteAnswer>(Refused(Error, Op, C.PathParams));
	}
	int32 Total = 0;
	bool bConditional = true;
	for (const FSvPlayerWrite& Write : Request.Writes)
	{
		if (!CheckPlayerId(Write.Player, TEXT("writes[].player"), Error) || !CheckPlayerOps(Write.Ops, Error))
		{
			return Failed<FSvPlayersWriteAnswer>(Refused(Error, Op, C.PathParams));
		}
		Total += Write.Ops.Num();
		if (!EveryOpVersioned(Write.Ops)) bConditional = false;
	}
	if (Total > SvStudioDataLimits::MaxWriteManyOps)
	{
		return Failed<FSvPlayersWriteAnswer>(Refused(FString::Printf(TEXT("a write-many holds at most %d ops in all (got %d)"), SvStudioDataLimits::MaxWriteManyOps, Total), Op, C.PathParams));
	}
	C.BodyJson = SvServerJson::WriteBody(Request);
	C.bEveryOpHasIfVersion = bConditional;
	return SendObject<FSvPlayersWriteAnswer>(Http, C, Options);
}

TSvFuture<FSvStudioGameDataAnswer> FSvServerPlayerData::GetGameData(int64 GameId, const FSvStudioDataReadQuery& Query, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("studioData.getGameData");
	FSvServerCall C = GameCall(Op, GameId);
	FString Error;
	if (!CheckGameId(GameId, Error) || !ReadQuery(Query, C, Error)) return Failed<FSvStudioGameDataAnswer>(Refused(Error, Op, C.PathParams));
	return SendObject<FSvStudioGameDataAnswer>(Http, C, Options);
}

TSvFuture<FSvStudioDataOpResults> FSvServerPlayerData::UpdateGameData(int64 GameId, const TArray<FSvStudioGameDataOp>& Ops, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("studioData.updateGameData");
	FSvServerCall C = GameCall(Op, GameId);
	FString Error;
	if (!CheckGameId(GameId, Error) || !CheckCount(Ops.Num(), 1, SvStudioDataLimits::MaxOpsPerPlayer, TEXT("ops"), Error))
	{
		return Failed<FSvStudioDataOpResults>(Refused(Error, Op, C.PathParams));
	}
	bool bConditional = true;
	for (int32 I = 0; I < Ops.Num(); ++I)
	{
		if (!CheckOp(Ops[I].Op, Ops[I].Store, Ops[I].Key, Ops[I].ValueJson, false, false, I, Error)) return Failed<FSvStudioDataOpResults>(Refused(Error, Op, C.PathParams));
		if (!Ops[I].HasIfVersion) bConditional = false;
	}
	SvServerJson::FObjectWriter W;
	W.ObjectArrayIfSet(TEXT("ops"), Ops);
	C.BodyJson = W.Close();
	C.bEveryOpHasIfVersion = bConditional;
	return SendObject<FSvStudioDataOpResults>(Http, C, Options);
}

TSvFuture<FSvDataImportReport> FSvServerPlayerData::Import(int64 GameId, const FSvDataImportRequest& Request, const FSvRequestOptions& Options)
{
	const TCHAR* Op = TEXT("studioData.importData");
	FSvServerCall C = GameCall(Op, GameId);
	FString Error;
	if (!CheckGameId(GameId, Error) || !CheckCount(Request.Rows.Num(), 1, SvStudioDataLimits::MaxImportRows, TEXT("rows"), Error))
	{
		return Failed<FSvDataImportReport>(Refused(Error, Op, C.PathParams));
	}
	for (int32 I = 0; I < Request.Rows.Num(); ++I)
	{
		const FString& Data = Request.Rows[I].DataJson;
		if (!Data.IsEmpty() && (!SvServerJson::IsJsonValue(Data) || !Data.TrimStart().StartsWith(TEXT("{"))))
		{
			return Failed<FSvDataImportReport>(Refused(FString::Printf(TEXT("rows[%d] data must be a JSON object (JSON text)"), I), Op, C.PathParams));
		}
	}
	C.BodyJson = SvServerJson::WriteBody(Request);
	return SendObject<FSvDataImportReport>(Http, C, Options);
}

TSvFuture<FSvErasedPlayersPage> FSvServerPlayerData::ListErasedPlayers(const FSvErasedPlayersQuery& Query, const FSvRequestOptions& Options)
{
	return ListPage(Http, Query, Options);
}

TSvFuture<FSvVoid> FSvServerPlayerData::ErasedPlayerPages(const FSvErasedPlayersQuery& Query, TFunction<bool(const FSvErasedPlayersPage&)> OnPage,
	const FSvRequestOptions& Options)
{
	if (!OnPage) return Failed<FSvVoid>(Refused(TEXT("OnPage is required"), GListErasedOp));
	const TSharedRef<FErasedPager> Pager = MakeShared<FErasedPager>();
	Pager->Http = Http;
	Pager->OnPage = MoveTemp(OnPage);
	Pager->Options = Options;
	TSvFuture<FSvVoid> Future = Pager->Box->GetFuture();
	Pager->Step(Query);
	return Future;
}
#endif
