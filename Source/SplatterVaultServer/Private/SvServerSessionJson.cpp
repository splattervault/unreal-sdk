// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerSessionJson.h"

using SvServerJson::FObjectReader;
using SvServerJson::FObjectWriter;

namespace
{
	/** { templateId: { fieldKey: "value" } }; left out when empty. */
	void WriteConfigFiles(FObjectWriter& W, const TMap<FString, FSvConfigFileValues>& Files)
	{
		if (Files.Num() == 0) return;
		W.BeginObject(TEXT("configFileOverrides"));
		for (const TPair<FString, FSvConfigFileValues>& F : Files) W.StringMap(*F.Key, F.Value.Values);
		W.EndObject();
	}
}

// ─── Reads ──────────────────────────────────────────────────────────────────────────────────────────────────────────────

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvSessionConnectionPort& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("id"), Out.Id);
	O.String(TEXT("label"), Out.Label);
	O.Int32(TEXT("port"), Out.Port);
	O.String(TEXT("protocol"), Out.Protocol);
	O.String(TEXT("url"), Out.Url);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvSessionConnectionInstructions& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("summary"), Out.Summary);
	O.StringArray(TEXT("steps"), Out.Steps);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvSessionConnection& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("host"), Out.Host);
	O.Int32(TEXT("primaryPort"), Out.HasPrimaryPort, Out.PrimaryPort);
	O.Array(TEXT("ports"), Out.Ports);
	O.String(TEXT("password"), Out.Password);
	O.String(TEXT("version"), Out.Version);
	O.String(TEXT("platform"), Out.Platform);
	O.String(TEXT("connectionMode"), Out.ConnectionMode);
	O.String(TEXT("launchUrl"), Out.LaunchUrl);
	O.Bool(TEXT("showHost"), Out.ShowHost);
	O.Bool(TEXT("showPassword"), Out.ShowPassword);
	O.String(TEXT("code"), Out.Code);
	O.String(TEXT("serverName"), Out.ServerName);
	O.Object(TEXT("instructions"), Out.HasInstructions, Out.Instructions);
	O.String(TEXT("url"), Out.Url);
	O.String(TEXT("tlsExpiresAt"), Out.TlsExpiresAt);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvServerSizeInfo& Out)
{
	FObjectReader O(R, Node);
	O.Int64(TEXT("id"), Out.Id);
	O.String(TEXT("friendlyName"), Out.FriendlyName);
	O.Double(TEXT("creditsPerMinute"), Out.CreditsPerMinute);
	O.Double(TEXT("listCreditsPerMinute"), Out.HasListCreditsPerMinute, Out.ListCreditsPerMinute);
	O.Double(TEXT("discountPercent"), Out.HasDiscountPercent, Out.DiscountPercent);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvServerSession& Out)
{
	FObjectReader O(R, Node);
	O.Int64(TEXT("id"), Out.Id);
	O.String(TEXT("code"), Out.Code);
	O.String(TEXT("serverName"), Out.ServerName);
	O.String(TEXT("hostname"), Out.Hostname);
	O.String(TEXT("friendlyName"), Out.FriendlyName);
	O.String(TEXT("status"), Out.Status);
	O.String(TEXT("gameType"), Out.GameType);
	O.String(TEXT("region"), Out.Region);
	O.String(TEXT("requestedArea"), Out.RequestedArea);
	O.String(TEXT("mode"), Out.Mode);
	O.String(TEXT("scheduledStartTime"), Out.ScheduledStartTime);
	O.String(TEXT("scheduledEndTime"), Out.ScheduledEndTime);
	O.String(TEXT("serverStart"), Out.ServerStart);
	O.String(TEXT("serverStoppedAt"), Out.ServerStoppedAt);
	O.String(TEXT("slaveIp"), Out.SlaveIp);
	O.Int32(TEXT("slavePort"), Out.HasSlavePort, Out.SlavePort);
	O.Object(TEXT("connection"), Out.HasConnection, Out.Connection);
	O.Int64(TEXT("createdById"), Out.HasCreatedById, Out.CreatedById);
	O.String(TEXT("serverType"), Out.ServerType);
	O.Int64(TEXT("serverSizeId"), Out.HasServerSizeId, Out.ServerSizeId);
	O.Int64(TEXT("buildId"), Out.HasBuildId, Out.BuildId);
	O.Int64(TEXT("volumeId"), Out.HasVolumeId, Out.VolumeId);
	O.Bool(TEXT("creditsDeducted"), Out.CreditsDeducted);
	O.Int64(TEXT("organizationId"), Out.HasOrganizationId, Out.OrganizationId);
	O.String(TEXT("stopReason"), Out.StopReason);
	O.RawJson(TEXT("stopReasonDetails"), Out.StopReasonDetailsJson);
	O.Int32(TEXT("idleTimeoutMinutes"), Out.HasIdleTimeoutMinutes, Out.IdleTimeoutMinutes);
	O.String(TEXT("idleSince"), Out.IdleSince);
	O.String(TEXT("lastPeerSampleAt"), Out.LastPeerSampleAt);
	O.String(TEXT("idleMonitorState"), Out.IdleMonitorState);
	O.Bool(TEXT("ready"), Out.HasReady, Out.Ready);
	O.String(TEXT("readyAt"), Out.ReadyAt);
	O.String(TEXT("readyDeadlineAt"), Out.ReadyDeadlineAt);
	O.Object(TEXT("serverSize"), Out.HasServerSize, Out.ServerSize);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvStopSessionResult& Out)
{
	FObjectReader O(R, Node);
	O.Object(TEXT("session"), Out.Session);
	O.Double(TEXT("totalHours"), Out.TotalHours);
	O.Double(TEXT("totalCost"), Out.TotalCost);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvCancelScheduleResult& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("message"), Out.Message);
	O.Object(TEXT("session"), Out.Session);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvDeleteSessionResult& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("message"), Out.Message);
	O.Object(TEXT("session"), Out.Session);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvLaunchArgumentOption& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("label"), Out.Label);
	O.String(TEXT("value"), Out.Value);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvLaunchArgument& Out)
{
	FObjectReader O(R, Node);
	O.String(TEXT("flag"), Out.Flag);
	O.String(TEXT("value"), Out.Value);
	O.String(TEXT("type"), Out.Type);
	O.Bool(TEXT("userConfigurable"), Out.UserConfigurable);
	O.String(TEXT("label"), Out.Label);
	O.String(TEXT("description"), Out.Description);
	O.Bool(TEXT("required"), Out.Required);
	O.Array(TEXT("options"), Out.Options);
	O.Double(TEXT("min"), Out.HasMin, Out.Min);
	O.Double(TEXT("max"), Out.HasMax, Out.Max);
	O.String(TEXT("trueValue"), Out.TrueValue);
	O.String(TEXT("falseValue"), Out.FalseValue);
	O.String(TEXT("pattern"), Out.Pattern);
	O.String(TEXT("semantic"), Out.Semantic);
	O.Bool(TEXT("excludeWhenPublic"), Out.ExcludeWhenPublic);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvPoolClaimResult& Out)
{
	FObjectReader O(R, Node);
	O.Int64(TEXT("sessionId"), Out.SessionId);
	O.Int64(TEXT("serverInstanceId"), Out.ServerInstanceId);
	O.Object(TEXT("connection"), Out.HasConnection, Out.Connection);
	return O.Ok();
}

