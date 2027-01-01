#pragma once

#include "CoreMinimal.h"
#include "SailingCargo.h"
#include "SailingLocalMissions.h"

namespace Sailing::Phone
{
// The first three indices are the existing economy pages and keyboard shortcuts.
enum class EApp : uint8 { Messages, Collection, Store, Map, Guide, Dialler, Tasks, Weather, Camera, Gallery, Finance, Market, Transport, Home, Recent };
inline constexpr EApp Grid[]={
    EApp::Map, EApp::Guide, EApp::Tasks,
    EApp::Dialler, EApp::Messages, EApp::Collection,
    EApp::Camera, EApp::Gallery, EApp::Store,
    EApp::Finance, EApp::Market, EApp::Transport
};
inline FName AppButton(EApp App) { return FName(TEXT("PhonePage"),int32(App)+1); }
inline constexpr int32 FirstNumber=101;
inline constexpr int32 ContactCount=3;
inline constexpr TCHAR Keys[]=TEXT("0123456789*#");

// The screen faces the player, angled up and slightly to their right.
inline constexpr double Pitch=11., Yaw=19.;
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

enum class EDeal : uint8 { Stake, Resort, Penthouse, Tank, Car, Buggy, Offroad, Launch, None };
enum class EFinancePage : uint8 { Overview, Activity, Investments };
inline FName DealButton(EDeal Deal) { return FName(TEXT("Deal"),int32(Deal)+1); }
struct FOffer
{
    const TCHAR* Label;
    int32 Price;
    bool bSold=false;
    bool bUpgrade=false;
    int32 Influence=0;
};
struct FTouch
{
    FVector2D UV{.5,.5};
    float Age=1.f;
    FName Pending;
    static constexpr float Release=.57f;
    // A second press can start anywhere along the return stroke.
    FVector2D FromUV{.5,.5};
    double FromReach=0.;
    double Approach() const { return FMath::SmoothStep(0.f,ContactTime(),Age); }
    FVector2D AimUV() const { return FromReach>0. ? FMath::Lerp(FromUV,UV,Approach()) : UV; }
    void Begin(FVector2D Target,FName Action)
    {
        const auto Start=AimUV();
        FromReach=Pressure();
        FromUV=Start;
        UV=Target;
        Age=0.f;
        Pending=Action;
    }
    float ContactTime() const
    {
        const double Range=FVector2D::Distance(UV,FVector2D(1.,.49));
        return .145f+.137f*FMath::Clamp(Range,0.,1.);
    }
    float PressTime() const { return ContactTime()+.04f; }
    double Pressure() const
    {
        const double T=Approach();
        const double Lift=.68*FromReach*T*(1.-T);
        return (FMath::Lerp(FromReach,1.,T)-Lift)*(1.f-FMath::SmoothStep(PressTime(),PressTime()+.85f*ContactTime(),Age));
    }
};

struct FState
{
    EApp App=EApp::Home;
    TArray<EApp> Recent;
    FString Number;
    bool bCalling=false;
    bool bLocalMap=false;
    float MapZoom=0.f;
    int32 Habitat=0;

    Missions::FPractice Practice;
    FName Focus;
    EDeal Pending=EDeal::None;
    EFinancePage FinancePage=EFinancePage::Overview;
    int32 Page=0, Photo=INDEX_NONE;
    float Zoom=1.f;
    FRotator Aim=FRotator::ZeroRotator;
    FString Feedback;
    void ResetPage()
    {
        Focus=NAME_None;
        Pending=EDeal::None;
        Feedback.Reset();
        FinancePage=EFinancePage::Overview;
        Page=0;
        Photo=INDEX_NONE;
        Zoom=1.f;
        Aim=FRotator::ZeroRotator;
    }
    void Open(EApp Next)
    {
        if (Next!=App) { Number.Reset(); bCalling=false; }
        ResetPage();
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
