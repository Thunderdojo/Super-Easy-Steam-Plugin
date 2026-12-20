// SPDX-License-Identifier: MIT
#include "SuperEasySteamVoice.h"
#include "SuperEasySteamSubsystem.h"

#include "Components/AudioComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Sound/SoundWaveProcedural.h"
#include "HAL/PlatformTime.h"

#if WITH_SUPEREASY_STEAM
THIRD_PARTY_INCLUDES_START
#include "steam/steam_api.h"
#include "steam/isteamnetworkingmessages.h"
THIRD_PARTY_INCLUDES_END
#endif

DEFINE_LOG_CATEGORY_STATIC(LogSuperEasySteamVoice, Log, All);

namespace SESVoice
{
    // Keep this distinct from the game's relay connection.
    constexpr int32 MessageChannel = 1737;
    // Voice packet layout shared by CaptureAndSend and ReceiveAndPlay, in bytes.
    // 0..3 magic and version, 4..11 original speaker SteamID, 12..15 sequence,
    // 16 onward Steam-compressed audio. Integer fields use native Win64 byte order.
    // Bump the version byte if the layout changes and update both ends together.
    constexpr int32 HeaderBytes = 16;
    constexpr int32 MaxCompressedBytes = 16384;
    constexpr int32 MaxUncompressedBytes = 131072;
    constexpr int32 MaxBufferedAudioBytes = 96000; // <=1 second at 48 kHz mono/16-bit
    constexpr uint8 Magic[4] = { 'S', 'E', 'S', 1 };
    constexpr double SilenceSeconds = 0.75;
    constexpr double DestroyIdleSeconds = 5.0;

#if WITH_SUPEREASY_STEAM
    SteamNetworkingIdentity MakeIdentity(uint64 SteamId)
    {
        SteamNetworkingIdentity Id;
        Id.Clear();
        Id.SetSteamID(CSteamID(SteamId));
        return Id;
    }
#endif
}

#if WITH_SUPEREASY_STEAM
class FSESSteamVoiceCallbackListener
{
public:
    explicit FSESSteamVoiceCallbackListener(FSuperEasySteamVoice* InVoice)
        : Voice(InVoice)
        , SessionRequested(this, &FSESSteamVoiceCallbackListener::OnRequest)
    {
    }

    FSuperEasySteamVoice* Voice;
    CCallback<FSESSteamVoiceCallbackListener, SteamNetworkingMessagesSessionRequest_t> SessionRequested;

    void OnRequest(SteamNetworkingMessagesSessionRequest_t* Request)
    {
        if (Voice && Request && Request->m_identityRemote.GetSteamID().IsValid())
        {
            Voice->OnSessionRequest(Request->m_identityRemote.GetSteamID().ConvertToUint64(), &Request->m_identityRemote);
        }
    }
};
#else
class FSESSteamVoiceCallbackListener {};
#endif

FSuperEasySteamVoice::FSuperEasySteamVoice(USuperEasySteamSubsystem* InOwner)
    : Owner(InOwner)
{
#if WITH_SUPEREASY_STEAM
    Callbacks = MakeUnique<FSESSteamVoiceCallbackListener>(this);
#endif
}

FSuperEasySteamVoice::~FSuperEasySteamVoice()
{
    Shutdown();
}

uint64 FSuperEasySteamVoice::GetLobbyId() const
{
    if (!Owner || !Owner->IsInSteamSession())
    {
        return 0;
    }
    FSESSteamServerInfo Info;
    if (!Owner->GetCurrentSteamSession(Info) || Info.Backend != ESESSessionBackend::SteamLobby)
    {
        return 0;
    }
    return FCString::Strtoui64(*Info.LobbyId, nullptr, 10);
}

uint64 FSuperEasySteamVoice::GetLocalId() const
{
    return Owner ? FCString::Strtoui64(*Owner->GetLocalSteamId(), nullptr, 10) : 0;
}

