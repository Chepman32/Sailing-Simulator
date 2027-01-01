#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "GameFramework/SaveGame.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "SailingSaveLibrary.generated.h"

struct FSailingSlot
{
    int32 Index=INDEX_NONE; // 0 is reserved for automatic writes.
    FDateTime SavedUtc;
    double PlaySeconds=0.;
    FString Location;
    bool bDamaged=false;
    bool bRecovered=false;
    TArray<FColor> Thumbnail;
};

UCLASS()
class USailingSaveGame final : public USaveGame
{
    GENERATED_BODY()

public:
    UPROPERTY() FDateTime SavedUtc;
    UPROPERTY() double PlaySeconds=0.;
    UPROPERTY() FString Location;

    virtual void Serialize(FArchive& Ar) override;
    TArray<FColor> Thumbnail;
    TArray<uint8> Payload;
};

UCLASS()
class USailingSaveLibrary final : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    static constexpr int32 MaxManual=50;
    static constexpr int32 ThumbnailWidth=320;
    static constexpr int32 ThumbnailHeight=180;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void Refresh();
    const TArray<FSailingSlot>& Slots() const;
    int32 LatestIndex() const;
    int32 FreeIndex() const;
    bool Read(int32 Index, TArray<uint8>& OutPayload) const;
    bool WriteManual(int32 Index, bool bOverwrite, FSailingSlot&& Meta, TArray<uint8>&& Payload);
    bool WriteAuto(FSailingSlot&& Meta, TArray<uint8>&& Payload);
    bool DeleteManual(int32 Index);

    // All public methods run on the game thread. A successful Write* starts a
    // transaction. The new card becomes visible only after the worker commits.
    bool IsBusy() const;
    bool LastWriteSucceeded() const;

private:
    friend class FSailingSaveLibraryTest;
    FString Path(int32 Index) const;
    bool StartWrite(int32 Index, bool bOverwrite, FSailingSlot&& Meta, TArray<uint8>&& Payload);

    FString Directory;
    bool bTemporary=false;
    mutable TArray<FSailingSlot> Catalog;
    mutable FSailingSlot Pending;
    mutable TFuture<bool> WriteTask;
    mutable bool bLastWriteSucceeded=true;
};
