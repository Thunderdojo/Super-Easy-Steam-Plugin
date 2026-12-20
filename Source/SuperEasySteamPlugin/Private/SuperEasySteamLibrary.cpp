// SPDX-License-Identifier: MIT
#include "SuperEasySteamLibrary.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "SuperEasySteamSubsystem.h"

USuperEasySteamSubsystem* USuperEasySteamLibrary::GetSuperEasySteam(const UObject* WorldContextObject)
{
    if (!GEngine || !WorldContextObject)
    {
        return nullptr;
    }

    // Resolve through the caller so separate PIE worlds do not accidentally share
    // the same session lists, voice objects or Blueprint delegates.
    UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
    if (!World)
    {
        return nullptr;
    }

    UGameInstance* GameInstance = World->GetGameInstance();
    return GameInstance ? GameInstance->GetSubsystem<USuperEasySteamSubsystem>() : nullptr;
}
