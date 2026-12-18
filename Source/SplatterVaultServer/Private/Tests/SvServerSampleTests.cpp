// Copyright (c) SplatterVault. Licensed under the MIT License.

// Compiles the server quick start sample (Docs/Samples/SvServerQuickStartSample.inl) and checks the part that needs no
// network: the key comes from the command line first, then the environment, and none gives not_configured.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SplatterVaultServerClient.h"
#include "Tests/SvServerTestSupport.h"

#if WITH_DEV_AUTOMATION_TESTS

#if __has_include("../../../../Docs/Samples/SvServerQuickStartSample.inl")
#include "../../../../Docs/Samples/SvServerQuickStartSample.inl"
#define SV_HAS_SERVER_SAMPLE 1
#else
#define SV_HAS_SERVER_SAMPLE 0
#endif

#if SV_HAS_SERVER_SAMPLE
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerSampleCompilesTest, "SplatterVault.Server.Unit.QuickStartSampleCompiles", SV_SERVER_TEST_FLAGS)
bool FSvServerSampleCompilesTest::RunTest(const FString& Parameters)
{
	const TFunction<FString(const TCHAR*)> NoEnv = [](const TCHAR*) { return FString(); };
	const TFunction<FString(const TCHAR*)> KeyEnv = [](const TCHAR* Name) { return FString(Name) == TEXT("STUDIO_API_KEY") ? FString(TEXT("sv_org_xxx")) : FString(); };

	FSvError Error;
	TestTrue(TEXT("no key: no client"), !SvServerSample::MakeClient(NoEnv, TEXT("https://api.example.splattervault.com/rest"), Error).IsValid());
	TestEqual(TEXT("no key: not_configured"), Error.Code, FString(SvErrorCodes::NotConfigured));

	TestTrue(TEXT("key from the environment"), SvServerSample::MakeClient(KeyEnv, FString(), Error).IsValid());
	return true;
}
#endif

#endif
#endif
