// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "SvServerJson.h"
#include "SvStudioDataTypes.h"

// The player-data models from and to the API's JSON (see SvServerJson.h for the rules). Global overloads: the
// SvServerJson templates find them by argument-dependent lookup. Values are kept as exact JSON text; a store reads as
// an array of entries that name their key (case-sensitive), never a TMap.

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvResolvedPlayer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvResolvePlayersAnswer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioDataEntry& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioPlayerStores& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioPlayerDataAnswer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioDataOpResult& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioDataOpResults& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayersDataAnswer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerWriteResult& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayersWriteAnswer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioGameStores& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioGameDataAnswer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvDataImportResult& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvDataImportReport& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvErasedPlayer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvErasedPlayersPage& Out);

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStudioPlayerRef& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStudioDataOp& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvStudioGameDataOp& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayersDataRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerWrite& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayersWriteRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvDataImportRow& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvDataImportRequest& V);
