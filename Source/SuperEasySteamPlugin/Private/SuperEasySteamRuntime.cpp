// SPDX-License-Identifier: MIT
#include "SuperEasySteamRuntime.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreMisc.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

#if WITH_SUPEREASY_STEAM
THIRD_PARTY_INCLUDES_START
#include "steam/steam_api.h"
THIRD_PARTY_INCLUDES_END
#endif
#if WITH_SUPEREASY_STEAM
DEFINE_LOG_CATEGORY_STATIC(LogSuperEasySteamRuntime, Log, All);

namespace SESRuntime
{
    // Steamworks is process-global. PIE GameInstances and the relay
    // share this initialization and cannot shut each other down.
    static int32 References = 0;
    static bool bOwnsSteamApi = false;
#if PLATFORM_WINDOWS
    static void* SteamApiLibraryHandle = nullptr;
    static bool bReportedMissingDll = false;

    // IMPORTANT: Do not call ANY Steamworks import (including SteamUser() or
    // SteamUtils()) until this succeeds. MSVC's delay-load helper raises
    // 0xC06D007E if the DLL is missing when the first import is called.
    static bool LoadSteamApiDllIfRequired()
    {
        if (SteamApiLibraryHandle)
        {
            return true;
        }

        auto TryDll = [](const FString& Candidate) -> void*
        {
            if (!FPaths::FileExists(Candidate))
            {
                return nullptr;
            }
            void* Handle = FPlatformProcess::GetDllHandle(*Candidate);
            if (Handle)
            {
                UE_LOG(LogSuperEasySteamRuntime, Log, TEXT("Loaded Steamworks runtime from: %s"), *Candidate);
            }
            else
            {
                UE_LOG(LogSuperEasySteamRuntime, Warning, TEXT("Steamworks runtime exists but could not be loaded: %s"), *Candidate);
            }
            return Handle;
        };

// Build.cs picks a single SDK for headers, import library and runtime. Keep the
// DLL lookup in the same branch. Falling through to the other provider here could
// load a binary with a different interface version.
#if SES_ENGINE_STEAMWORKS
        const FString Root = FPaths::Combine(FPaths::EngineDir(), TEXT("Binaries"),
            TEXT("ThirdParty"), TEXT("Steamworks"));
        TArray<FString> Found;
        IFileManager::Get().FindFilesRecursive(Found, *Root, TEXT("steam_api64.dll"), true, false);
        for (const FString& Candidate : Found)
        {
            FString Path = Candidate;
            FPaths::NormalizeFilename(Path);
#ifdef STEAM_SDK_VER_PATH
            const FString ExpectedVersion = STEAM_SDK_VER_PATH;
            if (!Path.Contains(FString(TEXT("/")) + ExpectedVersion + TEXT("/"))) continue;
#else
            // Without a version hint, multiple installed versions are ambiguous.
            if (Found.Num() != 1) break;
#endif
            SteamApiLibraryHandle = TryDll(Path);
            if (SteamApiLibraryHandle) return true;
        }
        // Some packaging layouts flatten the engine runtime into the executable folder.
        if (Found.Num() == 0)
            SteamApiLibraryHandle = TryDll(FPaths::Combine(FPlatformProcess::BaseDir(), TEXT("steam_api64.dll")));
#else
        // UBT stages this private copy only for a fallback build.
        SteamApiLibraryHandle = TryDll(FPaths::Combine(FPlatformProcess::BaseDir(),
            TEXT("SESFallback"), TEXT("steam_api64.dll")));
#endif
        if (SteamApiLibraryHandle) return true;

        if (!bReportedMissingDll)
        {
            bReportedMissingDll = true;
            UE_LOG(LogSuperEasySteamRuntime, Error,
                TEXT("Cannot load the selected Steamworks DLL (engine provider=%d). Check the UE Steamworks installation "
                     "and staged runtime, then rebuild. Steam startup disabled."), SES_ENGINE_STEAMWORKS);
        }
        return false;
    }
#endif

    bool EnsureApiLibraryLoaded()
    {
#if PLATFORM_WINDOWS
        return LoadSteamApiDllIfRequired();
#else
        return true;
#endif
    }


    bool IsInitialized()
    {
        // Never probe SteamUtils()/SteamUser() here: this function is called
        // from StartupModule BEFORE the runtime DLL has necessarily been loaded.
        return bOwnsSteamApi;
    }

    bool TryInitialize()
    {
        // SteamAPI_Init is a client API, never initialize it in a dedicated server process.
        // Dedicated SteamGameServer_Init is handled independently by SESDedicatedGameServer.cpp.
        if (IsRunningDedicatedServer())
        {
            return false;
        }

        if (bOwnsSteamApi)
        {
            return true;
        }

#if PLATFORM_WINDOWS
        if (!LoadSteamApiDllIfRequired())
        {
            return false; // No delay-load call: avoid 0xC06D007E.
        }
#endif

        int32 AppId = 0;
        if (GConfig)
        {
            if (!GConfig->GetInt(TEXT("SuperEasySteam"), TEXT("SteamAppId"), AppId, GEngineIni))
            {
                GConfig->GetInt(TEXT("OnlineSubsystemSteam"), TEXT("SteamDevAppId"), AppId, GEngineIni);
            }
        }
        if (AppId > 0 && FPlatformMisc::GetEnvironmentVariable(TEXT("SteamAppId")).IsEmpty())
        {
            FPlatformMisc::SetEnvironmentVar(TEXT("SteamAppId"), *FString::FromInt(AppId));
        }

        if (SteamAPI_Init())
        {
            bOwnsSteamApi = true;
            UE_LOG(LogSuperEasySteamRuntime, Log, TEXT("SteamAPI_Init succeeded (AppID config: %d)"), AppId);
            return true;
        }
        UE_LOG(LogSuperEasySteamRuntime, Warning,
            TEXT("SteamAPI_Init failed (AppID config: %d). Check Steam client/login and AppID permissions."), AppId);
        return false;
    }

    // Count the owner even if initialization fails. A later tick retries without acquiring again.
    void Acquire()
    {
        ++References;
        TryInitialize();
    }

    void Release()
    {
        References = FMath::Max(0, References - 1);
        if (References == 0 && bOwnsSteamApi)
        {
            SteamAPI_Shutdown();
            bOwnsSteamApi = false;
        }
        // Deliberately retain the loaded Steamworks DLL until process exit:
        // unloading after MSVC delay imports have been resolved leaves cached
        // delay-load thunks pointing into an unloaded module on later PIE runs.
    }
}
#endif
#if !WITH_SUPEREASY_STEAM
namespace SESRuntime
{
    bool IsInitialized() { return false; }
    bool TryInitialize() { return false; }
    void Acquire() {}
    void Release() {}
    bool EnsureApiLibraryLoaded() { return false; }
}
#endif
