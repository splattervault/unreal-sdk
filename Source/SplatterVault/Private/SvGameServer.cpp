// Copyright (c) SplatterVault. Licensed under the MIT License.

// Node's sessionEnv.ts / reportPlayerCount.ts as Unity preview.9 carries them, plus the server identity token.
// Where they differ Unity wins: SessionId and SlavePort must fit an int32 (Node: any safe integer).

#include "SvGameServer.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

#if PLATFORM_ANDROID || PLATFORM_UNIX || PLATFORM_APPLE
#include <stdio.h>
#endif

namespace
{
	FString ProcessEnv(const TCHAR* Name)
	{
		return FPlatformMisc::GetEnvironmentVariable(Name);
	}

	/** The raw value when it has anything but whitespace, else empty. */
	FString Text(const TFunction<FString(const TCHAR*)>& GetEnv, const TCHAR* Name)
	{
		const FString Value = GetEnv ? GetEnv(Name) : FString();
		return Value.TrimStartAndEnd().IsEmpty() ? FString() : Value;
	}

	/** A positive whole number of digits only (after trimming) that fits an int32. */
	bool PositiveInt(const FString& Value, int32& Out)
	{
		const FString T = Value.TrimStartAndEnd();
		if (T.IsEmpty()) return false;
		int64 N = 0;
		for (const TCHAR C : T)
		{
			if (C < TEXT('0') || C > TEXT('9')) return false;
			N = N * 10 + (C - TEXT('0'));
			if (N > MAX_int32) return false;
		}
		if (N <= 0) return false;
		Out = static_cast<int32>(N);
		return true;
	}

	/** Puts Tmp in place of Path in one step: MoveFileEx REPLACE_EXISTING on Windows, rename() elsewhere. */
	bool AtomicReplace(const FString& Tmp, const FString& Path)
	{
		const FString FullTmp = FPaths::ConvertRelativePathToFull(Tmp);
		const FString FullPath = FPaths::ConvertRelativePathToFull(Path);
#if PLATFORM_WINDOWS
		return MoveFileExW(*FullTmp, *FullPath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#elif PLATFORM_ANDROID || PLATFORM_UNIX || PLATFORM_APPLE
		const FTCHARToUTF8 From(*FullTmp);
		const FTCHARToUTF8 To(*FullPath);
		return rename(From.Get(), To.Get()) == 0;
#else
		return IFileManager::Get().Move(*FullPath, *FullTmp, true, true, false, true);
#endif
	}
}

FSvSessionEnvironment FSvGameServer::ReadSessionEnvironment()
{
	return ReadSessionEnvironment(ProcessEnv);
}

FSvSessionEnvironment FSvGameServer::ReadSessionEnvironment(const TFunction<FString(const TCHAR*)>& GetEnv)
{
	FSvSessionEnvironment Env;
	Env.Code = Text(GetEnv, TEXT("CODE"));
	Env.GameType = Text(GetEnv, TEXT("GAME_TYPE"));
	Env.OnSplatterVault = !Env.Code.IsEmpty() && !Env.GameType.IsEmpty();
	Env.HasSessionId = PositiveInt(Text(GetEnv, TEXT("SESSION_ID")), Env.SessionId);
	Env.Mode = Text(GetEnv, TEXT("MODE"));
	Env.ServerName = Text(GetEnv, TEXT("SERVER_NAME"));
	Env.FriendlyName = Text(GetEnv, TEXT("FRIENDLY_NAME"));
	Env.BuildChannel = Text(GetEnv, TEXT("BUILD_CHANNEL"));
	Env.HasSlavePort = PositiveInt(Text(GetEnv, TEXT("SLAVE_PORT")), Env.SlavePort);
	return Env;
}

bool FSvGameServer::ReportPlayerCount(int32 Count)
{
	return ReportPlayerCount(Count, ProcessEnv);
}

bool FSvGameServer::ReportPlayerCount(int32 Count, const TFunction<FString(const TCHAR*)>& GetEnv)
{
	const FString File = GetEnv ? GetEnv(TEXT("SV_STATUS_FILE")) : FString();
	if (File.IsEmpty()) return false;

	const int32 Clamped = FMath::Clamp(Count, 0, MaxReportedPlayers);
	const FString Dir = FPaths::GetPath(File);
	// The file writer would create a missing folder; like Node and Unity, a missing folder is skipped instead.
	if (!Dir.IsEmpty() && !IFileManager::Get().DirectoryExists(*Dir)) return false;
	const FString Tmp = FPaths::Combine(Dir.IsEmpty() ? FString(TEXT(".")) : Dir,
		FString::Printf(TEXT(".%s.%s.tmp"), *FPaths::GetCleanFilename(File), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	const FString Body = FString::Printf(TEXT("{\"players\":%d,\"at\":\"%s\"}"), Clamped, *FDateTime::UtcNow().ToIso8601());

	// Silent flags: a missing folder or a full disk must not log errors or fail the game.
	if (!FFileHelper::SaveStringToFile(Body, *Tmp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Silent))
	{
		IFileManager::Get().Delete(*Tmp, false, true, true);
		return false;
	}
	if (!AtomicReplace(Tmp, File))
	{
		IFileManager::Get().Delete(*Tmp, false, true, true);
		return false;
	}
	return true;
}

FString FSvGameServer::GetServerToken()
{
	return GetServerToken(ProcessEnv);
}

FString FSvGameServer::GetServerToken(const TFunction<FString(const TCHAR*)>& GetEnv)
{
	if (!GetEnv) return FString();
	// The file first: the wrapper rewrites it every 20 minutes, while the variable holds the token as of the process's
	// start (valid for an hour). A missing or unreadable file falls through to the variable. Never logged.
	const FString Path = GetEnv(TEXT("SV_SERVER_TOKEN_FILE")).TrimStartAndEnd();
	if (!Path.IsEmpty())
	{
		FString FromFile;
		if (FFileHelper::LoadFileToString(FromFile, *Path, FFileHelper::EHashOptions::None, FILEREAD_Silent))
		{
			FromFile.TrimStartAndEndInline();
			if (!FromFile.IsEmpty()) return FromFile;
		}
	}
	return GetEnv(TEXT("SV_SERVER_TOKEN")).TrimStartAndEnd();
}
