// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"

// Shared process-global Steamworks owner used by the feature layer and transport.
// The GameInstance ticker pumps client callbacks.
namespace SESRuntime
{
    // Reports client API ownership only. Check login and relay availability separately.
    SUPEREASYSTEAMPLUGIN_API bool IsInitialized();
    SUPEREASYSTEAMPLUGIN_API bool TryInitialize();
    // Pair every Acquire with Release, including failed startups. For retries use
    // TryInitialize directly so the reference count stays balanced.
    SUPEREASYSTEAMPLUGIN_API void Acquire();
    SUPEREASYSTEAMPLUGIN_API void Release();
    // GameServer API is independent of SteamAPI_Init; shared DLL loader only.
    SUPEREASYSTEAMPLUGIN_API bool EnsureApiLibraryLoaded();
}
