// Copyright (C) 2026 Are "Thunder" Kristiansen
#pragma once
#include <steam/steam_gameserver.h>
#include <steam/isteamnetworkingutils.h>
#include <steam/isteamnetworkingsockets.h>
namespace ses {
inline bool startServer(uint16 game, uint16 query, const char* version, SteamErrMsg& error) {
    return SteamGameServer_InitEx(0u, game, query, eServerModeAuthentication, version, &error)
        == k_ESteamAPIInitResult_OK;
}
inline void warmRelay() {
    if (auto* utils = SteamNetworkingUtils()) utils->InitRelayNetworkAccess();
}
}
