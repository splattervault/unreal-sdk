// Copyright (c) SplatterVault. Licensed under the MIT License.

// TLS helpers for a game server: files from the environment, loading with Node's error codes, the matched-pair check
// with one re-read, and the renewal watcher. Fixture PEMs are Unity's test values (public, test only).

#include "Tests/SvTestSupport.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "SvGameServerTls.h"
#include "SvGameServerLibrary.h"

namespace
{
	TFunction<FString(const TCHAR*)> EnvOf(TMap<FString, FString> Map)
	{
		return [Map](const TCHAR* Name) { const FString* V = Map.Find(Name); return V ? *V : FString(); };
	}

	FString Fixture(const TCHAR* Name)
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("SplatterVault"));
		FString Text;
		if (Plugin.IsValid())
		{
			FFileHelper::LoadFileToString(Text, *(Plugin->GetBaseDir() / TEXT("Source/SplatterVault/Private/Tests/Fixtures/tls") / (FString(Name) + TEXT(".pem"))));
		}
		return Text;
	}

	struct FTempDir
	{
		FString Dir;
		FTempDir()
		{
			Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("SvTlsTests") / FGuid::NewGuid().ToString(EGuidFormats::Digits));
			IFileManager::Get().MakeDirectory(*Dir, true);
		}
		~FTempDir() { IFileManager::Get().DeleteDirectory(*Dir, false, true); }
		FString Write(const TCHAR* File, const FString& Text) const
		{
			const FString Path = Dir / File;
			FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			return Path;
		}
		FSvTlsFiles Files(const FString& Cert, const FString& Key) const
		{
			FSvTlsFiles F;
			F.CertFile = Write(TEXT("cert.pem"), Cert);
			F.KeyFile = Write(TEXT("key.pem"), Key);
			return F;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvTlsFilesFromEnvTest, "SplatterVault.Unit.Tls.FilesFromEnv", SV_TEST_FLAGS)
bool FSvTlsFilesFromEnvTest::RunTest(const FString&)
{
	FSvTlsFiles F;
	TestTrue(TEXT("both set"), FSvGameServerTls::TlsFiles(F, EnvOf({{TEXT("SV_TLS_CERT_FILE"), TEXT("/c.pem")}, {TEXT("SV_TLS_KEY_FILE"), TEXT("/k.pem")}})));
	TestEqual(TEXT("cert"), F.CertFile, FString(TEXT("/c.pem")));
	TestEqual(TEXT("key"), F.KeyFile, FString(TEXT("/k.pem")));
	TestFalse(TEXT("none"), FSvGameServerTls::TlsFiles(F, EnvOf({})));
	TestFalse(TEXT("cert only"), FSvGameServerTls::TlsFiles(F, EnvOf({{TEXT("SV_TLS_CERT_FILE"), TEXT("/c.pem")}})));
	TestFalse(TEXT("blank key"), FSvGameServerTls::TlsFiles(F, EnvOf({{TEXT("SV_TLS_CERT_FILE"), TEXT("/c.pem")}, {TEXT("SV_TLS_KEY_FILE"), TEXT("  ")}})));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvTlsLoadErrorsTest, "SplatterVault.Unit.Tls.LoadErrors", SV_TEST_FLAGS)
