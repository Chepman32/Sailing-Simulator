#if WITH_DEV_AUTOMATION_TESTS

#include "SailingToolBelt.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "SailingArchipelago.h"
#include "SailingExplorer.h"
#include "SailingIslandCoast.h"
#include "SailingPlayerController.h"
#include "SailingSandSpray.h"
#include "SailingSignal.h"
#include "SailingTrial.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingToolBeltTest, "SailingProbe.Tools",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FSailingToolBeltTest::RunTest(const FString&)
{
    if (!TestTrue(TEXT("Isolate sand and inventory changes with -SailingMeridianVolatile"),
        FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))) return false;
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("Playable Coral Pass"),Yacht)) return false;
    auto& Explorer=Yacht->Explorer();
    if (!TestFalse(TEXT("Start at the helm"),Explorer.Away())) return false;
    const auto Key=[&](FKey K,EInputEvent Event=IE_Pressed,float Value=1.f)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(K,Event,Event==IE_Released ? 0.f : Value));
    };
    const auto Tap=[&](FKey K){Key(K); Key(K,IE_Released);};
    const auto Select=[&](FKey Slot){Key(EKeys::U); Tap(Slot); Key(EKeys::U,IE_Released);};
    const auto Camera=[&]()
    {
        FMinimalViewInfo View;
        Yacht->CalcCamera(0.f,View);
        return View;
    };
    FString StillFolder,MotionFolder;
    FParse::Value(FCommandLine::Get(),TEXT("SailingToolShots="),StillFolder);
    FParse::Value(FCommandLine::Get(),TEXT("SailingDigFrames="),MotionFolder);
    int32 Frame=0;
    bool bRecord=false;
    const auto Render=[&](const FString& Folder,const FString& Name,int32 Warmup)
    {
        if (Folder.IsEmpty()) return;
        Player->PlayerCameraManager->UpdateCamera(1.f/60.f);
        World->SendAllEndOfFrameUpdates();
        auto* Viewport=World->GetGameViewport()->Viewport;
        for (int32 I=0; I<Warmup; ++I) Viewport->Draw(false);
        FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder,Name),false,false);
        Viewport->Draw(false);
    };
    const auto Capture=[&](const TCHAR* Name){Render(StillFolder,Name,4);};
    const auto Advance=[&](int32 Frames)
    {
        for (int32 I=0; I<Frames; ++I)
        {
            Player->PostProcessInput(1.f/60.f,false);
            if (bRecord && !MotionFolder.IsEmpty() && ++Frame%2==0)
                Render(MotionFolder,FString::Printf(TEXT("stroke-%04d.png"),Frame/2),1);
        }
    };
    ON_SCOPE_EXIT
    {
        Player->FlushPressedKeys();
        if (Explorer.Away()) Yacht->ToggleExplorer();
    };
    const auto CheckZoom=[&]()
    {
        const auto Wide=Camera();
        Tap(EKeys::LeftMouseButton);
        Advance(28);
        const auto Narrow=Camera();
        const double Scale=FMath::Tan(FMath::DegreesToRadians(Wide.FOV*.5)) /
            FMath::Tan(FMath::DegreesToRadians(Narrow.FOV*.5));
        AddInfo(FString::Printf(TEXT("FOV %.3f -> %.3f degrees, linear magnification %.5f"),Wide.FOV,Narrow.FOV,Scale));
        TestEqual(TEXT("Optical magnification"),Scale,10.,.001);
        TestTrue(TEXT("No camera translation"),Wide.Location.Equals(Narrow.Location,.001));
        TestTrue(TEXT("No direction change"),Wide.Rotation.Equals(Narrow.Rotation,.001));
        if (Explorer.Away()) Capture(TEXT("optics.png"));
        Tap(EKeys::LeftMouseButton);
        for (int32 I=0; I<11; ++I) Player->PostProcessInput(1.f/30.f,false);
        TestEqual(TEXT("Restore the same lens"),Camera().FOV,Wide.FOV,.001f);
    };

    const auto Start=Camera();
    Select(EKeys::One);
    CheckZoom();
    Tap(EKeys::Escape);
    TestEqual(TEXT("Putting the binoculars away restores the outside view"),Camera().FOV,Start.FOV,.001f);

    Yacht->ToggleExplorer();
    const auto& Island=Sailing::Islands::Cays()[0];
    const auto Probe=[&](FVector Point)
    {
        FHitResult Hit;
        World->LineTraceSingleByChannel(Hit,Point+FVector(0,0,180),Point-FVector(0,0,180),
            ECC_Visibility,FCollisionQueryParams(SCENE_QUERY_STAT(ShovelInput),true));
        return Hit;
    };
    const auto Beach=Probe(Sailing::Meridian::At(Island.Rim(.2,-4.),.7));
    if (!TestTrue(TEXT("Shore underfoot"),Beach.bBlockingHit)) return false;
    Explorer.Arrive(*Yacht,Beach.ImpactPoint,true);
    const auto Aim=[&](FRotator Target)
    {
        const auto Delta=(Target-Explorer.GetComponentRotation()).GetNormalized();
        Explorer.Look(Delta.Yaw/Explorer.LookDegreesPerCount,Delta.Pitch/Explorer.LookDegreesPerCount);
    };
    const FVector Landmark=Sailing::Meridian::At(Sailing::Islands::Cays()[3].Pier(),2.);
    Aim((Landmark-Explorer.GetComponentLocation()).Rotation());
    const auto Bearing=Explorer.GetComponentRotation();
    Key(EKeys::U);
    Key(EKeys::MouseY,IE_Axis,74.f);
    TestTrue(TEXT("Up selects binoculars without turning"),Player->Tools().Hovered()==ESailingTool::Binoculars &&
        Explorer.GetComponentRotation().Equals(Bearing,.001));
    Capture(TEXT("wheel.png"));
    Key(EKeys::U,IE_Released);
    Capture(TEXT("binoculars.png"));
    CheckZoom();
    Key(EKeys::U);
    Tap(EKeys::Three);
    Tap(EKeys::Escape);
    Key(EKeys::U,IE_Released);
    TestTrue(TEXT("Cancel preserves binoculars"),Player->Tools().Equipped==ESailingTool::Binoculars);
    Tap(EKeys::U);
    TestTrue(TEXT("Centre stows equipment"),Player->Tools().Equipped==ESailingTool::None);

    Select(EKeys::Right);
    Aim(FRotator(20.,Bearing.Yaw,0.));
    Player->PlayerCameraManager->UpdateCamera(1.f/60.f);
    Capture(TEXT("launcher.png"));
    Tap(EKeys::RightMouseButton);
    TActorIterator<ASailingSignal> Signal(World);
    TestTrue(TEXT("Handheld green signal stays in first person and starts at the player"),
        Signal && Signal->IsGreen() && FVector::Dist(Signal->GetActorLocation(),Explorer.GetComponentLocation())<90. &&
        Player->GetViewTarget()==Yacht && !Player->CurrentSignal());
    if (Signal) Signal->Destroy();

    Select(EKeys::Left);
    Aim(FRotator(-61.,12.,0.));
    bRecord=true;
    Advance(9);
    TestTrue(TEXT("The shovel enters over several frames"),Player->Tools().ShovelDraw>0.f && Player->Tools().ShovelDraw<1.f);
    Capture(TEXT("draw.png"));
    Advance(21);
    TestEqual(TEXT("Grip settles before the first stroke"),Player->Tools().ShovelDraw,1.f);
    const auto Eye=Explorer.GetComponentLocation();
    const auto Floor=[&]()
    {
        FHitResult Hit;
        World->LineTraceSingleByChannel(Hit,Eye,Eye+Explorer.GetForwardVector()*285.,ECC_Visibility,
            FCollisionQueryParams(SCENE_QUERY_STAT(BladeContact),true));
        return Hit.ImpactPoint.Z;
    };
    const double Z=Floor();
    Capture(TEXT("shovel.png"));
    Key(EKeys::LeftMouseButton);
    Advance(12);
    TestEqual(TEXT("No excavation during windup"),Floor(),Z,.01);
    Advance(8);
    Capture(TEXT("stroke.png"));
    TestTrue(TEXT("Blade makes contact before the cut develops"),Floor()>Z-1. && Player->Tools().Scoop.Load>0.);
    Advance(5);
    const double Partial=Floor();
    Capture(TEXT("cut.png"));
    Advance(6);
    Capture(TEXT("lift.png"));
    TestTrue(TEXT("Blade carries a visible load"),Player->Tools().Scoop.OnBlade(Player->Tools().Stroke)>.3);
    const double Once=Floor();
    TestTrue(TEXT("One contact progressively excavates the aim point"),Partial<Z-.4 && Once<Partial-1. && Once<Z-4.);
    Advance(4);
    Capture(TEXT("release.png"));
    Advance(5);
    Capture(TEXT("toss.png"));
    const auto* Spray=Beach.GetActor()->FindComponentByClass<USailingSandSpray>();
    TestTrue(TEXT("Sand in flight during recovery"),Spray && Spray->GetVisibleFlag());
    Advance(12);
    Capture(TEXT("landing.png"));
    Advance(104);
    Key(EKeys::LeftMouseButton,IE_Released);
    Advance(70);
    bRecord=false;
    TestTrue(TEXT("Holding repeats, releasing stops"),Floor()<Once-3. && Player->Tools().Stroke==0.f);
    TestTrue(TEXT("Last grains settle after release"),Spray && !Spray->GetVisibleFlag());
    Capture(TEXT("dig.png"));
    Tap(EKeys::Escape);
    Capture(TEXT("sand.png"));
    const double OriginalZ=Explorer.ShoreFooting().Z;
    double Deepest=OriginalZ;
    for (int32 I=0; I<46; ++I)
    {
        Explorer.SetMovement({1.,0.},false,false,false);
        Explorer.Advance(*Yacht,1.f/60.f);
        Deepest=FMath::Min(Deepest,Explorer.ShoreFooting().Z);
    }
    Explorer.ClearInput();
    TestTrue(TEXT("The player walks into the excavation and back out"),
        Deepest<OriginalZ-10. && Explorer.ShoreFooting().Z>Deepest+8.);
    // Drop the tool during the lift and turn away. The accepted stroke
    // belongs to the terrain even though the view model is now gone.
    Explorer.Arrive(*Yacht,Beach.ImpactPoint,true);
    Aim(FRotator(-61.,-100.,0.));
    Select(EKeys::Three);
    FHitResult Target;
    if (World->LineTraceSingleByChannel(Target,Eye,Eye+Explorer.GetForwardVector()*285.,ECC_Visibility,
        FCollisionQueryParams(SCENE_QUERY_STAT(InterruptedStroke),true)))
    {
        const auto Point=Target.ImpactPoint;
        Tap(EKeys::LeftMouseButton);
        Advance(22);
        TestTrue(TEXT("Short tap reached sand"),Player->Tools().Scoop.Load>0.);
        Tap(EKeys::Escape);
        Aim(FRotator(-45.,72.,0.));
        for (int32 I=0; I<136; ++I) Player->PostProcessInput(1.f/120.f,false);
        TestTrue(TEXT("Stowing finishes at the original aim"),Probe(Point).ImpactPoint.Z<Point.Z-4.);
        TestTrue(TEXT("Stowed spray is retired"),Spray && !Spray->GetVisibleFlag());
    }
    else AddError(TEXT("Missing shore at the interrupted stroke"));
    Select(EKeys::One);
    Tap(EKeys::LeftMouseButton);
    Advance(25);
    Tap(EKeys::Tab);
    TestTrue(TEXT("Inventory puts tools away without leaving a zoomed lens"),
        Player->GetPanel()==ESailingPanel::Gear && Player->Tools().Equipped==ESailingTool::None &&
        Player->Tools().Magnification()==1.f);
    Tap(EKeys::Tab);
    Key(EKeys::U);
    Player->FlushPressedKeys();
    TestTrue(TEXT("Losing focus cannot equip a tool"),!Player->Tools().bOpen && Player->Tools().Equipped==ESailingTool::None);
    return true;
}
#endif
