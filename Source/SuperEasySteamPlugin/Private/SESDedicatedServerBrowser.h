// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "SuperEasySteamTypes.h"
#if WITH_SUPEREASY_STEAM
THIRD_PARTY_INCLUDES_START
#include "steam/steam_api.h"
THIRD_PARTY_INCLUDES_END
#endif

class USuperEasySteamSubsystem;

#if WITH_SUPEREASY_STEAM
// One Steam master-list request at a time. The response object must outlive
// the request because Steam calls its virtual methods directly. Cancel before
// the client API shuts down, including when the menu is closed mid-search.
class FSESDedicatedServerBrowser final : public ISteamMatchmakingServerListResponse
{
public:
    explicit FSESDedicatedServerBrowser(USuperEasySteamSubsystem* InOwner) : Owner(InOwner) {}
    ~FSESDedicatedServerBrowser();
    bool Find(int32 MaxResults);
    void Tick();
    void Cancel();

    virtual void ServerResponded(HServerListRequest HRequest, int iServer) override;
    virtual void ServerFailedToRespond(HServerListRequest HRequest, int iServer) override;
    virtual void RefreshComplete(HServerListRequest HRequest, EMatchMakingServerResponse Response) override;
private:
    USuperEasySteamSubsystem* Owner = nullptr;
    HServerListRequest Request = nullptr;
    bool bCompleted = false;
    bool bSuccessful = false;
    int32 Limit = 50;
    FString GameName;
    TArray<FSESSteamServerInfo> Results;
};
#else
class FSESDedicatedServerBrowser
{
public:
    explicit FSESDedicatedServerBrowser(USuperEasySteamSubsystem*) {}
    bool Find(int32) { return false; }
    void Tick() {}
};
#endif
