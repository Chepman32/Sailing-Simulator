#pragma once

#include "CoreMinimal.h"

class ASailingYachtPawn;
class USailingWallet;

namespace Sailing::Missions
{
inline constexpr int32 PhotoReward=300;
inline constexpr int32 DiveReward=600;
inline constexpr int32 HelmReward=700;
inline constexpr double TrialMeters=250.;
inline constexpr float TrialDepthM=3.f;

enum class ETrial : uint8 { Photo, Helm, Dive, None };
constexpr uint8 AwardBit(ETrial Trial) { return Trial<ETrial::None ? 1u<<uint8(Trial) : 0; }
int32 Reward(ETrial Trial);
FString Title(ETrial Trial);
FString Instructions(ETrial Trial);

// Local objectives can be started anywhere. Only completed awards persist.
struct FPractice
{
    ETrial Active=ETrial::None;
    ETrial Choice=ETrial::Photo;
    bool bSubmerged=false;
    double Meters=0.;
    TOptional<FVector2D> Previous;
    ETrial Available(uint8 Completed,bool Next=false) const;
    void Begin(ETrial Trial);
    bool Advance(float Seconds,FVector2D PositionM,bool AtHelm,bool Swimming,float DepthM);
    FString Progress() const;
    FString Finish(ASailingYachtPawn& Yacht,USailingWallet& Wallet);
};
}
