// SPDX-License-Identifier: MIT
#include "SESDedicatedGameServer.h"
#include "SuperEasySteamRuntime.h"
THIRD_PARTY_INCLUDES_START
#include "CoreSteam/Server.h"
THIRD_PARTY_INCLUDES_END
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreMisc.h"
#include "Misc/Parse.h"
#include "HAL/PlatformMisc.h"

DEFINE_LOG_CATEGORY_STATIC(LogSESDedicated, Log, All);
static FSESDedicatedGameServer* GSESDedicatedGameServer = nullptr;
FSESDedicatedGameServer* GetSESDedicatedGameServer() { return GSESDedicatedGameServer; }

void FSESDedicatedGameServer::Startup()
{
    if (!IsRunningDedicatedServer()) return;
    GSESDedicatedGameServer = this;
    if (GConfig)
    {
        GConfig->GetBool(TEXT("SuperEasySteamDedicated"), TEXT("bEnabled"), bEnabled, GEngineIni);
        GConfig->GetBool(TEXT("SuperEasySteamDedicated"), TEXT("bUseRelay"), bUseRelay, GEngineIni);
        GConfig->GetInt(TEXT("SuperEasySteam"), TEXT("SteamAppId"), AppId, GEngineIni);
        GConfig->GetInt(TEXT("SuperEasySteamDedicated"), TEXT("GamePort"), GamePort, GEngineIni);
        GConfig->GetInt(TEXT("SuperEasySteamDedicated"), TEXT("QueryPort"), QueryPort, GEngineIni);
        GConfig->GetInt(TEXT("SuperEasySteamDedicated"), TEXT("MaxPlayers"), MaxPlayers, GEngineIni);
        GConfig->GetString(TEXT("SuperEasySteam"), TEXT("GameName"), GameName, GEngineIni);
        GConfig->GetString(TEXT("SuperEasySteamDedicated"), TEXT("ServerName"), ServerName, GEngineIni);
        GConfig->GetString(TEXT("SuperEasySteamDedicated"), TEXT("Version"), Version, GEngineIni);
    }
    // These match the dedicated-server launch flags used by Unreal.
    FParse::Value(FCommandLine::Get(), TEXT("Port="), GamePort);
    FParse::Value(FCommandLine::Get(), TEXT("QueryPort="), QueryPort);
    FParse::Value(FCommandLine::Get(), TEXT("SESMaxPlayers="), MaxPlayers);
    FParse::Value(FCommandLine::Get(), TEXT("SESAppId="), AppId);
    FString OverrideName;
    if (FParse::Value(FCommandLine::Get(), TEXT("SESServerName="), OverrideName)) ServerName = OverrideName;
    if (GameName.IsEmpty()) GameName = FApp::GetProjectName();
    if (ServerName.IsEmpty()) ServerName = GameName + TEXT(" Dedicated");
    if (!bEnabled)
    {
        UE_LOG(LogSESDedicated, Log, TEXT("Dedicated Steam GameServer disabled (set [SuperEasySteamDedicated] bEnabled=true). IP networking may still run."));
        return;
    }
    if (AppId <= 0 || !FMath::IsWithinInclusive(GamePort, 1, 65535) ||
        !FMath::IsWithinInclusive(QueryPort, 1, 65535) ||
        GamePort == QueryPort)
    {
        UE_LOG(LogSESDedicated, Error, TEXT("Bad Steam dedicated configuration: AppId=%d GamePort=%d QueryPort=%d"),
            AppId, GamePort, QueryPort);
        return;
    }
    MaxPlayers = FMath::Clamp(MaxPlayers, 1, 250);
    // Avoid calling Steamworks before the DLL is available; ticker waits for engine startup.
    TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateRaw(this, &FSESDedicatedGameServer::Tick), 0.f);
}

