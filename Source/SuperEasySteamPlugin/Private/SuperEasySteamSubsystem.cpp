// SPDX-License-Identifier: MIT
// Where to start when changing this file
//   Session menus   CreateSession, FindSessions and JoinSession choose a backend.
//   Steam lobbies   FSuperEasySteamImpl::Poll finishes the requests and starts the relay.
//   LAN sessions    FSuperEasySteamOnlineSessionImpl translates Unreal search results.
//   Startup         Initialize, TickSteam and Deinitialize own the client lifetime.
//   Voice           The subsystem's voice methods live in SuperEasySteamVoice.cpp.
//   Dedicated       SESDedicatedGameServer registers hosts. SESDedicatedServerBrowser finds them.
#include "SuperEasySteamSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture.h"
#include "TextureResource.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/CoreMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ConfigCacheIni.h"
#include "OnlineSubsystem.h"

#include "Interfaces/OnlineSessionInterface.h"
#include "OnlineSessionSettings.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/UObjectGlobals.h"

#if ENGINE_MAJOR_VERSION >= 5
#include "Containers/Ticker.h"
#else
#include "Containers/Ticker.h"
#endif

#if WITH_SUPEREASY_STEAM
THIRD_PARTY_INCLUDES_START
#include "steam/steam_api.h"
#include "steam/isteamnetworkingutils.h"
THIRD_PARTY_INCLUDES_END
#endif

#include "SuperEasySteamRuntime.h"
#include "SESRelay.h"
#include "SuperEasySteamVoice.h"
#include "SESDedicatedServerBrowser.h"
#include "SESDedicatedGameServer.h"

DEFINE_LOG_CATEGORY_STATIC(LogSuperEasySteam, Log, All);

// Steam lobby metadata is shared with other builds. When changing the wire format,
// update MakeServerInfo, lobby creation and search together. Change MarkerValue
// when older clients must no longer discover or join these lobbies.
namespace SESKeys
{
    static constexpr const char* Plugin = "ses_plugin";
    static constexpr const char* Project = "ses_project"; // legacy key; now stores GameName
    static constexpr const char* ServerName = "ses_server_name";
    static constexpr const char* MapName = "ses_map_name";
    static constexpr const char* HostSteamId = "ses_host_steamid";
    static constexpr const char* MarkerValue = "ses-sdr-2";
}

#if WITH_SUPEREASY_STEAM
namespace
{
    ELobbyDistanceFilter ToSteamDistance(ESESSteamLobbyDistance Distance)
    {
        switch (Distance)
        {
        case ESESSteamLobbyDistance::Close: return k_ELobbyDistanceFilterClose;
        case ESESSteamLobbyDistance::Default: return k_ELobbyDistanceFilterDefault;
        case ESESSteamLobbyDistance::Far: return k_ELobbyDistanceFilterFar;
        case ESESSteamLobbyDistance::Worldwide:
        default: return k_ELobbyDistanceFilterWorldwide;
        }
    }

    FString SteamIdToString(const CSteamID& SteamId)
    {
        return FString::Printf(TEXT("%llu"), static_cast<unsigned long long>(SteamId.ConvertToUint64()));
    }

    bool StringToSteamId(const FString& Value, CSteamID& OutSteamId)
    {
        if (Value.IsEmpty())
        {
            return false;
        }

        TCHAR* End = nullptr;
        const uint64 Raw = FCString::Strtoui64(*Value, &End, 10);
        if (Raw == 0 || End == *Value)
        {
            return false;
        }

        CSteamID Parsed(Raw);
        if (!Parsed.IsValid())
        {
            return false;
        }

        OutSteamId = Parsed;
        return true;
    }

    ELobbyType ToSteamLobbyType(ESESSteamLobbyVisibility Visibility)
    {
        switch (Visibility)
        {
        case ESESSteamLobbyVisibility::Private:     return k_ELobbyTypePrivate;
        case ESESSteamLobbyVisibility::FriendsOnly: return k_ELobbyTypeFriendsOnly;
        case ESESSteamLobbyVisibility::Invisible:   return k_ELobbyTypeInvisible;
        case ESESSteamLobbyVisibility::Public:
        default:                                    return k_ELobbyTypePublic;
        }
    }

    ELeaderboardSortMethod ToSteamSortMethod(ESESLeaderboardSortMethod Method)
    {
        return Method == ESESLeaderboardSortMethod::Ascending
            ? k_ELeaderboardSortMethodAscending
            : k_ELeaderboardSortMethodDescending;
    }

    ELeaderboardDisplayType ToSteamDisplayType(ESESLeaderboardDisplayType Type)
    {
        switch (Type)
        {
        case ESESLeaderboardDisplayType::TimeSeconds:      return k_ELeaderboardDisplayTypeTimeSeconds;
        case ESESLeaderboardDisplayType::TimeMilliseconds: return k_ELeaderboardDisplayTypeTimeMilliSeconds;
        case ESESLeaderboardDisplayType::Numeric:
        default:                                           return k_ELeaderboardDisplayTypeNumeric;
        }
    }

    ELeaderboardDataRequest ToSteamRequestType(ESESLeaderboardRequestType Type)
    {
        switch (Type)
        {
        case ESESLeaderboardRequestType::GlobalAroundUser: return k_ELeaderboardDataRequestGlobalAroundUser;
        case ESESLeaderboardRequestType::Friends:          return k_ELeaderboardDataRequestFriends;
        case ESESLeaderboardRequestType::GlobalTop:
        default:                                           return k_ELeaderboardDataRequestGlobal;
        }
    }

    ELeaderboardUploadScoreMethod ToSteamUploadMethod(ESESLeaderboardUploadMethod Method)
    {
        return Method == ESESLeaderboardUploadMethod::ForceUpdate
            ? k_ELeaderboardUploadScoreMethodForceUpdate
            : k_ELeaderboardUploadScoreMethodKeepBest;
    }

    ESESFriendState ToFriendState(EPersonaState State)
    {
        switch (State)
        {
        case k_EPersonaStateOffline:        return ESESFriendState::Offline;
        case k_EPersonaStateOnline:         return ESESFriendState::Online;
        case k_EPersonaStateBusy:           return ESESFriendState::Busy;
        case k_EPersonaStateAway:           return ESESFriendState::Away;
        case k_EPersonaStateSnooze:         return ESESFriendState::Snooze;
        case k_EPersonaStateLookingToTrade: return ESESFriendState::LookingToTrade;
        case k_EPersonaStateLookingToPlay:  return ESESFriendState::LookingToPlay;
        default:                            return ESESFriendState::Unknown;
        }
    }

    FString ResultToText(EResult Result)
    {
        return FString::Printf(TEXT("Steam EResult %d"), static_cast<int32>(Result));
    }
}

enum class ESESPendingCallType : uint8
{
    CreateLobby,
    FindLobbies,
    JoinLobby,
    FindLeaderboard,
    FindOrCreateLeaderboard,
    DownloadLeaderboard,
    UploadLeaderboard
};

enum class ESESLeaderboardFollowup : uint8
{
    None,
    Read,
    Upload
};

// Steam returns a handle immediately and the result on a later tick. Keep all inputs
// needed to finish that particular request here, including any leaderboard follow-up.
// The initiating controller can disappear during map travel, so it is held weakly.
struct FSESPendingCall
{
    SteamAPICall_t Call = k_uAPICallInvalid;
    ESESPendingCallType Type = ESESPendingCallType::FindLobbies;

    FString Name;
    FString ServerName;
    FString MapName;
    FString LobbyId;
    int32 MaxPlayers = 0;
    bool bOpenMap = false;
    bool bAutoTravel = true;
    TWeakObjectPtr<APlayerController> PlayerController;
    ESESSteamLobbyVisibility LobbyVisibility = ESESSteamLobbyVisibility::Public;

    ESESLeaderboardFollowup Followup = ESESLeaderboardFollowup::None;
    ESESLeaderboardRequestType LeaderboardRequestType = ESESLeaderboardRequestType::GlobalTop;
    int32 RangeStart = 1;
    int32 RangeEnd = 10;
    int32 Score = 0;
    ESESLeaderboardUploadMethod UploadMethod = ESESLeaderboardUploadMethod::KeepBest;
    TArray<int32> Details;
};

// Client-side Steamworks state for one GameInstance. Poll handles results tied to a
// specific call handle. The CCallback members handle unsolicited events such as invites.
// Unreal online sessions have separate state in FSuperEasySteamOnlineSessionImpl below.
class FSuperEasySteamImpl
{
public:
    explicit FSuperEasySteamImpl(USuperEasySteamSubsystem* InOwner)
        : Owner(InOwner)
        , LobbyJoinRequestedCallback(this, &FSuperEasySteamImpl::OnLobbyJoinRequested)
        , AvatarImageLoadedCallback(this, &FSuperEasySteamImpl::OnAvatarImageLoaded)
        , AchievementIconFetchedCallback(this, &FSuperEasySteamImpl::OnAchievementIconFetched)
        , LobbyChatUpdateCallback(this, &FSuperEasySteamImpl::OnLobbyChatUpdate)
        , UserStatsReceivedCallback(this, &FSuperEasySteamImpl::OnUserStatsReceived)
        , UserAchievementStoredCallback(this, &FSuperEasySteamImpl::OnUserAchievementStored)
        , UserStatsStoredCallback(this, &FSuperEasySteamImpl::OnUserStatsStored)
        , OverlayActivatedCallback(this, &FSuperEasySteamImpl::OnOverlayActivated)
        , DLCInstalledCallback(this, &FSuperEasySteamImpl::OnDLCInstalled)
    {
    }

    USuperEasySteamSubsystem* Owner = nullptr;
    TArray<FSESPendingCall> PendingCalls;
    TMap<FString, uint64> LeaderboardHandles;
    TMap<uint64, TSet<ESESSteamAvatarSize>> PendingAvatarRequests;

    FSESRelay Relay;
    FString DedicatedId;
    uint64 CurrentLobby = 0;
    // Keep a Steam join request unique even while its async callback is pending.
    SteamAPICall_t Creating = k_uAPICallInvalid;
    uint64 JoiningLobby = 0;
    bool bHosting = false;
    bool bLobbySearchPending = false;
    bool bLeaderboardUploadPending = false;

    CCallback<FSuperEasySteamImpl, GameLobbyJoinRequested_t> LobbyJoinRequestedCallback;
    CCallback<FSuperEasySteamImpl, AvatarImageLoaded_t> AvatarImageLoadedCallback;
    CCallback<FSuperEasySteamImpl, UserAchievementIconFetched_t> AchievementIconFetchedCallback;
    CCallback<FSuperEasySteamImpl, LobbyChatUpdate_t> LobbyChatUpdateCallback;
    CCallback<FSuperEasySteamImpl, UserStatsReceived_t> UserStatsReceivedCallback;
    CCallback<FSuperEasySteamImpl, UserAchievementStored_t> UserAchievementStoredCallback;
    CCallback<FSuperEasySteamImpl, UserStatsStored_t> UserStatsStoredCallback;
    CCallback<FSuperEasySteamImpl, GameOverlayActivated_t> OverlayActivatedCallback;
    CCallback<FSuperEasySteamImpl, DlcInstalled_t> DLCInstalledCallback;

    bool IsReady() const
    {
        return SESRuntime::IsInitialized() && SteamUtils() != nullptr && SteamUser() != nullptr && SteamFriends() != nullptr &&
               SteamMatchmaking() != nullptr && SteamUserStats() != nullptr;
    }

    void AddCall(FSESPendingCall&& Pending)
    {
        if (Pending.Call != k_uAPICallInvalid)
        {
            PendingCalls.Add(MoveTemp(Pending));
        }
    }

    // The same two pins have three meanings. Global ranks start at 1, relative offsets
    // straddle the local player at 0, and a friends query ignores both bounds.
    bool StartDownloadLeaderboard(const FString& LeaderboardName, uint64 Handle,
        ESESLeaderboardRequestType RequestType, int32 RangeStart, int32 RangeEnd)
    {
        if (!IsReady() || Handle == 0)
        {
            return false;
        }

        if (RequestType == ESESLeaderboardRequestType::GlobalTop)
        {
            RangeStart = FMath::Max(1, RangeStart);
            RangeEnd = FMath::Max(RangeStart, RangeEnd);
        }
        else if (RequestType == ESESLeaderboardRequestType::GlobalAroundUser)
        {
            RangeStart = FMath::Min(RangeStart, 0);
            RangeEnd = FMath::Max(RangeEnd, 0);
        }
        else
        {
            RangeStart = 0;
            RangeEnd = 0;
        }

        const SteamAPICall_t Call = SteamUserStats()->DownloadLeaderboardEntries(
            static_cast<SteamLeaderboard_t>(Handle), ToSteamRequestType(RequestType), RangeStart, RangeEnd);
        if (Call == k_uAPICallInvalid)
        {
            return false;
        }

        FSESPendingCall Pending;
        Pending.Call = Call;
        Pending.Type = ESESPendingCallType::DownloadLeaderboard;
        Pending.Name = LeaderboardName;
        Pending.LeaderboardRequestType = RequestType;
        Pending.RangeStart = RangeStart;
        Pending.RangeEnd = RangeEnd;
        AddCall(MoveTemp(Pending));
        return true;
    }

