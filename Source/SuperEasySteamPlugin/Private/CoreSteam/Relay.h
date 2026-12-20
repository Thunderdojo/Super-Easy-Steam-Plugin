// Copyright (C) 2026 Are "Thunder" Kristiansen
#pragma once
#include "LocalPort.h"
#include <unordered_map>
#include <chrono>
#ifndef SES_TEST_API
#include <steam/steam_api.h>
#include <steam/isteamnetworkingsockets.h>
#include <steam/isteamnetworkingutils.h>
#endif

namespace ses {
// Single owner, all calls on the thread that dispatches Steam callbacks.
// Each remote connection has its own local source port, preserving UE's
// address/connection mapping and its connectionless challenge exchange.
class Relay final {
    using Clock = std::chrono::steady_clock;
    struct Peer {
        LocalPort udp;
        std::uint64_t id = 0;
        bool ready = false;
        Clock::time_point last = Clock::now();
    };
    std::unordered_map<HSteamNetConnection, Peer> peers;
    ISteamNetworkingSockets* api = nullptr;
    HSteamListenSocket listener = 0;
    HSteamNetPollGroup group = 0;
    std::uint16_t gamePort = 0;
    std::size_t limit = 0;
    static constexpr int virtualPort = 1738;
    static SteamNetworkingConfigValue_t relayOption() {
        SteamNetworkingConfigValue_t opt{};
        opt.SetInt32(k_ESteamNetworkingConfig_P2P_Transport_ICE_Enable, 0);
        return opt;
    }
    bool begin(ISteamNetworkingSockets* sockets) {
        stop();
        sent = received = dropped = 0;
        failed = false;
        api = sockets;
        if (api) group = api->CreatePollGroup();
        return group != 0;
    }
    bool add(HSteamNetConnection h, std::uint64_t id) {
        if (!h || !id || peers.size() >= limit || peers.count(h)) return false;
        for (const auto& p : peers) if (p.second.id == id) return false;
        auto& peer = peers[h];
        peer.id = id;
        if (peer.udp.open(gamePort) && (listener || api->SetConnectionPollGroup(h, group))) return true;
        peers.erase(h);
        return false;
    }
    void closePeer(HSteamNetConnection h) {
        peers.erase(h);
        api->CloseConnection(h, 1000, "SES end", false);
    }
public:
    std::uint64_t sent = 0, received = 0, dropped = 0;
    bool failed = false;
    Relay() = default;
    Relay(const Relay&) = delete;
    Relay& operator=(const Relay&) = delete;
    ~Relay() { stop(); }
    bool hosting() const { return listener != 0; }
    bool active() const { return hosting() || !peers.empty(); }
    std::size_t count() const { return peers.size(); }
    void stop() {
        while (!peers.empty()) closePeer(peers.begin()->first);
        if (listener) api->CloseListenSocket(listener);
        if (group) api->DestroyPollGroup(group);
        group = listener = gamePort = 0;
        api = nullptr;
        failed = false;
    }
    bool host(ISteamNetworkingSockets* sockets, std::size_t maxPeers) {
        if (!begin(sockets)) return false;
        limit = maxPeers;
        auto opt = relayOption();
        listener = api->CreateListenSocketP2P(virtualPort, 1, &opt);
        if (!listener) stop();
        return hosting();
    }
    std::uint16_t join(ISteamNetworkingSockets* sockets, std::uint64_t id) {
        if (!id || !begin(sockets)) return 0;
        limit = 1;
        SteamNetworkingIdentity remote{};
        remote.SetSteamID64(id);
        auto opt = relayOption();
        const auto h = api->ConnectP2P(remote, virtualPort, 1, &opt);
        if (add(h, id)) return peers.at(h).udp.port();
        if (h) closePeer(h);
        stop();
        return 0;
    }
    template<class Allow>
    void change(const SteamNetConnectionStatusChangedCallback_t& e, Allow allowed) {
        if (!api) return;
        const auto h = e.m_hConn;
        const auto state = e.m_info.m_eState;
        if (listener && e.m_info.m_hListenSocket == listener &&
            e.m_eOldState == k_ESteamNetworkingConnectionState_None &&
            state == k_ESteamNetworkingConnectionState_Connecting && !peers.count(h)) {
            const auto id = e.m_info.m_identityRemote.GetSteamID64();
            if (!allowed(id) || !add(h, id) || api->AcceptConnection(h) != k_EResultOK ||
                !api->SetConnectionPollGroup(h, group))
                closePeer(h);
            return;
        }
        auto it = peers.find(h);
        if (it == peers.end()) return;
        if (state == k_ESteamNetworkingConnectionState_Connected) it->second.ready = true;
        if (state == k_ESteamNetworkingConnectionState_ClosedByPeer ||
            state == k_ESteamNetworkingConnectionState_ProblemDetectedLocally) {
            closePeer(h);
            failed = !listener;
        }
    }
    template<class Allow> void prune(Allow allowed) {
        if (!listener) return;
        for (auto i = peers.begin(); i != peers.end();) {
            auto p = i++;
            if (!allowed(p->second.id)) closePeer(p->first);
        }
    }
    void pump(std::uint16_t serverPort) {
        if (!active()) return;
        if (listener && gamePort != serverPort) {
            gamePort = serverPort;
            for (auto& p : peers) p.second.udp.setTarget(gamePort);
        }
        const auto now = Clock::now();
        SteamNetworkingMessage_t* batch[32];
        for (int pass = 0; pass < 64; ++pass) {
            const int n = api->ReceiveMessagesOnPollGroup(group, batch, 32);
            for (int i = 0; i < n; ++i) {
                auto* m = batch[i];
                auto p = peers.find(m->m_conn);
                if (p != peers.end() && p->second.ready &&
                    p->second.udp.deliver(m->m_pData, m->m_cbSize)) ++received;
                else ++dropped;
                m->Release();
            }
            if (n < 32) break;
        }
        char bytes[65536];
        for (auto it = peers.begin(); it != peers.end();) {
            auto& entry = *it++;
            auto& peer = entry.second;
            if (now - peer.last > std::chrono::seconds(120)) {
                closePeer(entry.first);
                failed = !listener;
                continue;
            }
            if (!peer.ready || (listener && !gamePort)) continue;
            for (int i = 0; i < 128; ++i) {
                const int n = peer.udp.read(bytes, sizeof(bytes));
                if (n <= 0) break;
                peer.last = now;
                if (api->SendMessageToConnection(entry.first, bytes, static_cast<std::uint32_t>(n),
                    k_nSteamNetworkingSend_UnreliableNoNagle, nullptr) == k_EResultOK) ++sent;
                else ++dropped;
            }
        }
    }
};
}
