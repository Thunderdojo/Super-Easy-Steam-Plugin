// (C) 2026 Are "Thunder" Kristiansen.
// SPDX-License-Identifier: MIT
#include "SuperEasySteamPlugin.h"

#include "Modules/ModuleManager.h"
#include "Misc/CoreMisc.h"
#include "SESDedicatedGameServer.h"

#define LOCTEXT_NAMESPACE "FSuperEasySteamPluginModule"

void FSuperEasySteamPluginModule::StartupModule()
{
    if (IsRunningDedicatedServer())
    {
        DedicatedGameServer = new FSESDedicatedGameServer();
        DedicatedGameServer->Startup();
    }
}

void FSuperEasySteamPluginModule::ShutdownModule()
{
    if (DedicatedGameServer)
    {
        DedicatedGameServer->Shutdown();
        delete DedicatedGameServer;
        DedicatedGameServer = nullptr;
    }
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FSuperEasySteamPluginModule, SuperEasySteamPlugin)