    bool StartUploadLeaderboard(const FString& LeaderboardName, uint64 Handle, int32 Score,
        ESESLeaderboardUploadMethod UploadMethod, const TArray<int32>& Details)
    {
        if (!IsReady() || Handle == 0 || bLeaderboardUploadPending)
        {
            return false;
        }

        const int32* DetailData = Details.Num() > 0 ? Details.GetData() : nullptr;
        // Keep the upload cap aligned with NativeDetails in the download path. A game
        // that stores custom columns should keep their order stable across releases.
        const int32 DetailCount = FMath::Min(Details.Num(), 64);
        const SteamAPICall_t Call = SteamUserStats()->UploadLeaderboardScore(
            static_cast<SteamLeaderboard_t>(Handle), ToSteamUploadMethod(UploadMethod), Score, DetailData, DetailCount);
        if (Call == k_uAPICallInvalid)
        {
            return false;
        }

        FSESPendingCall Pending;
        Pending.Call = Call;
        Pending.Type = ESESPendingCallType::UploadLeaderboard;
        Pending.Name = LeaderboardName;
        Pending.Score = Score;
        Pending.UploadMethod = UploadMethod;
        Pending.Details = Details;
        bLeaderboardUploadPending = true;
        AddCall(MoveTemp(Pending));
        return true;
    }

    bool StartFindLeaderboard(const FString& LeaderboardName, bool bCreate,
        ESESLeaderboardSortMethod SortMethod, ESESLeaderboardDisplayType DisplayType,
        ESESLeaderboardFollowup Followup, ESESLeaderboardRequestType RequestType,
        int32 RangeStart, int32 RangeEnd, int32 Score,
        ESESLeaderboardUploadMethod UploadMethod, const TArray<int32>& Details)
    {
        if (!IsReady() || LeaderboardName.IsEmpty())
        {
            return false;
        }

        SteamAPICall_t Call = k_uAPICallInvalid;
        if (bCreate)
        {
            Call = SteamUserStats()->FindOrCreateLeaderboard(
                TCHAR_TO_UTF8(*LeaderboardName), ToSteamSortMethod(SortMethod), ToSteamDisplayType(DisplayType));
        }
        else
        {
            Call = SteamUserStats()->FindLeaderboard(TCHAR_TO_UTF8(*LeaderboardName));
        }

        if (Call == k_uAPICallInvalid)
        {
            return false;
        }

        FSESPendingCall Pending;
        Pending.Call = Call;
        Pending.Type = bCreate ? ESESPendingCallType::FindOrCreateLeaderboard : ESESPendingCallType::FindLeaderboard;
        Pending.Name = LeaderboardName;
        Pending.Followup = Followup;
        Pending.LeaderboardRequestType = RequestType;
        Pending.RangeStart = RangeStart;
        Pending.RangeEnd = RangeEnd;
        Pending.Score = Score;
        Pending.UploadMethod = UploadMethod;
        Pending.Details = Details;
        AddCall(MoveTemp(Pending));
        return true;
    }

    FSESSteamServerInfo MakeServerInfo(const CSteamID& LobbyId) const
    {
        FSESSteamServerInfo Result;
        if (!IsReady() || !LobbyId.IsValid())
        {
            return Result;
        }

        Result.LobbyId = SteamIdToString(LobbyId);
        Result.GameName = UTF8_TO_TCHAR(SteamMatchmaking()->GetLobbyData(LobbyId, SESKeys::Project));
        Result.ServerName = UTF8_TO_TCHAR(SteamMatchmaking()->GetLobbyData(LobbyId, SESKeys::ServerName));
        Result.MapName = UTF8_TO_TCHAR(SteamMatchmaking()->GetLobbyData(LobbyId, SESKeys::MapName));
        Result.CurrentPlayers = SteamMatchmaking()->GetNumLobbyMembers(LobbyId);
        Result.MaxPlayers = SteamMatchmaking()->GetLobbyMemberLimit(LobbyId);

        const CSteamID HostId = SteamMatchmaking()->GetLobbyOwner(LobbyId);
        Result.HostSteamId = SteamIdToString(HostId);
        Result.HostName = UTF8_TO_TCHAR(SteamFriends()->GetFriendPersonaName(HostId));
        Result.bOwnedByLocalUser = SteamUser()->GetSteamID() == HostId;
        Result.PingInMs = -1;
        Result.bIsLAN = false;
        Result.bUsesLobbies = true;
        Result.Backend = ESESSessionBackend::SteamLobby;
        Result.SearchResultId = INDEX_NONE;
        return Result;
    }

    // Copy and remove a completed request before broadcasting. RemoveAtSwap can move
    // another element, and a Blueprint listener can immediately enqueue more work.
    // Walk backwards so moved entries have already been visited this tick.
    void Poll()
    {
        if (!IsReady())
        {
            return;
        }

        for (int32 Index = PendingCalls.Num() - 1; Index >= 0; --Index)
        {
            FSESPendingCall Pending = PendingCalls[Index];
            bool bFailed = false;
            if (!SteamUtils()->IsAPICallCompleted(Pending.Call, &bFailed))
            {
                continue;
            }

            PendingCalls.RemoveAtSwap(Index); // supported in both UE4 and UE5

            switch (Pending.Type)
            {
            case ESESPendingCallType::CreateLobby:
            {
                LobbyCreated_t Result{};
                bool bCallFailed = bFailed;
                const bool bGot = SteamUtils()->GetAPICallResult(Pending.Call, &Result, sizeof(Result), LobbyCreated_t::k_iCallback, &bCallFailed);
                const bool bSuccess = bGot && !bCallFailed && Result.m_eResult == k_EResultOK && Result.m_ulSteamIDLobby != 0;
                // Leaving the menu can cancel our intent while the Steam call still succeeds.
                // Release the late lobby without replacing a newer host or join operation.
                if (Pending.Call != Creating)
                {
                    if (bSuccess) SteamMatchmaking()->LeaveLobby(CSteamID(Result.m_ulSteamIDLobby));
                    break;
                }
                Creating = k_uAPICallInvalid;
                if (!bSuccess)
                {
                    const FString Error = bGot ? ResultToText(Result.m_eResult) : TEXT("Steam did not return a valid CreateLobby result.");
                    Owner->OnSessionHosted.Broadcast(false, FString(), Error);
                    break;
                }

                const CSteamID LobbyId(Result.m_ulSteamIDLobby);
                CurrentLobby = Result.m_ulSteamIDLobby;
                bHosting = true;

                const FString ProjectKey = Owner->GetProjectLobbyNamespace();
                const FString HostId = SteamIdToString(SteamUser()->GetSteamID());
                // Hosting is useful only when both the local relay listener and the discovery
                // metadata are ready. Roll back both on failure before notifying the UI.
                const bool bMetadataOk = Relay.Listen(CurrentLobby, Pending.MaxPlayers, false) &&
                    SteamMatchmaking()->SetLobbyData(LobbyId, SESKeys::Plugin, SESKeys::MarkerValue) &&
                    SteamMatchmaking()->SetLobbyData(LobbyId, SESKeys::Project, TCHAR_TO_UTF8(*ProjectKey)) &&
                    SteamMatchmaking()->SetLobbyData(LobbyId, SESKeys::ServerName, TCHAR_TO_UTF8(*Pending.ServerName)) &&
                    SteamMatchmaking()->SetLobbyData(LobbyId, SESKeys::MapName, TCHAR_TO_UTF8(*Pending.MapName)) &&
                    SteamMatchmaking()->SetLobbyData(LobbyId, SESKeys::HostSteamId, TCHAR_TO_UTF8(*HostId)) &&
                    SteamMatchmaking()->SetLobbyJoinable(LobbyId, true);

                if (!bMetadataOk)
                {
                    SteamMatchmaking()->LeaveLobby(LobbyId);
                    Relay.Reset();
                    CurrentLobby = 0;
                    bHosting = false;
                    Owner->OnSessionHosted.Broadcast(false, FString(), TEXT("Steam relay listener or lobby metadata setup failed."));
                    break;
                }

                Owner->OnSessionHosted.Broadcast(true, SteamIdToString(LobbyId), FString());
                Owner->OnCurrentSessionUpdated.Broadcast(MakeServerInfo(LobbyId));

                if (Pending.bOpenMap && !Pending.MapName.IsEmpty())
                {
                    if (UWorld* World = Owner->GetWorld())
                    {
                        UGameplayStatics::OpenLevel(World, FName(*Pending.MapName), true, TEXT("listen"));
                    }
                }
                break;
            }

            case ESESPendingCallType::FindLobbies:
            {
                bLobbySearchPending = false;
                LobbyMatchList_t Result{};
                bool bCallFailed = bFailed;
                const bool bGot = SteamUtils()->GetAPICallResult(Pending.Call, &Result, sizeof(Result), LobbyMatchList_t::k_iCallback, &bCallFailed);
                if (!bGot || bCallFailed)
                {
                    Owner->OnSessionsFound.Broadcast(false, TArray<FSESSteamServerInfo>(), TEXT("Steam lobby search failed."));
                    break;
                }

                TArray<FSESSteamServerInfo> Servers;
                Servers.Reserve(static_cast<int32>(Result.m_nLobbiesMatching));
                for (uint32 LobbyIndex = 0; LobbyIndex < Result.m_nLobbiesMatching; ++LobbyIndex)
                {
                    const CSteamID LobbyId = SteamMatchmaking()->GetLobbyByIndex(static_cast<int>(LobbyIndex));
                    if (LobbyId.IsValid())
                    {
                        const FString GameName = UTF8_TO_TCHAR(SteamMatchmaking()->GetLobbyData(LobbyId, SESKeys::Project));
                        const FString Marker = UTF8_TO_TCHAR(SteamMatchmaking()->GetLobbyData(LobbyId, SESKeys::Plugin));
                        if (GameName.Equals(Owner->GetProjectLobbyNamespace(), ESearchCase::CaseSensitive) &&
                            Marker.Equals(UTF8_TO_TCHAR(SESKeys::MarkerValue), ESearchCase::CaseSensitive))
                        {
                            Servers.Add(MakeServerInfo(LobbyId));
                        }
                    }
                }
                Owner->OnSessionsFound.Broadcast(true, Servers, FString());
                break;
            }

            case ESESPendingCallType::JoinLobby:
            {
                const uint64 CompletedLobby = FCString::Strtoui64(*Pending.LobbyId, nullptr, 10);
                if (JoiningLobby != CompletedLobby)
                {
                    // The user left while JoinLobby was in flight; do not resurrect
                    // the session or start an unexpected ClientTravel.
                    UE_LOG(LogSuperEasySteam, Log, TEXT("Ignoring stale JoinLobby result for %s (join was cancelled)."), *Pending.LobbyId);
                    // Steam may have completed the async join even though we
                    // cancelled our local request. Leave that stale membership.
                    if (CompletedLobby != 0 && CompletedLobby != CurrentLobby)
                    {
                        SteamMatchmaking()->LeaveLobby(CSteamID(CompletedLobby));
                    }
                    break;
                }
                // Clear before broadcasting; Blueprint delegates can synchronously
                // try another JoinSteamSession from OnSessionJoined.
                JoiningLobby = 0;
                LobbyEnter_t Result{};
                bool bCallFailed = bFailed;
                const bool bGot = SteamUtils()->GetAPICallResult(Pending.Call, &Result, sizeof(Result), LobbyEnter_t::k_iCallback, &bCallFailed);
                const bool bSuccess = bGot && !bCallFailed &&
                    Result.m_EChatRoomEnterResponse == k_EChatRoomEnterResponseSuccess && Result.m_ulSteamIDLobby != 0;
                if (!bSuccess)
                {
                    const FString Error = bGot
                        ? FString::Printf(TEXT("Steam lobby join failed. ChatRoomEnterResponse=%u"), Result.m_EChatRoomEnterResponse)
                        : TEXT("Steam did not return a valid JoinLobby result.");
                    Owner->OnSessionJoined.Broadcast(false, Pending.LobbyId, FString(), Error);
                    break;
                }

                const CSteamID LobbyId(Result.m_ulSteamIDLobby);
                const FString GameName = UTF8_TO_TCHAR(SteamMatchmaking()->GetLobbyData(LobbyId, SESKeys::Project));
                const FString Marker = UTF8_TO_TCHAR(SteamMatchmaking()->GetLobbyData(LobbyId, SESKeys::Plugin));
                if (!GameName.Equals(Owner->GetProjectLobbyNamespace(), ESearchCase::CaseSensitive) || Marker != UTF8_TO_TCHAR(SESKeys::MarkerValue))
                {
                    SteamMatchmaking()->LeaveLobby(LobbyId);
                    Owner->OnSessionJoined.Broadcast(false, Pending.LobbyId, FString(),
                        TEXT("Lobby belongs to a different GameName or does not use Super Easy Steam."));
                    break;
                }
                CurrentLobby = Result.m_ulSteamIDLobby;
                const CSteamID HostId = SteamMatchmaking()->GetLobbyOwner(LobbyId);
                bHosting = HostId == SteamUser()->GetSteamID();
                // This address works only on the joining machine. Pass the lobby ID to friends,
                // never the temporary port that ClientTravel uses to reach our local relay.
                const uint16 LocalPort = bHosting ? 0 : Relay.Connect(HostId.ConvertToUint64());
                if (!LocalPort)
                {
                    SteamMatchmaking()->LeaveLobby(LobbyId);
                    CurrentLobby = 0;
                    bHosting = false;
                    Owner->OnSessionJoined.Broadcast(false, Pending.LobbyId, FString(), TEXT("Steam relay connection could not start."));
                    break;
                }
                const FString ConnectString = FString::Printf(TEXT("127.0.0.1:%d"), int32(LocalPort));

                // CurrentLobby was set above, so reentrant Join calls from the
                // success event are rejected instead of spawning another PendingNetDriver.
                Owner->OnSessionJoined.Broadcast(true, SteamIdToString(LobbyId), ConnectString, FString());
                Owner->OnCurrentSessionUpdated.Broadcast(MakeServerInfo(LobbyId));

                // A Blueprint bound to the success event may have left the lobby already.
                // Recheck ownership of the request before issuing travel on its behalf.
                if (Pending.bAutoTravel && !bHosting && CurrentLobby == Result.m_ulSteamIDLobby && Relay.Active())
                {
                    APlayerController* PC = Pending.PlayerController.Get();
                    if (!PC)
                    {
                        if (UGameInstance* GI = Owner->GetGameInstance())
                        {
                            PC = GI->GetFirstLocalPlayerController();
                        }
                    }
                    if (PC)
                    {
                        UE_LOG(LogSuperEasySteam, Log, TEXT("Lobby join complete. Starting one ClientTravel to %s"), *ConnectString);
                        PC->ClientTravel(ConnectString, TRAVEL_Absolute);
                    }
                    else
                    {
                        UE_LOG(LogSuperEasySteam, Warning, TEXT("Lobby join complete, but no local PlayerController was available for automatic ClientTravel."));
                    }
                }
                break;
            }

            case ESESPendingCallType::FindLeaderboard:
            case ESESPendingCallType::FindOrCreateLeaderboard:
            {
                LeaderboardFindResult_t Result{};
                bool bCallFailed = bFailed;
                const bool bGot = SteamUtils()->GetAPICallResult(Pending.Call, &Result, sizeof(Result), LeaderboardFindResult_t::k_iCallback, &bCallFailed);
                const bool bFound = bGot && !bCallFailed && Result.m_bLeaderboardFound != 0 && Result.m_hSteamLeaderboard != 0;
                if (bFound)
                {
                    LeaderboardHandles.Add(Pending.Name, static_cast<uint64>(Result.m_hSteamLeaderboard));
                }

                Owner->OnLeaderboardFound.Broadcast(Pending.Name, bFound, bFound ? FString() : TEXT("Steam leaderboard was not found."));

                if (!bFound)
                {
                    if (Pending.Followup == ESESLeaderboardFollowup::Read)
                    {
                        Owner->OnLeaderboardRead.Broadcast(Pending.Name, false, TArray<FSESLeaderboardEntry>(), TEXT("Steam leaderboard was not found."));
                    }
                    else if (Pending.Followup == ESESLeaderboardFollowup::Upload)
                    {
                        Owner->OnLeaderboardScoreUploaded.Broadcast(Pending.Name, false, false, 0, 0, TEXT("Steam leaderboard was not found."));
                    }
                    break;
                }

                const uint64 Handle = static_cast<uint64>(Result.m_hSteamLeaderboard);
                if (Pending.Followup == ESESLeaderboardFollowup::Read)
                {
                    if (!StartDownloadLeaderboard(Pending.Name, Handle, Pending.LeaderboardRequestType, Pending.RangeStart, Pending.RangeEnd))
                    {
                        Owner->OnLeaderboardRead.Broadcast(Pending.Name, false, TArray<FSESLeaderboardEntry>(), TEXT("Could not start leaderboard download."));
                    }
                }
                else if (Pending.Followup == ESESLeaderboardFollowup::Upload)
                {
                    if (!StartUploadLeaderboard(Pending.Name, Handle, Pending.Score, Pending.UploadMethod, Pending.Details))
                    {
                        Owner->OnLeaderboardScoreUploaded.Broadcast(Pending.Name, false, false, 0, 0, TEXT("Could not start leaderboard upload."));
                    }
                }
                break;
            }

            case ESESPendingCallType::DownloadLeaderboard:
            {
                LeaderboardScoresDownloaded_t Result{};
                bool bCallFailed = bFailed;
                const bool bGot = SteamUtils()->GetAPICallResult(Pending.Call, &Result, sizeof(Result), LeaderboardScoresDownloaded_t::k_iCallback, &bCallFailed);
                if (!bGot || bCallFailed)
                {
                    Owner->OnLeaderboardRead.Broadcast(Pending.Name, false, TArray<FSESLeaderboardEntry>(), TEXT("Steam leaderboard download failed."));
                    break;
                }

                TArray<FSESLeaderboardEntry> Entries;
                Entries.Reserve(Result.m_cEntryCount);
                for (int32 EntryIndex = 0; EntryIndex < Result.m_cEntryCount; ++EntryIndex)
                {
                    LeaderboardEntry_t NativeEntry{};
                    int32 NativeDetails[64]{};
                    if (!SteamUserStats()->GetDownloadedLeaderboardEntry(Result.m_hSteamLeaderboardEntries, EntryIndex, &NativeEntry, NativeDetails, 64))
                    {
                        continue;
                    }

                    FSESLeaderboardEntry Entry;
                    Entry.GlobalRank = NativeEntry.m_nGlobalRank;
                    Entry.Score = NativeEntry.m_nScore;
                    Entry.SteamId = SteamIdToString(NativeEntry.m_steamIDUser);
                    Entry.PersonaName = UTF8_TO_TCHAR(SteamFriends()->GetFriendPersonaName(NativeEntry.m_steamIDUser));
                    if (Entry.PersonaName.IsEmpty())
                    {
                        SteamFriends()->RequestUserInformation(NativeEntry.m_steamIDUser, false);
                    }
                    Entry.Avatar = Owner->GetSteamAvatarById(Entry.SteamId, ESESSteamAvatarSize::Medium);
                    for (int32 DetailIndex = 0; DetailIndex < FMath::Min(NativeEntry.m_cDetails, 64); ++DetailIndex)
                    {
                        Entry.Details.Add(NativeDetails[DetailIndex]);
                    }
                    Entries.Add(MoveTemp(Entry));
                }

                Owner->OnLeaderboardRead.Broadcast(Pending.Name, true, Entries, FString());
                break;
            }

            case ESESPendingCallType::UploadLeaderboard:
            {
                bLeaderboardUploadPending = false;
                LeaderboardScoreUploaded_t Result{};
                bool bCallFailed = bFailed;
                const bool bGot = SteamUtils()->GetAPICallResult(Pending.Call, &Result, sizeof(Result), LeaderboardScoreUploaded_t::k_iCallback, &bCallFailed);
                const bool bSuccess = bGot && !bCallFailed && Result.m_bSuccess != 0;
                Owner->OnLeaderboardScoreUploaded.Broadcast(
                    Pending.Name,
                    bSuccess,
                    bSuccess && Result.m_bScoreChanged != 0,
                    bSuccess ? Result.m_nGlobalRankNew : 0,
                    bSuccess ? Result.m_nGlobalRankPrevious : 0,
                    bSuccess ? FString() : TEXT("Steam leaderboard score upload failed."));
                break;
            }
            }
        }
    }

