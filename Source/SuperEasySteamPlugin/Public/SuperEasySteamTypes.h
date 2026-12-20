// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "SuperEasySteamTypes.generated.h"

UENUM(BlueprintType)
enum class ESESSteamLobbyVisibility : uint8
{
    Private     UMETA(DisplayName="Private / Invite Only"),
    FriendsOnly UMETA(DisplayName="Friends Only"),
    Public      UMETA(DisplayName="Public"),
    Invisible   UMETA(DisplayName="Invisible")
};


/** Maximum region distance used by Steam when searching public lobbies. */
UENUM(BlueprintType)
enum class ESESSteamLobbyDistance : uint8
{
    Close      UMETA(DisplayName="Close (same region)"),
    Default    UMETA(DisplayName="Default (nearby regions)"),
    Far        UMETA(DisplayName="Far (distant regions)"),
    Worldwide  UMETA(DisplayName="Worldwide (any region)")
};

/** Identifies how to join a search result. Keep existing entries in order for saved Blueprint assets. */
UENUM(BlueprintType)
enum class ESESSessionBackend : uint8
{
    SteamLobby   UMETA(DisplayName="Steam Lobby"),
    UnrealSession UMETA(DisplayName="Unreal Session"),
    SteamDedicatedIP UMETA(DisplayName="Steam Dedicated (IP)"),
    SteamDedicatedRelay UMETA(DisplayName="Steam Dedicated (Relay)")
};

UENUM(BlueprintType)
enum class ESESSteamAvatarSize : uint8
{
    Small  UMETA(DisplayName="Small"),
    Medium UMETA(DisplayName="Medium"),
    Large  UMETA(DisplayName="Large")
};

UENUM(BlueprintType)
enum class ESESFriendState : uint8
{
    Offline,
    Online,
    Busy,
    Away,
    Snooze,
    LookingToTrade,
    LookingToPlay,
    Unknown
};

/** Selects how Steam interprets the range. Friends ignores the bounds and Global Around User uses relative positions. */
UENUM(BlueprintType)
enum class ESESLeaderboardRequestType : uint8
{
    GlobalTop        UMETA(DisplayName="Global Top"),
    GlobalAroundUser UMETA(DisplayName="Around Local User"),
    Friends          UMETA(DisplayName="Friends")
};

UENUM(BlueprintType)
enum class ESESLeaderboardUploadMethod : uint8
{
    KeepBest    UMETA(DisplayName="Keep Best"),
    ForceUpdate UMETA(DisplayName="Force Update")
};

UENUM(BlueprintType)
enum class ESESLeaderboardSortMethod : uint8
{
    Ascending,
    Descending
};

UENUM(BlueprintType)
enum class ESESLeaderboardDisplayType : uint8
{
    Numeric,
    TimeSeconds,
    TimeMilliseconds
};

/** Steam Voice microphone transmission policy. */
UENUM(BlueprintType)
enum class ESESSteamVoiceMode : uint8
{
    PushToTalk UMETA(DisplayName="Push To Talk"),
    OpenMic UMETA(DisplayName="Open Mic")
};

/** How incoming voice is played. Both use the same Steam voice codec/transport. */
UENUM(BlueprintType)
enum class ESESSteamVoiceChannel : uint8
{
    Global UMETA(DisplayName="Global (2D)"),
    Proximity UMETA(DisplayName="Proximity (3D)")
};

/** Pass the entire result from Find to Join. Display names alone cannot identify the server or its transport. */
USTRUCT(BlueprintType)
struct SUPEREASYSTEAMPLUGIN_API FSESSteamServerInfo
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString LobbyId;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString ServerName;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString GameName;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString MapName;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    int32 CurrentPlayers = 0;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    int32 MaxPlayers = 0;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString HostSteamId;

    // Populated for Steam dedicated servers. IP:port or steam.<server ID>.
    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString ConnectAddress;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    int32 QueryPort = 0;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString HostName;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    bool bOwnedByLocalUser = false;

    /** A negative value means no latency measurement is available. Display an unknown value instead of zero. */
    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    int32 PingInMs = -1;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    bool bIsLAN = false;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    bool bUsesLobbies = true;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    ESESSessionBackend Backend = ESESSessionBackend::SteamLobby;

    /** Local key into the latest Unreal search. Discard previous rows when starting another search. */
    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    int32 SearchResultId = INDEX_NONE;
};

/** Snapshot of a Steam friend. Use the Steam ID as the stable key even when the player changes their name. */
USTRUCT(BlueprintType)
struct SUPEREASYSTEAMPLUGIN_API FSESSteamFriendInfo
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString SteamId;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString PersonaName;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    ESESFriendState State = ESESFriendState::Unknown;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    bool bPlayingThisGame = false;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString LobbyId;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    UTexture2D* Avatar = nullptr;
};

/** One score and its optional game-defined detail columns. Use Global Rank when showing a partial page. */
USTRUCT(BlueprintType)
struct SUPEREASYSTEAMPLUGIN_API FSESLeaderboardEntry
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    int32 GlobalRank = 0;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    int32 Score = 0;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString SteamId;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString PersonaName;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    UTexture2D* Avatar = nullptr;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    TArray<int32> Details;
};

/** Use ApiName for Steam calls and the localized display fields for the UI. */
USTRUCT(BlueprintType)
struct SUPEREASYSTEAMPLUGIN_API FSESSteamAchievementInfo
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString ApiName;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString DisplayName;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    FString Description;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    bool bUnlocked = false;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    bool bHidden = false;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    int64 UnlockUnixTime = 0;

    /** Current user's locked/unlocked Steam achievement icon. Null while downloading or if unavailable. */
    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam")
    UTexture2D* Icon = nullptr;
};


/** Steam DLC metadata for the currently running game's AppID.
 * DLC AppID is distinct from the base-game AppID.
 * bOwned and bInstalled are deliberately independent: optional DLC can be owned
 * without its files being downloaded. The game chooses how to unlock/load assets.
 */
USTRUCT(BlueprintType)
struct SUPEREASYSTEAMPLUGIN_API FSESSteamDLCInfo
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam|DLC")
    int32 DLCAppId = 0;

    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam|DLC")
    FString Name;

    /** True if Steam reports that the DLC has a currently visible store listing. */
    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam|DLC")
    bool bAvailableOnStore = false;

    /** Entitlement for the local Steam user; safe for local UI, NOT server-side purchase verification. */
    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam|DLC")
    bool bOwned = false;

    /** Steam reports the DLC as both owned AND installed (may include unlock-only DLC). */
    UPROPERTY(BlueprintReadOnly, Category="Super Easy Steam|DLC")
    bool bInstalled = false;
};