uint64 FSuperEasySteamVoice::GetLobbyOwnerId() const
{
#if WITH_SUPEREASY_STEAM
    const uint64 Lobby = GetLobbyId();
    if (Lobby && SteamMatchmaking())
    {
        return SteamMatchmaking()->GetLobbyOwner(CSteamID(Lobby)).ConvertToUint64();
    }
#endif
    return 0;
}

bool FSuperEasySteamVoice::IsHost() const
{
    return GetLocalId() != 0 && GetLocalId() == GetLobbyOwnerId();
}

bool FSuperEasySteamVoice::CanCommunicateWith(uint64 RemoteSteamId) const
{
#if WITH_SUPEREASY_STEAM
    if (!bEnabled || !Owner || !Owner->IsSteamAvailable() || !SteamMatchmaking() || RemoteSteamId == 0)
    {
        return false;
    }
    const uint64 Lobby = GetLobbyId();
    if (!Lobby || RemoteSteamId == GetLocalId())
    {
        return false;
    }
    const CSteamID LobbySteamId(Lobby);
    const int NumMembers = SteamMatchmaking()->GetNumLobbyMembers(LobbySteamId);
    for (int Index = 0; Index < NumMembers; ++Index)
    {
        if (SteamMatchmaking()->GetLobbyMemberByIndex(LobbySteamId, Index).ConvertToUint64() == RemoteSteamId)
        {
            return true;
        }
    }
#endif
    return false;
}

void FSuperEasySteamVoice::OnSessionRequest(uint64 RemoteId, const void* RemoteIdentity)
{
#if WITH_SUPEREASY_STEAM
    if (CanCommunicateWith(RemoteId) && SteamNetworkingMessages() && RemoteIdentity)
    {
        const auto* Identity = static_cast<const SteamNetworkingIdentity*>(RemoteIdentity);
        // Client receives voice only through lobby host; host receives voice from members.
        if (IsHost() || RemoteId == GetLobbyOwnerId())
        {
            SteamNetworkingMessages()->AcceptSessionWithUser(*Identity);
        }
    }
#endif
}

bool FSuperEasySteamVoice::Enable(bool bEnable)
{
    if (!bEnable)
    {
        Stop();
        bEnabled = false;
        ResetSession();
        return true;
    }
#if WITH_SUPEREASY_STEAM
    if (!Owner || !Owner->IsSteamAvailable() || !SteamUser() || !SteamNetworkingMessages())
    {
        UE_LOG(LogSuperEasySteamVoice, Warning, TEXT("Enable Steam Voice failed: Steam not ready or SteamNetworkingMessages unavailable."));
        return false;
    }
    bEnabled = true;
    if (Mode == ESESSteamVoiceMode::OpenMic && GetLobbyId() != 0)
    {
        return Start();
    }
    return true;
#else
    return false;
#endif
}

bool FSuperEasySteamVoice::Start()
{
#if WITH_SUPEREASY_STEAM
    if (!bEnabled || !Owner || !Owner->IsSteamAvailable() || !SteamUser() || GetLobbyId() == 0)
    {
        return false;
    }
    if (!bRecording)
    {
        SteamUser()->StartVoiceRecording();
        bRecording = true;
        if (SteamFriends())
        {
            SteamFriends()->SetInGameVoiceSpeaking(SteamUser()->GetSteamID(), true);
        }
    }
    return true;
#else
    return false;
#endif
}

void FSuperEasySteamVoice::Stop()
{
#if WITH_SUPEREASY_STEAM
    if (bRecording && Owner && Owner->IsSteamAvailable() && SteamUser())
    {
        SteamUser()->StopVoiceRecording();
        if (SteamFriends())
        {
            SteamFriends()->SetInGameVoiceSpeaking(SteamUser()->GetSteamID(), false);
        }
    }
#endif
    bRecording = false;
    if (GetLocalId() != 0)
    {
        UpdateSpeaker(FString::Printf(TEXT("%llu"), static_cast<unsigned long long>(GetLocalId())), false);
    }
}

