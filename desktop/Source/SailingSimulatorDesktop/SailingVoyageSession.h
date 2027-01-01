#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "SailingVoyageSession.generated.h"

class ASailingPlayerController;
class USailingSaveLibrary;
enum class EVoyageMenu : uint8;
namespace Sailing
{
    bool IsTitleWorld(const UWorld* World);
    bool UsesVoyageSlots(UWorld* World);
}

// Lives across OpenLevel. Only a validated snapshot crosses the level boundary.
UCLASS()
class USailingVoyageSession final : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    void Begin(ASailingPlayerController& Owner);
    void Deinitialize() override;
    bool IsTitle() const { return bTitle; }
    bool IsTravelling() const { return bTravel; }
    bool IsBusy() const;
    bool Save(int32 Slot, bool bOverwrite);
    bool Start(int32 Slot = INDEX_NONE);
    void ReturnToTitle();
    bool CanSave() const;
    void Advance(double Seconds);
    double Played() const { return PlaySeconds; }

private:
    TWeakObjectPtr<ASailingPlayerController> Player;
    UPROPERTY(Transient) TObjectPtr<USailingSaveLibrary> Library;
    TArray<uint8> Pending;
    FTSTicker::FDelegateHandle Ticker;
    TSharedPtr<struct FStreamableHandle> ArrivalAssets;
    uint64 TravelFrame = 0;
    bool bTitle = true, bTravel = false, bCapturing = false, bWriting = false;
    bool bAutoDue = false, bReturn = false;
    TOptional<int32> StartAfterImport;
    int32 WritingSlot = INDEX_NONE;
    double PlaySeconds = 0., NextAuto = 300., RetryAt = 0.;
    bool Tick(float Delta);
    void Travel(bool bToTitle);
    bool Record(int32 Index, bool bOverwrite);
    void Finish(bool bSuccess);
};
