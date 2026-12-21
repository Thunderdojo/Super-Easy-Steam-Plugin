// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"

// Shared process-global Steamworks owner used by the feature layer and transport.
// The GameInstance ticker pumps client callbacks.
namespace SESRuntime
{
    // Reports client API ownership only. Check login and relay availability separately.
    SUPEREASYSTEAMBOOTSTRAP_API bool IsInitialized();
    SUPEREASYSTEAMBOOTSTRAP_API bool TryInitialize();
    // Pair every Acquire with Release, including failed startups. For retries use
    // TryInitialize directly so the reference count stays balanced.
    SUPEREASYSTEAMBOOTSTRAP_API void Acquire();
    SUPEREASYSTEAMBOOTSTRAP_API void Release();
    // GameServer API is independent of SteamAPI_Init; shared DLL loader only.
    SUPEREASYSTEAMBOOTSTRAP_API bool EnsureApiLibraryLoaded();
}