void FSuperEasySteamVoice::SetMode(ESESSteamVoiceMode InMode)
{
    Mode = InMode;
    if (Mode == ESESSteamVoiceMode::OpenMic && bEnabled)
    {
        Start();
    }
    else if (Mode == ESESSteamVoiceMode::PushToTalk)
    {
        Stop();
    }
}

void FSuperEasySteamVoice::SetChannel(ESESSteamVoiceChannel InChannel)
{
    if (Channel != InChannel)
    {
        Channel = InChannel;
        ClearPlayback();
    }
}

void FSuperEasySteamVoice::SetMaxDistance(float InDistanceCm)
{
    MaxDistanceCm = FMath::Clamp(InDistanceCm, 100.f, 100000.f);
    if (Channel == ESESSteamVoiceChannel::Proximity)
    {
        ClearPlayback();
    }
}

void FSuperEasySteamVoice::SetSourceActor(const FString& SteamId, AActor* Actor)
{
    if (SteamId.IsEmpty()) return;
    if (Actor)
    {
        SourceActors.Add(SteamId, Actor);
    }
    else
    {
        SourceActors.Remove(SteamId);
    }
    DestroySpeakerPlayback(SteamId); // rebuild the attachment on next incoming packet
}

bool FSuperEasySteamVoice::SetMuted(const FString& SteamId, bool bMuted)
{
    if (SteamId.IsEmpty() || SteamId == (Owner ? Owner->GetLocalSteamId() : FString())) return false;
    if (bMuted)
    {
        MutedPlayers.Add(SteamId);
        DestroySpeakerPlayback(SteamId);
    }
    else MutedPlayers.Remove(SteamId);
    return true;
}

void FSuperEasySteamVoice::SetVolume(float InVolume)
{
    Volume = FMath::Clamp(InVolume, 0.f, 2.f);
    if (Owner)
    {
        for (const auto& Pair : Owner->VoiceAudioComponents)
        {
            if (IsValid(Pair.Value)) Pair.Value->SetVolumeMultiplier(Volume);
        }
    }
}

bool FSuperEasySteamVoice::IsSpeaking(const FString& SteamId) const
{
    return SpeakingPlayers.Contains(SteamId);
}

void FSuperEasySteamVoice::UpdateSpeaker(const FString& SteamId, bool bSpeaking)
{
    if (!Owner || SteamId.IsEmpty()) return;
    const bool bWasSpeaking = SpeakingPlayers.Contains(SteamId);
    if (bSpeaking)
    {
        LastAudioTime.Add(SteamId, FPlatformTime::Seconds());
        SpeakingPlayers.Add(SteamId);
    }
    else
    {
        SpeakingPlayers.Remove(SteamId);
    }
    if (bWasSpeaking != bSpeaking)
    {
        Owner->OnSteamVoiceSpeakingChanged.Broadcast(SteamId, bSpeaking);
    }
}

// Clients send one copy to the lobby owner. The owner forwards encoded bytes to
// each other listener. Keep the speaker ID intact when forwarding so each client
// can apply its own mute list and attach audio to the correct character.
void FSuperEasySteamVoice::SendToLobby(const uint8* Data, int32 DataSize)
{
#if WITH_SUPEREASY_STEAM
    if (!Data || DataSize < SESVoice::HeaderBytes || !SteamNetworkingMessages() || !SteamMatchmaking()) return;
    const uint64 Lobby = GetLobbyId();
    if (!Lobby) return;
    const int Flags = k_nSteamNetworkingSend_UnreliableNoDelay | k_nSteamNetworkingSend_AutoRestartBrokenSession;
    if (IsHost())
    {
        const CSteamID LobbySteamId(Lobby);
        const int NumMembers = SteamMatchmaking()->GetNumLobbyMembers(LobbySteamId);
        for (int Index = 0; Index < NumMembers; ++Index)
        {
            const uint64 Id = SteamMatchmaking()->GetLobbyMemberByIndex(LobbySteamId, Index).ConvertToUint64();
            if (Id && Id != GetLocalId())
            {
                const SteamNetworkingIdentity Identity = SESVoice::MakeIdentity(Id);
                SteamNetworkingMessages()->SendMessageToUser(Identity, Data, static_cast<uint32>(DataSize), Flags, SESVoice::MessageChannel);
            }
        }
    }
    else
    {
        const uint64 HostId = GetLobbyOwnerId();
        if (CanCommunicateWith(HostId))
        {
            const SteamNetworkingIdentity Identity = SESVoice::MakeIdentity(HostId);
            SteamNetworkingMessages()->SendMessageToUser(Identity, Data, static_cast<uint32>(DataSize), Flags, SESVoice::MessageChannel);
        }
    }
#endif
}

