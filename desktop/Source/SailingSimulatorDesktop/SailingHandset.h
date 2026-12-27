#pragma once

#include "CoreMinimal.h"
#include "SailingCargo.h"

namespace Sailing::Phone
{
// The first three indices are the existing economy pages and keyboard shortcuts.
enum class EApp : uint8 { Messages, Collection, Store, Map, Guide, Dialler, Tasks, Weather, Home, Recent };
inline constexpr int32 FirstNumber=101;
inline constexpr int32 ContactCount=3;
inline constexpr TCHAR Keys[]=TEXT("0123456789*#");

// The screen faces the player, angled up and slightly to their right.
inline constexpr double Pitch=12., Yaw=7.;
inline FLinearColor Highlight(const FRotator& View, const FVector& Sun, float DirectBeam)
{
    const FVector Normal=FRotator(Pitch,180.-Yaw,0.).Vector();
    const FRotator Mirror=View.RotateVector(FVector::ForwardVector.MirrorByVector(Normal)).Rotation();
    const FRotator Delta=(Sun.Rotation()-Mirror).GetNormalized();
    // Sweep the solar image across the glass over 28 degrees of a full turn.
    const double U=Delta.Yaw/14., V=Delta.Pitch/30.;
    const double Fade=1.-FMath::SmoothStep(.76,1.,FMath::Max(FMath::Abs(U),FMath::Abs(V)));
    return FLinearColor(.5-.49*U,.5-.49*V,Sun.Z>0. ? DirectBeam*Fade : 0.,1.);
}

struct FTask
{
    Cargo::EItem Item;
    int32 Found, Required, Reward;
    bool bSent;
};

struct FState
{
    EApp App=EApp::Home;
    TArray<EApp> Recent;
    FString Number;
    bool bCalling=false;
    bool bLocalMap=false;
    int32 Habitat=0;

    void Open(EApp Next)
    {
        if (Next!=App) { Number.Reset(); bCalling=false; }
        App=Next;
        if (App<EApp::Home)
        {
            Recent.Remove(App);
            Recent.Insert(App,0);
            if (Recent.Num()>5) Recent.Pop();
        }
    }
    void Dial(int32 Key)
    {
        if (bCalling) return;
        if (Key==12) Number.LeftChopInline(1);
        else if (Key==13) bCalling=!Number.IsEmpty();
        else if (Key>=0 && Key<12 && Number.Len()<12) Number.AppendChar(Keys[Key]);
    }
    int32 Contact() const
    {
        for (int32 I=0; I<ContactCount; ++I)
            if (Number==FString::FromInt(FirstNumber+I)) return I;
        return INDEX_NONE;
    }
};
}
