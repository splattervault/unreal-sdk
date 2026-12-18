// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

// See SvServerSessionTypes.h: the module header stops a build below UE 5.5 with a clear #error, and UHT still makes
// this header's .gen.cpp on 5.3 / 5.4, so the #error is only pulled in where the module is supported.
#if SV_SERVER_ENGINE_SUPPORTED
#include "SplatterVaultServerModule.h"
#endif

#include "CoreMinimal.h"
#include "SvTypes.h"
#include "SvStudioPlayerTypes.h"
#include "SvStudioDataTypes.generated.h"

/**
 * Models of the keyed client's player-data calls (FSplatterVaultServerClient::PlayerData()): each player's stores
 * ("player", "readonly", "internal") and the game's own data ("public", "internal"), with versions for safe concurrent
 * changes. Field for field with the Unity SDK's StudioDataModels.cs (preview.9). Field names are the API's JSON names in
 * PascalCase; ids, versions and sizes are int64.
 *
 * VALUES are arbitrary JSON, kept as JSON text (a field named ...Json): they are sent and read back exactly as the text
 * says, including whole numbers above 2^53 inside a value. A value the API leaves out or sends as null (a read with
 * KeysOnly) is empty text.
 *
 * KEYS: the stores are arrays of entries that name their Key, not maps: a key is case-sensitive ("Score" and "score" are
 * two keys), and Unreal's FString-keyed TMap treats them as one.
 *
 * A number or bool the API may leave out or send as null has a Has... flag. In a request an unset Has... flag and an empty
 * string are left out of the body.
 */

/** A player named by an id another system knows them by, or by their SplatterVault player id (PlayerId). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioPlayerRef
{
	GENERATED_BODY()

	/** The player's SplatterVault id. When set it is sent as the bare id and the fields below are ignored. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString PlayerId;

	/** "xsolla", "playfab", "supabase", "steam", "meta" or "studio". */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString Provider;

	/** The player's id in that system (at most 256 characters). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString ProviderId;

	/** The app of that system: Xsolla Login project id, PlayFab title id, Supabase project ref (at most 128 characters). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString ProviderApp;

	/** A ref by SplatterVault player id. */
	static FSvStudioPlayerRef ById(const FString& InPlayerId)
	{
		FSvStudioPlayerRef R;
		R.PlayerId = InPlayerId;
		return R;
	}
};

/** One ref of a resolve answer. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvResolvedPlayer
{
	GENERATED_BODY()

	/** The ref's place in the refs sent. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	int32 Index = 0;

	/** The player's SplatterVault id, or empty when no live player of this game holds the ref. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString Id;
};

/** The answer of PlayerData().Resolve. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvResolvePlayersAnswer
{
	GENERATED_BODY()

	/** One entry per ref, in the order sent. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvResolvedPlayer> Players;
};

/** One key of a player's or the game's data. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioDataEntry
{
	GENERATED_BODY()

	/** The key (case-sensitive). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString Key;

	/** The value as JSON text; empty when only keys were asked for (KeysOnly). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString ValueJson;

	/** The key's version: goes up on every change of the key, never back. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	int64 Version = 0;

	/** The value's size in bytes. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	int64 SizeBytes = 0;

	/** When it last changed (ISO 8601), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString UpdatedAt;

	/** Who wrote it last: "player", "studio", "console" or "import". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString UpdatedBy;
};

/** One player's stores in a game: the entries of each store. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioPlayerStores
{
	GENERATED_BODY()

	/** In a GetMany answer: the player these stores belong to. Empty in a Get answer. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString PlayerId;

	/** The "player" store (the player can read and change it). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvStudioDataEntry> Player;

	/** The "readonly" store (the player reads it, only your backend changes it). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvStudioDataEntry> Readonly;

	/** The "internal" store (never shown to the player). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvStudioDataEntry> Internal;
};

/** The answer of PlayerData().Get. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioPlayerDataAnswer
{
	GENERATED_BODY()

	/** The stores asked for. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FSvStudioPlayerStores Data;
};

/**
 * One change of a player's data (PlayerData().Update, WriteMany). Make one with Set, Delete or Inc. Own type, not the
 * player module's FSvDataOps: the studio op names its store, the limits differ (100 per player, not 25) and a Blueprint
 * struct is needed for a request body.
 */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioDataOp
{
	GENERATED_BODY()

	/** "set", "delete" or "inc". */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString Op;

	/** "player", "readonly" or "internal". */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString Store;

	/** Letters, digits, _ . : - (first: a letter, digit or _), at most 128; never starting with "sv". */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString Key;

	/** set: the value as JSON text (any JSON but null, at most 32 KiB), sent exactly as given. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString ValueJson;

	/** inc: By is set. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasBy = false;

	/** inc: a whole number to add (negative to take away). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	int64 By = 0;

	/** inc: add to the number at this field of an object value. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString Field;

	/** inc: Min is set. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasMin = false;

	/** inc: the counter may not go below it. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	int64 Min = 0;

	/** inc: Max is set. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasMax = false;

	/** inc: the counter may not go above it. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	int64 Max = 0;

	/** IfVersion is set (0 is a version: only while the key does not exist). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasIfVersion = false;

	/** Change only while the key is at this version. The SDK sends a write again only when every op has one. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	int64 IfVersion = 0;

	/** A set op: ValueJson is JSON text. */
	static FSvStudioDataOp Set(const FString& InStore, const FString& InKey, const FString& InValueJson)
	{
		FSvStudioDataOp O;
		O.Op = TEXT("set");
		O.Store = InStore;
		O.Key = InKey;
		O.ValueJson = InValueJson;
		return O;
	}

	/** A delete op. */
	static FSvStudioDataOp Delete(const FString& InStore, const FString& InKey)
	{
		FSvStudioDataOp O;
		O.Op = TEXT("delete");
		O.Store = InStore;
		O.Key = InKey;
		return O;
	}

	/** An inc op: adds InBy (a missing key starts at 0). */
	static FSvStudioDataOp Inc(const FString& InStore, const FString& InKey, int64 InBy)
	{
		FSvStudioDataOp O;
		O.Op = TEXT("inc");
		O.Store = InStore;
		O.Key = InKey;
		O.HasBy = true;
		O.By = InBy;
		return O;
	}

	/** This op only while the key is at InVersion. */
	FSvStudioDataOp& WithIfVersion(int64 InVersion)
	{
		HasIfVersion = true;
		IfVersion = InVersion;
		return *this;
	}
};