    void OnLobbyJoinRequested(GameLobbyJoinRequested_t* Callback)
    {
        if (!Owner || !Callback)
        {
            return;
        }
        Owner->NativeHandleInviteAccepted(SteamIdToString(Callback->m_steamIDLobby), SteamIdToString(Callback->m_steamIDFriend));
    }

    void OnAvatarImageLoaded(AvatarImageLoaded_t* Callback)
    {
        if (!Owner || !Callback)
        {
            return;
        }
        Owner->NativeHandleAvatarLoaded(SteamIdToString(Callback->m_steamID));
    }

    void OnAchievementIconFetched(UserAchievementIconFetched_t* Callback)
    {
        if (!Owner || !Callback || !SteamUtils() || Callback->m_nGameID.AppID() != SteamUtils()->GetAppID())
        {
            return;
        }
        Owner->NativeHandleAchievementIconFetched(
            UTF8_TO_TCHAR(Callback->m_rgchAchievementName),
            Callback->m_bAchieved != 0,
            Callback->m_nIconHandle);
    }

    void OnLobbyChatUpdate(LobbyChatUpdate_t* Callback)
    {
        if (!Owner || !Callback || Callback->m_ulSteamIDLobby != CurrentLobby)
        {
            return;
        }
        Owner->NativeHandleLobbyMemberChanged();
    }

    void OnUserStatsReceived(UserStatsReceived_t* Callback)
    {
        if (!Owner || !Callback)
        {
            return;
        }
        const bool bSuccess = Callback->m_eResult == k_EResultOK;
        Owner->NativeHandleUserStatsReceived(bSuccess, bSuccess ? FString() : ResultToText(Callback->m_eResult));
    }

    void OnUserAchievementStored(UserAchievementStored_t* Callback)
    {
        if (!Owner || !Callback)
        {
            return;
        }
        Owner->NativeHandleAchievementStored(
            UTF8_TO_TCHAR(Callback->m_rgchAchievementName), true,
            static_cast<int32>(Callback->m_nCurProgress), static_cast<int32>(Callback->m_nMaxProgress));
    }

    void OnUserStatsStored(UserStatsStored_t* Callback)
    {
        if (!Owner || !Callback)
        {
            return;
        }
        const bool bSuccess = Callback->m_eResult == k_EResultOK;
        Owner->NativeHandleStatsStored(bSuccess, bSuccess ? FString() : ResultToText(Callback->m_eResult));
    }

    void OnOverlayActivated(GameOverlayActivated_t* Callback)
    {
        if (!Owner || !Callback) return;
        const bool bActive = Callback->m_bActive != 0;
        UE_LOG(LogSuperEasySteam, Log, TEXT("Steam overlay active=%d"), int32(bActive));
        Owner->OnSteamOverlayChanged.Broadcast(bActive);
    }

    void OnDLCInstalled(DlcInstalled_t* Callback)
    {
        if (!Owner || !Callback || !SteamApps() || Callback->m_nAppID == k_uAppIdInvalid)
        {
            return;
        }
        // The callback represents Steam's installation completion, not Unreal
        // mounting a separately cooked .pak/.utoc/.ucas asset container.
        const int32 DLCAppId = static_cast<int32>(Callback->m_nAppID);
        UE_LOG(LogSuperEasySteam, Log, TEXT("Steam DLC installed: %d"), DLCAppId);
        Owner->OnSteamDLCInstalled.Broadcast(DLCAppId);
    }
};
#endif // WITH_SUPEREASY_STEAM

namespace SESOnlineKeys
{
    static const FName Plugin(TEXT("SES_PLUGIN"));
    static const FName Project(TEXT("SES_PROJECT"));
    static const FName ServerName(TEXT("SES_SERVER_NAME"));
    static const FName MapName(TEXT("SES_MAP_NAME"));
}

// Unreal session path for LAN and explicit non-lobby requests. Preserve native
// results here because a displayed server name or address cannot reconstruct
// the platform-specific data required by IOnlineSession::JoinSession.
class FSuperEasySteamOnlineSessionImpl
{
public:
    explicit FSuperEasySteamOnlineSessionImpl(USuperEasySteamSubsystem* InOwner)
        : Owner(InOwner)
    {
    }

    ~FSuperEasySteamOnlineSessionImpl()
    {
        ClearDelegates();
    }

    USuperEasySteamSubsystem* Owner = nullptr;
    TSharedPtr<FOnlineSessionSearch> ActiveSearch;
    TMap<int32, FOnlineSessionSearchResult> CachedSearchResults;
    int32 NextSearchResultId = 1;
    bool bInSession = false;
    bool bHosting = false;
    bool bCurrentLAN = false;
    bool bCurrentUsesLobbies = false;
    TWeakObjectPtr<APlayerController> PendingPlayerController;

    FDelegateHandle CreateHandle;
    FDelegateHandle FindHandle;
    FDelegateHandle JoinHandle;

    IOnlineSessionPtr GetSessions() const
    {
        IOnlineSubsystem* OSS = IOnlineSubsystem::Get();
        return OSS ? OSS->GetSessionInterface() : nullptr;
    }

