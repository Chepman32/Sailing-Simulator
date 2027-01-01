#pragma once

#include "CoreMinimal.h"
#include "SailingHandset.h"
#include "Engine/Texture2D.h"

class ASailingPlayerController;
class ASailingYachtPawn;

// The shutter suppresses HUD drawing for one frame. Only the current gallery
// page stays resident, irrespective of how many voyages are in the album.
struct FPhonePhotos
{
    static constexpr int32 PageSize=6;
    FPhonePhotos();
    void Update(ASailingPlayerController& Player, ASailingYachtPawn& Yacht, Sailing::Phone::FState& State);
    void Stop();
    void Shoot(ASailingPlayerController& Player, ASailingYachtPawn& Yacht, Sailing::Phone::FState& State);
    static bool Submerged(const ASailingPlayerController& Player,const ASailingYachtPawn& Yacht);
    bool Capturing() const { return Captured.IsValid(); }
    ~FPhonePhotos() { Stop(); }
    UTexture2D* Image(int32 Index) const;
    int32 Count() const { return Files.Num(); }
    int32 Pages() const { return FMath::Max(1,FMath::DivideAndRoundUp(Count(),PageSize)); }
    FString Folder;
private:
    void Unbind();
    FDelegateHandle Captured,HDRCaptured,Processed;
    FString Result;
    bool bPhotoStored=false;
    TArray<FString> Files;
    TArray<TStrongObjectPtr<UTexture2D>> Album;
    int32 LoadedPage=INDEX_NONE;
    double ClearFeedback=0.;
};
