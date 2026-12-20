// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "SESRelay.h"
#include "Containers/Ticker.h"
#if WITH_SUPEREASY_STEAM
THIRD_PARTY_INCLUDES_START
#include "steam/steam_gameserver.h"
THIRD_PARTY_INCLUDES_END
#endif

// Runs only inside an actual Unreal dedicated-server process, independent of GameInstance.
// Steam registers the server. The Unreal IP driver receives packets either directly
// or through the local relay adapter, depending on the selected connection path.
class FSESDedicatedGameServer
{
public:
    void Startup();
    void Shutdown();
    bool IsInitialized() const { return bInitialized; }
    // Login alone does not guarantee that the relay listener opened. Check RelayStatus
    // before advertising a SteamID join option in a server administration panel.
    bool IsLoggedOn() const { return bLoggedOn; }
    FString RelayStatus() const { return Relay.Status(); }
    FString GetSteamId() const { return GameServerSteamId; }
private:
    FSESRelay Relay;
    bool bUseRelay = true;
    bool Tick(float DeltaSeconds);
    void UpdateAdvertisedState();
    bool InitializeGameServer();

    FTSTicker::FDelegateHandle TickerHandle;
    float RetrySeconds = 0.f;
    float MetadataSeconds = 0.f;
    bool bEnabled = false;
    bool bInitialized = false;
    bool bLoggedOn = false;
    FString GameServerSteamId;
    int32 AppId = 0;
    int32 GamePort = 7777;
    int32 QueryPort = 27015;
    int32 MaxPlayers = 16;
    FString GameName;
    FString ServerName;
    FString Version = TEXT("1.0.0");
    FString LastMap;
    int32 LastPlayers = -1;
#if WITH_SUPEREASY_STEAM
    void OnConnected(SteamServersConnected_t* Param);
    void OnConnectFailure(SteamServerConnectFailure_t* Param);
    void OnDisconnected(SteamServersDisconnected_t* Param);
    TUniquePtr<CCallback<FSESDedicatedGameServer, SteamServersConnected_t, true>> ConnectedCallback;
    TUniquePtr<CCallback<FSESDedicatedGameServer, SteamServerConnectFailure_t, true>> FailureCallback;
    TUniquePtr<CCallback<FSESDedicatedGameServer, SteamServersDisconnected_t, true>> DisconnectedCallback;
#endif
};

// Safe to call from GameInstance Blueprint getters; returns null outside dedicated.
FSESDedicatedGameServer* GetSESDedicatedGameServer();