    // These delegates target an ordinary C++ object. Remove them from the session
    // interface before destroying the object or reusing a completion handler.
    void ClearDelegates()
    {
        IOnlineSessionPtr Sessions = GetSessions();
        if (!Sessions.IsValid())
        {
            return;
        }
        if (CreateHandle.IsValid())
        {
            Sessions->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);
            CreateHandle.Reset();
        }
        if (FindHandle.IsValid())
        {
            Sessions->ClearOnFindSessionsCompleteDelegate_Handle(FindHandle);
            FindHandle.Reset();
        }
        if (JoinHandle.IsValid())
        {
            Sessions->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
            JoinHandle.Reset();
        }
    }

    bool Create(int32 PublicConnections, bool bUseLAN, bool bUseLobbies, const FString& ServerName, const FString& MapName)
    {
        IOnlineSessionPtr Sessions = GetSessions();
        if (!Sessions.IsValid() || !Owner)
        {
            if (Owner)
            {
                Owner->OnSessionHosted.Broadcast(false, FString(), TEXT("Unreal session interface is unavailable."));
            }
            return false;
        }

        if (Sessions->GetNamedSession(NAME_GameSession) != nullptr)
        {
            Owner->OnSessionHosted.Broadcast(false, FString(), TEXT("A GameSession already exists. Leave/destroy it before creating another session."));
            return false;
        }

        FOnlineSessionSettings Settings;
        Settings.bIsLANMatch = bUseLAN;
        Settings.NumPublicConnections = FMath::Max(1, PublicConnections);
        Settings.NumPrivateConnections = 0;
        Settings.bShouldAdvertise = true;
        Settings.bAllowJoinInProgress = true;
        Settings.bAllowInvites = true;
        Settings.bUsesPresence = !bUseLAN;
        Settings.bAllowJoinViaPresence = !bUseLAN;
        Settings.bAllowJoinViaPresenceFriendsOnly = false;
#if ENGINE_MAJOR_VERSION >= 5 || (ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION >= 27)
        Settings.bUseLobbiesIfAvailable = bUseLobbies;
#endif
        Settings.Set(SESOnlineKeys::Plugin, FString(TEXT("1")), EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
        Settings.Set(SESOnlineKeys::Project, Owner->GetProjectLobbyNamespace(), EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
        Settings.Set(SESOnlineKeys::ServerName, ServerName, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
        Settings.Set(SESOnlineKeys::MapName, MapName, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);

        bCurrentLAN = bUseLAN;
        bCurrentUsesLobbies = bUseLobbies;
        CreateHandle = Sessions->AddOnCreateSessionCompleteDelegate_Handle(
            FOnCreateSessionCompleteDelegate::CreateRaw(this, &FSuperEasySteamOnlineSessionImpl::OnCreateComplete));

        if (!Sessions->CreateSession(0, NAME_GameSession, Settings))
        {
            Sessions->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);
            CreateHandle.Reset();
            Owner->OnSessionHosted.Broadcast(false, FString(), TEXT("Unreal rejected CreateSession."));
            return false;
        }
        return true;
    }

    void OnCreateComplete(FName SessionName, bool bWasSuccessful)
    {
        IOnlineSessionPtr Sessions = GetSessions();
        if (Sessions.IsValid() && CreateHandle.IsValid())
        {
            Sessions->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);
            CreateHandle.Reset();
        }

        bInSession = bWasSuccessful;
        bHosting = bWasSuccessful;
        FString SessionId;
        if (bWasSuccessful && Sessions.IsValid())
        {
            if (FNamedOnlineSession* Named = Sessions->GetNamedSession(SessionName))
            {
                if (Named->SessionInfo.IsValid())
                {
                    SessionId = Named->SessionInfo->GetSessionId().ToString();
                }
            }
        }

        if (Owner)
        {
            Owner->OnSessionHosted.Broadcast(bWasSuccessful, SessionId,
                bWasSuccessful ? FString() : TEXT("Unreal session creation failed."));
            if (bWasSuccessful)
            {
                FSESSteamServerInfo Info;
                if (GetCurrentInfo(Info))
                {
                    Owner->OnCurrentSessionUpdated.Broadcast(Info);
                }
            }
        }
    }

    bool Find(int32 MaxResults, bool bUseLAN, bool bUseLobbies)
    {
        IOnlineSessionPtr Sessions = GetSessions();
        if (!Sessions.IsValid() || !Owner || ActiveSearch.IsValid())
        {
            return false;
        }

        // IDs restart at one on each search. Refresh the entire list in the UI. An old
        // row could otherwise select a different server that reused its numeric key.
        CachedSearchResults.Empty();
        NextSearchResultId = 1;
        ActiveSearch = MakeShared<FOnlineSessionSearch>();
        ActiveSearch->MaxSearchResults = FMath::Clamp(MaxResults, 1, 5000);
        ActiveSearch->bIsLanQuery = bUseLAN;
        ActiveSearch->PingBucketSize = 50;

        if (!bUseLAN)
        {
            ActiveSearch->QuerySettings.Set(SESOnlineKeys::Plugin, FString(TEXT("1")), EOnlineComparisonOp::Equals);
            ActiveSearch->QuerySettings.Set(SESOnlineKeys::Project, Owner->GetProjectLobbyNamespace(), EOnlineComparisonOp::Equals);
        }

        bCurrentLAN = bUseLAN;
        bCurrentUsesLobbies = bUseLobbies;
        FindHandle = Sessions->AddOnFindSessionsCompleteDelegate_Handle(
            FOnFindSessionsCompleteDelegate::CreateRaw(this, &FSuperEasySteamOnlineSessionImpl::OnFindComplete));

        if (!Sessions->FindSessions(0, ActiveSearch.ToSharedRef()))
        {
            Sessions->ClearOnFindSessionsCompleteDelegate_Handle(FindHandle);
            FindHandle.Reset();
            ActiveSearch.Reset();
            Owner->OnSessionsFound.Broadcast(false, TArray<FSESSteamServerInfo>(), TEXT("Unreal rejected FindSessions."));
            return false;
        }
        return true;
    }

    FSESSteamServerInfo MakeInfo(const FOnlineSessionSearchResult& Result, int32 ResultId) const
    {
        FSESSteamServerInfo Info;
        Info.Backend = ESESSessionBackend::UnrealSession;
        Result.Session.SessionSettings.Get(SESOnlineKeys::Project, Info.GameName);
        Info.SearchResultId = ResultId;
        Info.PingInMs = Result.PingInMs;
        Info.bIsLAN = Result.Session.SessionSettings.bIsLANMatch;
#if ENGINE_MAJOR_VERSION >= 5 || (ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION >= 27)
        Info.bUsesLobbies = Result.Session.SessionSettings.bUseLobbiesIfAvailable;
#else
        Info.bUsesLobbies = false;
#endif
        Result.Session.SessionSettings.Get(SESOnlineKeys::ServerName, Info.ServerName);
        Result.Session.SessionSettings.Get(SESOnlineKeys::MapName, Info.MapName);
        Info.MaxPlayers = Result.Session.SessionSettings.NumPublicConnections;
        Info.CurrentPlayers = FMath::Max(0, Info.MaxPlayers - Result.Session.NumOpenPublicConnections);
        Info.HostName = Result.Session.OwningUserName;
        if (Result.Session.OwningUserId.IsValid())
        {
            Info.HostSteamId = Result.Session.OwningUserId->ToString();
        }
        if (Result.Session.SessionInfo.IsValid())
        {
            Info.LobbyId = Result.Session.SessionInfo->GetSessionId().ToString();
        }
        return Info;
    }

    void OnFindComplete(bool bWasSuccessful)
    {
        IOnlineSessionPtr Sessions = GetSessions();
        if (Sessions.IsValid() && FindHandle.IsValid())
        {
            Sessions->ClearOnFindSessionsCompleteDelegate_Handle(FindHandle);
            FindHandle.Reset();
        }

        TArray<FSESSteamServerInfo> Results;
        if (bWasSuccessful && ActiveSearch.IsValid())
        {
            Results.Reserve(ActiveSearch->SearchResults.Num());
            for (const FOnlineSessionSearchResult& NativeResult : ActiveSearch->SearchResults)
            {
                const int32 ResultId = NextSearchResultId++;
                CachedSearchResults.Add(ResultId, NativeResult);
                Results.Add(MakeInfo(NativeResult, ResultId));
            }
        }
        ActiveSearch.Reset();

        if (Owner)
        {
            Owner->OnSessionsFound.Broadcast(bWasSuccessful, Results,
                bWasSuccessful ? FString() : TEXT("Unreal session search failed."));
        }
    }

    bool Join(APlayerController* PlayerController, const FSESSteamServerInfo& SearchResult)
    {
        IOnlineSessionPtr Sessions = GetSessions();
        const FOnlineSessionSearchResult* NativeResult = CachedSearchResults.Find(SearchResult.SearchResultId);
        if (!Sessions.IsValid() || !Owner || !NativeResult || !NativeResult->IsValid())
        {
            if (Owner)
            {
                Owner->OnSessionJoined.Broadcast(false, SearchResult.LobbyId, FString(), TEXT("The Unreal session search result is no longer valid. Find sessions again."));
            }
            return false;
        }

        PendingPlayerController = PlayerController;
        JoinHandle = Sessions->AddOnJoinSessionCompleteDelegate_Handle(
            FOnJoinSessionCompleteDelegate::CreateRaw(this, &FSuperEasySteamOnlineSessionImpl::OnJoinComplete));
        if (!Sessions->JoinSession(0, NAME_GameSession, *NativeResult))
        {
            Sessions->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
            JoinHandle.Reset();
            PendingPlayerController.Reset();
            Owner->OnSessionJoined.Broadcast(false, SearchResult.LobbyId, FString(), TEXT("Unreal rejected JoinSession."));
            return false;
        }
        return true;
    }

    void OnJoinComplete(FName SessionName, EOnJoinSessionCompleteResult::Type Result)
    {
        IOnlineSessionPtr Sessions = GetSessions();
        if (Sessions.IsValid() && JoinHandle.IsValid())
        {
            Sessions->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
            JoinHandle.Reset();
        }

        const bool bSuccess = Result == EOnJoinSessionCompleteResult::Success;
        FString ConnectString;
        if (bSuccess && Sessions.IsValid())
        {
            Sessions->GetResolvedConnectString(SessionName, ConnectString);
        }

        if (bSuccess && !ConnectString.IsEmpty())
        {
            APlayerController* PC = PendingPlayerController.Get();
            if (!PC && Owner && Owner->GetGameInstance())
            {
                PC = Owner->GetGameInstance()->GetFirstLocalPlayerController();
            }
            if (PC)
            {
                PC->ClientTravel(ConnectString, TRAVEL_Absolute);
            }
        }

        PendingPlayerController.Reset();
        bInSession = bSuccess;
        bHosting = false;
        if (Owner)
        {
            Owner->OnSessionJoined.Broadcast(bSuccess, FString(), ConnectString,
                bSuccess ? FString() : FString::Printf(TEXT("Unreal JoinSession failed (%d)."), static_cast<int32>(Result)));
        }
    }

    void Leave()
    {
        IOnlineSessionPtr Sessions = GetSessions();
        if (Sessions.IsValid() && Sessions->GetNamedSession(NAME_GameSession) != nullptr)
        {
            Sessions->DestroySession(NAME_GameSession);
        }
        bInSession = false;
        bHosting = false;
    }

    bool GetCurrentInfo(FSESSteamServerInfo& OutInfo) const
    {
        IOnlineSessionPtr Sessions = GetSessions();
        if (!Sessions.IsValid())
        {
            return false;
        }
        FNamedOnlineSession* Named = Sessions->GetNamedSession(NAME_GameSession);
        if (!Named)
        {
            return false;
        }

        OutInfo = FSESSteamServerInfo();
        OutInfo.Backend = ESESSessionBackend::UnrealSession;
        OutInfo.bIsLAN = Named->SessionSettings.bIsLANMatch;
#if ENGINE_MAJOR_VERSION >= 5 || (ENGINE_MAJOR_VERSION == 4 && ENGINE_MINOR_VERSION >= 27)
        OutInfo.bUsesLobbies = Named->SessionSettings.bUseLobbiesIfAvailable;
#else
        OutInfo.bUsesLobbies = false;
#endif
        Named->SessionSettings.Get(SESOnlineKeys::Project, OutInfo.GameName);
        Named->SessionSettings.Get(SESOnlineKeys::ServerName, OutInfo.ServerName);
        Named->SessionSettings.Get(SESOnlineKeys::MapName, OutInfo.MapName);
        OutInfo.MaxPlayers = Named->SessionSettings.NumPublicConnections;
        OutInfo.CurrentPlayers = FMath::Max(0, OutInfo.MaxPlayers - Named->NumOpenPublicConnections);
        OutInfo.HostName = Named->OwningUserName;
        if (Named->OwningUserId.IsValid())
        {
            OutInfo.HostSteamId = Named->OwningUserId->ToString();
        }
        if (Named->SessionInfo.IsValid())
        {
            OutInfo.LobbyId = Named->SessionInfo->GetSessionId().ToString();
        }
        OutInfo.bOwnedByLocalUser = bHosting;
        return true;
    }
};

void USuperEasySteamSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);

    // This plugin does NOT load or initialize OnlineSubsystemSteam.
    // Settings are read from the project so they also work with source-built UE4/UE5.
    if (GConfig)
    {
        bool bEnabledFromConfig = bUseSteam;
        if (GConfig->GetBool(TEXT("OnlineSubsystem"), TEXT("bUsesSteam"), bEnabledFromConfig, GEngineIni))
        {
            bUseSteam = bEnabledFromConfig;
        }
        // Plugin-specific config has higher precedence than legacy settings.
        GConfig->GetBool(TEXT("SuperEasySteam"), TEXT("bUseSteam"), bUseSteam, GEngineIni);
        GConfig->GetString(TEXT("SuperEasySteam"), TEXT("GameName"), ConfiguredGameName, GEngineIni);
        ConfiguredGameName.TrimStartAndEndInline();
        if (!GConfig->GetInt(TEXT("SuperEasySteam"), TEXT("SteamAppId"), ConfiguredAppId, GEngineIni))
        {
            GConfig->GetInt(TEXT("OnlineSubsystemSteam"), TEXT("SteamDevAppId"), ConfiguredAppId, GEngineIni);
        }
    }

#if WITH_SUPEREASY_STEAM
    // The dedicated module owns SteamGameServer and pumps its callbacks separately.
    if (IsRunningDedicatedServer())
    {
        SteamInitError = TEXT("Dedicated process: Steam client lobby/voice APIs are intentionally disabled. Optional SteamGameServer registration is managed by the plugin module (see [SuperEasySteamDedicated]); game transport uses the configured server mode.");
        UE_LOG(LogSuperEasySteam, Log, TEXT("%s"), *SteamInitError);
    }
    else if (bUseSteam)
    {
        // Explicit AppID is a development override only. A Steam-launched game
        // normally already has SteamAppId supplied by the client.
        if (ConfiguredAppId > 0 && FPlatformMisc::GetEnvironmentVariable(TEXT("SteamAppId")).IsEmpty())
        {
            FPlatformMisc::SetEnvironmentVar(TEXT("SteamAppId"), *FString::FromInt(ConfiguredAppId));
        }
        SESRuntime::Acquire();
        bRuntimeAcquired = true;
        SteamInitError = SESRuntime::IsInitialized() ? FString() :
            TEXT("SteamAPI_Init failed. Start Steam, sign in, and verify SteamAppId / steam_appid.txt and steam_api runtime files.");
        if (!SteamInitError.IsEmpty())
        {
            UE_LOG(LogSuperEasySteam, Warning, TEXT("%s"), *SteamInitError);
        }
    }
    else
    {
        SteamInitError = TEXT("Steam disabled by configuration (bUseSteam=false).");
    }
    if (bUseSteam && !IsRunningDedicatedServer() && SESRuntime::EnsureApiLibraryLoaded())
    {
        Impl = new FSuperEasySteamImpl(this);
        Voice = new FSuperEasySteamVoice(this);
        DedicatedBrowser = new FSESDedicatedServerBrowser(this);
    }
