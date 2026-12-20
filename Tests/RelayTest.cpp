// SPDX-License-Identifier: MIT
// Separate test executable. No Valve libraries, no Unreal.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <string>
#include <vector>
#define SES_TEST_API
using HSteamNetConnection = unsigned;
using HSteamListenSocket = unsigned;
using HSteamNetPollGroup = unsigned;
enum {
    k_ESteamNetworkingConnectionState_None,
    k_ESteamNetworkingConnectionState_Connecting,
    k_ESteamNetworkingConnectionState_Connected,
    k_ESteamNetworkingConnectionState_ClosedByPeer,
    k_ESteamNetworkingConnectionState_ProblemDetectedLocally,
    k_EResultOK, k_nSteamNetworkingSend_UnreliableNoNagle,
    k_ESteamNetworkingConfig_P2P_Transport_ICE_Enable
};
struct SteamNetworkingIdentity {
    std::uint64_t id = 0;
    void SetSteamID64(std::uint64_t value) { id = value; }
    std::uint64_t GetSteamID64() const { return id; }
};
struct SteamNetworkingConfigValue_t {
    int ice = -1;
    void SetInt32(int key, int value) { assert(key == k_ESteamNetworkingConfig_P2P_Transport_ICE_Enable); ice = value; }
};
struct SteamNetConnectionStatusChangedCallback_t {
    unsigned m_hConn;
    struct { int m_eState; unsigned m_hListenSocket; SteamNetworkingIdentity m_identityRemote; } m_info;
    int m_eOldState = k_ESteamNetworkingConnectionState_None;
};
struct SteamNetworkingMessage_t {
    unsigned m_conn;
    std::string data;
    const void* m_pData;
    int m_cbSize;
    void Release() { delete this; }
};
// The mock delivers messages to the other endpoint's queue. The real LocalPort
// still sends UDP through the OS. This tests framing and peer lifetime without
// Steam credentials, relay routing, packet loss or an Unreal game world.
struct ISteamNetworkingSockets {
    std::deque<SteamNetworkingMessage_t*> inbox;
    std::vector<unsigned> closed;
    ISteamNetworkingSockets* other = nullptr;
    bool reject = false;
    unsigned groups = 0;
    unsigned CreatePollGroup() { return ++groups; }
    void DestroyPollGroup(unsigned) { --groups; }
    void CloseListenSocket(unsigned) {}
    unsigned CreateListenSocketP2P(int p,int n,SteamNetworkingConfigValue_t* o) {
        assert(p == 1738 && n == 1 && !o->ice); return 9;
    }
    unsigned ConnectP2P(SteamNetworkingIdentity id,int p,int n,SteamNetworkingConfigValue_t* o) {
        assert(id.id == 123 && p == 1738 && n == 1 && !o->ice); return 11;
    }
    int AcceptConnection(unsigned) { return reject ? -1 : k_EResultOK; }
    bool SetConnectionPollGroup(unsigned, unsigned) { return true; }
    void CloseConnection(unsigned h,int,const char*,bool) { closed.push_back(h); }
    int SendMessageToConnection(unsigned h, const void* d,unsigned n,int flags,void*) {
        assert(flags == k_nSteamNetworkingSend_UnreliableNoNagle);
        auto* m = new SteamNetworkingMessage_t{};
        m->m_conn = h; m->data.assign(static_cast<const char*>(d),n);
        m->m_pData = m->data.data(); m->m_cbSize = static_cast<int>(n);
        other->inbox.push_back(m);
        return k_EResultOK;
    }
    int ReceiveMessagesOnPollGroup(unsigned,SteamNetworkingMessage_t** out,int cap) {
        int n = 0;
        while (!inbox.empty() && n < cap) { out[n++] = inbox.front(); inbox.pop_front(); }
        return n;
    }
};
#include "../Source/SuperEasySteamPlugin/Private/CoreSteam/Relay.h"
int main() {
#ifdef _WIN32
    WSADATA w{};
    assert(WSAStartup(MAKEWORD(2,2), &w) == 0);
#endif
    ISteamNetworkingSockets a,b;
    a.other = &b; b.other = &a;
    ses::Relay client,server;
    ses::LocalPort game,player;
    assert(game.open(0));
    assert(!server.host(nullptr,2));
    assert(server.host(&b,2));
    const auto allowed = [](std::uint64_t id) { return id == 77 || id == 88; };
    const auto incoming = [&](unsigned h,unsigned id) {
        server.change({h,{k_ESteamNetworkingConnectionState_Connecting,9,{id}}},allowed);
    };
    incoming(5,44);
    assert(!server.count() && b.closed.back() == 5);
    b.reject = true; incoming(6,77); b.reject = false;
    assert(!server.count() && b.closed.back() == 6);
    auto port = client.join(&a,123);
    assert(port && player.open(port));
    incoming(11,77); incoming(12,77);
    assert(server.count() == 1 && b.closed.back()==12);
    incoming(13,88);
    assert(server.count() == 2);
    server.prune([](auto id){return id == 77;});
    assert(server.count() == 1 && b.closed.back()==13);
    client.change({11,{k_ESteamNetworkingConnectionState_Connected,0,{123}}},allowed);
    server.change({11,{k_ESteamNetworkingConnectionState_Connected,9,{77}}},allowed);
    char buf[4096];
    // Use varying lengths and embedded zero bytes to catch truncation or accidental
    // string handling. Exercise both directions so an incorrect return port fails too.
    for(int i=0; i<10000; ++i) {
        const std::string bytes(1+(i%1400),static_cast<char>(i));
        assert(player.deliver(bytes.data(),static_cast<int>(bytes.size())));
        client.pump(0); server.pump(game.port());
        int n = game.read(buf,sizeof(buf));
        assert(n == int(bytes.size()) && bytes == std::string(buf,n));
        assert(game.deliver(buf,n));
        server.pump(game.port()); client.pump(0);
        n = player.read(buf,sizeof(buf));
        assert(n == int(bytes.size()) && bytes == std::string(buf,n));
    }
    assert(client.sent==10000 && server.sent==10000 && !client.dropped && !server.dropped);
    client.change({11,{k_ESteamNetworkingConnectionState_ClosedByPeer,0,{123}}},allowed);
    assert(client.failed && !client.active());
    assert(client.join(&a,123) && !client.failed);
    client.stop(); server.stop();
    assert(!a.groups && !b.groups && !client.active() && !server.active());
    puts("PASS: 10000 binary round trips, real UDP loopback, mock Steam, admission, duplicates, pruning, close, reconnect and cleanup");
}
