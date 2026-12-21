# Steam overlay test | UE 5.8 Win64 | 0.2.0-rc3

## Upgrade a working RC2 project

1. Close Unreal Editor and back up the existing plugin outside the project. For a Git checkout, update the branch in place after backing up. For a ZIP installation, use the entire new folder under Plugins/SuperEasySteamPlugin. Do not copy the ZIP over the previous installation. Two runtime files have moved. Keep any private Steamworks fallback SDK if your project needs one.
2. Keep the working RC2 project configuration. No changes to GameInstance, sessions, Steam AppID or Blueprint graphs are needed. Regenerate project files, then build the project editor target in Development Editor / Win64. Live Coding cannot install a startup module.
3. Start Steam, check its in-game overlay setting and shortcut, and start one new Standalone Game process. Wait at least 10 seconds in the main menu. Open and close the overlay with the configured shortcut (usually Shift+Tab). Test hosting, finding and refreshing a lobby again.
4. Check the new Standalone log in Saved/Logs. Look for the command line with -game. Check the sequence below. Adapter enumeration alone does not establish that a graphics device has been created.

| Log entry | What to check |
| --- | --- |
| LogSESBootstrap | PostConfigInit should run in the game process. |
| SteamAPI_Init succeeded | Should precede Creating D3D12 RHI. If only a later retry works, check AppID, Steam login and DLL selection. |
| Steam overlay enabled=1 | Steam reported availability at the ten-second check. A zero is a sample, not a permanent failure. |
| Steam overlay active=1 then active=0 | Steam sent open and close callbacks. Confirm the overlay visually too. |

For a control run, launch a new Standalone process with -SESLateSteam in Additional Launch Parameters. This skips the early acquisition only. Remove that flag for normal use. Restart the process between tests. If early init succeeds but the overlay is unavailable, check the per-game and global Steam settings and compare with a packaged Development build launched through Steam.

## Blueprint

From Get Super Easy Steam, use Is Steam Overlay Enabled to query availability. Open Steam Overlay requests the Friends panel and returns whether a request was issued. Bind On Steam Overlay Changed to receive Active when visibility changes. Steam Ready and overlay availability can occur at different times. The overlay is optional for server discovery.

## Lifetime

The Core-only bootstrap owns one process reference. Each GameInstance uses the same Steam client and still pumps callbacks. The last release shuts down the API. The early path skips the ordinary editor, in-process PIE, dedicated servers, commandlets and headless runs. The existing GameInstance fallback is retained. Dedicated server registration remains in the default module.

## Rollback

Close Unreal, move RC3 out of the project, restore the original RC2 folder, regenerate project files and rebuild. Remove references to any RC3-only nodes before rolling back.
