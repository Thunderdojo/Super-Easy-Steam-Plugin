# Super Easy Steam Plugin — Quick Start (UE5.8 / Win64)

## 1. Configure
Place the plugin in `Plugins/SuperEasySteamPlugin` and build the project with UE 5.8. Set `SteamAppId` and `GameName` in `Config/DefaultEngine.ini` using the [example configuration](../Config/Steam480_Example.ini). Keep Unreal’s default `IpNetDriver` and disable the built-in Steam plugins listed in the [setup guide](../README_SETUP.md).

## 2. Host
From an active `PlayerController` call `Create Steam Session` with `PublicConnections=4`, `UseLAN=false`, `UseLobbiesIfAvailable=true`, `ServerName` and `MapName`. On **Success**, call `Open Level` for the intended level with the `listen` option. Creating a session does not itself open a map.

## 3. Find / Join
Call `Find Steam Sessions` and bind `On Success` results to your server list. Each `FSESSteamServerInfo` has `ServerName`, `MapName`, `CurrentPlayers`, `MaxPlayers`, `LobbyId`, `HostSteamId` and more. Pass the same struct to `Join Steam Session`. Do not call `Open Level` after Join; plugin travel is automatic.

## 4. Disconnect
Call `Get Super Easy Steam` → `Disconnect Steam Session` with your local `PlayerController` and optional `MainMenuLevel`, such as `Lvl_MainMenu`. This handles Unreal disconnect plus Steam lobby leave in one node.

## 5. Friends / avatars
`Get Steam Friends`, `Get Local Steam Avatar`, `Get Steam Avatar By Id` and `Invite Steam Friend To Current Session` can populate a simple social UI. Invite requires a current Steam lobby/session. Avatars can arrive asynchronously via `OnAvatarReady`.

## 6. Leaderboards / achievements / stats
Use `Find Steam Leaderboard` / `Get Steam Leaderboard` and listen for `OnLeaderboardRead`. Use `Upload Steam Leaderboard Score` to submit data. For achievements call `Refresh Steam Achievements`, then `Get Cached Steam Achievements` and `Get Steam Achievement Icon`. Unlock with `Unlock Steam Achievement`. For integer/float stats, use `Get/Set Steam Stat Int/Float` followed by `Store Steam Stats` (unless using immediate storage).

## 7. DLC
`Get Steam DLC List`, `Is Steam DLC Owned`, `Is Steam DLC Installed`, `Install Steam DLC`, `Uninstall Steam DLC` and `Get Steam DLC Download Progress`. Both entitlement-only and separate-depot models are supported at the Steam API level. The plugin does not mount Unreal content automatically.

## 8. Optional voice (not runtime validated)
After joining a Steam lobby, use `Enable Steam Voice(true)`, `Set Steam Voice Mode(PushToTalk)`, `Set Steam Voice Channel(Global)`; key Pressed → `Start Steam Voice`, Released → `Stop Steam Voice`. For Proximity use `Set Steam Voice Player Actor` with remote SteamID and the matching replicated actor. Test on two distinct PCs/accounts before enabling in production.

## Dedicated servers

See [DedicatedServers.md](DedicatedServers.md) for SteamID join, discovery and optional direct IP.

## Steam overlay

See the [Standalone test and Blueprint guide](Overlay.md) for availability, the Friends panel and visibility callbacks.
