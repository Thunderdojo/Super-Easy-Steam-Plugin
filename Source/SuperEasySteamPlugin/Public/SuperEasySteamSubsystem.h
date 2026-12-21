// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Runtime/Launch/Resources/Version.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "SuperEasySteamTypes.h"
#include "SuperEasySteamSubsystem.generated.h"

class FSuperEasySteamImpl;
class FSuperEasySteamOnlineSessionImpl;
class FSuperEasySteamVoice;
class FSESDedicatedServerBrowser;
class AActor;
class UAudioComponent;
class USoundWaveProcedural;
class UWorld;
class APlayerController;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSESOnSteamOverlayChanged, bool, bActive);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSESOnSteamReady);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSESOnSessionHosted, bool, bSuccess, const FString&, LobbyId, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSESOnSessionsFound, bool, bSuccess, const TArray<FSESSteamServerInfo>&, Servers, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FSESOnSessionJoined, bool, bSuccess, const FString&, LobbyId, const FString&, ConnectString, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSESOnSessionLeft);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSESOnInviteAccepted, const FString&, LobbyId, const FString&, FriendSteamId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSESOnCurrentSessionUpdated, const FSESSteamServerInfo&, SessionInfo);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSESOnAvatarReady, const FString&, SteamId, ESESSteamAvatarSize, Size, UTexture2D*, Avatar);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSESOnLeaderboardFound, const FString&, LeaderboardName, bool, bFound, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FSESOnLeaderboardRead, const FString&, LeaderboardName, bool, bSuccess, const TArray<FSESLeaderboardEntry>&, Entries, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_SixParams(FSESOnLeaderboardScoreUploaded, const FString&, LeaderboardName, bool, bSuccess, bool, bScoreChanged, int32, NewGlobalRank, int32, PreviousGlobalRank, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSESOnAchievementsRead, bool, bSuccess, const TArray<FSESSteamAchievementInfo>&, Achievements, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSESOnAchievementIconReady, const FString&, ApiName, bool, bUnlocked, UTexture2D*, Icon);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FSESOnAchievementStored, const FString&, ApiName, bool, bSuccess, int32, CurrentProgress, int32, MaxProgress);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSESOnStatsStored, bool, bSuccess, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSESOnSteamDLCInstalled, int32, DLCAppId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSESOnDedicatedServersFound, bool, bSuccess, const TArray<FSESSteamServerInfo>&, Servers, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSESOnSteamVoiceSpeakingChanged, const FString&, SteamId, bool, bSpeaking);

/**
 * Blueprint-first Steam helper built on the Steamworks API.
 * Initializes Steamworks directly from the SDK. Does not use OnlineSubsystemSteam.
 * Lobbies handle discovery and invites. The relay connects Steam peers to Unreal's IP driver.
 */
