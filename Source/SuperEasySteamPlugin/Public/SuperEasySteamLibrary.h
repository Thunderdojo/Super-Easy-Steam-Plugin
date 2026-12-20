// (C) 2026 Are "Thunder" Kristiansen. All Rights Reserved.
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
    UFUNCTION(BlueprintPure, Category="Super Easy Steam", meta=(WorldContext="WorldContextObject", DisplayName="Get Super Easy Steam"))
    static USuperEasySteamSubsystem* GetSuperEasySteam(const UObject* WorldContextObject);
};
