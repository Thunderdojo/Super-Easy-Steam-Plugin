// SPDX-License-Identifier: MIT
#pragma once
#include <steam/steam_gameserver.h>
#include <steam/isteamnetworkingutils.h>
#include <steam/isteamnetworkingsockets.h>
namespace ses {
// Steamworks 1.60 uses InitEx with separate game and query ports. The error buffer
// belongs to the caller so the engine adapter can report the original SDK diagnostic.
inline bool startServer(uint16 game, uint16 query, const char* version, SteamErrMsg& error) {
    return SteamGameServer_InitEx(0u, game, query, eServerModeAuthentication, version, &error)
        == k_ESteamAPIInitResult_OK;
}
// Start route discovery while the game is still preparing the session. Completion
// is asynchronous. The adapter reports availability through GetRelayNetworkStatus.
inline void warmRelay() {
    if (auto* utils = SteamNetworkingUtils()) utils->InitRelayNetworkAccess();
}
}