void FSuperEasySteamVoice::CaptureAndSend()
{
#if WITH_SUPEREASY_STEAM
    if (!bRecording || !SteamUser() || !GetLobbyId()) return;
    uint32 BytesAvailable = 0;
    const EVoiceResult Available = SteamUser()->GetAvailableVoice(&BytesAvailable);
    if (Available != k_EVoiceResultOK || BytesAvailable == 0) return;
    if (BytesAvailable > static_cast<uint32>(SESVoice::MaxCompressedBytes))
    {
        UE_LOG(LogSuperEasySteamVoice, Warning, TEXT("Compressed voice packet exceeded safe limit (%u)."), BytesAvailable);
        return;
    }
    TArray<uint8> Packet;
    Packet.SetNumUninitialized(SESVoice::HeaderBytes + static_cast<int32>(BytesAvailable));
    FMemory::Memcpy(Packet.GetData(), SESVoice::Magic, 4);
    const uint64 Sender = GetLocalId();
    const uint32 Sequence = NextSequence++;
    FMemory::Memcpy(Packet.GetData() + 4, &Sender, sizeof(Sender));
    FMemory::Memcpy(Packet.GetData() + 12, &Sequence, sizeof(Sequence));
    uint32 BytesWritten = 0;
    if (SteamUser()->GetVoice(true, Packet.GetData() + SESVoice::HeaderBytes, BytesAvailable, &BytesWritten) == k_EVoiceResultOK && BytesWritten > 0)
    {
        Packet.SetNumUninitialized(SESVoice::HeaderBytes + static_cast<int32>(BytesWritten));
        SendToLobby(Packet.GetData(), Packet.Num());
        UpdateSpeaker(Owner->GetLocalSteamId(), true);
    }
#endif
}

