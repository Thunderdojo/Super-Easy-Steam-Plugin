// (C) 2026 Are "Thunder" Kristiansen. All Rights Reserved.
#pragma once

#include "Modules/ModuleManager.h"

class FSESDedicatedGameServer;

class FSuperEasySteamPluginModule final : public IModuleInterface
{
public:
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;
private:
    FSESDedicatedGameServer* DedicatedGameServer = nullptr;
};