#else
    SteamInitError = TEXT("This platform has no Steamworks SDK support.");
#endif
    OnlineSessionImpl = new FSuperEasySteamOnlineSessionImpl(this);
    bSteamReadyHandled = false;

#if ENGINE_MAJOR_VERSION >= 5
    CoreTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateUObject(this, &USuperEasySteamSubsystem::TickSteam), 0.0f);
#else
    CoreTickerHandle = FTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateUObject(this, &USuperEasySteamSubsystem::TickSteam), 0.0f);
#endif

    PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &USuperEasySteamSubsystem::HandlePostLoadMap);

    // Steam may become ready a little after the GameInstance subsystem itself.
    // TickSteam detects that transition and emits OnSteamReady exactly once.
    TickSteam(0.0f);
}

// Release callback listeners, audio and relay sockets while the SDK is still
// available. The final SESRuntime::Release may shut down the shared client API.
void USuperEasySteamSubsystem::Deinitialize()
{
    delete DedicatedBrowser;
    DedicatedBrowser = nullptr;
    if (Voice)
    {
        Voice->Shutdown();
        delete Voice;
        Voice = nullptr;
    }
#if WITH_SUPEREASY_STEAM
    if (Impl && Impl->IsReady() && Impl->CurrentLobby != 0)
    {
        SteamMatchmaking()->LeaveLobby(CSteamID(Impl->CurrentLobby));
        Impl->Relay.Reset();
        Impl->DedicatedId.Reset();
        Impl->CurrentLobby = 0;
        Impl->bHosting = false;
    }
#endif

    if (PostLoadMapHandle.IsValid())
    {
        FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
        PostLoadMapHandle.Reset();
    }

    if (CoreTickerHandle.IsValid())
    {
#if ENGINE_MAJOR_VERSION >= 5
        FTSTicker::GetCoreTicker().RemoveTicker(CoreTickerHandle);
#else
        FTicker::GetCoreTicker().RemoveTicker(CoreTickerHandle);
#endif
        CoreTickerHandle.Reset();
    }

    delete OnlineSessionImpl;
    OnlineSessionImpl = nullptr;

#if WITH_SUPEREASY_STEAM
    delete Impl;
    if (bRuntimeAcquired)
    {
        SESRuntime::Release();
        bRuntimeAcquired = false;
    }
#endif
    Impl = nullptr;
    bSteamReadyHandled = false;
    AvatarCache.Empty();
    AchievementIconCache.Empty();

    Super::Deinitialize();
}

bool USuperEasySteamSubsystem::TickSteam(float DeltaSeconds)
{
#if WITH_SUPEREASY_STEAM
    if (Impl && bUseSteam)
    {
        if (!SESRuntime::IsInitialized())
        {
            InitRetrySeconds += DeltaSeconds;
            // Retry failed client initialization without blocking map startup. This interval
            // is independent of relay pumping and does not time out a pending Blueprint node.
            if (InitRetrySeconds >= 5.0f)
            {
                InitRetrySeconds = 0.0f;
                if (SESRuntime::TryInitialize())
                {
                    SteamInitError.Empty();
                }
            }
        }
        if (SESRuntime::IsInitialized())
        {
            // Required when no Unreal Steam plugin is pumping callbacks for us.
            // Callbacks may change session membership. Pump the relay afterwards so it
            // uses the latest connection states, then dispatch completed requests.
            SteamAPI_RunCallbacks();
            if (!bOverlayProbeFinished)
            {
                OverlayProbeSeconds += DeltaSeconds;
                if (OverlayProbeSeconds >= 10.f)
                {
                    bOverlayProbeFinished = true;
                    UE_LOG(LogSuperEasySteam, Log, TEXT("Steam overlay enabled=%d (10s check)"), int32(IsSteamOverlayEnabled()));
                }
            }
            if (!Impl->Relay.Tick(GetWorld(), DeltaSeconds))
            {
                UE_LOG(LogSuperEasySteam, Warning, TEXT("Relay disconnected. Ending Steam session."));
                LeaveSteamSession();
            }
            if (DedicatedBrowser) DedicatedBrowser->Tick();
            if (Impl->IsReady() && !bSteamReadyHandled)
            {
                HandleSteamReadyOnce();
            }
            Impl->Poll();
            if (Voice)
            {
                Voice->Tick(DeltaSeconds);
            }
        }
    }
#endif
    return true;
}

// An invite accepted before launch arrives as +connect_lobby. Running games use
// OnLobbyJoinRequested. Both routes converge on JoinSteamSession.
void USuperEasySteamSubsystem::HandleSteamReadyOnce()
{
#if WITH_SUPEREASY_STEAM
    if (bSteamReadyHandled || !IsSteamAvailable())
    {
        return;
    }

    bSteamReadyHandled = true;
    if (auto* Utils = SteamNetworkingUtils()) Utils->InitRelayNetworkAccess();
    SteamInitError.Empty();
    UE_LOG(LogSuperEasySteam, Log, TEXT("Standalone Steamworks ready. AppID=%d GameName=%s"),
        GetSteamAppId(), *GetSteamGameName());
    SteamUserStats()->RequestUserStats(SteamUser()->GetSteamID());
    OnSteamReady.Broadcast();

    TArray<FString> Tokens;
    FString(FCommandLine::Get()).ParseIntoArrayWS(Tokens);
    for (int32 Index = 0; Index + 1 < Tokens.Num(); ++Index)
    {
        if (Tokens[Index].Equals(TEXT("+connect_lobby"), ESearchCase::IgnoreCase))
        {
            JoinSteamSession(Tokens[Index + 1], true, nullptr);
            break;
        }
    }
#endif
}

bool USuperEasySteamSubsystem::IsSteamOverlayEnabled() const
{
#if WITH_SUPEREASY_STEAM
    return IsSteamAvailable() && SteamUtils() && SteamUtils()->IsOverlayEnabled();
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::OpenSteamOverlay()
{
#if WITH_SUPEREASY_STEAM
    if (IsSteamOverlayEnabled() && SteamFriends())
    {
        SteamFriends()->ActivateGameOverlay("friends");
        return true;
    }
#endif
    return false;
}

bool USuperEasySteamSubsystem::IsSteamAvailable() const
{
#if WITH_SUPEREASY_STEAM
    return bUseSteam && Impl && Impl->IsReady();
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::IsSteamLoggedOn() const
{
#if WITH_SUPEREASY_STEAM
    return IsSteamAvailable() && SteamUser()->BLoggedOn();
#else
    return false;
#endif
}

int32 USuperEasySteamSubsystem::GetSteamAppId() const
{
#if WITH_SUPEREASY_STEAM
    return IsSteamAvailable() ? static_cast<int32>(SteamUtils()->GetAppID()) : ConfiguredAppId;
#else
    return 0;
#endif
}

FString USuperEasySteamSubsystem::GetLocalSteamId() const
{
#if WITH_SUPEREASY_STEAM
    return IsSteamAvailable() ? SteamIdToString(SteamUser()->GetSteamID()) : FString();
#else
    return FString();
#endif
}

FString USuperEasySteamSubsystem::GetLocalPersonaName() const
{
#if WITH_SUPEREASY_STEAM
    return IsSteamAvailable() ? UTF8_TO_TCHAR(SteamFriends()->GetPersonaName()) : FString();
#else
    return FString();
#endif
}

UTexture2D* USuperEasySteamSubsystem::GetLocalSteamAvatar(ESESSteamAvatarSize Size)
{
#if WITH_SUPEREASY_STEAM
    return IsSteamAvailable() ? GetSteamAvatarById(GetLocalSteamId(), Size) : nullptr;
#else
    return nullptr;
#endif
}

UTexture2D* USuperEasySteamSubsystem::GetSteamAvatarById(const FString& SteamId, ESESSteamAvatarSize Size)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable())
    {
        return nullptr;
    }

    const FString CacheKey = FString::Printf(TEXT("%s_%d"), *SteamId, static_cast<int32>(Size));
    if (UTexture2D** Cached = AvatarCache.Find(CacheKey))
    {
        return *Cached;
    }

    CSteamID NativeId;
    if (!StringToSteamId(SteamId, NativeId))
    {
        return nullptr;
    }

    int32 ImageHandle = 0;
    switch (Size)
    {
    case ESESSteamAvatarSize::Small:  ImageHandle = SteamFriends()->GetSmallFriendAvatar(NativeId); break;
    case ESESSteamAvatarSize::Large:  ImageHandle = SteamFriends()->GetLargeFriendAvatar(NativeId); break;
    case ESESSteamAvatarSize::Medium:
    default:                          ImageHandle = SteamFriends()->GetMediumFriendAvatar(NativeId); break;
    }

    if (ImageHandle == -1)
    {
        Impl->PendingAvatarRequests.FindOrAdd(NativeId.ConvertToUint64()).Add(Size);
        SteamFriends()->RequestUserInformation(NativeId, false);
        return nullptr;
    }

    if (ImageHandle <= 0)
    {
        return nullptr;
    }

    UTexture2D* Texture = BuildSteamImageTexture(ImageHandle);
    if (Texture)
    {
        AvatarCache.Add(CacheKey, Texture);
    }
    return Texture;
#else
    return nullptr;
#endif
}

FString USuperEasySteamSubsystem::GetSteamPersonaNameById(const FString& SteamId)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable())
    {
        return FString();
    }

    CSteamID NativeId;
    if (!StringToSteamId(SteamId, NativeId))
    {
        return FString();
    }

    FString Name = UTF8_TO_TCHAR(SteamFriends()->GetFriendPersonaName(NativeId));
    if (Name.IsEmpty())
    {
        SteamFriends()->RequestUserInformation(NativeId, true);
    }
    return Name;
#else
    return FString();
#endif
}

TArray<FSESSteamFriendInfo> USuperEasySteamSubsystem::GetSteamFriends(bool bOnlyOnline, ESESSteamAvatarSize AvatarSize)
{
    TArray<FSESSteamFriendInfo> Friends;
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable())
    {
        return Friends;
    }

    const int32 Count = SteamFriends()->GetFriendCount(k_EFriendFlagImmediate);
    Friends.Reserve(Count);
    const AppId_t AppId = SteamUtils()->GetAppID();

    for (int32 Index = 0; Index < Count; ++Index)
    {
        const CSteamID FriendId = SteamFriends()->GetFriendByIndex(Index, k_EFriendFlagImmediate);
        const EPersonaState PersonaState = SteamFriends()->GetFriendPersonaState(FriendId);
        if (bOnlyOnline && PersonaState == k_EPersonaStateOffline)
        {
            continue;
        }

        FSESSteamFriendInfo Info;
        Info.SteamId = SteamIdToString(FriendId);
        Info.PersonaName = UTF8_TO_TCHAR(SteamFriends()->GetFriendPersonaName(FriendId));
        Info.State = ToFriendState(PersonaState);
        Info.Avatar = GetSteamAvatarById(Info.SteamId, AvatarSize);

        FriendGameInfo_t GameInfo{};
        if (SteamFriends()->GetFriendGamePlayed(FriendId, &GameInfo))
        {
            Info.bPlayingThisGame = GameInfo.m_gameID.AppID() == AppId;
            if (GameInfo.m_steamIDLobby.IsValid())
            {
                Info.LobbyId = SteamIdToString(GameInfo.m_steamIDLobby);
            }
        }

        Friends.Add(MoveTemp(Info));
    }
#endif
    return Friends;
}

bool USuperEasySteamSubsystem::CreateSession(APlayerController* PlayerController, int32 PublicConnections, bool bUseLAN,
    bool bUseLobbiesIfAvailable, const FString& ServerName, const FString& MapName)
{
    PublicConnections = FMath::Clamp(PublicConnections, 1, 250);
    if (ServerName.IsEmpty())
    {
        OnSessionHosted.Broadcast(false, FString(), TEXT("Server Name is empty."));
        return false;
    }

    // Main online path: direct Steamworks lobby. LAN and explicit non-lobby
    // sessions use Unreal's session interface so the Blueprint API stays familiar.
    if (!bUseLAN && bUseLobbiesIfAvailable)
    {
        if (OnlineSessionImpl && OnlineSessionImpl->bInSession)
        {
            OnSessionHosted.Broadcast(false, FString(), TEXT("A session already exists. Leave it before creating another session."));
            return false;
        }
        return HostSteamSession(ServerName, MapName, PublicConnections, ESESSteamLobbyVisibility::Public, false);
    }

#if WITH_SUPEREASY_STEAM
    if (Impl && Impl->CurrentLobby != 0)
    {
        OnSessionHosted.Broadcast(false, FString(), TEXT("A Steam lobby already exists. Leave it before creating another session."));
        return false;
    }
#endif
    return OnlineSessionImpl && OnlineSessionImpl->Create(PublicConnections, bUseLAN, bUseLobbiesIfAvailable, ServerName, MapName);
}

