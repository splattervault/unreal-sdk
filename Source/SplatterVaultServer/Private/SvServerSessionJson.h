// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "SvServerJson.h"
#include "SvServerSessionTypes.h"

// The session, game and server-pool models from and to the API's JSON (see SvServerJson.h for the rules). Global
// overloads: the SvServerJson templates find them by argument-dependent lookup.

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvSessionConnectionPort& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvSessionConnectionInstructions& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvSessionConnection& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvServerSizeInfo& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvServerSession& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStopSessionResult& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvCancelScheduleResult& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvDeleteSessionResult& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvLaunchArgumentOption& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvLaunchArgument& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPoolClaimResult& Out);
bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvServerPool& Out);

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvCreateCreditSessionRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvRescheduleSessionRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPoolClaimRequest& V);
void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPoolClaimShareTargets& V);
