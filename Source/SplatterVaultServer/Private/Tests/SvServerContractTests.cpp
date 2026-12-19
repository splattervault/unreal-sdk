// Copyright (c) SplatterVault. Licensed under the MIT License.

// The operation table against the Node SDK's table (a literal copy here) and against the Studio API description.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerOperations.h"
#include "Tests/SvServerTestSupport.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	struct FExpectedRow
	{
		const TCHAR* Id;
		const TCHAR* Method;
		const TCHAR* Path;
		ESvServerRetry Retry;
		double TimeoutSeconds;
	};

	// Copied from the Node SDK's src/operations.ts (v0.8.0 plus sessions.deletePending, unreleased). SLOW = 60 s,
	// IMPORT = 120 s, no timeout = 0.
	const FExpectedRow GNodeRows[] = {
		{TEXT("sessions.createCredit"), TEXT("POST"), TEXT("/credits/sessions"), ESvServerRetry::Never, 60.0},
		{TEXT("sessions.listCredit"), TEXT("GET"), TEXT("/credits/sessions"), ESvServerRetry::Safe, 0.0},
		{TEXT("sessions.stopCredit"), TEXT("POST"), TEXT("/credits/sessions/{sessionId}/stop"), ESvServerRetry::Never, 60.0},
		{TEXT("sessions.renameCredit"), TEXT("PUT"), TEXT("/credits/sessions/{sessionId}/friendly-name"), ESvServerRetry::Never, 0.0},
		{TEXT("sessions.rescheduleCredit"), TEXT("PUT"), TEXT("/credits/sessions/{sessionId}/schedule"), ESvServerRetry::Never, 0.0},
		{TEXT("sessions.cancelScheduledCredit"), TEXT("POST"), TEXT("/credits/sessions/{sessionId}/cancel-schedule"), ESvServerRetry::Never, 0.0},
		{TEXT("sessions.createSubscription"), TEXT("POST"), TEXT("/subscriptions/sessions"), ESvServerRetry::Never, 60.0},
		{TEXT("sessions.listSubscription"), TEXT("GET"), TEXT("/subscriptions/sessions"), ESvServerRetry::Safe, 0.0},
		{TEXT("sessions.stopSubscription"), TEXT("POST"), TEXT("/subscriptions/sessions/{sessionId}/stop"), ESvServerRetry::Never, 60.0},
		{TEXT("sessions.renameSubscription"), TEXT("PUT"), TEXT("/subscriptions/sessions/{sessionId}/friendly-name"), ESvServerRetry::Never, 0.0},
		{TEXT("sessions.rescheduleSubscription"), TEXT("PUT"), TEXT("/subscriptions/sessions/{sessionId}/schedule"), ESvServerRetry::Never, 0.0},
		{TEXT("sessions.cancelScheduledSubscription"), TEXT("POST"), TEXT("/subscriptions/sessions/{sessionId}/cancel-schedule"), ESvServerRetry::Never, 0.0},
		{TEXT("sessions.deletePending"), TEXT("DELETE"), TEXT("/subscriptions/sessions/{sessionId}"), ESvServerRetry::Never, 60.0},
		{TEXT("sessions.listMine"), TEXT("GET"), TEXT("/game-sessions/my-sessions"), ESvServerRetry::Safe, 0.0},
		{TEXT("sessions.get"), TEXT("GET"), TEXT("/game-sessions/{id}"), ESvServerRetry::Safe, 0.0},
		{TEXT("games.getConfigurableArgs"), TEXT("GET"), TEXT("/game-types/{id}/configurable-args"), ESvServerRetry::Safe, 0.0},
		{TEXT("serverPools.claim"), TEXT("POST"), TEXT("/server-pools/{id}/claim"), ESvServerRetry::Never, 60.0},
		{TEXT("serverPools.list"), TEXT("GET"), TEXT("/server-pools"), ESvServerRetry::Safe, 0.0},
		{TEXT("regions.nearest"), TEXT("POST"), TEXT("/regions/nearest"), ESvServerRetry::Safe, 0.0},
		{TEXT("regions.playerAreas"), TEXT("POST"), TEXT("/regions/player-areas"), ESvServerRetry::Safe, 0.0},
		{TEXT("regions.readyTimes"), TEXT("GET"), TEXT("/regions/ready-times"), ESvServerRetry::Safe, 0.0},
		{TEXT("regions.areas"), TEXT("GET"), TEXT("/regions/areas"), ESvServerRetry::Safe, 0.0},
		{TEXT("billing.getCredits"), TEXT("GET"), TEXT("/credits"), ESvServerRetry::Safe, 0.0},
		{TEXT("billing.getCreditStats"), TEXT("GET"), TEXT("/credits/stats"), ESvServerRetry::Safe, 0.0},
		{TEXT("billing.getKeyOrgCredits"), TEXT("GET"), TEXT("/org/credits"), ESvServerRetry::Safe, 0.0},
		{TEXT("billing.getKeyOrgSubscriptions"), TEXT("GET"), TEXT("/org/subscription"), ESvServerRetry::Safe, 0.0},
		{TEXT("billing.getOrgCredits"), TEXT("GET"), TEXT("/organizations/{orgId}/credits"), ESvServerRetry::Safe, 0.0},
		{TEXT("billing.getOrgSubscription"), TEXT("GET"), TEXT("/organizations/{orgId}/subscription"), ESvServerRetry::Safe, 0.0},
		{TEXT("billing.getSubscriptions"), TEXT("GET"), TEXT("/subscriptions"), ESvServerRetry::Safe, 0.0},
		{TEXT("billing.getUsage"), TEXT("GET"), TEXT("/subscriptions/usage"), ESvServerRetry::Safe, 0.0},
		{TEXT("playerAuth.studio.signIn"), TEXT("POST"), TEXT("/player-auth/studio"), ESvServerRetry::Never, 0.0},
		{TEXT("playerAuth.studio.importPlayers"), TEXT("POST"), TEXT("/player-auth/studio/import"), ESvServerRetry::Safe, 120.0},
		{TEXT("playerAuth.studio.erasePlayer"), TEXT("DELETE"), TEXT("/player-auth/studio/players/{playerId}"), ESvServerRetry::Never, 0.0},
		{TEXT("playerServers.connect.start"), TEXT("POST"), TEXT("/studio/player-connect"), ESvServerRetry::Never, 0.0},
		{TEXT("playerServers.connect.exchange"), TEXT("POST"), TEXT("/studio/player-connect/exchange"), ESvServerRetry::Never, 0.0},
		{TEXT("playerServers.connection"), TEXT("GET"), TEXT("/studio/players/{playerId}/connection"), ESvServerRetry::Safe, 0.0},
		{TEXT("playerServers.start"), TEXT("POST"), TEXT("/studio/players/{playerId}/servers"), ESvServerRetry::Never, 60.0},
		{TEXT("playerServers.list"), TEXT("GET"), TEXT("/studio/players/{playerId}/servers"), ESvServerRetry::Safe, 0.0},
		{TEXT("playerServers.stop"), TEXT("POST"), TEXT("/studio/players/{playerId}/servers/{sessionId}/stop"), ESvServerRetry::Never, 60.0},
		{TEXT("studioData.resolvePlayers"), TEXT("POST"), TEXT("/studio-data/games/{gameId}/players/resolve"), ESvServerRetry::Safe, 0.0},
		{TEXT("studioData.getPlayerData"), TEXT("GET"), TEXT("/studio-data/games/{gameId}/players/{playerId}/data"), ESvServerRetry::Safe, 0.0},
		{TEXT("studioData.updatePlayerData"), TEXT("PATCH"), TEXT("/studio-data/games/{gameId}/players/{playerId}/data"), ESvServerRetry::IfVersion, 0.0},
		{TEXT("studioData.clearPlayerData"), TEXT("DELETE"), TEXT("/studio-data/games/{gameId}/players/{playerId}/data"), ESvServerRetry::Safe, 0.0},
		{TEXT("studioData.getPlayersData"), TEXT("POST"), TEXT("/studio-data/games/{gameId}/data/get"), ESvServerRetry::Safe, 0.0},
		{TEXT("studioData.writePlayersData"), TEXT("POST"), TEXT("/studio-data/games/{gameId}/data/write"), ESvServerRetry::IfVersion, 0.0},
		{TEXT("studioData.getGameData"), TEXT("GET"), TEXT("/studio-data/games/{gameId}/game-data"), ESvServerRetry::Safe, 0.0},
		{TEXT("studioData.updateGameData"), TEXT("PATCH"), TEXT("/studio-data/games/{gameId}/game-data"), ESvServerRetry::IfVersion, 0.0},
		{TEXT("studioData.importData"), TEXT("POST"), TEXT("/studio-data/games/{gameId}/import"), ESvServerRetry::Safe, 120.0},
		{TEXT("studioData.listErasedPlayers"), TEXT("GET"), TEXT("/studio-data/erased-players"), ESvServerRetry::Safe, 0.0},
		{TEXT("store.studio.getCatalog"), TEXT("GET"), TEXT("/store/studio/catalog"), ESvServerRetry::Safe, 0.0},
		{TEXT("store.studio.getPlayer"), TEXT("GET"), TEXT("/store/studio/players/{player}"), ESvServerRetry::Safe, 0.0},
		{TEXT("store.studio.getPlayerHistory"), TEXT("GET"), TEXT("/store/studio/players/{player}/history"), ESvServerRetry::Safe, 0.0},
		{TEXT("store.studio.grant"), TEXT("POST"), TEXT("/store/studio/players/{player}/grants"), ESvServerRetry::IdempotencyKey, 0.0},
		{TEXT("store.studio.consume"), TEXT("POST"), TEXT("/store/studio/players/{player}/consume"), ESvServerRetry::IdempotencyKey, 0.0},
		{TEXT("store.studio.purchase"), TEXT("POST"), TEXT("/store/studio/players/{player}/purchases"), ESvServerRetry::IdempotencyKey, 0.0},
		{TEXT("store.studio.updateItem"), TEXT("PATCH"), TEXT("/store/studio/players/{player}/items/{instanceId}"), ESvServerRetry::IdempotencyKey, 0.0},
		{TEXT("store.studio.reverse"), TEXT("POST"), TEXT("/store/studio/players/{player}/reversals"), ESvServerRetry::IdempotencyKey, 0.0},
		{TEXT("store.studio.syncMetaPurchases"), TEXT("POST"), TEXT("/store/studio/players/{player}/platform-purchases/meta"), ESvServerRetry::Never, 0.0},
		{TEXT("store.studio.importCatalog"), TEXT("POST"), TEXT("/store/studio/imports/catalog"), ESvServerRetry::Safe, 120.0},
		{TEXT("store.studio.importHoldings"), TEXT("POST"), TEXT("/store/studio/imports/holdings"), ESvServerRetry::Safe, 120.0},
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerContractTableTest, "SplatterVault.Server.Unit.Contract.TableMatchesNode", SV_SERVER_TEST_FLAGS)
bool FSvServerContractTableTest::RunTest(const FString& Parameters)
{
	const TConstArrayView<FSvOperationSpec> Table = SvServerOperations();
	TestEqual(TEXT("the table has 60 rows"), Table.Num(), 60);
	TestEqual(TEXT("the expected list has 60 rows"), (int32)UE_ARRAY_COUNT(GNodeRows), 60);
	TSet<FString> Seen;
	for (const FSvOperationSpec& Op : Table) Seen.Add(Op.Id);
	TestEqual(TEXT("the ids are unique"), Seen.Num(), Table.Num());

	for (const FExpectedRow& Want : GNodeRows)
	{
		const FSvOperationSpec* Got = SvFindOperation(Want.Id);
		if (!TestNotNull(FString::Printf(TEXT("%s is in the table"), Want.Id), Got)) continue;
		TestEqual(FString::Printf(TEXT("%s method"), Want.Id), FString(Got->Method), FString(Want.Method));
		TestEqual(FString::Printf(TEXT("%s path"), Want.Id), FString(Got->Path), FString(Want.Path));
		TestTrue(FString::Printf(TEXT("%s retry"), Want.Id), Got->Retry == Want.Retry);
		TestEqual(FString::Printf(TEXT("%s timeout"), Want.Id), Got->TimeoutSeconds, Want.TimeoutSeconds);
		const bool bGet = FString(Want.Method) == TEXT("GET");
		const bool bPostRead = FString(Want.Id) == TEXT("regions.nearest") || FString(Want.Id) == TEXT("regions.playerAreas") ||
			FString(Want.Id) == TEXT("studioData.resolvePlayers") || FString(Want.Id) == TEXT("studioData.getPlayersData");
		TestEqual(FString::Printf(TEXT("%s bRead"), Want.Id), Got->bRead, bGet || bPostRead);
		TestEqual(FString::Printf(TEXT("%s bPublic"), Want.Id), Got->bPublic, FString(Want.Id) == TEXT("regions.nearest") || FString(Want.Id) == TEXT("regions.areas"));
		TestEqual(FString::Printf(TEXT("%s bKeyOptional"), Want.Id), Got->bKeyOptional, FString(Want.Id) == TEXT("regions.areas"));
	}
	// The table holds nothing the list does not.
	for (const FSvOperationSpec& Op : Table)
	{
		bool bFound = false;
		for (const FExpectedRow& Want : GNodeRows) bFound |= FString(Want.Id) == Op.Id;
		TestTrue(FString::Printf(TEXT("%s is an expected row"), Op.Id), bFound);
	}
	TestNull(TEXT("an unknown id finds nothing"), SvFindOperation(TEXT("nope.nothing")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerContractApiTest, "SplatterVault.Server.Unit.Contract.TableInApiDescription", SV_SERVER_TEST_FLAGS)
bool FSvServerContractApiTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("SplatterVault"));
	if (!TestTrue(TEXT("the SplatterVault plugin is found"), Plugin.IsValid())) return false;
	const FString File = Plugin->GetBaseDir() / TEXT("tools/sdk-mock/studio-api.json");
	FString Text;
	if (!TestTrue(FString::Printf(TEXT("the API description is readable (sync tools/ to the build host): %s"), *File), FFileHelper::LoadFileToString(Text, *File))) return false;
	TSharedPtr<FJsonObject> Root;
	if (!TestTrue(TEXT("the API description parses"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid())) return false;
	const TSharedPtr<FJsonObject>* Paths = nullptr;
	if (!TestTrue(TEXT("the description has paths"), Root->TryGetObjectField(TEXT("paths"), Paths))) return false;

	// operationId -> method + path, as the description writes them.
	TMap<FString, TPair<FString, FString>> Described;
	TSet<FString> OrgKeyOps;    // security lists orgApiKey
	TMap<FString, bool> EmptySecurity; // security is empty or absent (Node: op.security ?? [])
	for (const auto& PathItem : (*Paths)->Values)
	{
		const TSharedPtr<FJsonObject>* Item = nullptr;
		if (!PathItem.Value->TryGetObject(Item)) continue;
		for (const auto& Method : (*Item)->Values)
		{
			const TSharedPtr<FJsonObject>* Op = nullptr;
			FString OperationId;
			if (Method.Value->TryGetObject(Op) && (*Op)->TryGetStringField(TEXT("operationId"), OperationId))
			{
				Described.Add(OperationId, TPair<FString, FString>(FString(*Method.Key).ToUpper(), FString(*PathItem.Key)));
				const TArray<TSharedPtr<FJsonValue>>* Security = nullptr;
				const bool bHasSecurity = (*Op)->TryGetArrayField(TEXT("security"), Security);
				EmptySecurity.Add(OperationId, !bHasSecurity || Security->Num() == 0);
				if (bHasSecurity)
				{
					for (const TSharedPtr<FJsonValue>& Scheme : *Security)
					{
						const TSharedPtr<FJsonObject>* SchemeObj = nullptr;
						if (Scheme->TryGetObject(SchemeObj) && (*SchemeObj)->HasField(TEXT("orgApiKey"))) OrgKeyOps.Add(OperationId);
					}
				}
			}
		}
	}
	TestTrue(TEXT("the description names operations"), Described.Num() > 59);

	for (const FSvOperationSpec& Op : SvServerOperations())
	{
		const TPair<FString, FString>* Found = Described.Find(Op.Id);
		if (!TestNotNull(FString::Printf(TEXT("%s is in the API description"), Op.Id), Found)) continue;
		TestEqual(FString::Printf(TEXT("%s method"), Op.Id), Found->Key, FString(Op.Method));
		TestEqual(FString::Printf(TEXT("%s path"), Op.Id), Found->Value, FString(Op.Path));
		// Only a public route (security: []) is sent without the key.
		TestEqual(FString::Printf(TEXT("%s bPublic matches an empty security list"), Op.Id), Op.bPublic, EmptySecurity.FindRef(Op.Id));
	}

	// The other direction (Node's contract test): the table holds exactly the orgApiKey operations plus the public
	// operations the SDK calls for a studio backend.
	const TCHAR* PublicSdkOps[] = {TEXT("regions.nearest"), TEXT("regions.areas")};
	TSet<FString> Expected = OrgKeyOps;
	for (const TCHAR* Id : PublicSdkOps)
	{
		Expected.Add(Id);
		TestTrue(FString::Printf(TEXT("%s is public in the description"), Id), EmptySecurity.FindRef(Id));
		TestFalse(FString::Printf(TEXT("%s is not an orgApiKey operation"), Id), OrgKeyOps.Contains(Id));
	}
	TSet<FString> InTable;
	for (const FSvOperationSpec& Op : SvServerOperations()) InTable.Add(Op.Id);
	TestTrue(TEXT("the description has orgApiKey operations"), OrgKeyOps.Num() > 40);
	for (const FString& Id : Expected) TestTrue(FString::Printf(TEXT("%s (orgApiKey or public SDK operation) is in the table"), *Id), InTable.Contains(Id));
	for (const FString& Id : InTable) TestTrue(FString::Printf(TEXT("%s (in the table) is an orgApiKey or public SDK operation"), *Id), Expected.Contains(Id));
	TestEqual(TEXT("the sets have the same size"), InTable.Num(), Expected.Num());
	// Only the public SDK operations are sent without the key.
	TSet<FString> Keyless;
	for (const FSvOperationSpec& Op : SvServerOperations()) if (Op.bPublic) Keyless.Add(Op.Id);
	TestEqual(TEXT("only the public SDK operations are keyless"), Keyless.Num(), (int32)UE_ARRAY_COUNT(PublicSdkOps));
	for (const TCHAR* Id : PublicSdkOps) TestTrue(FString::Printf(TEXT("%s is keyless"), Id), Keyless.Contains(Id));
	return true;
}

#endif
#endif
