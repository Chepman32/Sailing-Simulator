#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "Misc/App.h"
#include "SailingSpraySheet.h"
#include "SailingTrial.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingSheetMotion, "Sailing.Sea.SpraySheet",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSailingSheetMotion::RunTest(const FString&)
{
    using namespace Sailing;
    FSpraySection Water{{0.,0.,0.},FVector::RightVector,{15.,0.,0.},{0.,0.,0.},0.,0.,.77};
    const FVector Mid=Water.Point(.15,.55);
    const FVector Fringe=Water.Point(.15,.9);
    TestTrue(TEXT("The outer spray rises beyond the denser root"),
        Fringe.Y>Mid.Y && Fringe.Z>Mid.Z && Mid.Z>0. && Mid.X>0. && Mid.X<15.*.15);
    TestTrue(TEXT("The outer edge falls back through sea level"),Water.Point(.7,.9).Z<0.);
    Water.Wind=FVector(0.,8.,0.);
    TestTrue(TEXT("Wind carries the atomizing edge"),Water.Point(.15,.9).Y>Fringe.Y);

    TArray<FVector> P;
    TArray<FVector2D> UV;
    TArray<FLinearColor> Color;
    P.SetNumZeroed(FSpraySheet::Vertices);
    UV.SetNumZeroed(P.Num());
    Color.SetNumZeroed(P.Num());
    const auto Pass=[&](int32 FPS)
    {
        FSpraySheet Sheet;
        for (int32 I=0; I<=FPS; ++I)
        {
            Water.Time=double(I)/FPS;
            Water.Origin={15.*Water.Time,0.,0.};
            Sheet.Record(Water);
        }
        TestTrue(TEXT("A moving wet rail produces geometry"),Sheet.Write(0,1.,1.f,P,UV,Color));
        const int32 V=14*FSpraySheet::Rows+3;
        const FVector Point=P[V];
        TestTrue(TEXT("The curtain has a cross section above the wake"),
            Color[V].A>.1 && P[V+1].Y>P[V].Y && P[V].Z>P[V-1].Z);
        Water.Time+=.03;
        Water.Origin.X+=500.;
        Water.Load=0.;
        Sheet.Record(Water);
        TestFalse(TEXT("A dry arrival cannot drag the sheet across the map"),Sheet.Write(0,Water.Time,1.f,P,UV,Color));
        TestFalse(TEXT("A teleport collapses all old triangles"),
            P.ContainsByPredicate([&](FVector Sample){return !Sample.Equals(Water.Origin*100.,.001);}));
        Water.Load=.77;
        return Point;
    };
    const FVector At30=Pass(30);
    TestTrue(TEXT("Emission spacing is independent of render rate"),At30.Equals(Pass(120),.01));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingSeaPhase, "Sailing.Sea.PresentationClock",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FSailingSeaPhase::RunTest(const FString&)
{
    UWorld* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    const auto* Player=World ? World->GetFirstPlayerController() : nullptr;
    TWeakObjectPtr<ASailingYachtPawn> Boat=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestTrue(TEXT("Playable yacht"),Boat.IsValid())) return false;
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this,Boat,Time=World->GetTimeSeconds(),Phase=Boat->SeaFrame().TimeS,Frames=0]() mutable
    {
        if (!Boat.IsValid())
        {
            AddError(TEXT("The yacht disappeared while sampling the sea clock"));
            return true;
        }
        const auto Current=Boat->GetWorld()->GetTimeSeconds();
        const float Sea=Boat->SeaFrame().TimeS;
        if (Current<=Time) return false;
        TestTrue(TEXT("Wave phase is monotone"), Sea>=Phase);
        // A 30 Hz replay advances two 60 Hz simulation steps. Ignore hitches
        // outside that regime, e.g. a variable-rate interactive editor.
        if (FApp::UseFixedTimeStep() && FMath::IsNearlyEqual(double(Current-Time),1./30.,.0001))
            TestEqual(TEXT("One water advance per rendered frame"),double(Sea-Phase),1./30.,.0002);
        Time=Current;
        Phase=Sea;
        return ++Frames>=48;
    }));
    return true;
}
#endif
