// SPDX-License-Identifier: MIT
#include "SESRelay.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "IPAddress.h"
#if WITH_SUPEREASY_STEAM
#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#endif
THIRD_PARTY_INCLUDES_START
#include "CoreSteam/Relay.h"
#include "steam/steam_gameserver.h"
THIRD_PARTY_INCLUDES_END
#if PLATFORM_WINDOWS
#include "Windows/HideWindowsPlatformTypes.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogSESRelay, Log, All);

// Use the callback registry for the API that owns the socket. The server and client
// pumps are separate. Members are destroyed in reverse order, so both callback
// objects go away before Link closes its sockets.
struct FSESRelay::FState
{
    ses::Relay Link;
    uint64 Lobby = 0;
    bool Dedicated = false;
    float Age = 0;
    TUniquePtr<CCallback<FState, SteamNetConnectionStatusChangedCallback_t, true>> Server;
    TUniquePtr<CCallback<FState, SteamNetConnectionStatusChangedCallback_t>> Client;

    explicit FState(bool IsServer) : Dedicated(IsServer)
    {
        if (Dedicated)
            Server = MakeUnique<CCallback<FState, SteamNetConnectionStatusChangedCallback_t, true>>(this, &FState::Changed);
        else
            Client = MakeUnique<CCallback<FState, SteamNetConnectionStatusChangedCallback_t>>(this, &FState::Changed);
    }

    bool Allow(uint64 Id) const
    {
        if (!Id || !CSteamID(Id).BIndividualAccount()) return false;
        // A dedicated server has no lobby roster. This permits individual Steam accounts
        // subject to the peer limit. Add game-specific admission checks here if needed.
        // Steam ticket verification would require a separate authentication exchange.
        if (Dedicated) return true;
        auto* Match = SteamMatchmaking();
        if (!Lobby || !Match) return false;
        const CSteamID Room(Lobby);
        const int32 N = Match->GetNumLobbyMembers(Room);
        for (int32 I = 0; I < N; ++I)
            if (Match->GetLobbyMemberByIndex(Room, I).ConvertToUint64() == Id) return true;
        return false;
    }

    void Changed(SteamNetConnectionStatusChangedCallback_t* Event)
    {
        if (!Event) return;
        Link.change(*Event, [this](uint64 Id) { return Allow(Id); });
        if (Link.failed)
            UE_LOG(LogSESRelay, Warning, TEXT("Steam relay closed, reason %d"), Event->m_info.m_eEndReason);
    }
};

FSESRelay::~FSESRelay() { Reset(); }

void FSESRelay::Reset()
{
    if (State)
    {
        UE_LOG(LogSESRelay, Log, TEXT("Stopping %s"), *Status());
        delete State;
        State = nullptr;
    }
}

bool FSESRelay::Active() const { return State && State->Link.active(); }

FString FSESRelay::Status() const
{
    if (!State) return TEXT("Idle");
    // Availability describes Steam's relay network. Peer count includes handshakes.
    // The counters measure forwarded datagrams, not successful Unreal logins.
    const auto& Link = State->Link;
    const auto* Label = Link.hosting() ? TEXT("listener") : TEXT("client");
    int32 Availability = 0;
    if (auto* Utils = SteamNetworkingUtils()) Availability = static_cast<int32>(Utils->GetRelayNetworkStatus(nullptr));
    return FString::Printf(TEXT("SDR %s | availability %d | peers %d | sent %llu | received %llu | dropped %llu"),
        Label, Availability, static_cast<int32>(Link.count()),
        static_cast<unsigned long long>(Link.sent), static_cast<unsigned long long>(Link.received),
        static_cast<unsigned long long>(Link.dropped));
}

bool FSESRelay::Listen(uint64 Lobby, int32 Limit, bool Dedicated)
{
    Reset();
    State = new FState(Dedicated);
    State->Lobby = Lobby;
    if (auto* Utils = SteamNetworkingUtils()) Utils->InitRelayNetworkAccess();
    auto* Api = Dedicated ? SteamGameServerNetworkingSockets() : SteamNetworkingSockets();
    if (!State->Link.host(Api, static_cast<size_t>(FMath::Clamp(Limit, 1, 250))))
    {
        Reset();
        UE_LOG(LogSESRelay, Error, TEXT("Unable to open Steam relay listener."));
        return false;
    }
    UE_LOG(LogSESRelay, Log, TEXT("Steam relay listener created, virtual port 1738, ICE disabled."));
    return true;
}

uint16 FSESRelay::Connect(uint64 Remote)
{
    Reset();
    State = new FState(false);
    if (auto* Utils = SteamNetworkingUtils()) Utils->InitRelayNetworkAccess();
    const uint16 Port = State->Link.join(SteamNetworkingSockets(), Remote);
    if (!Port) Reset();
    return Port;
}

bool FSESRelay::Tick(UWorld* World, float Seconds)
{
    if (!State) return true;
    if (State->Link.failed) return false;
    uint16 Port = 0;
    if (State->Link.hosting() && World &&
        World->GetNetMode() == (State->Dedicated ? NM_DedicatedServer : NM_ListenServer))
    {
        if (UNetDriver* Driver = World->GetNetDriver())
        {
            // Read the actual bound port instead of assuming 7777. The driver can bind
            // a different port after a collision or a map change.
            auto Addr = Driver->GetLocalAddr();
            if (Addr.IsValid() && Addr->GetPort() > 0 && Addr->GetPort() <= 65535)
                Port = static_cast<uint16>(Addr->GetPort());
        }
    }
    State->Age += Seconds;
    if (State->Lobby && State->Age >= 2.f)
    {
        State->Age = 0.f;
        // Recheck membership after admission so a player who left the lobby cannot
        // keep forwarding indefinitely. Avoid scanning the roster for each packet.
        State->Link.prune([this](uint64 Id) { return State->Allow(Id); });
    }
    State->Link.pump(Port);
    return !State->Link.failed;
}
#endif
