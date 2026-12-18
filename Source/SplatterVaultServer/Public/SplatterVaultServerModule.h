// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

#if !SV_SERVER_ENGINE_SUPPORTED
#error "SplatterVaultServer needs Unreal Engine 5.5 or newer (redirect detection). The player module works on 5.3+."
#endif

DECLARE_LOG_CATEGORY_EXTERN(LogSplatterVaultServer, Log, All);
