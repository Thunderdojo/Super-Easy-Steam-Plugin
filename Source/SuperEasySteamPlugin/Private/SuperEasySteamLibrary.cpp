// (C) 2026 Are "Thunder" Kristiansen.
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

    UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
    if (!World)
    {
        return nullptr;
    }

    UGameInstance* GameInstance = World->GetGameInstance();
    return GameInstance ? GameInstance->GetSubsystem<USuperEasySteamSubsystem>() : nullptr;
}