bool SvJsonRead(const FSvRawJson& R, int32 Node, FSvServerPool& Out)
{
	FObjectReader O(R, Node);
	O.Int64(TEXT("id"), Out.Id);
	O.String(TEXT("name"), Out.Name);
	O.String(TEXT("description"), Out.Description);
	O.Int64(TEXT("ownerUserId"), Out.HasOwnerUserId, Out.OwnerUserId);
	O.Int64(TEXT("ownerOrganizationId"), Out.HasOwnerOrganizationId, Out.OwnerOrganizationId);
	O.Int64(TEXT("gameTypeConfigId"), Out.GameTypeConfigId);
	O.String(TEXT("region"), Out.Region);
	O.Int64(TEXT("serverSizeId"), Out.HasServerSizeId, Out.ServerSizeId);
	O.String(TEXT("status"), Out.Status);
	O.String(TEXT("provisioningMode"), Out.ProvisioningMode);
	O.String(TEXT("sizingMode"), Out.SizingMode);
	O.Int32(TEXT("fixedCount"), Out.HasFixedCount, Out.FixedCount);
	O.Int32(TEXT("minInstances"), Out.HasMinInstances, Out.MinInstances);
	O.Int32(TEXT("maxInstances"), Out.HasMaxInstances, Out.MaxInstances);
	O.Bool(TEXT("autoClaim"), Out.AutoClaim);
	O.Bool(TEXT("shared"), Out.Shared);
	O.Bool(TEXT("warmStart"), Out.WarmStart);
	O.Int64(TEXT("buildId"), Out.HasBuildId, Out.BuildId);
	O.Double(TEXT("liveBurnPerMinute"), Out.HasLiveBurnPerMinute, Out.LiveBurnPerMinute);
	O.String(TEXT("createdAt"), Out.CreatedAt);
	O.String(TEXT("updatedAt"), Out.UpdatedAt);
	return O.Ok();
}

// ─── Writes ─────────────────────────────────────────────────────────────────────────────────────────────────────────────

