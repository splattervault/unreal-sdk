// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SplatterVaultServerModule.h"
#endif

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

// Always compiled so the module loads on every engine version; the code below is 5.5+ only.
IMPLEMENT_MODULE(FDefaultModuleImpl, SplatterVaultServer)

#if SV_SERVER_ENGINE_SUPPORTED
DEFINE_LOG_CATEGORY(LogSplatterVaultServer);
#endif
