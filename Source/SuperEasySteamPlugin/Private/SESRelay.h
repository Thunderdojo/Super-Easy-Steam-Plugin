// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"
class UWorld;

// Game-thread bridge between Unreal world lifetime and the standalone transport.
// One instance belongs to the client subsystem or to the dedicated server module.
// Listen and Connect replace the active session. Reset before releasing Steamworks.
class FSESRelay final
{
public:
    FSESRelay() = default;
    FSESRelay(const FSESRelay&) = delete;
    FSESRelay& operator=(const FSESRelay&) = delete;
    ~FSESRelay();
    bool Listen(uint64 Lobby, int32 Limit, bool Dedicated);
    uint16 Connect(uint64 Remote);
    // Pass the current world each frame because travel can replace it. False signals
    // that a client lost its server. An idle relay returns true.
    bool Tick(UWorld* World, float Seconds);
    void Reset();
    bool Active() const;
    FString Status() const;
private:
    struct FState;
    FState* State = nullptr;
};
