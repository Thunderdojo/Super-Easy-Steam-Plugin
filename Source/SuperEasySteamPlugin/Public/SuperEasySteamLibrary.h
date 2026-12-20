// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "SuperEasySteamLibrary.generated.h"

class USuperEasySteamSubsystem;

UCLASS()
class SUPEREASYSTEAMPLUGIN_API USuperEasySteamLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    /** Returns the subsystem for this world. It can be null outside a running game. Use Is Steam Logged On to check connectivity. */
    UFUNCTION(BlueprintPure, Category="Super Easy Steam", meta=(WorldContext="WorldContextObject", DisplayName="Get Super Easy Steam"))
    static USuperEasySteamSubsystem* GetSuperEasySteam(const UObject* WorldContextObject);
};
