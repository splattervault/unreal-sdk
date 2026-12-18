// Copyright (c) SplatterVault. Licensed under the MIT License.

// Tests for the key-free game-server helpers: session environment, player count report, server identity token.

#include "Tests/SvTestSupport.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "SvGameServer.h"
#include "SvGameServerLibrary.h"

namespace
{
	TFunction<FString(const TCHAR*)> EnvOf(TMap<FString, FString> Map)
	{
		return [Map](const TCHAR* Name) { const FString* V = Map.Find(Name); return V ? *V : FString(); };
	}

	FString TempDir()
	{
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("SvGameServerTests") / FGuid::NewGuid().ToString(EGuidFormats::Digits);
		IFileManager::Get().MakeDirectory(*Dir, true);
		return FPaths::ConvertRelativePathToFull(Dir);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvSessionEnvRulesTest, "SplatterVault.Unit.GameServer.SessionEnvRules", SV_TEST_FLAGS)
bool FSvSessionEnvRulesTest::RunTest(const FString&)
{
	{
		const FSvSessionEnvironment E = FSvGameServer::ReadSessionEnvironment(EnvOf({}));
		TestFalse(TEXT("empty: not on SV"), E.OnSplatterVault);
		TestFalse(TEXT("no session id"), E.HasSessionId);
		TestFalse(TEXT("no slave port"), E.HasSlavePort);
		TestTrue(TEXT("empty code"), E.Code.IsEmpty());
	}
	{
		const FSvSessionEnvironment E = FSvGameServer::ReadSessionEnvironment(EnvOf({
			{TEXT("CODE"), TEXT("ABCD")}, {TEXT("GAME_TYPE"), TEXT("PPG")}, {TEXT("SESSION_ID"), TEXT(" 42 ")},
			{TEXT("MODE"), TEXT("Pub")}, {TEXT("SERVER_NAME"), TEXT("srv")}, {TEXT("FRIENDLY_NAME"), TEXT("Friendly")},
			{TEXT("BUILD_CHANNEL"), TEXT("beta")}, {TEXT("SLAVE_PORT"), TEXT("8100")}}));
		TestTrue(TEXT("on SV"), E.OnSplatterVault);
		TestTrue(TEXT("has session id"), E.HasSessionId);
		TestEqual(TEXT("session id"), E.SessionId, 42);
		TestEqual(TEXT("code"), E.Code, FString(TEXT("ABCD")));
		TestEqual(TEXT("game type"), E.GameType, FString(TEXT("PPG")));
		TestEqual(TEXT("mode"), E.Mode, FString(TEXT("Pub")));
		TestEqual(TEXT("server name"), E.ServerName, FString(TEXT("srv")));
		TestEqual(TEXT("friendly"), E.FriendlyName, FString(TEXT("Friendly")));
		TestEqual(TEXT("channel"), E.BuildChannel, FString(TEXT("beta")));
		TestTrue(TEXT("has slave port"), E.HasSlavePort);
		TestEqual(TEXT("slave port"), E.SlavePort, 8100);
	}
	// onSplatterVault needs both CODE and GAME_TYPE (and not whitespace-only); SESSION_ID is not required.
	TestFalse(TEXT("code only"), FSvGameServer::ReadSessionEnvironment(EnvOf({{TEXT("CODE"), TEXT("A")}})).OnSplatterVault);
	TestFalse(TEXT("type only"), FSvGameServer::ReadSessionEnvironment(EnvOf({{TEXT("GAME_TYPE"), TEXT("PPG")}})).OnSplatterVault);
	TestFalse(TEXT("blank code"), FSvGameServer::ReadSessionEnvironment(EnvOf({{TEXT("CODE"), TEXT("  ")}, {TEXT("GAME_TYPE"), TEXT("PPG")}})).OnSplatterVault);
	TestTrue(TEXT("both without SESSION_ID (pool)"), FSvGameServer::ReadSessionEnvironment(EnvOf({{TEXT("CODE"), TEXT("A")}, {TEXT("GAME_TYPE"), TEXT("PPG")}, {TEXT("SESSION_ID"), TEXT("")}})).OnSplatterVault);
	// Bad numbers read as not set.
	const TCHAR* Bad[] = {TEXT("0"), TEXT("-5"), TEXT("12a"), TEXT("1.5"), TEXT("abc"), TEXT(" "), TEXT("+3"), TEXT("99999999999")};
	for (const TCHAR* B : Bad)
	{
		const FSvSessionEnvironment E = FSvGameServer::ReadSessionEnvironment(EnvOf({{TEXT("SESSION_ID"), B}, {TEXT("SLAVE_PORT"), B}}));
		TestFalse(FString::Printf(TEXT("session id '%s'"), B), E.HasSessionId);
		TestFalse(FString::Printf(TEXT("slave port '%s'"), B), E.HasSlavePort);
	}
	// The Blueprint wrapper reads the process environment and never crashes.
	USvGameServerLibrary::ReadSessionEnvironment();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvReportPlayerCountAtomicTest, "SplatterVault.Unit.GameServer.ReportPlayerCountAtomic", SV_TEST_FLAGS)
bool FSvReportPlayerCountAtomicTest::RunTest(const FString&)
{
	TestFalse(TEXT("no SV_STATUS_FILE"), FSvGameServer::ReportPlayerCount(5, EnvOf({})));

	const FString Dir = TempDir();
	const FString File = Dir / TEXT("status.json");
	const auto Env = EnvOf({{TEXT("SV_STATUS_FILE"), File}});

	TestTrue(TEXT("write"), FSvGameServer::ReportPlayerCount(7, Env));
	FString Text;
	TestTrue(TEXT("file exists"), FFileHelper::LoadFileToString(Text, *File));
	TestTrue(TEXT("json players"), Text.StartsWith(TEXT("{\"players\":7,\"at\":\"")));
	TestTrue(TEXT("json at closes"), Text.EndsWith(TEXT("Z\"}")));

	// Replacing an existing file works, and no temporary file is left behind.
	TestTrue(TEXT("overwrite"), FSvGameServer::ReportPlayerCount(9, Env));
	FFileHelper::LoadFileToString(Text, *File);
	TestTrue(TEXT("second value"), Text.StartsWith(TEXT("{\"players\":9,")));
	TArray<FString> Found;
	IFileManager::Get().FindFiles(Found, *(Dir / TEXT("*")), true, false);
	TestEqual(TEXT("only the target remains"), Found.Num(), 1);

	// Clamped to 0..Max, never refused.
	TestTrue(TEXT("negative"), FSvGameServer::ReportPlayerCount(-3, Env));
	FFileHelper::LoadFileToString(Text, *File);
	TestTrue(TEXT("clamped to 0"), Text.StartsWith(TEXT("{\"players\":0,")));
	TestTrue(TEXT("too many"), FSvGameServer::ReportPlayerCount(MAX_int32, Env));
	FFileHelper::LoadFileToString(Text, *File);
	TestTrue(TEXT("clamped to max"), Text.StartsWith(TEXT("{\"players\":100000,")));
	TestEqual(TEXT("max constant"), FSvGameServer::MaxReportedPlayers, 100000);

	// A missing folder or an unwritable target is skipped: false, no crash, nothing left behind.
	TestFalse(TEXT("missing folder"), FSvGameServer::ReportPlayerCount(1, EnvOf({{TEXT("SV_STATUS_FILE"), Dir / TEXT("nope") / TEXT("s.json")}})));
	TestFalse(TEXT("target is a folder"), FSvGameServer::ReportPlayerCount(1, EnvOf({{TEXT("SV_STATUS_FILE"), Dir}})));
	USvGameServerLibrary::ReportPlayerCount(1);

	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerTokenFileThenEnvTest, "SplatterVault.Unit.GameServer.ServerTokenFileThenEnv", SV_TEST_FLAGS)
bool FSvServerTokenFileThenEnvTest::RunTest(const FString&)
{
	const FString Dir = TempDir();
	const FString File = Dir / TEXT("token.txt");

	TestTrue(TEXT("nothing set"), FSvGameServer::GetServerToken(EnvOf({})).IsEmpty());

	FFileHelper::SaveStringToFile(TEXT("  file-token\r\n"), *File);
	TestEqual(TEXT("file wins, trimmed"), FSvGameServer::GetServerToken(EnvOf({{TEXT("SV_SERVER_TOKEN_FILE"), File}, {TEXT("SV_SERVER_TOKEN"), TEXT("env-token")}})), FString(TEXT("file-token")));

	TestEqual(TEXT("env only, trimmed"), FSvGameServer::GetServerToken(EnvOf({{TEXT("SV_SERVER_TOKEN"), TEXT(" env-token ")}})), FString(TEXT("env-token")));
	TestEqual(TEXT("missing file falls back"), FSvGameServer::GetServerToken(EnvOf({{TEXT("SV_SERVER_TOKEN_FILE"), Dir / TEXT("none")}, {TEXT("SV_SERVER_TOKEN"), TEXT("env-token")}})), FString(TEXT("env-token")));

	FFileHelper::SaveStringToFile(TEXT("  \r\n"), *File);
	TestEqual(TEXT("empty file falls back"), FSvGameServer::GetServerToken(EnvOf({{TEXT("SV_SERVER_TOKEN_FILE"), File}, {TEXT("SV_SERVER_TOKEN"), TEXT("env-token")}})), FString(TEXT("env-token")));
	TestTrue(TEXT("empty file, no env -> empty"), FSvGameServer::GetServerToken(EnvOf({{TEXT("SV_SERVER_TOKEN_FILE"), File}})).IsEmpty());
	TestTrue(TEXT("blank env -> empty"), FSvGameServer::GetServerToken(EnvOf({{TEXT("SV_SERVER_TOKEN"), TEXT("   ")}})).IsEmpty());
	USvGameServerLibrary::GetServerToken();

	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

#endif