void FSuperEasySteamVoice::DecodeAndQueue(const FString& SpeakerId, const uint8* Encoded, int32 EncodedBytes)
{
#if WITH_SUPEREASY_STEAM
    if (!Owner || !SteamUser() || !Encoded || EncodedBytes <= 0 || MutedPlayers.Contains(SpeakerId)) return;
    UWorld* World = Owner->GetWorld();
    if (!World || !World->IsGameWorld()) return;

    AActor* SourceActor = nullptr;
    if (Channel == ESESSteamVoiceChannel::Proximity)
    {
        const TWeakObjectPtr<AActor>* Source = SourceActors.Find(SpeakerId);
        SourceActor = Source ? Source->Get() : nullptr;
        if (!IsValid(SourceActor) || !SourceActor->GetRootComponent())
        {
            // Never unintentionally play proximity chat as global 2D audio.
            return;
        }
    }

    const uint32 RecommendedRate = SteamUser()->GetVoiceOptimalSampleRate();
    const uint32 SampleRate = RecommendedRate >= 11025u && RecommendedRate <= 48000u ? RecommendedRate : 24000u;
    TArray<uint8> PCM;
    PCM.SetNumUninitialized(SESVoice::MaxUncompressedBytes);
    uint32 BytesDecoded = 0;
    const EVoiceResult Result = SteamUser()->DecompressVoice(Encoded, static_cast<uint32>(EncodedBytes),
        PCM.GetData(), static_cast<uint32>(PCM.Num()), &BytesDecoded, SampleRate);
    if (Result != k_EVoiceResultOK || BytesDecoded < 2) return;

    USoundWaveProcedural* Wave = Owner->VoiceSoundWaves.FindRef(SpeakerId);
    UAudioComponent* Component = Owner->VoiceAudioComponents.FindRef(SpeakerId);
    if (!IsValid(Wave) || !IsValid(Component))
    {
        DestroySpeakerPlayback(SpeakerId);
        Wave = NewObject<USoundWaveProcedural>(Owner);
        Wave->NumChannels = 1;
        Wave->SetSampleRate(static_cast<int32>(SampleRate));
        Wave->Duration = 3600.f;
        Wave->bLooping = true;
        Wave->SoundGroup = SOUNDGROUP_Voice;
        Wave->VirtualizationMode = EVirtualizationMode::PlayWhenSilent;
        Component = NewObject<UAudioComponent>(World->GetWorldSettings());
        Component->bAutoActivate = false;
        Component->bAutoDestroy = false;
        Component->bAllowSpatialization = Channel == ESESSteamVoiceChannel::Proximity;
        Component->bOverrideAttenuation = Channel == ESESSteamVoiceChannel::Proximity;
        if (Component->bOverrideAttenuation)
        {
            Component->AttenuationOverrides.bAttenuate = true;
            Component->AttenuationOverrides.AttenuationShape = EAttenuationShape::Sphere;
            Component->AttenuationOverrides.AttenuationShapeExtents = FVector(100.f, 0.f, 0.f);
            Component->AttenuationOverrides.FalloffDistance = MaxDistanceCm;
        }
        Component->RegisterComponentWithWorld(World);
        if (SourceActor && SourceActor->GetRootComponent())
        {
            Component->AttachToComponent(SourceActor->GetRootComponent(), FAttachmentTransformRules::SnapToTargetNotIncludingScale);
        }
        Component->SetSound(Wave);
        Component->SetVolumeMultiplier(Volume);
        Owner->VoiceSoundWaves.Add(SpeakerId, Wave);
        Owner->VoiceAudioComponents.Add(SpeakerId, Component);
    }
    // Prefer dropping a new chunk to growing playback delay indefinitely. This is a
    // byte threshold checked before enqueueing. Its duration depends on SampleRate.
    if (Wave->GetAvailableAudioByteCount() < SESVoice::MaxBufferedAudioBytes)
    {
        Wave->QueueAudio(PCM.GetData(), static_cast<int32>(BytesDecoded));
        if (!Component->IsPlaying())
        {
            Component->Play();
        }
    }
    UpdateSpeaker(SpeakerId, true);
#endif
}