void FSESDedicatedGameServer::Shutdown()
{
    if (GSESDedicatedGameServer == this) GSESDedicatedGameServer = nullptr;
    Relay.Reset();
    bLoggedOn = false;
    GameServerSteamId.Reset();
    if (TickerHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
        TickerHandle.Reset();
    }
#if WITH_SUPEREASY_STEAM
    // Destroy callback registrations before shutting down the server API.
    ConnectedCallback.Reset(); FailureCallback.Reset(); DisconnectedCallback.Reset();
    if (bInitialized)
    {
        if (SteamGameServer()) SteamGameServer()->SetAdvertiseServerActive(false);
        SteamGameServer_Shutdown();
        bInitialized = false;
    }
#endif
}

bool FSESDedicatedGameServer::Tick(float DeltaSeconds)
{
#if WITH_SUPEREASY_STEAM
    if (!bInitialized)
    {
        RetrySeconds += DeltaSeconds;
        // Only retry SDK startup on this interval. Once initialized, run the callbacks
        // and transport every tick and throttle the slower browser metadata separately.
        if (RetrySeconds >= 3.f)
        {
            RetrySeconds = 0.f;
            InitializeGameServer();
        }
    }
    if (bInitialized)
    {
        SteamGameServer_RunCallbacks();
        if (Relay.Active() && GEngine)
        {
            UWorld* GameWorld = nullptr;
            for (const auto& Context : GEngine->GetWorldContexts())
            {
                UWorld* Candidate = Context.World();
                if (Candidate && Candidate->IsGameWorld() && Candidate->GetNetMode() == NM_DedicatedServer)
                {
                    GameWorld = Candidate;
                    break;
                }
            }
            Relay.Tick(GameWorld, DeltaSeconds);
        }
        MetadataSeconds += DeltaSeconds;
        if (MetadataSeconds >= 2.f)
        {
            MetadataSeconds = 0.f;
            UpdateAdvertisedState();
        }
    }
#endif
    return true;
}

bool FSESDedicatedGameServer::InitializeGameServer()
{
#if WITH_SUPEREASY_STEAM
    if (!SESRuntime::EnsureApiLibraryLoaded()) return false;
    // Steamworks uses an independent GameServer API. Do not call SteamAPI_Init.
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("SteamAppId")).IsEmpty())
    {
        FPlatformMisc::SetEnvironmentVar(TEXT("SteamAppId"), *FString::FromInt(AppId));
    }
    // Authentication mode allows Steam master-server listing. VAC/secure mode is
    // deliberately NOT claimed: the game must separately validate player auth tickets.
    SteamErrMsg InitError{};
    if (!ses::startServer(static_cast<uint16>(GamePort), static_cast<uint16>(QueryPort), TCHAR_TO_UTF8(*Version), InitError))
    {
        UE_LOG(LogSESDedicated, Warning, TEXT("SteamGameServer_InitEx failed for AppID %d, retrying. %s"),
            AppId, UTF8_TO_TCHAR(InitError));
        return false;
    }
    bInitialized = true;
    if (!SteamGameServer())
    {
        UE_LOG(LogSESDedicated, Error, TEXT("SteamGameServer interface was null after initialization."));
        SteamGameServer_Shutdown(); bInitialized = false;
        return false;
    }
    // Steam limits ModDir to k_cbMaxGameServerGameDir: use short, stable, project-scoped ID.
    FString ModDir = GameName.Left(28);
    ModDir.ReplaceInline(TEXT(" "), TEXT("_"));
    SteamGameServer()->SetProduct(TCHAR_TO_UTF8(*FString::FromInt(AppId)));
    SteamGameServer()->SetGameDescription(TCHAR_TO_UTF8(*GameName));
    SteamGameServer()->SetModDir(TCHAR_TO_UTF8(*ModDir));
    SteamGameServer()->SetDedicatedServer(true);
    SteamGameServer()->SetServerName(TCHAR_TO_UTF8(*ServerName));
    SteamGameServer()->SetMaxPlayerCount(MaxPlayers);
    SteamGameServer()->SetPasswordProtected(false);
    // The browser reads ses_sdr2 to choose SteamID travel instead of a public IP.
    // Keep the tag and the ModDir normalization in sync with ServerResponded.
    const FString GameTag = FString::Printf(TEXT("ses_%s%s"), *ModDir, bUseRelay ? TEXT(",ses_sdr2") : TEXT(""));
    SteamGameServer()->SetGameTags(TCHAR_TO_UTF8(*GameTag));
    UpdateAdvertisedState();
    ConnectedCallback = MakeUnique<CCallback<FSESDedicatedGameServer, SteamServersConnected_t, true>>(this, &FSESDedicatedGameServer::OnConnected);
    FailureCallback = MakeUnique<CCallback<FSESDedicatedGameServer, SteamServerConnectFailure_t, true>>(this, &FSESDedicatedGameServer::OnConnectFailure);
    DisconnectedCallback = MakeUnique<CCallback<FSESDedicatedGameServer, SteamServersDisconnected_t, true>>(this, &FSESDedicatedGameServer::OnDisconnected);
    SteamGameServer()->LogOnAnonymous();
    if (bUseRelay) ses::warmRelay();
    UE_LOG(LogSESDedicated, Log, TEXT("Steam dedicated init succeeded: AppID=%d, Name='%s', game UDP=%d, query UDP=%d; logging on..."),
        AppId, *ServerName, GamePort, QueryPort);
    return true;
