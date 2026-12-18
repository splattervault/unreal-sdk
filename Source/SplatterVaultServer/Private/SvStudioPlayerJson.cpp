// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvStudioPlayerJson.h"

#include "SvServerSessionJson.h"

using SvServerJson::FObjectReader;

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStudioSignedInPlayer& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("id"), Out.Id);
	O.String(TEXT("displayName"), Out.DisplayName);
	O.String(TEXT("createdAt"), Out.CreatedAt);
	O.Bool(TEXT("newPlayer"), Out.NewPlayer);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerIdentity& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("provider"), Out.Provider);
	O.String(TEXT("linkedAt"), Out.LinkedAt);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerSignIn& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("token"), Out.Token);
	O.String(TEXT("expiresAt"), Out.ExpiresAt);
	O.Object(TEXT("player"), Out.Player);
	O.Array(TEXT("identities"), Out.Identities);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvImportCounts& Out)
{
	FObjectReader O(R, Node);
	O.Int32(TEXT("rows"), Out.Rows);
	O.Int32(TEXT("created"), Out.Created);
	O.Int32(TEXT("updated"), Out.Updated);
	O.Int32(TEXT("unchanged"), Out.Unchanged);
	O.Int32(TEXT("conflict"), Out.Conflict);
	O.Int32(TEXT("invalid"), Out.Invalid);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerImportResult& Out)
{
	FObjectReader O(R, Node);
	O.Int32(TEXT("line"), Out.Line);
	O.String(TEXT("status"), Out.Status);
	O.String(TEXT("playerId"), Out.PlayerId);
	O.String(TEXT("ref"), Out.Ref);
	O.String(TEXT("message"), Out.Message);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerImportReport& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("importId"), Out.ImportId);
	O.Bool(TEXT("dryRun"), Out.DryRun);
	O.Object(TEXT("counts"), Out.Counts);
	O.Array(TEXT("results"), Out.Results);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerConnectStart& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("authorizeUrl"), Out.AuthorizeUrl);
	O.Int32(TEXT("expiresIn"), Out.ExpiresIn);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerSpending& Out)
{
	FObjectReader O(R, Node);
	O.Bool(TEXT("enabled"), Out.Enabled);
	O.Double(TEXT("monthlyLimit"), Out.HasMonthlyLimit, Out.MonthlyLimit);
	O.Double(TEXT("spentThisMonth"), Out.SpentThisMonth);
	O.Double(TEXT("remaining"), Out.Remaining);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerConnection& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("playerId"), Out.PlayerId);
	O.Bool(TEXT("connected"), Out.Connected);
	O.Object(TEXT("spending"), Out.Spending);
	O.Bool(TEXT("canStart"), Out.CanStart);
	O.String(TEXT("buyUrl"), Out.BuyUrl);
	O.Bool(TEXT("needsCredits"), Out.NeedsCredits);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStartedPlayerServer& Out)
{
	FObjectReader O(R, Node);
	O.Int64(TEXT("id"), Out.Id);
	O.String(TEXT("code"), Out.Code);
	O.String(TEXT("status"), Out.Status);
	O.String(TEXT("friendlyName"), Out.FriendlyName);
	O.Object(TEXT("connection"), Out.HasConnection, Out.Connection);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPlayerServerSummary& Out)
{
	FObjectReader O(R, Node);
	O.Int64(TEXT("id"), Out.Id);
	O.String(TEXT("code"), Out.Code);
	O.String(TEXT("status"), Out.Status);
	O.String(TEXT("friendlyName"), Out.FriendlyName);
	O.String(TEXT("createdAt"), Out.CreatedAt);
	O.String(TEXT("stoppedAt"), Out.StoppedAt);
	O.String(TEXT("stopReason"), Out.StopReason);
	O.Object(TEXT("connection"), Out.HasConnection, Out.Connection);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStopPlayerServerResult& Out)
{
	FObjectReader O(R, Node);
	O.Int64(TEXT("id"), Out.Id);
	O.String(TEXT("status"), Out.Status);
	return O.Ok();
}

// ─── Request bodies: the order of the Unity models' fields ──────────────────────────────────────────────────────────

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvSignInRequest& V)
{
	W.Int64If(TEXT("gameId"), V.HasGameId, V.GameId);
	W.StringIfSet(TEXT("gameKey"), V.GameKey);
	W.StringIfSet(TEXT("externalId"), V.ExternalId);
	W.StringIfSet(TEXT("displayName"), V.DisplayName);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerImportProviderApps& V)
{
	W.StringIfSet(TEXT("xsolla"), V.Xsolla);
	W.StringIfSet(TEXT("playfab"), V.Playfab);
	W.StringIfSet(TEXT("supabase"), V.Supabase);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerImportIdentity& V)
{
	W.StringIfSet(TEXT("provider"), V.Provider);
	W.StringIfSet(TEXT("providerId"), V.ProviderId);
	W.StringIfSet(TEXT("providerApp"), V.ProviderApp);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerImportRow& V)
{
	W.ObjectArrayIfSet(TEXT("identities"), V.Identities);
	W.StringIfSet(TEXT("email"), V.Email);
	W.BoolIf(TEXT("emailVerified"), V.HasEmailVerified, V.EmailVerified);
	W.StringIfSet(TEXT("passwordHash"), V.PasswordHash);
	W.StringIfSet(TEXT("displayName"), V.DisplayName);
	W.StringIfSet(TEXT("ref"), V.Ref);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerImportRequest& V)
{
	W.Int64If(TEXT("gameId"), V.HasGameId, V.GameId);
	W.StringIfSet(TEXT("gameKey"), V.GameKey);
	W.Bool(TEXT("dryRun"), V.DryRun);
	W.BoolIf(TEXT("createMissingPlayers"), V.HasCreateMissingPlayers, V.CreateMissingPlayers);
	if (V.HasProviderApps) W.Object(TEXT("providerApps"), V.ProviderApps);
	W.StringIfSet(TEXT("jobId"), V.JobId);
	W.Int64If(TEXT("batch"), V.HasBatch, V.Batch);
	W.BoolIf(TEXT("metaAgreement"), V.HasMetaAgreement, V.MetaAgreement);
	W.ObjectArrayIfSet(TEXT("rows"), V.Rows);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerConnectStartRequest& V)
{
	W.Int64(TEXT("gameId"), V.GameId);
	W.String(TEXT("playerId"), V.PlayerId);
	W.String(TEXT("playerDisplayName"), V.PlayerDisplayName);
	W.String(TEXT("redirectUri"), V.RedirectUri);
	W.String(TEXT("state"), V.State);
	W.Int64If(TEXT("suggestedMonthlyLimit"), V.HasSuggestedMonthlyLimit, V.SuggestedMonthlyLimit);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerConnectExchangeRequest& V)
{
	W.String(TEXT("code"), V.Code);
	W.String(TEXT("redirectUri"), V.RedirectUri);
}

void SvJsonWrite(SvServerJson::FObjectWriter& W, const FSvPlayerServerStartRequest& V)
{
	W.Int64(TEXT("gameId"), V.GameId);
	W.Int64(TEXT("serverSizeId"), V.ServerSizeId);
	W.StringIfSet(TEXT("requestedArea"), V.RequestedArea);
	W.StringIfSet(TEXT("friendlyName"), V.FriendlyName);
	if (V.LaunchArgs.Num() > 0) W.StringMap(TEXT("launchArgs"), V.LaunchArgs);
	W.Int64If(TEXT("idleTimeoutMinutes"), V.HasIdleTimeoutMinutes, V.IdleTimeoutMinutes);
}
#endif