void FSuperEasySteamVoice::ReceiveAndPlay()
{
#if WITH_SUPEREASY_STEAM
    ISteamNetworkingMessages* Messages = SteamNetworkingMessages();
    if (!Messages || !GetLobbyId()) return;

    SteamNetworkingMessage_t* Incoming[32]{};
    for (int Batch = 0; Batch < 4; ++Batch)
    {
        const int Count = Messages->ReceiveMessagesOnChannel(SESVoice::MessageChannel, Incoming, 32);
        if (Count <= 0) break;
        for (int Index = 0; Index < Count; ++Index)
        {
            SteamNetworkingMessage_t* Message = Incoming[Index];
            if (!Message) continue;
            const uint64 Peer = Message->m_identityPeer.GetSteamID().IsValid() ? Message->m_identityPeer.GetSteamID().ConvertToUint64() : 0;
            if (CanCommunicateWith(Peer) &&
                (IsHost() || Peer == GetLobbyOwnerId()) &&
                Message->m_cbSize > SESVoice::HeaderBytes &&
                Message->m_cbSize <= SESVoice::HeaderBytes + SESVoice::MaxCompressedBytes)
            {
                const uint8* Raw = static_cast<const uint8*>(Message->m_pData);
                if (FMemory::Memcmp(Raw, SESVoice::Magic, 4) == 0)
                {
                    uint64 Speaker = 0;
                    uint32 Sequence = 0;
                    FMemory::Memcpy(&Speaker, Raw + 4, sizeof(Speaker));
                    FMemory::Memcpy(&Sequence, Raw + 12, sizeof(Sequence));
                    // Peer identifies the Steam sender. Speaker comes from the packet. A host
                    // requires both to match. A client accepts a different speaker only through
                    // the lobby owner after checking the speaker is a member.
                    const bool bAuthenticated = IsHost() ? Speaker == Peer : CanCommunicateWith(Speaker);
                    const FString SpeakerId = FString::Printf(TEXT("%llu"), static_cast<unsigned long long>(Speaker));
                    const uint32* Previous = LastSequence.Find(SpeakerId);
                    // Subtract before converting to signed so a small forward step across
                    // the uint32 wrap still counts as newer. Late audio is discarded.
                    const bool bNewPacket = !Previous || static_cast<int32>(Sequence - *Previous) > 0;
                    if (bAuthenticated && bNewPacket)
                    {
                        LastSequence.Add(SpeakerId, Sequence);
                        if (IsHost())
                        {
                            // Host relays the authenticated sender's payload to all other
                            // members. No voice is injected into the game's NetDriver.
                            const CSteamID LobbySteamId(GetLobbyId());
                            const int CountMembers = SteamMatchmaking()->GetNumLobbyMembers(LobbySteamId);
                            for (int MemberIndex = 0; MemberIndex < CountMembers; ++MemberIndex)
                            {
                                const uint64 Dest = SteamMatchmaking()->GetLobbyMemberByIndex(LobbySteamId, MemberIndex).ConvertToUint64();
                                if (Dest != 0 && Dest != Speaker && Dest != GetLocalId())
                                {
                                    const SteamNetworkingIdentity DestIdentity = SESVoice::MakeIdentity(Dest);
                                    Messages->SendMessageToUser(DestIdentity, Raw, Message->m_cbSize,
                                        k_nSteamNetworkingSend_UnreliableNoDelay | k_nSteamNetworkingSend_AutoRestartBrokenSession,
                                        SESVoice::MessageChannel);
                                }
                            }
                        }
                        DecodeAndQueue(SpeakerId, Raw + SESVoice::HeaderBytes, Message->m_cbSize - SESVoice::HeaderBytes);
                    }
                }
            }
            Message->Release();
        }
        if (Count < 32) break;
    }
#endif
}

void FSuperEasySteamVoice::Tick(float DeltaSeconds)
{
    if (!bEnabled || !Owner || !Owner->IsSteamAvailable()) return;
    if (GetLobbyId() == 0)
    {
        if (bRecording) Stop();
        return;
    }
    if (Mode == ESESSteamVoiceMode::OpenMic && !bRecording) Start();
    CaptureAndSend();
    ReceiveAndPlay();
    const double Now = FPlatformTime::Seconds();
    TArray<FString> Quiet;
    TArray<FString> Idle;
    // A short pause turns off the speaking indicator. A longer pause frees audio
    // resources. Collect IDs first because cleanup mutates the speaker maps.
    for (const auto& Pair : LastAudioTime)
    {
        if (SpeakingPlayers.Contains(Pair.Key) && Now - Pair.Value > SESVoice::SilenceSeconds) Quiet.Add(Pair.Key);
        if (Now - Pair.Value > SESVoice::DestroyIdleSeconds) Idle.Add(Pair.Key);
    }
    for (const FString& Id : Quiet) UpdateSpeaker(Id, false);
    for (const FString& Id : Idle)
    {
        DestroySpeakerPlayback(Id);
        LastAudioTime.Remove(Id);
        LastSequence.Remove(Id);
    }
}

void FSuperEasySteamVoice::DestroySpeakerPlayback(const FString& SteamId)
{
    if (!Owner) return;
    if (UAudioComponent* Component = Owner->VoiceAudioComponents.FindRef(SteamId))
    {
        if (IsValid(Component))
        {
            Component->Stop();
            Component->DestroyComponent();
        }
    }
    Owner->VoiceAudioComponents.Remove(SteamId);
    Owner->VoiceSoundWaves.Remove(SteamId);
}