bool USuperEasySteamSubsystem::FindSessions(APlayerController* PlayerController, int32 MaxResults, bool bUseLAN, bool bUseLobbies, ESESSteamLobbyDistance Distance)
{
    if (!bUseLAN && bUseLobbies)
    {
        return FindSteamSessions(MaxResults, Distance);
    }
    return OnlineSessionImpl && OnlineSessionImpl->Find(MaxResults, bUseLAN, bUseLobbies);
}

// Use the backend captured by Find. Re-evaluating login state here could send
// a cached LAN result down the Steam lobby path after a late Steam login.
bool USuperEasySteamSubsystem::JoinSession(APlayerController* PlayerController, const FSESSteamServerInfo& SearchResult)
{
    if (SearchResult.Backend == ESESSessionBackend::SteamDedicatedIP || SearchResult.Backend == ESESSessionBackend::SteamDedicatedRelay)
    {
        const bool bTravelRequested = JoinDedicatedSteamServer(SearchResult.ConnectAddress, PlayerController);
        // Existing async Join Session node expects this event. This signals the
        // travel request, NOT completion of the Unreal network handshake.
        OnSessionJoined.Broadcast(bTravelRequested, FString(),
            bTravelRequested ? SearchResult.ConnectAddress : FString(),
            bTravelRequested ? FString() : TEXT("Could not initiate dedicated travel."));
        return bTravelRequested;
    }
    if (SearchResult.Backend == ESESSessionBackend::SteamLobby)
    {
        return JoinSteamSession(SearchResult.LobbyId, true, PlayerController);
    }
    return OnlineSessionImpl && OnlineSessionImpl->Join(PlayerController, SearchResult);
}

bool USuperEasySteamSubsystem::IsDedicatedSteamGameServerInitialized() const
{
    const FSESDedicatedGameServer* Server = GetSESDedicatedGameServer();
    return Server && Server->IsInitialized();
}

bool USuperEasySteamSubsystem::IsDedicatedSteamGameServerLoggedOn() const
{
    const FSESDedicatedGameServer* Server = GetSESDedicatedGameServer();
    return Server && Server->IsLoggedOn();
}

FString USuperEasySteamSubsystem::GetDedicatedSteamGameServerId() const
{
    const FSESDedicatedGameServer* Server = GetSESDedicatedGameServer();
    return Server ? Server->GetSteamId() : FString();
}

bool USuperEasySteamSubsystem::FindDedicatedSteamServers(int32 MaxResults)
{
#if WITH_SUPEREASY_STEAM
    if (DedicatedBrowser && DedicatedBrowser->Find(MaxResults)) return true;
    OnDedicatedServersFound.Broadcast(false, TArray<FSESSteamServerInfo>(),
        TEXT("Cannot start Steam dedicated server search (Steam not ready or search pending)."));
#endif
    return false;
}

FString USuperEasySteamSubsystem::GetSteamRelayStatus() const
{
#if WITH_SUPEREASY_STEAM
    if (const auto* Server = GetSESDedicatedGameServer()) return Server->RelayStatus();
    if (Impl) return Impl->Relay.Status();
#endif
    return TEXT("Idle");
}

// The server ID identifies the Steam endpoint. Only the temporary loopback port
// goes to Unreal. A true result means travel was requested, not that login succeeded.
bool USuperEasySteamSubsystem::JoinDedicatedSteamRelay(const FString& ServerSteamId, APlayerController* PlayerController)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || IsInSteamSession() || Impl->Creating || Impl->JoiningLobby || ServerSteamId.Len() > 20 ||
        ServerSteamId.IsEmpty() || !ServerSteamId.IsNumeric()) return false;
    CSteamID Id;
    if (!StringToSteamId(ServerSteamId, Id) || SteamIdToString(Id) != ServerSteamId || !Id.BGameServerAccount()) return false;
    APlayerController* PC = PlayerController ? PlayerController : UGameplayStatics::GetPlayerController(this, 0);
    if (!PC || !PC->IsLocalController()) return false;
    const uint16 LocalPort = Impl->Relay.Connect(Id.ConvertToUint64());
    if (!LocalPort) return false;
    Impl->DedicatedId = ServerSteamId;
    PC->ClientTravel(FString::Printf(TEXT("127.0.0.1:%d"), int32(LocalPort)), TRAVEL_Absolute);
    return true;
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::JoinDedicatedSteamServer(const FString& ConnectAddress, APlayerController* PlayerController)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || IsRunningDedicatedServer()) return false;
    if (IsInSteamSession())
    {
        UE_LOG(LogSuperEasySteam, Warning, TEXT("Leave/disconnect the current Steam lobby before joining a dedicated server."));
        return false;
    }
    // IP and numeric port only: do not permit ClientTravel options/URLs from server-browser data.
    FString Address = ConnectAddress;
    Address.TrimStartAndEndInline();
    if (Address.StartsWith(TEXT("steam."))) return JoinDedicatedSteamRelay(Address.Mid(6), PlayerController);
    FString IpPart, PortPart;
    if (!Address.Split(TEXT(":"), &IpPart, &PortPart)) return false;
    if (!PortPart.IsNumeric()) return false;
    const int32 Port = FCString::Atoi(*PortPart);
    if (Port <= 0 || Port > 65535) return false;
    TArray<FString> Octets;
    IpPart.ParseIntoArray(Octets, TEXT("."), false);
    if (Octets.Num() != 4) return false;
    for (const FString& Octet : Octets)
    {
        if (Octet.IsEmpty() || Octet.Len() > 3 || !Octet.IsNumeric() || FCString::Atoi(*Octet) > 255)
            return false;
    }
    APlayerController* PC = PlayerController;
    if (!PC) PC = UGameplayStatics::GetPlayerController(this, 0);
    if (!PC || !PC->IsLocalController()) return false;

    // Direct IP is selected only by an explicit IP address.
    PC->ClientTravel(Address, TRAVEL_Absolute);
    UE_LOG(LogSuperEasySteam, Log, TEXT("Dedicated Steam server: initiating IP ClientTravel to %s (direct IP)."), *Address);
    return true; // Travel requested, NOT a completed connection.
#else
    return false;
#endif
}

void USuperEasySteamSubsystem::UseSteamLobbyTransport()
{
#if WITH_SUPEREASY_STEAM
    // Retained for existing Blueprint graphs. Automatic for lobby sessions.
#endif
}

bool USuperEasySteamSubsystem::HostSteamSession(const FString& ServerName, const FString& MapName, int32 MaxPlayers,
    ESESSteamLobbyVisibility Visibility, bool bOpenMapAsListenServer)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || ServerName.IsEmpty())
    {
        OnSessionHosted.Broadcast(false, FString(), TEXT("Steam is unavailable or Server Name is empty."));
        return false;
    }

    if (!Impl->DedicatedId.IsEmpty() || Impl->JoiningLobby || Impl->Creating) return false;
    MaxPlayers = FMath::Clamp(MaxPlayers, 1, 250);
    if (Impl->CurrentLobby != 0)
    {
        SteamMatchmaking()->LeaveLobby(CSteamID(Impl->CurrentLobby));
        Impl->Relay.Reset();
        Impl->DedicatedId.Reset();
        Impl->CurrentLobby = 0;
        Impl->bHosting = false;
    }

    const SteamAPICall_t Call = SteamMatchmaking()->CreateLobby(ToSteamLobbyType(Visibility), MaxPlayers);
    if (Call == k_uAPICallInvalid)
    {
        OnSessionHosted.Broadcast(false, FString(), TEXT("Steam rejected CreateLobby."));
        return false;
    }

    FSESPendingCall Pending;
    Pending.Call = Call;
    Impl->Creating = Call;
    Pending.Type = ESESPendingCallType::CreateLobby;
    Pending.ServerName = ServerName;
    Pending.MapName = MapName;
    Pending.MaxPlayers = MaxPlayers;
    Pending.LobbyVisibility = Visibility;
    Pending.bOpenMap = bOpenMapAsListenServer;
    Impl->AddCall(MoveTemp(Pending));
    return true;
#else
    OnSessionHosted.Broadcast(false, FString(), TEXT("This platform was built without Steam support."));
    return false;
#endif
}

bool USuperEasySteamSubsystem::FindSteamSessions(int32 MaxResults, ESESSteamLobbyDistance Distance)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || Impl->bLobbySearchPending)
    {
        return false;
    }

    MaxResults = FMath::Clamp(MaxResults, 1, 50);
    const FString ProjectKey = GetProjectLobbyNamespace();
    // Set filters immediately before each request. GameName separates games sharing
    // an AppID. Distance only affects discovery and cannot select a relay location.
    SteamMatchmaking()->AddRequestLobbyListStringFilter(SESKeys::Plugin, SESKeys::MarkerValue, k_ELobbyComparisonEqual);
    SteamMatchmaking()->AddRequestLobbyListStringFilter(SESKeys::Project, TCHAR_TO_UTF8(*ProjectKey), k_ELobbyComparisonEqual);
    SteamMatchmaking()->AddRequestLobbyListDistanceFilter(ToSteamDistance(Distance));
    SteamMatchmaking()->AddRequestLobbyListResultCountFilter(MaxResults);

    const SteamAPICall_t Call = SteamMatchmaking()->RequestLobbyList();
    if (Call == k_uAPICallInvalid)
    {
        return false;
    }

    Impl->bLobbySearchPending = true;
    FSESPendingCall Pending;
    Pending.Call = Call;
    Pending.Type = ESESPendingCallType::FindLobbies;
    Impl->AddCall(MoveTemp(Pending));
    return true;
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::JoinSteamSession(const FString& LobbyId, bool bAutoTravel, APlayerController* PlayerController)
{
#if WITH_SUPEREASY_STEAM
    if (Impl && (!Impl->DedicatedId.IsEmpty() || Impl->Creating)) return false;
#endif

#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable())
    {
        return false;
    }

    CSteamID NativeLobby;
    if (!StringToSteamId(LobbyId, NativeLobby))
    {
        OnSessionJoined.Broadcast(false, LobbyId, FString(), TEXT("Invalid Steam lobby ID."));
        return false;
    }

    const uint64 RequestedLobby = NativeLobby.ConvertToUint64();

    // A pending Steam callback and an active lobby membership both represent a
    // join already in progress/completed. A second JoinLobby can otherwise start
    // another ClientTravel for the same peer before Unreal's first connection ends.
    if (Impl->JoiningLobby != 0)
    {
        UE_LOG(LogSuperEasySteam, Warning, TEXT("JoinSteamSession ignored: Steam lobby join is already pending (requested %s)."), *LobbyId);
        return false;
    }
    if (Impl->CurrentLobby == RequestedLobby)
    {
        UE_LOG(LogSuperEasySteam, Warning, TEXT("JoinSteamSession ignored: already in lobby %s. LeaveSteamSession before joining again."), *LobbyId);
        return false;
    }

    if (Impl->CurrentLobby != 0)
    {
        SteamMatchmaking()->LeaveLobby(CSteamID(Impl->CurrentLobby));
        Impl->Relay.Reset();
        Impl->DedicatedId.Reset();
        Impl->CurrentLobby = 0;
        Impl->bHosting = false;
    }

    const SteamAPICall_t Call = SteamMatchmaking()->JoinLobby(NativeLobby);
    if (Call == k_uAPICallInvalid)
    {
        OnSessionJoined.Broadcast(false, LobbyId, FString(), TEXT("Steam rejected JoinLobby."));
        return false;
    }

    FSESPendingCall Pending;
    Pending.Call = Call;
    Pending.Type = ESESPendingCallType::JoinLobby;
    Pending.LobbyId = LobbyId;
    Pending.bAutoTravel = bAutoTravel;
    Pending.PlayerController = PlayerController;
    Impl->JoiningLobby = RequestedLobby;
    Impl->AddCall(MoveTemp(Pending));
    return true;
#else
    return false;
#endif
}

void USuperEasySteamSubsystem::LeaveSteamSession()
{
    if (Voice)
    {
        Voice->ResetSession();
    }
    bool bHadSession = OnlineSessionImpl && OnlineSessionImpl->bInSession;
#if WITH_SUPEREASY_STEAM
    bHadSession = bHadSession || (Impl && (Impl->CurrentLobby != 0 || !Impl->DedicatedId.IsEmpty()));
    if (IsSteamAvailable() && Impl && Impl->CurrentLobby != 0)
    {
        SteamMatchmaking()->LeaveLobby(CSteamID(Impl->CurrentLobby));
    }
    if (Impl)
    {
        Impl->Relay.Reset();
        Impl->DedicatedId.Reset();
        Impl->CurrentLobby = 0;
        // Invalidate pending intentions as well as active membership. Poll still needs
        // to consume late results and release any lobby Steam created after cancellation.
        Impl->Creating = k_uAPICallInvalid;
        Impl->JoiningLobby = 0;
        Impl->bHosting = false;
    }
#endif
    if (OnlineSessionImpl)
    {
        OnlineSessionImpl->Leave();
    }
    if (bHadSession)
    {
        OnSessionLeft.Broadcast();
    }
}