UCLASS()
class SUPEREASYSTEAMPLUGIN_API USuperEasySteamSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    // ---------------------------------------------------------------------
    // Steam status / user
    // ---------------------------------------------------------------------

    /** Checks whether the Steam client interfaces are usable. For online matchmaking, check Is Steam Logged On. */
    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Steam")
    bool IsSteamAvailable() const;

    /** Same check as Is Steam Available. If false, bind On Steam Ready to wait for client initialization. */
    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Steam")
    bool IsSteamReady() const { return IsSteamAvailable(); }

    /** Checks both API readiness and the local user's Steam network login. Use this when choosing Steam or LAN. */
    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Steam")
    bool IsSteamLoggedOn() const;

    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Steam")
    int32 GetSteamAppId() const;

    /** Returns the latest client startup diagnostic. Use relay status separately to diagnose an active connection. */
    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Steam")
    FString GetSteamInitializationError() const;

    /** True once Steam reports the overlay is available, even when it is closed. */
    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Overlay")
    bool IsSteamOverlayEnabled() const;

    /** Requests the Steam friends panel. True means the request was issued. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Overlay")
    bool OpenSteamOverlay();

    /** Raised on opening and closing the overlay, including the Steam shortcut. */
    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Overlay")
    FSESOnSteamOverlayChanged OnSteamOverlayChanged;

    /** GameName is a matchmaking namespace and works with Steam AppID 480 or real AppIDs. */
    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Sessions")
    FString GetSteamGameName() const;

    /** Set before hosting/searching. Host metadata is updated if you are already hosting. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Sessions")
    bool SetSteamGameName(const FString& NewGameName);

    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Steam")
    FString GetLocalSteamId() const;

    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Steam")
    FString GetLocalPersonaName() const;

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Steam")
    UTexture2D* GetLocalSteamAvatar(ESESSteamAvatarSize Size = ESESSteamAvatarSize::Medium);

    /** Returns a cached or newly loaded avatar. Show a placeholder when null and listen for On Avatar Ready with the matching ID and size. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Steam")
    UTexture2D* GetSteamAvatarById(const FString& SteamId, ESESSteamAvatarSize Size = ESESSteamAvatarSize::Medium);

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Steam")
    FString GetSteamPersonaNameById(const FString& SteamId);

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Friends")
    TArray<FSESSteamFriendInfo> GetSteamFriends(bool bOnlyOnline = false, ESESSteamAvatarSize AvatarSize = ESESSteamAvatarSize::Medium);

    /** Dedicated server-side status; these never initialize the Steam client API. */
    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Dedicated Servers")
    bool IsDedicatedSteamGameServerInitialized() const;

    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Dedicated Servers")
    bool IsDedicatedSteamGameServerLoggedOn() const;

    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Dedicated Servers")
    FString GetDedicatedSteamGameServerId() const;

    // ---------------------------------------------------------------------
    // Sessions / lobbies
    // ---------------------------------------------------------------------

    // Low-level C++ starters used by the Blueprint async session nodes.
    // Create does NOT open a map; host travel stays under Blueprint control, like Unreal's Create Session node.
    bool CreateSession(APlayerController* PlayerController, int32 PublicConnections, bool bUseLAN,
        bool bUseLobbiesIfAvailable, const FString& ServerName, const FString& MapName);
    bool FindSessions(APlayerController* PlayerController, int32 MaxResults, bool bUseLAN, bool bUseLobbies,
        ESESSteamLobbyDistance Distance = ESESSteamLobbyDistance::Worldwide);
    bool JoinSession(APlayerController* PlayerController, const FSESSteamServerInfo& SearchResult);

    bool HostSteamSession(const FString& ServerName, const FString& MapName, int32 MaxPlayers = 4,
        ESESSteamLobbyVisibility Visibility = ESESSteamLobbyVisibility::Public,
        bool bOpenMapAsListenServer = false);
    bool FindSteamSessions(int32 MaxResults = 50, ESESSteamLobbyDistance Distance = ESESSteamLobbyDistance::Worldwide);
    bool JoinSteamSession(const FString& LobbyId, bool bAutoTravel = true, APlayerController* PlayerController = nullptr);

    /** Search Steam's *dedicated* server master list, independently of the Steam lobby browser.
     * Async result delivered by OnDedicatedServersFound. Filters to this project's GameName.
     */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Dedicated Servers")
    bool FindDedicatedSteamServers(int32 MaxResults = 50);

    /** Disconnect existing session first. Accepts steam.<server ID> or an explicit IPv4:port address.
     * Returns whether travel was requested (not whether handshake/login succeeded).
     */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Dedicated Servers", meta=(AdvancedDisplay="PlayerController"))
    bool JoinDedicatedSteamServer(const FString& ConnectAddress, APlayerController* PlayerController = nullptr);

    /** Connect by the running dedicated server's SteamID without a public IP query. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Dedicated Servers")
    bool JoinDedicatedSteamRelay(const FString& ServerSteamId, APlayerController* PlayerController = nullptr);

    /** Diagnostic text for the local relay. Peer counts include pending connections. Verify game login separately. */
    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Networking")
    FString GetSteamRelayStatus() const;

    /** Compatibility node. Lobby connections always select relay automatically. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Dedicated Servers")
    void UseSteamLobbyTransport();

    /** Releases session membership and stops the relay. Use Disconnect Steam Session to leave the current game world too. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Sessions")
    void LeaveSteamSession();

    /** Disconnect Unreal networking AND leave the Steam lobby in one call.
     * Optional MainMenuLevel opens that map after cleanup (also ends listen-server hosting).
     * Without a map, clients execute the same 'disconnect' console command that Unreal supports;
     * listen hosts return to the project's configured default map.
     */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Sessions", meta=(AdvancedDisplay="PlayerController,MainMenuLevel"))
    bool DisconnectSteamSession(APlayerController* PlayerController = nullptr, FName MainMenuLevel = NAME_None);

    /** Reports tracked session membership, including LAN. A player can be in a lobby before a map is loaded. */
    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Sessions")
    bool IsInSteamSession() const;

    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Sessions")
    bool IsHostingSteamSession() const;

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Sessions")
    bool GetCurrentSteamSession(FSESSteamServerInfo& OutSessionInfo) const;

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Sessions")
    bool UpdateHostedServerName(const FString& NewServerName);

    /** Changes the map name advertised in the Steam lobby. Use server travel to move players to another map. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Sessions")
    bool UpdateHostedMapName(const FString& NewMapName);

    /** Changes the Steam lobby member limit. Configure game capacity and the relay peer limit separately. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Sessions")
    bool UpdateHostedMaxPlayers(int32 NewMaxPlayers);

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Friends")
    bool InviteSteamFriendToCurrentSession(const FString& FriendSteamId);

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Friends")
    bool OpenSteamInviteOverlay();

    /** Disable before handling On Invite Accepted yourself to avoid starting a second join. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Friends")
    void SetAutoJoinAcceptedInvites(bool bEnabled);

    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Friends")
    bool GetAutoJoinAcceptedInvites() const { return bAutoJoinAcceptedInvites; }

    // ---------------------------------------------------------------------
    // Voice - Steam microphone codec + dedicated SteamNetworkingMessages channel.
    // All peers must enable Voice. Host relays voice to the other lobby members.
    // ---------------------------------------------------------------------

    /** Disabled by default; enable after joining/hosting a lobby. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Voice")
    bool EnableSteamVoice(bool bEnable);

    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Voice")
    bool IsSteamVoiceEnabled() const;

    /** Push-to-talk: call when key is pressed, and Stop on release. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Voice")
    bool StartSteamVoice();

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Voice")
    void StopSteamVoice();

    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Voice")
    bool IsSteamVoiceRecording() const;

    /** Open Mic is opt-in; Push To Talk is the default. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Voice")
    void SetSteamVoiceMode(ESESSteamVoiceMode Mode);

    /** Global (2D) or proximity (3D, requires a voice source actor per speaker). */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Voice")
    void SetSteamVoiceChannel(ESESSteamVoiceChannel Channel);

    /** Max 3D voice distance in Unreal centimeters. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Voice")
    void SetSteamVoiceProximityDistance(float MaxDistanceCm);

    /** For 3D voice: bind each remote speaker's SteamID to their replicated character/actor. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Voice")
    void SetSteamVoicePlayerActor(const FString& SteamId, AActor* SourceActor);

    /** Silences a remote speaker on this machine. The host continues forwarding their audio to other listeners. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Voice")
    bool MuteSteamVoicePlayer(const FString& SteamId, bool bMute);

    /** 0..2 linear gain, affects remote speakers only. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Voice")
    void SetSteamVoiceVolume(float Volume);

    UFUNCTION(BlueprintPure, Category="Super Easy Steam|Voice")
    bool IsSteamPlayerSpeaking(const FString& SteamId) const;

    // ---------------------------------------------------------------------
    // Leaderboards - direct ISteamUserStats
    // ---------------------------------------------------------------------

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Leaderboards")
    bool FindSteamLeaderboard(const FString& LeaderboardName);

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Leaderboards")
    bool FindOrCreateSteamLeaderboard(const FString& LeaderboardName,
        ESESLeaderboardSortMethod SortMethod = ESESLeaderboardSortMethod::Descending,
        ESESLeaderboardDisplayType DisplayType = ESESLeaderboardDisplayType::Numeric);

    /** Requests entries and reports them through On Leaderboard Read. Use ranks for Global Top and offsets around zero for Global Around User. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Leaderboards")
    bool GetSteamLeaderboard(const FString& LeaderboardName,
        ESESLeaderboardRequestType RequestType = ESESLeaderboardRequestType::GlobalTop,
        int32 RangeStart = 1, int32 RangeEnd = 10);

    /** Submits a score with up to 64 integer details. Wait for On Leaderboard Score Uploaded before submitting another score. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Leaderboards")
    bool UploadSteamLeaderboardScore(const FString& LeaderboardName, int32 Score,
        ESESLeaderboardUploadMethod UploadMethod,
        const TArray<int32>& Details);

    // ---------------------------------------------------------------------
    // Achievements / stats - direct ISteamUserStats
    // ---------------------------------------------------------------------

    /** Requests current user stats from Steam. Rebuild the achievement list when On Achievements Read fires. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Achievements")
    bool RefreshSteamAchievements();

    /** Reads the current local Steam data. Icons can arrive later through On Achievement Icon Ready. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Achievements")
    TArray<FSESSteamAchievementInfo> GetCachedSteamAchievements();

    /** Returns the current locked/unlocked image, or null until OnAchievementIconReady fires. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Achievements")
    UTexture2D* GetSteamAchievementIcon(const FString& AchievementApiName);

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Achievements")
    bool UnlockSteamAchievement(const FString& AchievementApiName, bool bStoreImmediately = true);

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Achievements")
    bool IndicateSteamAchievementProgress(const FString& AchievementApiName, int32 CurrentProgress, int32 MaxProgress);

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Stats")
    bool GetSteamStatInt(const FString& StatApiName, int32& OutValue) const;

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Stats")
    bool SetSteamStatInt(const FString& StatApiName, int32 Value, bool bStoreImmediately = false);

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Stats")
    bool GetSteamStatFloat(const FString& StatApiName, float& OutValue) const;

    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Stats")
    bool SetSteamStatFloat(const FString& StatApiName, float Value, bool bStoreImmediately = false);

    /** Requests storage of pending changes. Listen for On Stats Stored to learn whether Steam accepted the update. */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|Stats")
    bool StoreSteamStats();

    // ---------------------------------------------------------------------
    // DLC - direct ISteamApps (works for unlock-only AND downloaded DLC)
    // ---------------------------------------------------------------------

    /** Lists DLC reported by Steam for the current game. Steam can limit enumeration
     * to 64 entries; use the AppID-based nodes for DLC not present in this list.
     */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|DLC")
    TArray<FSESSteamDLCInfo> GetSteamDLCList() const;

    /** Local-user entitlement, including unlock-only DLC bundled inside the game.
     * Do not rely on this client-side answer for secure server grants/trading.
     */
    UFUNCTION(BlueprintPure, Category="Super Easy Steam|DLC")
    bool IsSteamDLCOwned(int32 DLCAppId) const;

    /** True only if Steam reports the DLC as owned AND installed. */
    UFUNCTION(BlueprintPure, Category="Super Easy Steam|DLC")
    bool IsSteamDLCInstalled(int32 DLCAppId) const;

    /** Request Steam to install an owned optional DLC. True = request was issued
     * (or the DLC was already installed), NOT that download is finished.
     * Steam decides how/when download occurs; listen for OnSteamDLCInstalled.
     */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|DLC")
    bool InstallSteamDLC(int32 DLCAppId);

    /** Request Steam to uninstall an owned optional DLC. True = request issued
     * (or DLC was already absent); this does not revoke ownership.
     */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|DLC")
    bool UninstallSteamDLC(int32 DLCAppId);

    /** True only while Steam reports an active optional-DLC download.
     * Outputs are reset to zero when not downloading; no download timer is started.
     */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|DLC")
    bool GetSteamDLCDownloadProgress(int32 DLCAppId, int64& BytesDownloaded, int64& BytesTotal, float& Percent) const;

    /** Open the DLC's Steam store page in the game overlay. Use DLCAppId=0 to
     * open the base game's store page. True = overlay request made, not a purchase.
     */
    UFUNCTION(BlueprintCallable, Category="Super Easy Steam|DLC")
    bool OpenSteamDLCStore(int32 DLCAppId = 0);

    // ---------------------------------------------------------------------
    // Events
    // ---------------------------------------------------------------------

    /** Fires once per subsystem when the client interfaces become ready. Check Is Steam Ready first if binding after startup. */
    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Steam")
    FSESOnSteamReady OnSteamReady;

    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Sessions")
    FSESOnSessionHosted OnSessionHosted;

    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Sessions")
    FSESOnSessionsFound OnSessionsFound;

    /** Session result. Travel and the Unreal login handshake can still fail after this event. */
    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Sessions")
    FSESOnSessionJoined OnSessionJoined;

    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Dedicated Servers")
    FSESOnDedicatedServersFound OnDedicatedServersFound;

    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Sessions")
    FSESOnSessionLeft OnSessionLeft;

    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Friends")
    FSESOnInviteAccepted OnInviteAccepted;

    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Sessions")
    FSESOnCurrentSessionUpdated OnCurrentSessionUpdated;

    /** Match Steam ID and requested size before assigning an image to a recycled list row. */
    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Steam")
    FSESOnAvatarReady OnAvatarReady;

    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Leaderboards")
    FSESOnLeaderboardFound OnLeaderboardFound;

    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Leaderboards")
    FSESOnLeaderboardRead OnLeaderboardRead;

    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Leaderboards")
    FSESOnLeaderboardScoreUploaded OnLeaderboardScoreUploaded;

    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Achievements")
    FSESOnAchievementsRead OnAchievementsRead;

    /** Called when Steam finishes fetching a missing achievement image. */
    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Achievements")
    FSESOnAchievementIconReady OnAchievementIconReady;

    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Achievements")
    FSESOnAchievementStored OnAchievementStored;

    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Stats")
    FSESOnStatsStored OnStatsStored;

    /** Fires for local and remote voice activity transitions; useful for HUD icons. */
    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|Voice")
    FSESOnSteamVoiceSpeakingChanged OnSteamVoiceSpeakingChanged;

    /** Sent by Steam after a DLC is owned and fully installed. */
    UPROPERTY(BlueprintAssignable, Category="Super Easy Steam|DLC")
    FSESOnSteamDLCInstalled OnSteamDLCInstalled;

