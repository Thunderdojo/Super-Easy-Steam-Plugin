<img align="right" src="Resources/Icon128.png" width="96" height="96" alt="Super Easy Steam Plugin icon">

# Super Easy Steam Plugin

Build Steam multiplayer menus in Unreal Engine with Blueprint nodes for hosting, finding and joining games. Use the same nodes for local LAN sessions while developing, even when Steam is offline.

**Unreal Engine 5.7 · Windows 64-bit · C++ plugin with Blueprint support**

> **Development preview · v0.2.0-rc3**  
> Source available for testing. Build the plugin locally for your Unreal Engine installation.

RC3 starts Steam during `PostConfigInit` so the overlay can attach before graphics startup. [Overlay setup and Blueprint nodes](Docs/Overlay.md)

## Install from source

Close Unreal Editor. From the root of your C++ project, run

```sh
git clone https://github.com/Thunderdojo/Super-Easy-Steam-Plugin.git Plugins/SuperEasySteamPlugin
```

If you downloaded a ZIP, rename the extracted folder to `SuperEasySteamPlugin`. The descriptor should be at `Plugins/SuperEasySteamPlugin/SuperEasySteamPlugin.uplugin`.

Follow the [setup and upgrade guide](README_SETUP.md) to configure the AppID, game name and plugins before rebuilding your Editor target.

[Blueprint quick start](Docs/QuickStart.md) · [Dedicated servers](Docs/DedicatedServers.md) · [Multiplayer test plan](Docs/TestPlan.md)

## What’s working so far

RC3 was built and tested in UE 5.7 on Windows. Standalone Game displayed the Steam notification, Shift+Tab opened the overlay, and a hosted session appeared in the server browser. The transport core passed 10,000 local UDP round trips using a simulated Steam connection. It also compiled and linked against Steamworks SDK 1.60 on Linux.

**Still to verify** — live Steam Relay connections between separate networks, Unreal replication and travel over the relay, dedicated server joins, and voice chat between players.

## Features in RC3

| Area | What you can do |
| --- | --- |
| Sessions | Create and search Steam lobbies, filter by game name and search distance, join from a result, and disconnect |
| Local multiplayer | Use Unreal LAN sessions through the same Blueprint session nodes |
| Friends | Display Steam names and avatars and invite friends to a lobby |
| Progression | Read and update stats, unlock achievements, and submit leaderboard scores |
| DLC | Check ownership, installation status, and download progress |
| Voice | Enable optional lobby voice with push-to-talk and proximity modes |
| Dedicated servers | Experiment with server registration, discovery, SteamID joins, and direct IP connections |

## First multiplayer test

Use two PCs with separate Steam accounts. Both players need the same game build, Steam AppID and `GameName`. AppID `480` is shared by many developers, so pick a distinctive game name for your tests.

1. **Host** — Call `Create Steam Session`. On success, call `Open Level` with your gameplay map and set **Options** to `listen`.
2. **Find** — On the second PC, call `Find Steam Sessions`. Start with **Distance** set to **Worldwide** and display the returned server names.
3. **Join** — Pass the selected result directly to `Join Steam Session`. The plugin starts client travel automatically.
4. **Verify** — Check that the host sees the new player. Change a replicated variable on the server and confirm the client receives it. Use `Get Steam Relay Status` to inspect traffic counters.
5. **Leave** — Call `Disconnect Steam Session` and supply your main menu map.

### Switch between Steam and LAN

For a development menu, evaluate `Is Steam Logged On` when the player clicks **Host** or **Find**. Use the result to select the session settings.

| Mode | Use LAN | Use Lobbies If Available (Create) | Use Lobbies (Find) |
| --- | --- | --- | --- |
| Steam | Off | On | On |
| LAN | On | Off | Off |

The join node reads the connection type from the search result. LAN discovery is limited to the local network.

## How the relay works

Unreal’s standard `IpNetDriver` handles the game connection, handshake, replication and RPCs. A local UDP adapter forwards packets through Valve’s SteamNetworkingSockets API. Each remote player gets a separate local endpoint.

Steam lobby gameplay uses **Steam Datagram Relay** with direct ICE connections disabled. The goal is to let players host without forwarding a game port on their router. Keep the firewall enabled. Steam still needs outbound connectivity.

For dedicated servers, joining by SteamID skips the public server browser. Browser discovery can require a reachable query port. Direct IP connections have separate network requirements.

## Build requirements

- Unreal Engine 5.7 and a Win64 C++ build toolchain.
- Unreal’s bundled Steamworks SDK takes priority. A separate local SDK is optional if the engine module or headers are missing.
- Enable `OnlineSubsystem`, `OnlineSubsystemUtils` and `OnlineSubsystemNull`. Disable `OnlineSubsystemSteam`, `SteamSockets` and `SteamShared` for this configuration.

The Steamworks SDK, Valve’s Spacewar example and Unreal Engine source are excluded from this repository.

## License

The original plugin code and documentation are available under the [MIT License](LICENSE). Unreal Engine and Steamworks have separate terms. See [third-party notices](THIRD_PARTY_NOTICES.md).

---