bool USuperEasySteamSubsystem::DisconnectSteamSession(APlayerController* PlayerController, FName MainMenuLevel)
{
    UWorld* World = GetWorld();
    const bool bWasHosting = IsHostingSteamSession();
    const bool bHadSession = IsInSteamSession();
    const bool bWasClient = World && World->GetNetMode() == NM_Client;
    const bool bWasListenServer = World && World->GetNetMode() == NM_ListenServer;

    // Disconnect Steam lobby before the world is torn down. This also stops voice.
    LeaveSteamSession();

    if (!World || (!bHadSession && !bWasClient && !bWasListenServer))
    {
        return false;
    }

    if (!MainMenuLevel.IsNone())
    {
        // OpenLevel ends both an outgoing client connection and a listen server.
        UGameplayStatics::OpenLevel(World, MainMenuLevel, true);
        return true;
    }

    if (bWasClient)
    {
        APlayerController* LocalPC = PlayerController ? PlayerController : World->GetFirstPlayerController();
        if (LocalPC && LocalPC->IsLocalController())
        {
            // Known-good UE client disconnect path used by this project's tests.
            LocalPC->ConsoleCommand(TEXT("disconnect"), true);
            return true;
        }
        if (UGameInstance* GI = GetGameInstance())
        {
            GI->ReturnToMainMenu();
            return true;
        }
        return false;
    }

    if (bWasHosting || bWasListenServer)
    {
        if (UGameInstance* GI = GetGameInstance())
        {
            GI->ReturnToMainMenu();
            return true;
        }
        return false;
    }
    return bHadSession;
}

bool USuperEasySteamSubsystem::IsInSteamSession() const
{
    if (OnlineSessionImpl && OnlineSessionImpl->bInSession)
    {
        return true;
    }
#if WITH_SUPEREASY_STEAM
    return Impl && (Impl->CurrentLobby != 0 || !Impl->DedicatedId.IsEmpty());
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::IsHostingSteamSession() const
{
    if (OnlineSessionImpl && OnlineSessionImpl->bInSession && OnlineSessionImpl->bHosting)
    {
        return true;
    }
#if WITH_SUPEREASY_STEAM
    return Impl && Impl->CurrentLobby != 0 && Impl->bHosting;
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::GetCurrentSteamSession(FSESSteamServerInfo& OutSessionInfo) const
{
#if WITH_SUPEREASY_STEAM
    if (IsSteamAvailable() && Impl && Impl->CurrentLobby != 0)
    {
        OutSessionInfo = Impl->MakeServerInfo(CSteamID(Impl->CurrentLobby));
        return true;
    }
#endif
#if WITH_SUPEREASY_STEAM
    if (Impl && !Impl->DedicatedId.IsEmpty())
    {
        OutSessionInfo = FSESSteamServerInfo();
        OutSessionInfo.HostSteamId = Impl->DedicatedId;
        OutSessionInfo.Backend = ESESSessionBackend::SteamDedicatedRelay;
        OutSessionInfo.bUsesLobbies = false;
        OutSessionInfo.ConnectAddress = FString(TEXT("steam.")) + Impl->DedicatedId;
        return true;
    }
#endif
    return OnlineSessionImpl && OnlineSessionImpl->GetCurrentInfo(OutSessionInfo);
}

bool USuperEasySteamSubsystem::UpdateHostedServerName(const FString& NewServerName)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || !Impl || Impl->CurrentLobby == 0 || !Impl->bHosting || NewServerName.IsEmpty())
    {
        return false;
    }
    const bool bResult = SteamMatchmaking()->SetLobbyData(CSteamID(Impl->CurrentLobby), SESKeys::ServerName, TCHAR_TO_UTF8(*NewServerName));
    if (bResult)
    {
        NativeHandleLobbyMemberChanged();
    }
    return bResult;
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::UpdateHostedMapName(const FString& NewMapName)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || !Impl || Impl->CurrentLobby == 0 || !Impl->bHosting || NewMapName.IsEmpty())
    {
        return false;
    }
    const bool bResult = SteamMatchmaking()->SetLobbyData(CSteamID(Impl->CurrentLobby), SESKeys::MapName, TCHAR_TO_UTF8(*NewMapName));
    if (bResult)
    {
        NativeHandleLobbyMemberChanged();
    }
    return bResult;
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::UpdateHostedMaxPlayers(int32 NewMaxPlayers)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || !Impl || Impl->CurrentLobby == 0 || !Impl->bHosting)
    {
        return false;
    }
    NewMaxPlayers = FMath::Clamp(NewMaxPlayers, 1, 250);
    const bool bResult = SteamMatchmaking()->SetLobbyMemberLimit(CSteamID(Impl->CurrentLobby), NewMaxPlayers);
    if (bResult)
    {
        NativeHandleLobbyMemberChanged();
    }
    return bResult;
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::InviteSteamFriendToCurrentSession(const FString& FriendSteamId)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || !Impl || Impl->CurrentLobby == 0)
    {
        return false;
    }
    CSteamID FriendId;
    return StringToSteamId(FriendSteamId, FriendId) &&
        SteamMatchmaking()->InviteUserToLobby(CSteamID(Impl->CurrentLobby), FriendId);
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::OpenSteamInviteOverlay()
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || !Impl || Impl->CurrentLobby == 0)
    {
        return false;
    }
    SteamFriends()->ActivateGameOverlayInviteDialog(CSteamID(Impl->CurrentLobby));
    return true;
#else
    return false;
#endif
}

void USuperEasySteamSubsystem::SetAutoJoinAcceptedInvites(bool bEnabled)
{
    bAutoJoinAcceptedInvites = bEnabled;
}

// -----------------------------------------------------------------------------
// DLC: Steam entitlement and install status are independent of Unreal asset
// loading. These calls work for both unlock-only and separate-depot DLC.
// -----------------------------------------------------------------------------
TArray<FSESSteamDLCInfo> USuperEasySteamSubsystem::GetSteamDLCList() const
{
    TArray<FSESSteamDLCInfo> Results;
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || !SteamApps())
    {
        return Results;
    }

    const int32 Count = SteamApps()->GetDLCCount();
    Results.Reserve(FMath::Max(0, Count));
    for (int32 Index = 0; Index < Count; ++Index)
    {
        AppId_t NativeAppId = k_uAppIdInvalid;
        bool bStoreAvailable = false;
        char NameBuffer[512] = {};
        if (!SteamApps()->BGetDLCDataByIndex(Index, &NativeAppId, &bStoreAvailable,
            NameBuffer, static_cast<int>(sizeof(NameBuffer))))
        {
            continue;
        }
        if (NativeAppId == k_uAppIdInvalid)
        {
            continue;
        }

        FSESSteamDLCInfo Info;
        Info.DLCAppId = static_cast<int32>(NativeAppId);
        Info.Name = UTF8_TO_TCHAR(NameBuffer);
        Info.bAvailableOnStore = bStoreAvailable;
        Info.bOwned = SteamApps()->BIsSubscribedApp(NativeAppId);
        Info.bInstalled = SteamApps()->BIsDlcInstalled(NativeAppId);
        Results.Add(MoveTemp(Info));
    }
#endif
    return Results;
}

bool USuperEasySteamSubsystem::IsSteamDLCOwned(int32 DLCAppId) const
{
#if WITH_SUPEREASY_STEAM
    return DLCAppId > 0 && IsSteamAvailable() && SteamApps() &&
        SteamApps()->BIsSubscribedApp(static_cast<AppId_t>(DLCAppId));
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::IsSteamDLCInstalled(int32 DLCAppId) const
{
#if WITH_SUPEREASY_STEAM
    return DLCAppId > 0 && IsSteamAvailable() && SteamApps() &&
        SteamApps()->BIsDlcInstalled(static_cast<AppId_t>(DLCAppId));
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::InstallSteamDLC(int32 DLCAppId)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamDLCOwned(DLCAppId) || !SteamApps())
    {
        UE_LOG(LogSuperEasySteam, Warning,
            TEXT("InstallSteamDLC rejected (Steam unavailable, invalid AppID, or no entitlement): %d"), DLCAppId);
        return false;
    }
    if (!IsSteamDLCInstalled(DLCAppId))
    {
        // Steam's native InstallDLC returns void. This is only an accepted
        // request; completion is reported by the Steam DlcInstalled_t callback.
        SteamApps()->InstallDLC(static_cast<AppId_t>(DLCAppId));
        UE_LOG(LogSuperEasySteam, Log, TEXT("Steam DLC install requested: %d"), DLCAppId);
    }
    return true;
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::UninstallSteamDLC(int32 DLCAppId)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamDLCOwned(DLCAppId) || !SteamApps())
    {
        UE_LOG(LogSuperEasySteam, Warning,
            TEXT("UninstallSteamDLC rejected (Steam unavailable, invalid AppID, or no entitlement): %d"), DLCAppId);
        return false;
    }
    if (IsSteamDLCInstalled(DLCAppId))
    {
        // UninstallDLC is also void and does not remove purchase entitlement.
        SteamApps()->UninstallDLC(static_cast<AppId_t>(DLCAppId));
        UE_LOG(LogSuperEasySteam, Log, TEXT("Steam DLC uninstall requested: %d"), DLCAppId);
    }
    return true;
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::GetSteamDLCDownloadProgress(
    int32 DLCAppId, int64& BytesDownloaded, int64& BytesTotal, float& Percent) const
{
    BytesDownloaded = 0;
    BytesTotal = 0;
    Percent = 0.0f;
#if WITH_SUPEREASY_STEAM
    if (DLCAppId <= 0 || !IsSteamAvailable() || !SteamApps())
    {
        return false;
    }

    uint64 Downloaded = 0;
    uint64 Total = 0;
    const bool bDownloading = SteamApps()->GetDlcDownloadProgress(
        static_cast<AppId_t>(DLCAppId), &Downloaded, &Total);
    if (bDownloading)
    {
        BytesDownloaded = static_cast<int64>(FMath::Min<uint64>(Downloaded, static_cast<uint64>(MAX_int64)));
        BytesTotal = static_cast<int64>(FMath::Min<uint64>(Total, static_cast<uint64>(MAX_int64)));
        Percent = Total > 0
            ? FMath::Clamp(static_cast<float>(static_cast<double>(Downloaded) / static_cast<double>(Total) * 100.0), 0.0f, 100.0f)
            : 0.0f;
    }
    return bDownloading;
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::OpenSteamDLCStore(int32 DLCAppId)
{
#if WITH_SUPEREASY_STEAM
    if (DLCAppId < 0 || !IsSteamAvailable() || !SteamFriends() || !SteamUtils() ||
        !SteamUtils()->IsOverlayEnabled())
    {
        UE_LOG(LogSuperEasySteam, Warning,
            TEXT("OpenSteamDLCStore unavailable (invalid AppID, Steam unavailable, or overlay disabled): %d"), DLCAppId);
        return false;
    }

    const AppId_t TargetAppId = DLCAppId > 0
        ? static_cast<AppId_t>(DLCAppId)
        : SteamUtils()->GetAppID();
    SteamFriends()->ActivateGameOverlayToStore(TargetAppId, k_EOverlayToStoreFlag_None);
    UE_LOG(LogSuperEasySteam, Log, TEXT("Requested Steam DLC store overlay for AppID %u"), TargetAppId);
    return true;
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::FindSteamLeaderboard(const FString& LeaderboardName)
{
#if WITH_SUPEREASY_STEAM
    return Impl && Impl->StartFindLeaderboard(LeaderboardName, false,
        ESESLeaderboardSortMethod::Descending, ESESLeaderboardDisplayType::Numeric,
        ESESLeaderboardFollowup::None, ESESLeaderboardRequestType::GlobalTop,
        1, 10, 0, ESESLeaderboardUploadMethod::KeepBest, TArray<int32>());
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::FindOrCreateSteamLeaderboard(const FString& LeaderboardName,
    ESESLeaderboardSortMethod SortMethod, ESESLeaderboardDisplayType DisplayType)
{
#if WITH_SUPEREASY_STEAM
    return Impl && Impl->StartFindLeaderboard(LeaderboardName, true, SortMethod, DisplayType,
        ESESLeaderboardFollowup::None, ESESLeaderboardRequestType::GlobalTop,
        1, 10, 0, ESESLeaderboardUploadMethod::KeepBest, TArray<int32>());
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::GetSteamLeaderboard(const FString& LeaderboardName,
    ESESLeaderboardRequestType RequestType, int32 RangeStart, int32 RangeEnd)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || !Impl || LeaderboardName.IsEmpty())
    {
        return false;
    }

    if (const uint64* Existing = Impl->LeaderboardHandles.Find(LeaderboardName))
    {
        return Impl->StartDownloadLeaderboard(LeaderboardName, *Existing, RequestType, RangeStart, RangeEnd);
    }

    return Impl->StartFindLeaderboard(LeaderboardName, false,
        ESESLeaderboardSortMethod::Descending, ESESLeaderboardDisplayType::Numeric,
        ESESLeaderboardFollowup::Read, RequestType, RangeStart, RangeEnd,
        0, ESESLeaderboardUploadMethod::KeepBest, TArray<int32>());
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::UploadSteamLeaderboardScore(const FString& LeaderboardName, int32 Score,
    ESESLeaderboardUploadMethod UploadMethod, const TArray<int32>& Details)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || !Impl || LeaderboardName.IsEmpty())
    {
        return false;
    }

    if (const uint64* Existing = Impl->LeaderboardHandles.Find(LeaderboardName))
    {
        return Impl->StartUploadLeaderboard(LeaderboardName, *Existing, Score, UploadMethod, Details);
    }

    return Impl->StartFindLeaderboard(LeaderboardName, false,
        ESESLeaderboardSortMethod::Descending, ESESLeaderboardDisplayType::Numeric,
        ESESLeaderboardFollowup::Upload, ESESLeaderboardRequestType::GlobalTop,
        1, 10, Score, UploadMethod, Details);
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::RefreshSteamAchievements()
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable())
    {
        OnAchievementsRead.Broadcast(false, TArray<FSESSteamAchievementInfo>(), TEXT("Steam is unavailable."));
        return false;
    }
    return SteamUserStats()->RequestUserStats(SteamUser()->GetSteamID()) != k_uAPICallInvalid;
#else
    OnAchievementsRead.Broadcast(false, TArray<FSESSteamAchievementInfo>(), TEXT("This platform was built without Steam support."));
    return false;
#endif
}