private:
    friend class FSuperEasySteamImpl;
    friend class FSuperEasySteamOnlineSessionImpl;
    friend class FSuperEasySteamVoice;
    friend class FSESDedicatedServerBrowser;

    FSuperEasySteamImpl* Impl = nullptr;
    FSuperEasySteamVoice* Voice = nullptr;
    FSESDedicatedServerBrowser* DedicatedBrowser = nullptr;

    // Strong GC references for streaming sound objects owned by the voice layer.
    UPROPERTY(Transient)
    TMap<FString, USoundWaveProcedural*> VoiceSoundWaves;

    UPROPERTY(Transient)
    TMap<FString, UAudioComponent*> VoiceAudioComponents;
    FSuperEasySteamOnlineSessionImpl* OnlineSessionImpl = nullptr;
    // Bounded startup diagnostic. Never block sessions on overlay availability.
    float OverlayProbeSeconds = 0.f;
    bool bOverlayProbeFinished = false;
    bool bSteamReadyHandled = false;
#if ENGINE_MAJOR_VERSION >= 5
    FTSTicker::FDelegateHandle CoreTickerHandle;
#else
    FDelegateHandle CoreTickerHandle;
#endif
    FDelegateHandle PostLoadMapHandle;

    UPROPERTY(Transient)
    TMap<FString, UTexture2D*> AvatarCache;

    // Hold transient Steam image textures strongly until this GameInstance shuts down.
    // State-specific keys prevent an unlocked icon from reusing its locked thumbnail.
    UPROPERTY(Transient)
    TMap<FString, UTexture2D*> AchievementIconCache;

    bool bAutoJoinAcceptedInvites = true;
    bool bUseSteam = true;
    FString ConfiguredGameName;
    FString SteamInitError;
    int32 ConfiguredAppId = 0;
    float InitRetrySeconds = 0.f;
    bool bRuntimeAcquired = false;

    bool TickSteam(float DeltaSeconds);
    void HandleSteamReadyOnce();
    void HandlePostLoadMap(UWorld* LoadedWorld);
    FString GetProjectLobbyNamespace() const;
    UTexture2D* BuildSteamImageTexture(int32 ImageHandle);
    TArray<FSESSteamAchievementInfo> BuildAchievementList();

    void NativeHandleInviteAccepted(const FString& LobbyId, const FString& FriendSteamId);
    void NativeHandleAvatarLoaded(const FString& SteamId);
    void NativeHandleAchievementIconFetched(const FString& ApiName, bool bUnlocked, int32 ImageHandle);
    void NativeHandleLobbyMemberChanged();
    void NativeHandleUserStatsReceived(bool bSuccess, const FString& Error);
    void NativeHandleAchievementStored(const FString& ApiName, bool bSuccess, int32 CurrentProgress, int32 MaxProgress);
    void NativeHandleStatsStored(bool bSuccess, const FString& Error);
};
