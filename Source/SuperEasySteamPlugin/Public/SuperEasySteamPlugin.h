// SPDX-License-Identifier: MIT
#pragma once

#include "Modules/ModuleManager.h"

class FSESDedicatedGameServer;

// Dedicated server registration lives for the process, across map changes.
// Client session state belongs to USuperEasySteamSubsystem instead.
class FSuperEasySteamPluginModule final : public IModuleInterface
{
public:
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;
private:
    FSESDedicatedGameServer* DedicatedGameServer = nullptr;
};