void FSuperEasySteamVoice::ClearPlayback()
{
    if (!Owner) return;
    TArray<FString> Keys;
    Owner->VoiceAudioComponents.GetKeys(Keys);
    for (const FString& Id : Keys) DestroySpeakerPlayback(Id);
}

void FSuperEasySteamVoice::ResetSession()
{
#if WITH_SUPEREASY_STEAM
    // Close ONLY the voice channel; never close the game's relay connection.
    if (Owner && Owner->IsSteamAvailable() && SteamNetworkingMessages() && SteamMatchmaking())
    {
        const uint64 Lobby = GetLobbyId();
        if (Lobby)
        {
            const CSteamID LobbySteamId(Lobby);
            const int Members = SteamMatchmaking()->GetNumLobbyMembers(LobbySteamId);
            for (int Index = 0; Index < Members; ++Index)
            {
                const uint64 Peer = SteamMatchmaking()->GetLobbyMemberByIndex(LobbySteamId, Index).ConvertToUint64();
                if (Peer && Peer != GetLocalId())
                {
                    const SteamNetworkingIdentity Identity = SESVoice::MakeIdentity(Peer);
                    SteamNetworkingMessages()->CloseChannelWithUser(Identity, SESVoice::MessageChannel);
                }
            }
        }
    }
#endif
    Stop();
    ClearPlayback();
    SourceActors.Empty();
    LastSequence.Empty();
    LastAudioTime.Empty();
    TArray<FString> Speakers = SpeakingPlayers.Array();
    for (const FString& Speaker : Speakers) UpdateSpeaker(Speaker, false);
    // Mute preferences, enabled state and voice mode persist between sessions.
}

void FSuperEasySteamVoice::OnWorldChanged()
{
    // Audio components belong to the old UWorld and cannot survive level travel.
    ClearPlayback();
    SourceActors.Empty();
}

void FSuperEasySteamVoice::Shutdown()
{
    ResetSession();
    bEnabled = false;
    Callbacks.Reset();
}

bool USuperEasySteamSubsystem::EnableSteamVoice(bool bEnable)
{
    return Voice && Voice->Enable(bEnable);
}

bool USuperEasySteamSubsystem::IsSteamVoiceEnabled() const
{
    return Voice && Voice->IsEnabled();
}

bool USuperEasySteamSubsystem::StartSteamVoice()
{
    return Voice && Voice->Start();
}

void USuperEasySteamSubsystem::StopSteamVoice()
{
    if (Voice) Voice->Stop();
}

bool USuperEasySteamSubsystem::IsSteamVoiceRecording() const
{
    return Voice && Voice->IsRecording();
}

void USuperEasySteamSubsystem::SetSteamVoiceMode(ESESSteamVoiceMode InMode)
{
    if (Voice) Voice->SetMode(InMode);
}

void USuperEasySteamSubsystem::SetSteamVoiceChannel(ESESSteamVoiceChannel InChannel)
{
    if (Voice) Voice->SetChannel(InChannel);
}

void USuperEasySteamSubsystem::SetSteamVoiceProximityDistance(float MaxDistanceCm)
{
    if (Voice) Voice->SetMaxDistance(MaxDistanceCm);
}

void USuperEasySteamSubsystem::SetSteamVoicePlayerActor(const FString& SteamId, AActor* SourceActor)
{
    if (Voice) Voice->SetSourceActor(SteamId, SourceActor);
}

bool USuperEasySteamSubsystem::MuteSteamVoicePlayer(const FString& SteamId, bool bMute)
{
    return Voice && Voice->SetMuted(SteamId, bMute);
}

void USuperEasySteamSubsystem::SetSteamVoiceVolume(float InVolume)
{
    if (Voice) Voice->SetVolume(InVolume);
}

bool USuperEasySteamSubsystem::IsSteamPlayerSpeaking(const FString& SteamId) const
{
    return Voice && Voice->IsSpeaking(SteamId);
}
