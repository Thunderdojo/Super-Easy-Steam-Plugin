// SPDX-License-Identifier: MIT
#include "Modules/ModuleManager.h"
#include "SuperEasySteamRuntime.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreMisc.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogSESBootstrap, Log, All);

// This module uses Core only. Do not create UObjects, relay sockets, or
// callbacks here. The existing GameInstance subsystem still owns those.
class FSuperEasySteamBootstrapModule final : public IModuleInterface
{
public:
    virtual void StartupModule() override
    {
#if WITH_SES_BOOTSTRAP && !UE_SERVER
        const TCHAR* Cmd = FCommandLine::Get();
        if (IsRunningDedicatedServer() || IsRunningCommandlet() ||
            FParse::Param(Cmd, TEXT("server")) || FParse::Param(Cmd, TEXT("nullrhi")) ||
            FParse::Param(Cmd, TEXT("NoSteam")) || FParse::Param(Cmd, TEXT("SESLateSteam")))
        {
            return;
        }
#if WITH_EDITOR
        // A separate UnrealEditor -game process is Standalone. Leave regular
        // editor sessions (including in-process PIE) on their original path.
        if (!FParse::Param(Cmd, TEXT("game"))) return;
#endif
        if (!GConfig || GEngineIni.IsEmpty())
        {
            UE_LOG(LogSESBootstrap, Warning, TEXT("Engine config unavailable. Deferring Steam to GameInstance."));
            return;
        }
        bool bEnabled = true;
        GConfig->GetBool(TEXT("OnlineSubsystem"), TEXT("bUsesSteam"), bEnabled, GEngineIni);
        GConfig->GetBool(TEXT("SuperEasySteam"), TEXT("bUseSteam"), bEnabled, GEngineIni);
        if (!bEnabled) return;

        UE_LOG(LogSESBootstrap, Log, TEXT("PostConfigInit: acquiring Steam client before graphics startup."));
        SESRuntime::Acquire();
        bAcquired = true;
        if (!SESRuntime::IsInitialized())
        {
            UE_LOG(LogSESBootstrap, Warning, TEXT("Early Steam init failed. GameInstance will retry. Overlay may be unavailable."));
        }
#endif
    }

    virtual void ShutdownModule() override
    {
        if (bAcquired)
        {
            SESRuntime::Release();
            bAcquired = false;
        }
    }

    virtual bool SupportsDynamicReloading() override { return false; }

private:
    bool bAcquired = false;
};

IMPLEMENT_MODULE(FSuperEasySteamBootstrapModule, SuperEasySteamBootstrap)