TArray<FSESSteamAchievementInfo> USuperEasySteamSubsystem::GetCachedSteamAchievements()
{
    return BuildAchievementList();
}

UTexture2D* USuperEasySteamSubsystem::GetSteamAchievementIcon(const FString& AchievementApiName)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || AchievementApiName.IsEmpty() || !SteamUserStats() || !SteamUtils())
    {
        return nullptr;
    }

    bool bUnlocked = false;
    SteamUserStats()->GetAchievement(TCHAR_TO_UTF8(*AchievementApiName), &bUnlocked);
    const FString CacheKey = FString::Printf(TEXT("%s|%d"), *AchievementApiName, bUnlocked ? 1 : 0);
    if (UTexture2D** Cached = AchievementIconCache.Find(CacheKey))
    {
        return *Cached;
    }

    // A zero handle can mean that Steam is fetching the image asynchronously;
    // UserAchievementIconFetched_t will deliver it via OnAchievementIconReady.
    const int32 ImageHandle = SteamUserStats()->GetAchievementIcon(TCHAR_TO_UTF8(*AchievementApiName));
    if (ImageHandle <= 0)
    {
        return nullptr;
    }

    UTexture2D* Icon = BuildSteamImageTexture(ImageHandle);
    if (Icon)
    {
        AchievementIconCache.Add(CacheKey, Icon);
    }
    return Icon;
#else
    return nullptr;
#endif
}

bool USuperEasySteamSubsystem::UnlockSteamAchievement(const FString& AchievementApiName, bool bStoreImmediately)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || AchievementApiName.IsEmpty())
    {
        return false;
    }
    if (!SteamUserStats()->SetAchievement(TCHAR_TO_UTF8(*AchievementApiName)))
    {
        return false;
    }
    return !bStoreImmediately || SteamUserStats()->StoreStats();
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::IndicateSteamAchievementProgress(const FString& AchievementApiName, int32 CurrentProgress, int32 MaxProgress)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || AchievementApiName.IsEmpty() || MaxProgress <= 0)
    {
        return false;
    }
    CurrentProgress = FMath::Clamp(CurrentProgress, 0, MaxProgress);
    return SteamUserStats()->IndicateAchievementProgress(
        TCHAR_TO_UTF8(*AchievementApiName), static_cast<uint32>(CurrentProgress), static_cast<uint32>(MaxProgress));
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::GetSteamStatInt(const FString& StatApiName, int32& OutValue) const
{
    OutValue = 0;
#if WITH_SUPEREASY_STEAM
    return IsSteamAvailable() && !StatApiName.IsEmpty() && SteamUserStats()->GetStat(TCHAR_TO_UTF8(*StatApiName), &OutValue);
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::SetSteamStatInt(const FString& StatApiName, int32 Value, bool bStoreImmediately)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || StatApiName.IsEmpty() || !SteamUserStats()->SetStat(TCHAR_TO_UTF8(*StatApiName), Value))
    {
        return false;
    }
    return !bStoreImmediately || SteamUserStats()->StoreStats();
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::GetSteamStatFloat(const FString& StatApiName, float& OutValue) const
{
    OutValue = 0.0f;
#if WITH_SUPEREASY_STEAM
    return IsSteamAvailable() && !StatApiName.IsEmpty() && SteamUserStats()->GetStat(TCHAR_TO_UTF8(*StatApiName), &OutValue);
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::SetSteamStatFloat(const FString& StatApiName, float Value, bool bStoreImmediately)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || StatApiName.IsEmpty() || !SteamUserStats()->SetStat(TCHAR_TO_UTF8(*StatApiName), Value))
    {
        return false;
    }
    return !bStoreImmediately || SteamUserStats()->StoreStats();
#else
    return false;
#endif
}

bool USuperEasySteamSubsystem::StoreSteamStats()
{
#if WITH_SUPEREASY_STEAM
    return IsSteamAvailable() && SteamUserStats()->StoreStats();
#else
    return false;
#endif
}

// Map travel replaces world-owned voice objects. Keep the session alive and
// publish the new display name without leaking the editor's PIE prefix.
void USuperEasySteamSubsystem::HandlePostLoadMap(UWorld* LoadedWorld)
{
    if (Voice)
    {
        Voice->OnWorldChanged();
    }
    if (!LoadedWorld || !IsHostingSteamSession())
    {
        return;
    }

    FString MapName = LoadedWorld->GetMapName();
    if (!LoadedWorld->StreamingLevelsPrefix.IsEmpty())
    {
        MapName.RemoveFromStart(LoadedWorld->StreamingLevelsPrefix);
    }
    if (!MapName.IsEmpty())
    {
        UpdateHostedMapName(MapName);
    }
}

FString USuperEasySteamSubsystem::GetSteamInitializationError() const
{
    return SteamInitError;
}

FString USuperEasySteamSubsystem::GetSteamGameName() const
{
    return GetProjectLobbyNamespace();
}

bool USuperEasySteamSubsystem::SetSteamGameName(const FString& NewGameName)
{
    FString Name = NewGameName;
    Name.TrimStartAndEndInline();
    if (Name.IsEmpty() || Name.Len() > 200)
    {
        return false;
    }
#if WITH_SUPEREASY_STEAM
    if (IsSteamAvailable() && Impl && Impl->CurrentLobby != 0)
    {
        if (!Impl->bHosting)
        {
            return false; // Joining another game's lobby cannot redefine its namespace.
        }
        if (!SteamMatchmaking()->SetLobbyData(CSteamID(Impl->CurrentLobby), SESKeys::Project, TCHAR_TO_UTF8(*Name)))
        {
            return false;
        }
    }
#endif
    ConfiguredGameName = Name;
    return true;
}

FString USuperEasySteamSubsystem::GetProjectLobbyNamespace() const
{
    if (!ConfiguredGameName.IsEmpty())
    {
        return ConfiguredGameName;
    }
    FString ProjectName = FApp::GetProjectName();
    ProjectName.TrimStartAndEndInline();
    return ProjectName.IsEmpty() ? TEXT("SuperEasySteam") : ProjectName;
}

// Common path for avatars and achievement art. Steam supplies RGBA bytes. Keep
// the texture format and byte order in sync and retain the resulting UObject in
// a reflected cache for as long as widgets can request it.
UTexture2D* USuperEasySteamSubsystem::BuildSteamImageTexture(int32 ImageHandle)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || ImageHandle <= 0)
    {
        return nullptr;
    }

    uint32 Width = 0;
    uint32 Height = 0;
    if (!SteamUtils()->GetImageSize(ImageHandle, &Width, &Height) || Width == 0 || Height == 0)
    {
        return nullptr;
    }

    TArray<uint8> RGBA;
    RGBA.SetNumUninitialized(static_cast<int32>(Width * Height * 4));
    if (!SteamUtils()->GetImageRGBA(ImageHandle, RGBA.GetData(), RGBA.Num()))
    {
        return nullptr;
    }

    UTexture2D* Texture = UTexture2D::CreateTransient(static_cast<int32>(Width), static_cast<int32>(Height), PF_R8G8B8A8);
#if ENGINE_MAJOR_VERSION >= 5
    FTexturePlatformData* PlatformData = Texture ? Texture->GetPlatformData() : nullptr;
#else
    FTexturePlatformData* PlatformData = Texture ? Texture->PlatformData : nullptr;
#endif
    if (!PlatformData || PlatformData->Mips.Num() == 0)
    {
        return nullptr;
    }

    Texture->SRGB = true;
    Texture->NeverStream = true;
    void* Data = PlatformData->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
    FMemory::Memcpy(Data, RGBA.GetData(), RGBA.Num());
    PlatformData->Mips[0].BulkData.Unlock();
    Texture->UpdateResource();
    return Texture;
#else
    return nullptr;
#endif
}

TArray<FSESSteamAchievementInfo> USuperEasySteamSubsystem::BuildAchievementList()
{
    TArray<FSESSteamAchievementInfo> Result;
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable())
    {
        return Result;
    }

    const uint32 Count = SteamUserStats()->GetNumAchievements();
    Result.Reserve(static_cast<int32>(Count));
    for (uint32 Index = 0; Index < Count; ++Index)
    {
        const char* ApiNameAnsi = SteamUserStats()->GetAchievementName(Index);
        if (!ApiNameAnsi || ApiNameAnsi[0] == '\0')
        {
            continue;
        }

        FSESSteamAchievementInfo Info;
        Info.ApiName = UTF8_TO_TCHAR(ApiNameAnsi);

        const char* DisplayName = SteamUserStats()->GetAchievementDisplayAttribute(ApiNameAnsi, "name");
        const char* Description = SteamUserStats()->GetAchievementDisplayAttribute(ApiNameAnsi, "desc");
        const char* Hidden = SteamUserStats()->GetAchievementDisplayAttribute(ApiNameAnsi, "hidden");
        Info.DisplayName = DisplayName ? UTF8_TO_TCHAR(DisplayName) : FString();
        Info.Description = Description ? UTF8_TO_TCHAR(Description) : FString();
        Info.bHidden = Hidden && FCStringAnsi::Atoi(Hidden) != 0;

        bool bUnlocked = false;
        uint32 UnlockTime = 0;
        if (SteamUserStats()->GetAchievementAndUnlockTime(ApiNameAnsi, &bUnlocked, &UnlockTime))
        {
            Info.bUnlocked = bUnlocked;
            Info.UnlockUnixTime = static_cast<int64>(UnlockTime);
        }
        else
        {
            SteamUserStats()->GetAchievement(ApiNameAnsi, &bUnlocked);
            Info.bUnlocked = bUnlocked;
        }
        Info.Icon = GetSteamAchievementIcon(Info.ApiName);
        Result.Add(MoveTemp(Info));
    }
#endif
    return Result;
}

void USuperEasySteamSubsystem::NativeHandleInviteAccepted(const FString& LobbyId, const FString& FriendSteamId)
{
    OnInviteAccepted.Broadcast(LobbyId, FriendSteamId);
    if (bAutoJoinAcceptedInvites)
    {
        JoinSteamSession(LobbyId, true);
    }
}

void USuperEasySteamSubsystem::NativeHandleAvatarLoaded(const FString& SteamId)
{
#if WITH_SUPEREASY_STEAM
    if (!Impl)
    {
        return;
    }

    const uint64 RawId = FCString::Strtoui64(*SteamId, nullptr, 10);
    TSet<ESESSteamAvatarSize> Sizes;
    // Remove the pending set before notifying widgets. A listener can request another
    // size immediately and must get a fresh entry rather than modifying this iteration.
    if (!Impl->PendingAvatarRequests.RemoveAndCopyValue(RawId, Sizes))
    {
        Sizes.Add(ESESSteamAvatarSize::Small);
        Sizes.Add(ESESSteamAvatarSize::Medium);
        Sizes.Add(ESESSteamAvatarSize::Large);
    }

    for (ESESSteamAvatarSize Size : Sizes)
    {
        if (UTexture2D* Avatar = GetSteamAvatarById(SteamId, Size))
        {
            OnAvatarReady.Broadcast(SteamId, Size, Avatar);
        }
    }
#endif
}

void USuperEasySteamSubsystem::NativeHandleAchievementIconFetched(const FString& ApiName, bool bUnlocked, int32 ImageHandle)
{
#if WITH_SUPEREASY_STEAM
    if (!IsSteamAvailable() || ApiName.IsEmpty() || ImageHandle <= 0)
    {
        return; // Steam has no image for this achievement, or it is not yet ready.
    }

    const FString CacheKey = FString::Printf(TEXT("%s|%d"), *ApiName, bUnlocked ? 1 : 0);
    UTexture2D* Icon = AchievementIconCache.FindRef(CacheKey);
    if (!Icon)
    {
        Icon = BuildSteamImageTexture(ImageHandle);
        if (Icon)
        {
            AchievementIconCache.Add(CacheKey, Icon);
        }
    }
    if (Icon)
    {
        OnAchievementIconReady.Broadcast(ApiName, bUnlocked, Icon);
    }
#endif
}

void USuperEasySteamSubsystem::NativeHandleLobbyMemberChanged()
{
#if WITH_SUPEREASY_STEAM
    if (IsSteamAvailable() && Impl && Impl->CurrentLobby != 0)
    {
        OnCurrentSessionUpdated.Broadcast(Impl->MakeServerInfo(CSteamID(Impl->CurrentLobby)));
    }
#endif
}

void USuperEasySteamSubsystem::NativeHandleUserStatsReceived(bool bSuccess, const FString& Error)
{
    OnAchievementsRead.Broadcast(bSuccess, bSuccess ? BuildAchievementList() : TArray<FSESSteamAchievementInfo>(), Error);
}

void USuperEasySteamSubsystem::NativeHandleAchievementStored(const FString& ApiName, bool bSuccess, int32 CurrentProgress, int32 MaxProgress)
{
    OnAchievementStored.Broadcast(ApiName, bSuccess, CurrentProgress, MaxProgress);
#if WITH_SUPEREASY_STEAM
    if (bSuccess && IsSteamAvailable())
    {
        bool bUnlocked = false;
        SteamUserStats()->GetAchievement(TCHAR_TO_UTF8(*ApiName), &bUnlocked);
        if (UTexture2D* Icon = GetSteamAchievementIcon(ApiName))
        {
            OnAchievementIconReady.Broadcast(ApiName, bUnlocked, Icon);
        }
    }
#endif
}

void USuperEasySteamSubsystem::NativeHandleStatsStored(bool bSuccess, const FString& Error)
{
    OnStatsStored.Broadcast(bSuccess, Error);
}
