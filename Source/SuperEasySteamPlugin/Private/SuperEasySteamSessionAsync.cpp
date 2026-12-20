// (C) 2026 Are "Thunder" Kristiansen.
// SPDX-License-Identifier: MIT
#include "SuperEasySteamSessionAsync.h"

#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "SuperEasySteamSubsystem.h"

namespace
{
    USuperEasySteamSubsystem* ResolveSubsystem(APlayerController* PlayerController)
    {
        if (!PlayerController)
        {
            return nullptr;
        }
        UGameInstance* GameInstance = PlayerController->GetGameInstance();
        return GameInstance ? GameInstance->GetSubsystem<USuperEasySteamSubsystem>() : nullptr;
    }
}

USESCreateSteamSessionProxy* USESCreateSteamSessionProxy::CreateSteamSession(
    APlayerController* InPlayerController,
    int32 InPublicConnections,
    bool UseLAN,
    bool UseLobbiesIfAvailable,
    const FString& InServerName,
    const FString& InMapName)
{
    USESCreateSteamSessionProxy* Proxy = NewObject<USESCreateSteamSessionProxy>();
    Proxy->PlayerController = InPlayerController;
    Proxy->PublicConnections = InPublicConnections;
    Proxy->bUseLAN = UseLAN;
    Proxy->bUseLobbiesIfAvailable = UseLobbiesIfAvailable;
    Proxy->ServerName = InServerName;
    Proxy->MapName = InMapName;
    if (InPlayerController)
    {
        Proxy->RegisterWithGameInstance(InPlayerController);
    }
    return Proxy;
}

void USESCreateSteamSessionProxy::Activate()
{
    Subsystem = ResolveSubsystem(PlayerController);
    if (!Subsystem)
    {
        Finish(false);
        return;
    }

    Subsystem->OnSessionHosted.AddDynamic(this, &USESCreateSteamSessionProxy::HandleHosted);

    // LAN and non-lobby paths do not need the direct Steamworks API to be ready.
    if (bUseLAN || !bUseLobbiesIfAvailable || Subsystem->IsSteamReady())
    {
        StartOperation();
    }
    else
    {
        Subsystem->OnSteamReady.AddDynamic(this, &USESCreateSteamSessionProxy::HandleSteamReady);
    }
}

void USESCreateSteamSessionProxy::StartOperation()
{
    if (bFinished || !Subsystem)
    {
        return;
    }
    Subsystem->OnSteamReady.RemoveDynamic(this, &USESCreateSteamSessionProxy::HandleSteamReady);
    if (!Subsystem->CreateSession(PlayerController, PublicConnections, bUseLAN, bUseLobbiesIfAvailable, ServerName, MapName) && !bFinished)
    {
        Finish(false);
    }
}

void USESCreateSteamSessionProxy::HandleSteamReady()
{
    StartOperation();
}

void USESCreateSteamSessionProxy::HandleHosted(bool bSuccess, const FString& LobbyId, const FString& Error)
{
    Finish(bSuccess);
}

void USESCreateSteamSessionProxy::Cleanup()
{
    if (Subsystem)
    {
        Subsystem->OnSteamReady.RemoveDynamic(this, &USESCreateSteamSessionProxy::HandleSteamReady);
        Subsystem->OnSessionHosted.RemoveDynamic(this, &USESCreateSteamSessionProxy::HandleHosted);
    }
}

void USESCreateSteamSessionProxy::Finish(bool bSuccess)
{
    if (bFinished)
    {
        return;
    }
    bFinished = true;
    Cleanup();
    if (bSuccess)
    {
        OnSuccess.Broadcast();
    }
    else
    {
        OnFailure.Broadcast();
    }
    SetReadyToDestroy();
}

USESFindSteamSessionsProxy* USESFindSteamSessionsProxy::FindSteamSessions(
    APlayerController* InPlayerController,
    int32 InMaxResults,
    bool UseLAN,
    bool UseLobbies,
    ESESSteamLobbyDistance Distance)
{
    USESFindSteamSessionsProxy* Proxy = NewObject<USESFindSteamSessionsProxy>();
    Proxy->PlayerController = InPlayerController;
    Proxy->MaxResults = InMaxResults;
    Proxy->bUseLAN = UseLAN;
    Proxy->bUseLobbies = UseLobbies;
    Proxy->SearchDistance = Distance;
    if (InPlayerController)
    {
        Proxy->RegisterWithGameInstance(InPlayerController);
    }
    return Proxy;
}