bool FSvTlsLoadErrorsTest::RunTest(const FString&)
{
	const FString CertA = Fixture(TEXT("cert_a")), KeyA = Fixture(TEXT("key_a")), CertB = Fixture(TEXT("cert_b")), KeyB = Fixture(TEXT("key_b"));
	TestTrue(TEXT("fixtures present"), !CertA.IsEmpty() && !KeyA.IsEmpty() && !CertB.IsEmpty() && !KeyB.IsEmpty());
	FTempDir T;

	// ok
	{
		const TSvResult<FSvTlsMaterial> R = FSvGameServerTls::LoadTls(T.Files(CertA, KeyA));
		TestTrue(TEXT("pair loads"), R.IsOk());
		TestEqual(TEXT("cert pem"), R.GetValue().CertPem, CertA);
		TestEqual(TEXT("key pem"), R.GetValue().KeyPem, KeyA);
		TestTrue(TEXT("mtime set"), R.GetValue().CertModified.GetTicks() > 0 && R.GetValue().KeyModified.GetTicks() > 0);
	}
	// other key shapes load
	TestTrue(TEXT("sec1 ec key"), FSvGameServerTls::LoadTls(T.Files(CertA, Fixture(TEXT("key_a_sec1")))).IsOk());
	TestTrue(TEXT("rsa pkcs8"), FSvGameServerTls::LoadTls(T.Files(Fixture(TEXT("cert_rsa")), Fixture(TEXT("key_rsa")))).IsOk());
	TestTrue(TEXT("rsa pkcs1"), FSvGameServerTls::LoadTls(T.Files(Fixture(TEXT("cert_rsa")), Fixture(TEXT("key_rsa_pkcs1")))).IsOk());
	TestTrue(TEXT("chain: leaf first"), FSvGameServerTls::LoadTls(T.Files(CertA + CertB, KeyA)).IsOk());
	TestTrue(TEXT("chain: wrong leaf"), FSvGameServerTls::LoadTls(T.Files(CertB + CertA, KeyA)).IsError());
	// no public part in the key: returned unchecked when the reads agree
	TestTrue(TEXT("key without public part"), FSvGameServerTls::LoadTls(T.Files(CertA, Fixture(TEXT("key_a_nopublic")))).IsOk());

	// tls_not_configured: through the environment overloads
	{
		const TSvResult<FSvTlsMaterial> R = FSvGameServerTls::LoadTls(EnvOf({}));
		TestTrue(TEXT("not configured"), R.IsError());
		TestEqual(TEXT("code"), R.GetError().Code, FString(TEXT("tls_not_configured")));
		TestEqual(TEXT("status 0"), R.GetError().Status, 0);
		TestTrue(TEXT("names both"), R.GetError().Message.Contains(TEXT("SV_TLS_CERT_FILE")) && R.GetError().Message.Contains(TEXT("SV_TLS_KEY_FILE")));
		const TSvResult<FSvTlsMaterial> One = FSvGameServerTls::LoadTls(EnvOf({{TEXT("SV_TLS_CERT_FILE"), TEXT("/c.pem")}}));
		TestEqual(TEXT("one missing"), One.GetError().Code, FString(TEXT("tls_not_configured")));
		TestTrue(TEXT("names the missing one"), One.GetError().Message.Contains(TEXT("SV_TLS_KEY_FILE")));
	}
	// env overload reads the files
	{
		const FSvTlsFiles F = T.Files(CertA, KeyA);
		TestTrue(TEXT("via env"), FSvGameServerTls::LoadTls(EnvOf({{TEXT("SV_TLS_CERT_FILE"), F.CertFile}, {TEXT("SV_TLS_KEY_FILE"), F.KeyFile}})).IsOk());
	}
	// tls_unreadable
	{
		FSvTlsFiles F = T.Files(CertA, KeyA);
		F.KeyFile = T.Dir / TEXT("nope.pem");
		const TSvResult<FSvTlsMaterial> R = FSvGameServerTls::LoadTls(F);
		TestEqual(TEXT("missing key"), R.GetError().Code, FString(TEXT("tls_unreadable")));
		TestTrue(TEXT("names the path"), R.GetError().Message.Contains(F.KeyFile));
		F = T.Files(CertA, KeyA);
		F.CertFile = T.Dir / TEXT("nope.pem");
		TestEqual(TEXT("missing cert"), FSvGameServerTls::LoadTls(F).GetError().Code, FString(TEXT("tls_unreadable")));
	}
	// tls_invalid
	auto Invalid = [&](const FString& Cert, const FString& Key, const TCHAR* What)
	{
		const TSvResult<FSvTlsMaterial> R = FSvGameServerTls::LoadTls(T.Files(Cert, Key));
		TestTrue(What, R.IsError() && R.GetError().Code == TEXT("tls_invalid"));
		if (R.IsError())
		{
			TestFalse(TEXT("no PEM text in the message"), R.GetError().Message.Contains(TEXT("MIGHAgEA")) || R.GetError().Message.Contains(TEXT("PRIVATE KEY-----")));
		}
	};
	Invalid(CertA, KeyB, TEXT("cert A + key B"));
	Invalid(CertA, Fixture(TEXT("key_rsa")), TEXT("EC cert + RSA key"));
	Invalid(Fixture(TEXT("cert_rsa")), KeyA, TEXT("RSA cert + EC key"));
	Invalid(TEXT("not a certificate"), KeyA, TEXT("garbage cert"));
	Invalid(CertA, TEXT(""), TEXT("empty key"));
	Invalid(KeyA, KeyA, TEXT("key as cert"));
	Invalid(CertA, TEXT("-----BEGIN ENCRYPTED PRIVATE KEY-----\nMIGHAgEA\n-----END ENCRYPTED PRIVATE KEY-----\n"), TEXT("encrypted key"));
	Invalid(CertA, TEXT("-----BEGIN PRIVATE KEY-----\nMIGHAgEA\n-----END PRIVATE KEY-----\n"), TEXT("truncated key"));
	Invalid(TEXT("-----BEGIN CERTIFICATE-----\n!!!!\n-----END CERTIFICATE-----\n"), KeyA, TEXT("bad base64"));

	// the message of a failing pair names both files
	{
		const FSvTlsFiles F = T.Files(CertA, KeyB);
		const FSvError E = FSvGameServerTls::LoadTls(F).GetError();
		TestTrue(TEXT("names both files"), E.Message.Contains(F.CertFile) && E.Message.Contains(F.KeyFile));
	}

	// TryLoadTls never throws and gives the error
	{
		FSvTlsMaterial M;
		FSvError Err;
		TestTrue(TEXT("try ok"), FSvGameServerTls::TryLoadTls(M, T.Files(CertA, KeyA), &Err));
		TestFalse(TEXT("try bad"), FSvGameServerTls::TryLoadTls(M, T.Files(CertA, KeyB), &Err));
		TestEqual(TEXT("try error code"), Err.Code, FString(TEXT("tls_invalid")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvTlsMismatchReReadTest, "SplatterVault.Unit.Tls.MismatchReReadOnce", SV_TEST_FLAGS)
bool FSvTlsMismatchReReadTest::RunTest(const FString&)
{
	const FString CertA = Fixture(TEXT("cert_a")), KeyA = Fixture(TEXT("key_a")), CertB = Fixture(TEXT("cert_b")), KeyB = Fixture(TEXT("key_b"));
	FTempDir T;

	// a real mismatch: read twice (two files, four reads), then rejected
	{
		const FSvTlsFiles F = T.Files(CertA, KeyB);
		int32 Reads = 0;
		const TSvResult<FSvTlsMaterial> R = FSvGameServerTls::LoadTls(F, [&Reads](const FString& Path, TArray<uint8>& Out) { ++Reads; return FFileHelper::LoadFileToArray(Out, *Path); });
		TestEqual(TEXT("code"), R.GetError().Code, FString(TEXT("tls_invalid")));
		TestEqual(TEXT("two files read twice"), Reads, 4);
	}
	// a renewal lands between the two reads of the first attempt: old cert, new key; the second attempt returns the new pair
	{
		const FSvTlsFiles F = T.Files(CertA, KeyA);
		int32 CertReads = 0;
		const TSvResult<FSvTlsMaterial> R = FSvGameServerTls::LoadTls(F, [&](const FString& Path, TArray<uint8>& Out)
		{
			const bool bCert = Path == F.CertFile;
			if (bCert) { ++CertReads; }
			const bool bOk = FFileHelper::LoadFileToArray(Out, *Path);
			if (bCert && CertReads == 1)
			{
				FFileHelper::SaveStringToFile(KeyB, *F.KeyFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
				FFileHelper::SaveStringToFile(CertB, *F.CertFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			}
			return bOk;
		});
		TestTrue(TEXT("healed"), R.IsOk());
		TestEqual(TEXT("new cert"), R.GetValue().CertPem, CertB);
		TestEqual(TEXT("new key"), R.GetValue().KeyPem, KeyB);
		TestEqual(TEXT("cert read twice"), CertReads, 2);
	}
	// a key without a public part that changes between the reads is rejected
	{
		const FSvTlsFiles F = T.Files(CertA, Fixture(TEXT("key_a_nopublic")));
		int32 CertReads = 0;
		const TSvResult<FSvTlsMaterial> R = FSvGameServerTls::LoadTls(F, [&](const FString& Path, TArray<uint8>& Out)
		{
			const bool bOk = FFileHelper::LoadFileToArray(Out, *Path);
			if (Path == F.CertFile && ++CertReads == 1)
			{
				FFileHelper::SaveStringToFile(CertB, *F.CertFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			}
			return bOk;
		});
		TestEqual(TEXT("unverifiable and changed"), R.GetError().Code, FString(TEXT("tls_invalid")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvTlsWatcherTest, "SplatterVault.Unit.Tls.WatcherFiresOnChange", SV_TEST_FLAGS)
bool FSvTlsWatcherTest::RunTest(const FString&)
{
	const FString CertA = Fixture(TEXT("cert_a")), KeyA = Fixture(TEXT("key_a")), CertB = Fixture(TEXT("cert_b")), KeyB = Fixture(TEXT("key_b"));
	FTempDir T;
	const FSvTlsFiles F = T.Files(CertA, KeyA);
	auto Touch = [&](const FDateTime& When) { IFileManager::Get().SetTimeStamp(*F.CertFile, When); IFileManager::Get().SetTimeStamp(*F.KeyFile, When); };
	const FDateTime Base = FDateTime::UtcNow() - FTimespan::FromHours(1);
	Touch(Base);

	TArray<FSvTlsMaterial> Seen;
	TSharedPtr<FSvTlsWatcher> W = MakeShared<FSvTlsWatcher>(0.1, [&Seen](const FSvTlsMaterial& M) { Seen.Add(M); }, F);
	TestTrue(TEXT("started"), W->Start());
	TestTrue(TEXT("running"), W->IsRunning());
	TestTrue(TEXT("initial load is silent"), Seen.Num() == 0);
	TestEqual(TEXT("current is A"), W->GetCurrent().CertPem, CertA);

	W->Poll();
	TestEqual(TEXT("unchanged: no callback"), Seen.Num(), 0);

	// a half-renewed pair (new cert, old key) is never reported
	FFileHelper::SaveStringToFile(CertB, *F.CertFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	IFileManager::Get().SetTimeStamp(*F.CertFile, Base + FTimespan::FromMinutes(10));
	W->Poll();
	TestEqual(TEXT("half pair: no callback"), Seen.Num(), 0);
	TestEqual(TEXT("last error"), W->GetLastError().Code, FString(TEXT("tls_invalid")));
	TestEqual(TEXT("still A"), W->GetCurrent().CertPem, CertA);

	// the key arrives: the retry reports the pair once
	FFileHelper::SaveStringToFile(KeyB, *F.KeyFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	IFileManager::Get().SetTimeStamp(*F.KeyFile, Base + FTimespan::FromMinutes(11));
	W->Poll();
	TestEqual(TEXT("renewal reported"), Seen.Num(), 1);
	if (Seen.Num() == 1)
	{
		TestEqual(TEXT("new cert"), Seen[0].CertPem, CertB);
		TestEqual(TEXT("new key"), Seen[0].KeyPem, KeyB);
	}
	TestEqual(TEXT("error cleared"), W->GetLastError().Code, FString());
	W->Poll();
	TestEqual(TEXT("reported once"), Seen.Num(), 1);

	// a touch with the same content is not a change
	Touch(Base + FTimespan::FromMinutes(20));
	W->Poll();
	TestEqual(TEXT("same content: no callback"), Seen.Num(), 1);

	// a renewal that keeps the old mtime is still seen (cp -p, rsync -t), once
	{
		const int32 Before = Seen.Num();
		const FDateTime Old = Base + FTimespan::FromMinutes(20);
		FFileHelper::SaveStringToFile(CertA, *F.CertFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FFileHelper::SaveStringToFile(KeyA, *F.KeyFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		Touch(Old);
		W->Poll();
		TestEqual(TEXT("content change with restored mtime fires"), Seen.Num(), Before + 1);
		FFileHelper::SaveStringToFile(CertB, *F.CertFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FFileHelper::SaveStringToFile(KeyB, *F.KeyFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		Touch(Old);
		W->Poll();
		TestEqual(TEXT("again, same mtime"), Seen.Num(), Before + 2);
		W->Poll();
		TestEqual(TEXT("not repeated"), Seen.Num(), Before + 2);
	}

	// no callback after Stop; Stop twice is fine
	FFileHelper::SaveStringToFile(CertA, *F.CertFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FFileHelper::SaveStringToFile(KeyA, *F.KeyFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Touch(Base + FTimespan::FromMinutes(30));
	const int32 AtStop = Seen.Num();
	W->Stop();
	W->Stop();
	W->Poll();
	TestEqual(TEXT("no callback after Stop"), Seen.Num(), AtStop);

	// the destructor stops it
	W.Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvTlsWatcherUnconfiguredTest, "SplatterVault.Unit.Tls.WatcherNeedsFiles", SV_TEST_FLAGS)
bool FSvTlsWatcherUnconfiguredTest::RunTest(const FString&)
{
	// The test process has no SV_TLS_* variables (skip if some harness sets them).
	FSvTlsFiles Probe;
	if (FSvGameServerTls::TlsFiles(Probe)) return true;
	FSvTlsWatcher W(0.1, [](const FSvTlsMaterial&) {});
	TestFalse(TEXT("Start refuses"), W.Start());
	TestFalse(TEXT("not running"), W.IsRunning());
	TestEqual(TEXT("error code"), W.GetLastError().Code, FString(TEXT("tls_not_configured")));
	W.Stop();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvTlsLibraryTest, "SplatterVault.Unit.Tls.BlueprintNodes", SV_TEST_FLAGS)
bool FSvTlsLibraryTest::RunTest(const FString&)
{
	// The test process has no SV_TLS_* variables: both nodes report false, with the code on the error.
	FSvTlsFiles F;
	if (!USvGameServerLibrary::GetTlsFiles(F))
	{
		FSvTlsMaterial M;
		FSvError E;
		TestFalse(TEXT("not configured"), USvGameServerLibrary::TryLoadTls(M, E));
		TestEqual(TEXT("code"), E.Code, FString(TEXT("tls_not_configured")));
	}
	return true;
}

#endif