#else
    return false;
#endif
}

// Look up the current world on each refresh. Holding the previous world's
// GameState over travel could advertise the old map and player count.
void FSESDedicatedGameServer::UpdateAdvertisedState()
{
#if WITH_SUPEREASY_STEAM
    if (!bInitialized || !SteamGameServer()) return;
    if (!GEngine) return;
    for (const FWorldContext& Context : GEngine->GetWorldContexts())
    {
        UWorld* World = Context.World();
        if (!World || !World->IsGameWorld() || World->GetNetMode() != NM_DedicatedServer) continue;
        const FString Map = World->GetMapName();
        if (Map != LastMap)
        {
            LastMap = Map;
            SteamGameServer()->SetMapName(TCHAR_TO_UTF8(*Map));
        }
        int32 Current = 0;
        if (AGameStateBase* GameState = World->GetGameState()) Current = GameState->PlayerArray.Num();
        if (Current != LastPlayers)
        {
            LastPlayers = Current;
            SteamGameServer()->SetBotPlayerCount(0);
            // Without client authentication tickets Steam may report zero players
            // in its standard server browser. Publish a separate documented rule.
            SteamGameServer()->SetKeyValue("ses_players", TCHAR_TO_UTF8(*FString::FromInt(Current)));
        }
        break;
    }
#endif
}

#if WITH_SUPEREASY_STEAM
void FSESDedicatedGameServer::OnConnected(SteamServersConnected_t*)
{
    if (SteamGameServer())
    {
        bLoggedOn = true;
        GameServerSteamId = FString::Printf(TEXT("%llu"),
            static_cast<unsigned long long>(SteamGameServer()->GetSteamID().ConvertToUint64()));
        // Open the listener before advertising the server. If setup fails, clients
        // should not discover a server claiming a transport it cannot accept.
        if (bUseRelay && !Relay.Listen(0, MaxPlayers, true))
        {
            SteamGameServer()->SetAdvertiseServerActive(false);
            UE_LOG(LogSESDedicated, Error, TEXT("Relay unavailable. Server advertisement suppressed."));
            return;
        }
        SteamGameServer()->SetAdvertiseServerActive(true);
        UE_LOG(LogSESDedicated, Log, TEXT("Steam dedicated GameServer connected. SteamID=%llu. Server advertisement enabled."),
            static_cast<unsigned long long>(SteamGameServer()->GetSteamID().ConvertToUint64()));
    }
}
void FSESDedicatedGameServer::OnConnectFailure(SteamServerConnectFailure_t* Param)
{
    Relay.Reset();
    bLoggedOn = false;
    UE_LOG(LogSESDedicated, Warning, TEXT("Steam dedicated GameServer login failed (Steam result=%d)."),
        Param ? static_cast<int32>(Param->m_eResult) : -1);
}
void FSESDedicatedGameServer::OnDisconnected(SteamServersDisconnected_t* Param)
{
    Relay.Reset();
    bLoggedOn = false;
    UE_LOG(LogSESDedicated, Warning, TEXT("Steam dedicated GameServer disconnected (Steam result=%d)."),
        Param ? static_cast<int32>(Param->m_eResult) : -1);
}
#endif
