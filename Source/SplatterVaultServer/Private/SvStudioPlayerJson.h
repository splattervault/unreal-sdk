// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "SvServerJson.h"
#include "SvStudioPlayerTypes.h"

// The player models from and to the API's JSON (see SvServerJson.h for the rules). Global overloads: the SvServerJson
// templates find them by argument-dependent lookup.

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioSignedInPlayer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerIdentity& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerSignIn& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvImportCounts& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerImportResult& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerImportReport& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerConnectStart& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerSpending& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerConnection& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStartedPlayerServer& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerServerSummary& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStopPlayerServerResult& Out);

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvSignInRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerImportProviderApps& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerImportIdentity& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerImportRow& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerImportRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerConnectStartRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerConnectExchangeRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerServerStartRequest& V);
