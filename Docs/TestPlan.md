# 0.2.0-rc3 verification

## Win64 project check

RC3 was built and tested in UE 5.7 on Windows. Standalone Game displayed the Steam notification, Shift+Tab opened the overlay, and a hosted session appeared in the server browser. The full packaging and multiplayer checks below remain open.

- [ ] Follow the [overlay test](Overlay.md) and verify the Blueprint availability query, Friends panel request and both visibility callbacks.

## Performed on Linux

- Compiled and linked Tests/SdkCheck.cpp against Steamworks 1.60 headers and the Linux x64 Steam API library. This checks the C++ relay, client and server callback types, and game server initialization signature. No Valve login or game traffic is executed.
- Compiled Tests/RelayTest.cpp with C++17, AddressSanitizer and UndefinedBehaviorSanitizer. Leak detection was disabled because the environment prevents it. Passed 10,000 binary round trips, 1 to 1,400 bytes, with real loopback UDP and a simulated Steam API. Tested rejected identities, duplicate connections, failed acceptance, removal, reconnect and teardown.

From the plugin root on Linux with a local SDK folder set in SDK, reproduce with

    g++ -std=c++17 -Wall -Wextra -Werror -isystem "$SDK/public" -shared -fPIC Tests/SdkCheck.cpp -Wl,--no-undefined "$SDK/redistributable_bin/linux64/libsteam_api.so" -o /tmp/ses-check.so
    g++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined Tests/RelayTest.cpp -o /tmp/ses-test
    /tmp/ses-test

## Required Win64 acceptance run

- [ ] Run Build-Win64.ps1 and inspect Build.log for UHT, Editor, Game Development and Shipping errors. Rebuild the actual project and cook both maps. Check Steam startup with and without a logged-in client.
- [ ] Use two PCs and accounts on different networks. Keep inbound firewall rules and router configuration unchanged. Create, find and join a lobby, then repeat by invite. Check the server sees one new player per join.
- [ ] Get Steam Relay Status should report growing sent and received counts on both sides. Availability is the numeric Valve network state. Peer count includes pending connections. Dropped counts cover local forwarding errors. Verify the route in Steam diagnostics. Record latency, loss, game-thread time and bandwidth.
- [ ] Prove replication with an authoritative replicated actor. Change a RepNotify value via Server RPC, check the returned Client RPC and one multicast on each machine. Repeat with movement, late join, relevancy, dormancy, actor deletion and optional Iris.
- [ ] In Forsaken Future pick up a World Item, split a stack and equip it. Verify both views and authoritative inventory counts. Damage an NPC and verify replicated health, death and loot.
- [ ] Test two clients simultaneously, disconnect, reconnect, host shutdown, cancellation, seamless travel and packet loss. Local UDP source ports are pinned for each connection. Test any travel that creates a new socket separately.
- [ ] Repeat with a dedicated server by SteamID before testing public browser discovery. Verify rejection of wrong GameName for lobbies, older protocol builds, nonmembers and duplicate joins.
- [ ] Recheck LAN, optional IP, lobby voice, achievements, stats, leaderboards, DLC, friends and overlay. Keep the Win64 log and both game logs for diagnosis.
