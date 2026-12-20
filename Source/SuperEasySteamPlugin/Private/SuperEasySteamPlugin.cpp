// SPDX-License-Identifier: MIT
#include "SuperEasySteamPlugin.h"

#include "Modules/ModuleManager.h"
#include "Misc/CoreMisc.h"
#include "SESDedicatedGameServer.h"

#define LOCTEXT_NAMESPACE "FSuperEasySteamPluginModule"

void FSuperEasySteamPluginModule::StartupModule()
{
    // A listen host uses the player's Steam client. Only a dedicated process needs
    // an independent GameServer login and a ticker for its callbacks.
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