/** One change of the game's own data (PlayerData().UpdateGameData). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioGameDataOp
{
	GENERATED_BODY()

	/** "set" or "delete". */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString Op;

	/** "public" or "internal". */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString Store;

	/** The key (as for FSvStudioDataOp::Key). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString Key;

	/** set: the value as JSON text (any JSON but null, at most 256 KiB), sent exactly as given. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString ValueJson;

	/** IfVersion is set (0 is a version: only while the key does not exist). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasIfVersion = false;

	/** Change only while the key is at this version. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	int64 IfVersion = 0;

	static FSvStudioGameDataOp Set(const FString& InStore, const FString& InKey, const FString& InValueJson)
	{
		FSvStudioGameDataOp O;
		O.Op = TEXT("set");
		O.Store = InStore;
		O.Key = InKey;
		O.ValueJson = InValueJson;
		return O;
	}

	static FSvStudioGameDataOp Delete(const FString& InStore, const FString& InKey)
	{
		FSvStudioGameDataOp O;
		O.Op = TEXT("delete");
		O.Store = InStore;
		O.Key = InKey;
		return O;
	}

	FSvStudioGameDataOp& WithIfVersion(int64 InVersion)
	{
		HasIfVersion = true;
		IfVersion = InVersion;
		return *this;
	}
};

/** The result of one op. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioDataOpResult
{
	GENERATED_BODY()

	/** The op's store. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString Store;

	/** The op's key. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString Key;

	/** Version is set; false once the key is deleted (the API answers null). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	bool HasVersion = false;

	/** The key's version after the op. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	int64 Version = 0;

	/** inc only: the stored value after it, as JSON text. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString ValueJson;
};

/** The answer of Update and UpdateGameData: one result per op, in order. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioDataOpResults
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvStudioDataOpResult> Results;
};

/**
 * What to read of a player's or a game's data. A non-empty Stores or Keys list filters, whether or not its Has flag is
 * set (a caller who fills Keys and forgets HasKeys still gets the filtered read). A Has flag set with an empty list is
 * refused (invalid_argument, nothing sent), as Node and Unity refuse it, because an empty filter would read everything
 * (including "internal"). Flag unset and list empty: no filter, every one is read.
 */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioDataReadQuery
{
	GENERATED_BODY()

	/** Stores is a filter. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasStores = false;

	/** Which stores (player data: "player", "readonly", "internal"; game data: "public", "internal"). Non-empty filters; with HasStores it must not be empty. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	TArray<FString> Stores;

	/** Keys is a filter. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasKeys = false;

	/** Which keys, at most 100. Non-empty filters; with HasKeys it must not be empty. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	TArray<FString> Keys;

	/** KeysOnly is set. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasKeysOnly = false;

	/** True: versions and times without the values. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool KeysOnly = false;
};

/** The request of PlayerData().GetMany: several players' data (at most 100 players and 50 keys). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayersDataRequest
{
	GENERATED_BODY()

	/** The players' SplatterVault ids, 1 to 100. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	TArray<FString> Players;

	/** Set with an empty Stores is refused; a non-empty Stores filters with or without this. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasStores = false;

	/** Which stores. Non-empty filters; with HasStores it must not be empty. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	TArray<FString> Stores;

	/** Set with an empty Keys is refused; a non-empty Keys filters with or without this. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasKeys = false;

	/** Which keys, at most 50. Non-empty filters; with HasKeys it must not be empty. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	TArray<FString> Keys;
};

/** The answer of GetMany. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayersDataAnswer
{
	GENERATED_BODY()

	/** One entry per player found (each names its PlayerId). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvStudioPlayerStores> Players;

	/** Ids of no live player. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	TArray<FString> NotFound;
};

/** One player's ops of a write-many request. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerWrite
{
	GENERATED_BODY()

	/** The player's SplatterVault id. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString Player;

	/** 1 to 100 ops. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvStudioDataOp> Ops;
};

/** The request of PlayerData().WriteMany: all or nothing across every player; at most 100 players and 1,000 ops in all. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayersWriteRequest
{
	GENERATED_BODY()

	/** The writes, 1 to 100. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvPlayerWrite> Writes;
};

/** One player's results in a write-many answer. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayerWriteResult
{
	GENERATED_BODY()

	/** The player's id. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString Player;

	/** One result per op, in order. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvStudioDataOpResult> Results;
};

/** The answer of WriteMany. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvPlayersWriteAnswer
{
	GENERATED_BODY()

	/** One entry per player written. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvPlayerWriteResult> Results;
};

/** The game's stores: the entries of each. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioGameStores
{
	GENERATED_BODY()

	/** The "public" store (every player reads it). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvStudioDataEntry> Public;

	/** The "internal" store (only your backend). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvStudioDataEntry> Internal;
};

/** The answer of PlayerData().GetGameData. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvStudioGameDataAnswer
{
	GENERATED_BODY()

	/** The stores asked for. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FSvStudioGameStores Data;
};

/** One row of an import: type "player" (Ref or PlayerId, and DataJson by store) or "gameData" (Store and DataJson). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvDataImportRow
{
	GENERATED_BODY()

	/** "player" or "gameData". */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString Type;

	/** Line is set. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasLine = false;

	/** Your line number, answered back (default: the row's place). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	int32 Line = 0;

	/** Ref is set. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasRef = false;

	/** player rows: the player by another system's id (exactly one of this or PlayerId). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FSvStudioPlayerRef Ref;

	/** player rows: the SplatterVault player id. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString PlayerId;

	/** player rows: for a player the import creates. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString DisplayName;

	/** gameData rows: "public" or "internal". */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString Store;

	/** player rows: JSON object of store name to key/value object; gameData rows: a key/value object. Sent exactly as given. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString DataJson;
};

/** The request of PlayerData().Import: 1 to 1,000 rows (at most 8 MiB). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvDataImportRequest
{
	GENERATED_BODY()

	/** True: check and report, change nothing. Always sent. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool DryRun = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasCreateMissingPlayers = false;

	/** Create a player for a ref nobody holds yet (default false). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool CreateMissingPlayers = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasOverwrite = false;

	/** Replace keys that hold a different value (default false: reported as conflict). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool Overwrite = false;

	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasMetaAgreement = false;

	/** Required true when a row names a Meta id. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool MetaAgreement = false;

	/** The rows. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvDataImportRow> Rows;
};

/** The outcome of one row of a data import. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvDataImportResult
{
	GENERATED_BODY()

	/** The row's line. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	int32 Line = 0;

	/** "created", "updated", "unchanged", "conflict" or "invalid". */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString Status;

	/** The player's id, when the row names one. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString PlayerId;

	/** Why a row was not applied. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString Message;
};

/** The answer of PlayerData().Import. Counts are FSvImportCounts, as for a player import. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvDataImportReport
{
	GENERATED_BODY()

	/** The import's id. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString ImportId;

	/** Whether nothing was written. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	bool DryRun = false;

	/** How many rows had each outcome. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FSvImportCounts Counts;

	/** One entry per row. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvDataImportResult> Results;
};

/** Where to start reading erased players (ListErasedPlayers, ErasedPlayerPages). */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvErasedPlayersQuery
{
	GENERATED_BODY()

	/** The Next of the previous page (store it after each page). Takes precedence over Since. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString Cursor;

	/** For the very first call only: erases after this time (ISO 8601 text, sent as given). Give this or SinceTime. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FString Since;

	/** SinceTime is set. */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	bool HasSinceTime = false;

	/** The same as Since, as a time (UTC; sent as ISO 8601 with milliseconds). */
	UPROPERTY(BlueprintReadWrite, Category = "SplatterVault|Server|PlayerData")
	FDateTime SinceTime;
};

/** One erased player. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvErasedPlayer
{
	GENERATED_BODY()

	/** The player's SplatterVault id. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString Id;

	/** When they were erased (ISO 8601). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString ErasedAt;
};

/** One page (oldest first, 500 at most) of erased players. */
USTRUCT(BlueprintType)
struct SPLATTERVAULTSERVER_API FSvErasedPlayersPage
{
	GENERATED_BODY()

	/** The erased players. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	TArray<FSvErasedPlayer> Players;

	/** ALWAYS set: store it and pass it back as the cursor. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString Next;

	/** Every erase before this time is final (pass it as Since if you keep a time instead of the cursor). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	FString Until;

	/** The page was full: call again now. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server|PlayerData")
	bool More = false;
};
