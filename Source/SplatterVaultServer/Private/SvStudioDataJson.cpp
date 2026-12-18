// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvStudioDataJson.h"
#include "SvStudioPlayerJson.h"

using SvServerJson::FObjectReader;

namespace
{
	/** A store: an object of key to entry (missing or null: empty). The key is the member's name, exactly. */
	bool ReadEntries(const FSvRawJson& R, int32 Node, TArray<FSvStudioDataEntry>& Out)
	{
		Out.Reset();
		if (Node == FSvRawJson::None) return true;
		if (R.Type(Node) != EJson::Object) return false;
		for (const TPair<FString, int32>& Member : R.Members(Node))
		{
			FSvStudioDataEntry Entry;
			if (!SvJsonRead(R, Member.Value, Entry)) return false;
			Entry.Key = Member.Key;
			Out.Add(MoveTemp(Entry));
		}
		return true;
	}
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvResolvedPlayer& Out)
{
	FObjectReader O(R, Node);
	O.Int32(TEXT("index"), Out.Index);
	O.String(TEXT("id"), Out.Id);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvResolvePlayersAnswer& Out)
{
	FObjectReader O(R, Node);
	O.Array(TEXT("players"), Out.Players);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioDataEntry& Out)
{
	FObjectReader O(R, Node);
	O.RawJson(TEXT("value"), Out.ValueJson);
	O.Int64(TEXT("version"), Out.Version);
	O.Int64(TEXT("sizeBytes"), Out.SizeBytes);
	O.String(TEXT("updatedAt"), Out.UpdatedAt);
	O.String(TEXT("updatedBy"), Out.UpdatedBy);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioPlayerStores& Out)
{
	FObjectReader O(R, Node);
	bool bOk = O.Ok();
	bOk = ReadEntries(R, O.Field(TEXT("player")), Out.Player) && bOk;
	bOk = ReadEntries(R, O.Field(TEXT("readonly")), Out.Readonly) && bOk;
	bOk = ReadEntries(R, O.Field(TEXT("internal")), Out.Internal) && bOk;
	return bOk;
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioPlayerDataAnswer& Out)
{
	FObjectReader O(R, Node);
	O.Object(TEXT("data"), Out.Data);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioDataOpResult& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("store"), Out.Store);
	O.String(TEXT("key"), Out.Key);
	O.Int64(TEXT("version"), Out.HasVersion, Out.Version);
	O.RawJson(TEXT("value"), Out.ValueJson);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioDataOpResults& Out)
{
	FObjectReader O(R, Node);
	O.Array(TEXT("results"), Out.Results);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayersDataAnswer& Out)
{
	FObjectReader O(R, Node);
	bool bOk = O.Ok();
	O.StringArray(TEXT("notFound"), Out.NotFound);
	Out.Players.Reset();
	const int32 Players = O.Field(TEXT("players"));
	if (Players != FSvRawJson::None)
	{
		if (R.Type(Players) != EJson::Object) return false;
		for (const TPair<FString, int32>& Member : R.Members(Players))
		{
			FSvStudioPlayerStores Stores;
			if (!SvJsonRead(R, Member.Value, Stores)) return false;
			Stores.PlayerId = Member.Key;
			Out.Players.Add(MoveTemp(Stores));
		}
	}
	return bOk && O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerWriteResult& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("player"), Out.Player);
	O.Array(TEXT("results"), Out.Results);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayersWriteAnswer& Out)
{
	FObjectReader O(R, Node);
	O.Array(TEXT("results"), Out.Results);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioGameStores& Out)
{
	FObjectReader O(R, Node);
	bool bOk = O.Ok();
	bOk = ReadEntries(R, O.Field(TEXT("public")), Out.Public) && bOk;
	bOk = ReadEntries(R, O.Field(TEXT("internal")), Out.Internal) && bOk;
	return bOk;
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioGameDataAnswer& Out)
{
	FObjectReader O(R, Node);
	O.Object(TEXT("data"), Out.Data);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvDataImportResult& Out)
{
	FObjectReader O(R, Node);
	O.Int32(TEXT("line"), Out.Line);
	O.String(TEXT("status"), Out.Status);
	O.String(TEXT("playerId"), Out.PlayerId);
	O.String(TEXT("message"), Out.Message);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvDataImportReport& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("importId"), Out.ImportId);
	O.Bool(TEXT("dryRun"), Out.DryRun);
	O.Object(TEXT("counts"), Out.Counts);
	O.Array(TEXT("results"), Out.Results);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvErasedPlayer& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("id"), Out.Id);
	O.String(TEXT("erasedAt"), Out.ErasedAt);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvErasedPlayersPage& Out)
{
	FObjectReader O(R, Node);
	O.Array(TEXT("players"), Out.Players);
	O.String(TEXT("next"), Out.Next);
	O.String(TEXT("until"), Out.Until);
	O.Bool(TEXT("more"), Out.More);
	return O.Ok();
}

