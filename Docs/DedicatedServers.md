# Dedicated servers

1. Build a real Win64 Server target with a suitable Unreal toolchain. BuildPlugin alone does not create a game executable.
2. Merge Config/DedicatedServer_Example.ini into server settings. Use the same AppID and GameName as the client. Enable bEnabled and bUseRelay under SuperEasySteamDedicated. Start the game server with its Steam runtime dependencies installed.

    MyGameServer.exe /Game/Maps/YourMap -Port=7777 -QueryPort=27015 -log

3. Wait for Steam server login and the relay listener log. Copy the current numeric server ID from the server log or Get Dedicated Steam Game Server Id. Anonymous IDs can change between launches.
4. On the client disconnect any previous session. Call Join Dedicated Steam Relay with that ID. Alternatively use Join Dedicated Steam Server with steam. followed by the ID. Success indicates that the connection attempt started. Confirm login in GameMode and check replication.
5. For browser discovery, use Find Dedicated Steam Servers and pass a result to Join Steam Session. Servers advertising ses_sdr2 use relay. Untagged legacy results use IP. The public Steam browser may require a reachable UDP query port. Joining by SteamID skips this discovery step.
6. For deliberate direct-IP operation set bUseRelay=false and connect to an IPv4 address and port. This may require port forwarding. LAN and direct IP are separate from the SDR test.

This build uses SteamGameServer_InitEx and LogOnAnonymous. The old SteamPort option is unused. The game port must match the Unreal launch port. The plugin does not implement player ticket verification, VAC integration, a persistent server identity, dedicated voice or hosted data-center relay tickets. Restrict testing to trusted participants. An exposed Unreal game port can accept direct clients independently of the relay. Preserve inbound firewall restrictions when testing SDR.