void USESFindSteamSessionsProxy::Activate()
{
    Subsystem = ResolveSubsystem(PlayerController);
    if (!Subsystem)
    {
        Finish(false, TArray<FSESSteamServerInfo>());
        return;
    }

    Subsystem->OnSessionsFound.AddDynamic(this, &USESFindSteamSessionsProxy::HandleFound);
    if (bUseLAN || !bUseLobbies || Subsystem->IsSteamReady())
    {
        StartOperation();
    }
    else
    {
        Subsystem->OnSteamReady.AddDynamic(this, &USESFindSteamSessionsProxy::HandleSteamReady);
    }
}

void USESFindSteamSessionsProxy::StartOperation()
{
    if (bFinished || !Subsystem)
    {
        return;
    }
    Subsystem->OnSteamReady.RemoveDynamic(this, &USESFindSteamSessionsProxy::HandleSteamReady);
    if (!Subsystem->FindSessions(PlayerController, MaxResults, bUseLAN, bUseLobbies, SearchDistance) && !bFinished)
    {
        Finish(false, TArray<FSESSteamServerInfo>());
    }
}

void USESFindSteamSessionsProxy::HandleSteamReady()
{
    StartOperation();
}

void USESFindSteamSessionsProxy::HandleFound(bool bSuccess, const TArray<FSESSteamServerInfo>& Servers, const FString& Error)
{
    Finish(bSuccess, Servers);
}

void USESFindSteamSessionsProxy::Cleanup()
{
    if (Subsystem)
    {
        Subsystem->OnSteamReady.RemoveDynamic(this, &USESFindSteamSessionsProxy::HandleSteamReady);
        Subsystem->OnSessionsFound.RemoveDynamic(this, &USESFindSteamSessionsProxy::HandleFound);
    }
}

void USESFindSteamSessionsProxy::Finish(bool bSuccess, const TArray<FSESSteamServerInfo>& Results)
{
    if (bFinished)
    {
        return;
    }
    bFinished = true;
    Cleanup();
    if (bSuccess)
    {
        OnSuccess.Broadcast(Results);
    }
    else
    {
        OnFailure.Broadcast(Results);
    }
    SetReadyToDestroy();
}

USESJoinSteamSessionProxy* USESJoinSteamSessionProxy::JoinSteamSession(
    APlayerController* InPlayerController,
    const FSESSteamServerInfo& InSearchResult)
{
    USESJoinSteamSessionProxy* Proxy = NewObject<USESJoinSteamSessionProxy>();
    Proxy->PlayerController = InPlayerController;
    Proxy->SearchResult = InSearchResult;
    if (InPlayerController)
    {
        Proxy->RegisterWithGameInstance(InPlayerController);
    }
    return Proxy;
}

void USESJoinSteamSessionProxy::Activate()
{
    Subsystem = ResolveSubsystem(PlayerController);
    if (!Subsystem)
    {
        Finish(false);
        return;
    }

    Subsystem->OnSessionJoined.AddDynamic(this, &USESJoinSteamSessionProxy::HandleJoined);
    if (SearchResult.Backend != ESESSessionBackend::SteamLobby || Subsystem->IsSteamReady())
    {
        StartOperation();
    }
    else
    {
        Subsystem->OnSteamReady.AddDynamic(this, &USESJoinSteamSessionProxy::HandleSteamReady);
    }
}

void USESJoinSteamSessionProxy::StartOperation()
{
    if (bFinished || !Subsystem)
    {
        return;
    }
    Subsystem->OnSteamReady.RemoveDynamic(this, &USESJoinSteamSessionProxy::HandleSteamReady);
    if (!Subsystem->JoinSession(PlayerController, SearchResult) && !bFinished)
    {
        Finish(false);
    }
}

void USESJoinSteamSessionProxy::HandleSteamReady()
{
    StartOperation();
}

void USESJoinSteamSessionProxy::HandleJoined(bool bSuccess, const FString& LobbyId, const FString& ConnectString, const FString& Error)
{
    Finish(bSuccess);
}

void USESJoinSteamSessionProxy::Cleanup()
{
    if (Subsystem)
    {
        Subsystem->OnSteamReady.RemoveDynamic(this, &USESJoinSteamSessionProxy::HandleSteamReady);
        Subsystem->OnSessionJoined.RemoveDynamic(this, &USESJoinSteamSessionProxy::HandleJoined);
    }
}

void USESJoinSteamSessionProxy::Finish(bool bSuccess)
{
    if (bFinished)
    {
        return;
    }
    bFinished = true;
    Cleanup();
    if (bSuccess)
    {
        OnSuccess.Broadcast();
    }
    else
    {
        OnFailure.Broadcast();
    }
    SetReadyToDestroy();
}
