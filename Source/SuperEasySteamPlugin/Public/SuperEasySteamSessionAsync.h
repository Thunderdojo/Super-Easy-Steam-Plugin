// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "SuperEasySteamTypes.h"
#include "SuperEasySteamSessionAsync.generated.h"

class APlayerController;
class USuperEasySteamSubsystem;

// Each async node wraps one request. Update both the factory signature and its
// CPP_Default metadata when changing a Blueprint pin default.
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSESCreateSessionAsyncDelegate);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSESFindSessionsAsyncDelegate, const TArray<FSESSteamServerInfo>&, Results);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSESJoinSessionAsyncDelegate);

/**
 * Create Session style node for Super Easy Steam.
 * It intentionally mirrors Unreal's familiar Blueprint session flow.
 * On Success does NOT open a level; open your host map with ?listen yourself.
 */
UCLASS()
class SUPEREASYSTEAMPLUGIN_API USESCreateSteamSessionProxy : public UBlueprintAsyncActionBase
{
    GENERATED_BODY()

public:
    UPROPERTY(BlueprintAssignable)
    FSESCreateSessionAsyncDelegate OnSuccess;

    UPROPERTY(BlueprintAssignable)
    FSESCreateSessionAsyncDelegate OnFailure;

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Sessions",
        meta=(BlueprintInternalUseOnly="true", DisplayName="Create Steam Session",
              CPP_Default_PublicConnections="4", CPP_Default_UseLAN="false",
              CPP_Default_UseLobbiesIfAvailable="true", CPP_Default_ServerName="Steam Server"))
    static USESCreateSteamSessionProxy* CreateSteamSession(
        APlayerController* PlayerController,
        int32 PublicConnections,
        bool UseLAN,
        bool UseLobbiesIfAvailable,
        const FString& ServerName,
        const FString& MapName);

    virtual void Activate() override;

private:
    UPROPERTY()
    APlayerController* PlayerController = nullptr;

    UPROPERTY()
    USuperEasySteamSubsystem* Subsystem = nullptr;

    int32 PublicConnections = 4;
    bool bUseLAN = false;
    bool bUseLobbiesIfAvailable = true;
    FString ServerName;
    FString MapName;
    bool bFinished = false;

    void StartOperation();
    void Cleanup();
    void Finish(bool bSuccess);

    UFUNCTION()
    void HandleSteamReady();

    UFUNCTION()
    void HandleHosted(bool bSuccess, const FString& LobbyId, const FString& Error);
};

/** Find Session style node returning Super Easy Steam's own server result struct. */
UCLASS()
class SUPEREASYSTEAMPLUGIN_API USESFindSteamSessionsProxy : public UBlueprintAsyncActionBase
{
    GENERATED_BODY()

public:
    UPROPERTY(BlueprintAssignable)
    FSESFindSessionsAsyncDelegate OnSuccess;

    UPROPERTY(BlueprintAssignable)
    FSESFindSessionsAsyncDelegate OnFailure;

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Sessions",
        meta=(BlueprintInternalUseOnly="true", DisplayName="Find Steam Sessions",
              CPP_Default_MaxResults="50", CPP_Default_UseLAN="false", CPP_Default_UseLobbies="true", CPP_Default_Distance="Worldwide"))
    static USESFindSteamSessionsProxy* FindSteamSessions(
        APlayerController* PlayerController,
        int32 MaxResults,
        bool UseLAN,
        bool UseLobbies,
        ESESSteamLobbyDistance Distance = ESESSteamLobbyDistance::Worldwide);

    virtual void Activate() override;

private:
    UPROPERTY()
    APlayerController* PlayerController = nullptr;

    UPROPERTY()
    USuperEasySteamSubsystem* Subsystem = nullptr;

    int32 MaxResults = 50;
    bool bUseLAN = false;
    bool bUseLobbies = true;
    ESESSteamLobbyDistance SearchDistance = ESESSteamLobbyDistance::Worldwide;
    bool bFinished = false;

    void StartOperation();
    void Cleanup();
    void Finish(bool bSuccess, const TArray<FSESSteamServerInfo>& Results);

    UFUNCTION()
    void HandleSteamReady();

    UFUNCTION()
    void HandleFound(bool bSuccess, const TArray<FSESSteamServerInfo>& Servers, const FString& Error);
};

/** Pass a result from the latest search. Success reports the session join before gameplay login is confirmed. */
UCLASS()
class SUPEREASYSTEAMPLUGIN_API USESJoinSteamSessionProxy : public UBlueprintAsyncActionBase
{
    GENERATED_BODY()

public:
    UPROPERTY(BlueprintAssignable)
    FSESJoinSessionAsyncDelegate OnSuccess;

    UPROPERTY(BlueprintAssignable)
    FSESJoinSessionAsyncDelegate OnFailure;

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Sessions",
        meta=(BlueprintInternalUseOnly="true", DisplayName="Join Steam Session"))
    static USESJoinSteamSessionProxy* JoinSteamSession(
        APlayerController* PlayerController,
        const FSESSteamServerInfo& SearchResult);

    virtual void Activate() override;

private:
    UPROPERTY()
    APlayerController* PlayerController = nullptr;

    UPROPERTY()
    USuperEasySteamSubsystem* Subsystem = nullptr;

    FSESSteamServerInfo SearchResult;
    bool bFinished = false;

    void StartOperation();
    void Cleanup();
    void Finish(bool bSuccess);

    UFUNCTION()
    void HandleSteamReady();

    UFUNCTION()
    void HandleJoined(bool bSuccess, const FString& LobbyId, const FString& ConnectString, const FString& Error);
};
