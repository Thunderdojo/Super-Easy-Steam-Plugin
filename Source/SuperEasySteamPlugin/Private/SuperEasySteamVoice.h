// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Templates/UniquePtr.h"
#include "SuperEasySteamTypes.h"

class USuperEasySteamSubsystem;
class AActor;
class FSESSteamVoiceCallbackListener;

/**
 * Optional voice layer, deliberately independent from the gameplay relay.
 * Voice uses SteamUser's codec, SteamNetworkingMessages channel 1737, and
 * Unreal procedural PCM playback. It is off until explicitly enabled.
 */
class FSuperEasySteamVoice
{
public:
    explicit FSuperEasySteamVoice(USuperEasySteamSubsystem* InOwner);
    ~FSuperEasySteamVoice();

    bool Enable(bool bEnable);
    bool IsEnabled() const { return bEnabled; }
    bool Start();
    void Stop();
    bool IsRecording() const { return bRecording; }
    void SetMode(ESESSteamVoiceMode InMode);
    void SetChannel(ESESSteamVoiceChannel InChannel);
    void SetMaxDistance(float InDistanceCm);
    void SetSourceActor(const FString& SteamId, AActor* Actor);
    bool SetMuted(const FString& SteamId, bool bMuted);
    void SetVolume(float InVolume);
    bool IsSpeaking(const FString& SteamId) const;
    void Tick(float DeltaSeconds);
    void ResetSession();
    void OnWorldChanged();
    void Shutdown();

    /** Called by the internal Steamworks callback listener. */
    void OnSessionRequest(uint64 RemoteId, const void* RemoteIdentity);

private:
    USuperEasySteamSubsystem* Owner = nullptr;
    bool bEnabled = false;
    bool bRecording = false;
    ESESSteamVoiceMode Mode = ESESSteamVoiceMode::PushToTalk;
    ESESSteamVoiceChannel Channel = ESESSteamVoiceChannel::Global;
    float Volume = 1.f;
    float MaxDistanceCm = 1500.f;
    uint32 NextSequence = 1;

    TUniquePtr<FSESSteamVoiceCallbackListener> Callbacks;
    // Actor references expire on death or travel. Rebind a replacement pawn by SteamID.
    // The subsystem owns the corresponding sound waves and components for GC.
    TMap<FString, TWeakObjectPtr<AActor>> SourceActors;
    TSet<FString> MutedPlayers;
    TMap<FString, double> LastAudioTime;
    TSet<FString> SpeakingPlayers;
    TMap<FString, uint32> LastSequence;

    bool CanCommunicateWith(uint64 RemoteSteamId) const;
    uint64 GetLobbyId() const;
    uint64 GetLobbyOwnerId() const;
    uint64 GetLocalId() const;
    bool IsHost() const;
    void UpdateSpeaker(const FString& SteamId, bool bSpeaking);
    void CaptureAndSend();
    void ReceiveAndPlay();
    void SendToLobby(const uint8* Data, int32 DataSize);
    void DecodeAndQueue(const FString& SpeakerId, const uint8* Encoded, int32 EncodedBytes);
    void ClearPlayback();
    void DestroySpeakerPlayback(const FString& SteamId);
};