// ─── Request bodies: the order of the Unity models' fields ──────────────────────────────────────────────────────────

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStudioPlayerRef& V)
{
	W.StringIfSet(TEXT("provider"), V.Provider);
	W.StringIfSet(TEXT("providerId"), V.ProviderId);
	W.StringIfSet(TEXT("providerApp"), V.ProviderApp);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStudioDataOp& V)
{
	W.StringIfSet(TEXT("op"), V.Op);
	W.StringIfSet(TEXT("store"), V.Store);
	W.StringIfSet(TEXT("key"), V.Key);
	if (!V.ValueJson.IsEmpty()) W.RawJson(TEXT("value"), V.ValueJson);
	W.Int64If(TEXT("by"), V.HasBy, V.By);
	W.StringIfSet(TEXT("field"), V.Field);
	W.Int64If(TEXT("min"), V.HasMin, V.Min);
	W.Int64If(TEXT("max"), V.HasMax, V.Max);
	W.Int64If(TEXT("ifVersion"), V.HasIfVersion, V.IfVersion);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStudioGameDataOp& V)
{
	W.StringIfSet(TEXT("op"), V.Op);
	W.StringIfSet(TEXT("store"), V.Store);
	W.StringIfSet(TEXT("key"), V.Key);
	if (!V.ValueJson.IsEmpty()) W.RawJson(TEXT("value"), V.ValueJson);
	W.Int64If(TEXT("ifVersion"), V.HasIfVersion, V.IfVersion);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayersDataRequest& V)
{
	W.StringArrayIfSet(TEXT("players"), V.Players);
	W.StringArrayIfSet(TEXT("stores"), V.Stores);
	W.StringArrayIfSet(TEXT("keys"), V.Keys);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerWrite& V)
{
	W.StringIfSet(TEXT("player"), V.Player);
	W.ObjectArrayIfSet(TEXT("ops"), V.Ops);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayersWriteRequest& V)
{
	W.ObjectArrayIfSet(TEXT("writes"), V.Writes);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvDataImportRow& V)
{
	W.StringIfSet(TEXT("type"), V.Type);
	if (V.HasLine) W.Int64(TEXT("line"), V.Line);
	if (V.HasRef) W.Object(TEXT("ref"), V.Ref);
	W.StringIfSet(TEXT("playerId"), V.PlayerId);
	W.StringIfSet(TEXT("displayName"), V.DisplayName);
	W.StringIfSet(TEXT("store"), V.Store);
	if (!V.DataJson.IsEmpty()) W.RawJson(TEXT("data"), V.DataJson);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvDataImportRequest& V)
{
	W.Bool(TEXT("dryRun"), V.DryRun);
	W.BoolIf(TEXT("createMissingPlayers"), V.HasCreateMissingPlayers, V.CreateMissingPlayers);
	W.BoolIf(TEXT("overwrite"), V.HasOverwrite, V.Overwrite);
	W.BoolIf(TEXT("metaAgreement"), V.HasMetaAgreement, V.MetaAgreement);
	W.ObjectArrayIfSet(TEXT("rows"), V.Rows);
}
#endif