void SvJsonWrite(FObjectWriter& W, const FSvCreateCreditSessionRequest& V)
{
	// The Node schema's order. Empty strings, unset Has... flags and empty lists are left out (Unity: null is not sent,
	// and serverName / mode / matchSize are not sent when empty).
	W.StringIfSet(TEXT("gameTypeConfigKey"), V.GameTypeConfigKey);
	W.StringIfSet(TEXT("region"), V.Region);
	W.StringIfSet(TEXT("friendlyName"), V.FriendlyName);
	W.StringIfSet(TEXT("serverName"), V.ServerName);
	W.StringIfSet(TEXT("mode"), V.Mode);
	W.RawMapIfSet(TEXT("environmentVariables"), V.EnvironmentVariablesJson);
	W.StringIfSet(TEXT("scheduledStartTime"), V.ScheduledStartTime);
	W.StringIfSet(TEXT("scheduledEndTime"), V.ScheduledEndTime);
	W.Int64If(TEXT("serverSizeId"), V.HasServerSizeId, V.ServerSizeId);
	W.Int64If(TEXT("organizationId"), V.HasOrganizationId, V.OrganizationId);
	W.Int64If(TEXT("buildId"), V.HasBuildId, V.BuildId);
	W.StringIfSet(TEXT("channel"), V.Channel);
	W.Int64If(TEXT("volumeId"), V.HasVolumeId, V.VolumeId);
	WriteConfigFiles(W, V.ConfigFileOverrides);
	W.Int64If(TEXT("presetId"), V.HasPresetId, V.PresetId);
	W.Int64If(TEXT("reservedIpId"), V.HasReservedIpId, V.ReservedIpId);
	W.BoolIf(TEXT("isLive"), V.HasIsLive, V.IsLive);
	W.BoolIf(TEXT("shareConnectionInfo"), V.HasShareConnectionInfo, V.ShareConnectionInfo);
	W.BoolIf(TEXT("autoDestroyOnProcessExit"), V.HasAutoDestroyOnProcessExit, V.AutoDestroyOnProcessExit);
	W.Int64If(TEXT("idleTimeoutMinutes"), V.HasIdleTimeoutMinutes, V.IdleTimeoutMinutes);
	W.StringArrayIfSet(TEXT("playerIps"), V.PlayerIps);
	W.StringIfSet(TEXT("matchSize"), V.MatchSize);
}

void SvJsonWrite(FObjectWriter& W, const FSvRescheduleSessionRequest& V)
{
	// Unity's ScheduleBody: only the times given; a cleared end time is sent as null (never left out).
	W.StringIfSet(TEXT("scheduledStartTime"), V.ScheduledStartTime);
	if (!V.ScheduledEndTime.IsEmpty()) W.String(TEXT("scheduledEndTime"), V.ScheduledEndTime);
	else if (V.ClearScheduledEndTime) W.Null(TEXT("scheduledEndTime"));
}

void SvJsonWrite(FObjectWriter& W, const FSvPoolClaimShareTargets& V)
{
	if (V.GroupIds.Num() > 0) W.Int64Array(TEXT("groupIds"), V.GroupIds);
	if (V.TeamIds.Num() > 0) W.Int64Array(TEXT("teamIds"), V.TeamIds);
	if (V.UserIds.Num() > 0) W.Int64Array(TEXT("userIds"), V.UserIds);
}

void SvJsonWrite(FObjectWriter& W, const FSvPoolClaimRequest& V)
{
	W.StringIfSet(TEXT("friendlyName"), V.FriendlyName);
	W.StringIfSet(TEXT("mode"), V.Mode);
	W.Int64If(TEXT("idleTimeoutMinutes"), V.HasIdleTimeoutMinutes, V.IdleTimeoutMinutes);
	W.StringIfSet(TEXT("scheduledEndTime"), V.ScheduledEndTime);
	W.Int64If(TEXT("presetId"), V.HasPresetId, V.PresetId);
	W.RawMapIfSet(TEXT("argOverrides"), V.ArgOverridesJson);
	WriteConfigFiles(W, V.ConfigFileOverrides);
	W.BoolIf(TEXT("autoDestroyOnProcessExit"), V.HasAutoDestroyOnProcessExit, V.AutoDestroyOnProcessExit);
	W.BoolIf(TEXT("isLive"), V.HasIsLive, V.IsLive);
	W.BoolIf(TEXT("shareConnectionInfo"), V.HasShareConnectionInfo, V.ShareConnectionInfo);
	W.StringIfSet(TEXT("streamUrl"), V.StreamUrl);
	if (!V.ShareTargets.IsEmpty()) W.Object(TEXT("shareTargets"), V.ShareTargets);
	W.Int64If(TEXT("organizationId"), V.HasOrganizationId, V.OrganizationId);
	W.Int64If(TEXT("ttlSeconds"), V.HasTtlSeconds, V.TtlSeconds);
}
#endif
