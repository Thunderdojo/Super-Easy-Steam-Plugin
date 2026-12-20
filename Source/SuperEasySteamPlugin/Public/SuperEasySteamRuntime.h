// (C) 2026 Are "Thunder" Kristiansen.
// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"

// Shared process-global Steamworks owner used by the feature layer and transport.
// SteamAPI_RunCallbacks is pumped once by the GameInstance subsystem.
namespace SESRuntime
{
    SUPEREASYSTEAMPLUGIN_API bool IsInitialized();
    SUPEREASYSTEAMPLUGIN_API bool TryInitialize();
    SUPEREASYSTEAMPLUGIN_API void Acquire();
    SUPEREASYSTEAMPLUGIN_API void Release();
    // GameServer API is independent of SteamAPI_Init; shared DLL loader only.
    SUPEREASYSTEAMPLUGIN_API bool EnsureApiLibraryLoaded();
}
