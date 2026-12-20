// SPDX-License-Identifier: MIT
// Compile and link check only. Do not invoke the function.
#include "../Source/SuperEasySteamPlugin/Private/CoreSteam/Relay.h"
#include "../Source/SuperEasySteamPlugin/Private/CoreSteam/Server.h"
// Instantiate both callback registries against Valve's real headers. Compile and
// link this translation unit when changing SDK versions. The test deliberately
// has no main function and does not launch Steam or log on to a server.
struct CallbackCheck {
    void status(SteamNetConnectionStatusChangedCallback_t*) {}
    CCallback<CallbackCheck, SteamNetConnectionStatusChangedCallback_t, true> server{this, &CallbackCheck::status};
    CCallback<CallbackCheck, SteamNetConnectionStatusChangedCallback_t> client{this, &CallbackCheck::status};
};
void CheckSteamTypes() {
    CallbackCheck callbacks;
    SteamErrMsg error{};
    ses::startServer(7777,27015,"1.0",error);
    ses::warmRelay();
    ses::Relay link;
    SteamNetworkingUtils()->GetRelayNetworkStatus(nullptr);
    link.host(SteamGameServerNetworkingSockets(),8);
    link.join(SteamNetworkingSockets(),1);
    SteamNetConnectionStatusChangedCallback_t e{};
    link.change(e, [](uint64 id){return CSteamID(id).BIndividualAccount();});
    link.pump(7777);
}
