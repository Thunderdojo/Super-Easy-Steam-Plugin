// Copyright (C) 2026 Are "Thunder" Kristiansen
#pragma once
#include "CoreMinimal.h"
class UWorld;

class FSESRelay final
{
public:
    FSESRelay() = default;
    FSESRelay(const FSESRelay&) = delete;
    FSESRelay& operator=(const FSESRelay&) = delete;
    ~FSESRelay();
    bool Listen(uint64 Lobby, int32 Limit, bool Dedicated);
    uint16 Connect(uint64 Remote);
    bool Tick(UWorld* World, float Seconds);
    void Reset();
    bool Active() const;
    FString Status() const;
private:
    struct FState;
    FState* State = nullptr;
};
