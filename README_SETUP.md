# Super Easy Steam Plugin 0.2.0-rc3

**Upgrading from RC2?** Follow the [overlay upgrade steps](Docs/Overlay.md) before rebuilding. The Steam runtime has moved into a separate module.

Win64 source candidate for Unreal Engine 5.7. One plugin contains Steam sessions, friends, invites, achievements, stats, leaderboards, DLC, optional lobby voice, LAN sessions, the new gameplay relay and experimental dedicated server integration.

## Install or upgrade

1. Close the editor. Move any previous plugin folder outside the project and engine plugin paths. Extract this complete SuperEasySteamPlugin folder under your project's Plugins directory. Merging into an older copy leaves obsolete source and binaries behind.
2. Use a C++ project with the UE 5.7 Win64 build toolchain. The default build uses the engine's Steamworks module. Unreal takes priority even when a separate SDK is present. Only if the engine module rules or Steamworks headers are missing will the build try ThirdParty/Steamworks/sdk inside the plugin. The Win64 fallback DLL is staged under SESFallback. Check the SES Steamworks SDK build message and Loaded Steamworks runtime startup message. If the selected engine SDK is incomplete, repair the engine installation and rebuild. The loader cannot switch providers after compilation.
3. From PowerShell in the plugin directory, run the following command after replacing the example path and name. It edits the project descriptor and DefaultEngine.ini and creates timestamped backups.

    .\Setup-SuperEasySteam.ps1 -Project 'D:\Games\MyGame\MyGame.uproject' -GameName 'MyGame' -AppId 480

4. For manual setup, use Config/Steam480_Example.ini. Keep OnlineSubsystem, OnlineSubsystemUtils and OnlineSubsystemNull enabled. Disable OnlineSubsystemSteam, SteamSockets and SteamShared. Remove the old plugin driver section and restore Unreal's /Script/OnlineSubsystemUtils.IpNetDriver for GameNetDriver and any existing PendingNetDriver override. Custom driver configurations need manual review.
5. Regenerate project files and build the Editor target. For a separate plugin package check, run the command below. The script creates a fresh output folder under the Windows temporary directory and records Build.log.

    .\Build-Win64.ps1 -EngineRoot 'C:\Program Files\Epic Games\UE_5.7'

6. Start Steam with separate accounts on two computers. Use the same game build, GameName and AppID. AppID 480 is for development. Use your own AppID and configured Steamworks data before release. Follow Docs/QuickStart.md and Docs/TestPlan.md.

## How it connects

The new C++17 transport in Private/CoreSteam has no Unreal includes. A small adapter pumps Steam callbacks and forwards binary datagrams between a loopback-only UDP endpoint and SteamNetworkingSockets. Each peer has a separate local port. Unreal still owns its standard handshake, replication, RPC and travel. Existing Blueprint, lobby, social, stats and audio layers remain Unreal-integrated.

Lobby gameplay uses Steam Datagram Relay on virtual port 1738 with ICE disabled. No automatic fallback to a public IP occurs on a failed lobby relay. The connect string returned to the local client is ephemeral. Never share it or store it as a public address. Share a lobby invite or the dedicated SteamID instead. Old lobby builds use a different protocol marker.

Keep the firewall enabled. Steam needs outbound connectivity. Corporate filters may block it. The relay socket binds only to loopback. The standard Unreal listen socket can still listen on network interfaces. Keep inbound game traffic blocked for relay-only tests. The relay does not enforce a firewall policy, validate game ownership tickets or substitute for server-side gameplay checks. Separate direct LAN, IP, browser and optional voice paths have their own network behavior.

## Candidate status

The SDK and Spacewar sources are excluded. The C++ transport has a Linux loopback test and a separate Steamworks 1.60 compile/link check. RC3 was built and tested in UE 5.7 on Windows. Standalone Game displayed the Steam notification, Shift+Tab opened the overlay, and a hosted session appeared in the server browser. Full packaging, live relay connections, replication and performance still need verification. See the [test plan](Docs/TestPlan.md).

## Source control

Keep the Valve SDK, Spacewar, redistributables and build output out of the repository. The included .gitignore covers the expected locations inside this folder. Keep SDK downloads outside the repository. Git ignore rules do not remove files already tracked or committed. Review the tracked files and history before publishing. No Valve SDK is bundled in this source package.
