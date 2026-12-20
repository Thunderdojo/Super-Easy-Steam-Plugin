// SPDX-License-Identifier: MIT
#include "SESDedicatedServerBrowser.h"
#include "SuperEasySteamSubsystem.h"

#if WITH_SUPEREASY_STEAM
FSESDedicatedServerBrowser::~FSESDedicatedServerBrowser() { Cancel(); }

void FSESDedicatedServerBrowser::Cancel()
{
    if (Request && SteamMatchmakingServers())
    {
        SteamMatchmakingServers()->CancelQuery(Request);
        SteamMatchmakingServers()->ReleaseRequest(Request);
    }
    Request = nullptr;
    bCompleted = false;
}

bool FSESDedicatedServerBrowser::Find(int32 MaxResults)
{
    if (!Owner || !Owner->IsSteamAvailable() || !SteamMatchmakingServers() || Request) return false;
    Limit = FMath::Clamp(MaxResults, 1, 100);
    GameName = Owner->GetSteamGameName();
    Results.Reset();
    bCompleted = false;
    bSuccessful = false;
    // Steam filters by AppID. GameName further isolates different projects on AppID 480.
    const AppId_t Id = static_cast<AppId_t>(Owner->GetSteamAppId());
    if (!Id) return false;
    Request = SteamMatchmakingServers()->RequestInternetServerList(Id, nullptr, 0, this);
    return Request != nullptr;
}

void FSESDedicatedServerBrowser::ServerResponded(HServerListRequest HRequest, int iServer)
{
    if (!Request || HRequest != Request || static_cast<int32>(Results.Num()) >= Limit) return;
    gameserveritem_t* Item = SteamMatchmakingServers()->GetServerDetails(HRequest, iServer);
    if (!Item || !Item->m_bHadSuccessfulResponse) return;
    const FString AdvertisedGameDir = UTF8_TO_TCHAR(Item->m_szGameDir);
    FString ExpectedDir = GameName.Left(28);
    ExpectedDir.ReplaceInline(TEXT(" "), TEXT("_"));
    const FString ExpectedTag = FString::Printf(TEXT("ses_%s"), *ExpectedDir);
    const FString AdvertisedTags = UTF8_TO_TCHAR(Item->m_szGameTags);
    if (!AdvertisedGameDir.Equals(ExpectedDir, ESearchCase::IgnoreCase) &&
        !AdvertisedTags.Contains(ExpectedTag, ESearchCase::IgnoreCase)) return;

    // Copy the fields needed by the UI now. Steam owns Item and its strings and
    // may invalidate them when we release the request.
    FSESSteamServerInfo Entry;
    Entry.Backend = ESESSessionBackend::SteamDedicatedIP;
    Entry.bUsesLobbies = false;
    Entry.bIsLAN = false;
    Entry.ServerName = UTF8_TO_TCHAR(Item->GetName());
    Entry.GameName = GameName;
    Entry.MapName = UTF8_TO_TCHAR(Item->m_szMap);
    Entry.CurrentPlayers = Item->m_nPlayers;
    Entry.MaxPlayers = Item->m_nMaxPlayers;
    Entry.PingInMs = Item->m_nPing;
    Entry.HostSteamId = FString::Printf(TEXT("%llu"), static_cast<unsigned long long>(Item->m_steamID.ConvertToUint64()));
    Entry.ConnectAddress = UTF8_TO_TCHAR(Item->m_NetAdr.GetConnectionAddressString());
    TArray<FString> Tags;
    AdvertisedTags.ParseIntoArray(Tags, TEXT(","), true);
    // A relay result needs a server identity even if the browser supplies an IP.
    // Skip an invalid ID rather than silently switching the requested transport.
    if (Tags.Contains(TEXT("ses_sdr2")))
    {
        if (!Item->m_steamID.IsValid() || !Item->m_steamID.BGameServerAccount()) return;
        Entry.Backend = ESESSessionBackend::SteamDedicatedRelay;
        Entry.ConnectAddress = FString(TEXT("steam.")) + Entry.HostSteamId;
    }
    Entry.QueryPort = static_cast<int32>(Item->m_NetAdr.GetQueryPort());
    if (!Entry.ConnectAddress.IsEmpty()) Results.Add(MoveTemp(Entry));
}

void FSESDedicatedServerBrowser::ServerFailedToRespond(HServerListRequest, int) {}

// A successful empty list lets the UI distinguish no matches from a failed
// query. Defer release and the Blueprint event to Tick outside this callback.
void FSESDedicatedServerBrowser::RefreshComplete(HServerListRequest HRequest, EMatchMakingServerResponse Response)
{
    if (HRequest != Request) return;
    bSuccessful = (Response == eServerResponded || Response == eNoServersListedOnMasterServer);
    bCompleted = true;
}

void FSESDedicatedServerBrowser::Tick()
{
    if (!bCompleted) return;
    // Release outside Steam's callback to avoid invalidating its active stack.
    const bool bWasSuccessful = bSuccessful;
    Cancel();
    if (Owner)
    {
        Owner->OnDedicatedServersFound.Broadcast(bWasSuccessful, Results,
            bWasSuccessful ? FString() : TEXT("Steam dedicated server query did not complete successfully."));
    }
}
#endif
