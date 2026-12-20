// SPDX-License-Identifier: MIT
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
    // Both ends must agree on this Steam service number. It is independent of the Unreal
    // game port, the server browser query port and the local UDP ports allocated per peer.
    static constexpr int virtualPort = 1738;
    static SteamNetworkingConfigValue_t relayOption() {
        SteamNetworkingConfigValue_t opt{};
        // Apply the same no-ICE policy when listening and dialing. Changing just one end
        // can make peers disagree about which network paths are available.
        opt.SetInt32(k_ESteamNetworkingConfig_P2P_Transport_ICE_Enable, 0);
        return opt;
    }
    // Starting a new session tears down the previous one. A poll group lets one receive
    // call fetch traffic for many clients while retaining each message's connection ID.
    bool begin(ISteamNetworkingSockets* sockets) {
        stop();
        sent = received = dropped = 0;
        failed = false;
        api = sockets;
        if (api) group = api->CreatePollGroup();
        return group != 0;
    }
    // Reserve a local endpoint before accepting a remote peer. Outgoing connections join
    // the poll group here. Incoming ones join in change() after Steam accepts them.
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
    // Call before shutting down Steamworks. The API pointer is borrowed and must remain
    // valid while we close the peers, their listener and finally the poll group.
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
    // Return the loopback port for ClientTravel. Steam connects asynchronously. Keep
    // Unreal's first datagrams in the socket queue until the Connected callback arrives.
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
    // Steam delivers callbacks for other sockets too. Accept only new connections on
    // our listener and apply the caller's admission policy before allocating a peer.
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
            // A host keeps serving the remaining players. A client has lost its only server.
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
    // Run once per game tick. A zero server port pauses delivery while the world has
    // no listen driver. The client learns its own return port inside LocalPort::read.
    void pump(std::uint16_t serverPort) {
        if (!active()) return;
        if (listener && gamePort != serverPort) {
            gamePort = serverPort;
            for (auto& p : peers) p.second.udp.setTarget(gamePort);
        }
        const auto now = Clock::now();
        SteamNetworkingMessage_t* batch[32];
        // Bound work per tick to 64 batches of 32. Release every message, even if the
        // peer disappeared between queuing the message and dispatching its callback.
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
            // Increment before erasing a timed-out peer. The timeout measures time since
            // the local game sent a packet, so incoming traffic alone cannot retain a slot.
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
                // One UDP datagram becomes one Steam message. Unreal handles reliable RPCs
                // and packet loss. Making this stream reliable could delay later movement
                // updates behind an older packet awaiting retransmission.
                if (api->SendMessageToConnection(entry.first, bytes, static_cast<std::uint32_t>(n),
                    k_nSteamNetworkingSend_UnreliableNoNagle, nullptr) == k_EResultOK) ++sent;
                else ++dropped;
            }
        }
    }
};
}
