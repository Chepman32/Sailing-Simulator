#if WITH_DEV_AUTOMATION_TESTS
#include "SailingArchipelago.h"
#include "SailingExplorer.h"
#include "SailingMegaIsland.h"
#include "SailingPlayerController.h"
#include "SailingSandSpray.h"
#include "SailingTrial.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Misc/AutomationTest.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "ProceduralMeshComponent.h"

// Run in a fresh volatile world. To test a real restart, run twice with the
// same -SailingSandTestProfile=<new GUID> and add -SailingSandReadback on run 2.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingSandPersistenceTest,"SailingProbe.SandPersistence",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FSailingSandPersistenceTest::RunTest(const FString&)
{
    const TCHAR* Args=FCommandLine::Get();
    if (!TestTrue(TEXT("Isolate sand tests from player saves"),FParse::Param(Args,TEXT("SailingMeridianVolatile"))))
        return false;
    const bool bRead=FParse::Param(Args,TEXT("SailingSandReadback"));
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    auto* Islands=Yacht ? Yacht->Meridian() : nullptr;
    if (!TestNotNull(TEXT("Playable Coral Pass"),Islands)) return false;
    const auto Probe=[&](FVector Point,ECollisionChannel Channel=ECC_Visibility)
    {
        FHitResult Hit;
        const FVector Up(0,0,500);
        World->LineTraceSingleByChannel(Hit,Point+Up,Point-Up,Channel,
            FCollisionQueryParams(SCENE_QUERY_STAT(BeachRestart),true));
        return Hit;
    };
    const auto& Cay=Sailing::Islands::Cays()[0];
    const FVector Beach=Sailing::Meridian::At(Cay.Rim(.2,-7.));
    const FVector Placed(57500.,17800.,0.);
    const double Sea=100.*Sailing::SeaHeight(FVector2D(Beach)*.01,Yacht->SeaFrame(),true);
    auto& Explorer=Yacht->Explorer();
    ON_SCOPE_EXIT { if (Explorer.Away()) Yacht->ToggleExplorer(); };
    const auto Capture=[&](const TCHAR* Name)
    {
        FString Folder;
        if (!FApp::CanEverRender() || !FParse::Value(Args,TEXT("SailingSandShots="),Folder)) return;
        if (!Explorer.Away()) Yacht->ToggleExplorer();
        const FVector Camera=Beach+FVector(-205.,-35.,0.);
        Explorer.Arrive(*Yacht,Probe(Camera).ImpactPoint,true);
        const auto Look=(Beach+FVector(0,0,32)-Explorer.GetComponentLocation()).Rotation();
        const auto Delta=(Look-Explorer.GetComponentRotation()).GetNormalized();
        Explorer.Look(Delta.Yaw/Explorer.LookDegreesPerCount,Delta.Pitch/Explorer.LookDegreesPerCount);
        Player->PlayerCameraManager->UpdateCamera(1.f/60.f);
        World->SendAllEndOfFrameUpdates();
        auto* Viewport=World->GetGameViewport()->Viewport;
        for (int32 I=0; I<8; ++I) Viewport->Draw(false);
        FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder,Name),false,false);
        Viewport->Draw(false);
    };
    const auto Dig=[&](FVector Point,int32 Count)
    {
        for (int32 I=0; I<Count; ++I)
        {
            const auto Ground=Probe(Point);
            USailingSandSpray* Motion=nullptr;
            if (!Ground.bBlockingHit || !Islands->DigSand(Ground.ImpactPoint+FVector(0.,0.,164.),-FVector::UpVector,
                I==Count-1 ? &Motion : nullptr))
            {
                AddError(FString::Printf(TEXT("Missed stroke %d at %s on %s"),I+1,*Ground.ImpactPoint.ToString(),
                    *GetNameSafe(Ground.GetComponent())));
                return false;
            }
            if (Motion)
            {
                const double Start=FPlatformTime::Seconds();
                int32 Frames=1;
                while (Motion->Advance(1./60.)) ++Frames;
                AddInfo(FString::Printf(TEXT("Animated stroke: %d steps, %.2f ms/step (game thread)"),
                    Frames,(FPlatformTime::Seconds()-Start)*1000./Frames));
            }
        }
        return true;
    };
    if (!bRead)
    {
        const double Start=Probe(Beach).ImpactPoint.Z;
        AddInfo(FString::Printf(TEXT("Starting shore %.3f cm above datum, sea %.3f cm"),Start,Sea));
        TestTrue(TEXT("Start on dry ground more than 90 cm above sea level"),Start>90. && Start>Sea);
        Capture(TEXT("undisturbed.png"));
        if (!Dig(Placed,6) || !Dig(Beach,12)) return false;
        TestTrue(TEXT("Shallow excavation stays above water"),Probe(Beach).ImpactPoint.Z>Sea);
        Capture(TEXT("dry.png"));
        if (!Dig(Beach,68)) return false;
        TestTrue(TEXT("No 90 cm bedrock limit"),Start-Probe(Beach).ImpactPoint.Z>90.);
    }

    for (const FVector& Point : {Beach,Placed})
    {
        const auto Hit=Probe(Point);
        auto* Mesh=Cast<UProceduralMeshComponent>(Hit.GetComponent());
        if (!TestNotNull(TEXT("Editable ground survives startup"),Mesh)) return false;
        const auto* Section=Mesh->GetProcMeshSection(0);
        if (!TestNotNull(TEXT("An editable section exists"),Section)) return false;
        double Cut=0.,Heap=0.;
        FVector Crest=FVector::ZeroVector;
        for (const auto& Vertex : Section->ProcVertexBuffer)
        {
            Cut=FMath::Max(Cut,-Vertex.UV3.X);
            if (Vertex.UV3.X>Heap)
            {
                Heap=Vertex.UV3.X;
                Crest=Mesh->GetComponentTransform().TransformPosition(Vertex.Position);
            }
        }
        AddInfo(FString::Printf(TEXT("%s floor %.5f cm, cut %.5f cm, heap %.5f cm, vertices %d"),
            Point==Beach ? TEXT("Skipper") : TEXT("Long"),Hit.ImpactPoint.Z,Cut,Heap,Section->ProcVertexBuffer.Num()));
        if (!TestTrue(TEXT("Both the hollow and displaced sand remain"),Cut>10. && Heap>6.)) return false;
        TestEqual(TEXT("Walking surface at the bottom"),Probe(Point,ECC_Pawn).ImpactPoint.Z,Hit.ImpactPoint.Z,.1);
        TestEqual(TEXT("Walking surface at the crest"),Probe(Crest,ECC_Pawn).ImpactPoint.Z,Crest.Z,.15);
    }
    const double Bottom=Probe(Beach).ImpactPoint.Z;
    AddInfo(FString::Printf(TEXT("Floor below sea datum %.2f cm"),Sea-Bottom));
    TestTrue(TEXT("Deep hollow is below the ocean"),Bottom<Sea-5.);
    TestTrue(TEXT("Intact banks exclude water below datum"),
        100.*Yacht->SurfaceHeightM(FVector2D(Beach)*.01)<Bottom);
    Capture(bRead ? TEXT("reopened.png") : TEXT("isolated.png"));
    if (bRead)
    {
        const bool bDeep=FParse::Param(Args,TEXT("SailingSandDeep"));
        if (!Dig(Beach,bDeep ? 220 : 4)) return false;
        TestTrue(TEXT("The reopened pit can still deepen"),Probe(Beach).ImpactPoint.Z<Bottom);
        if (bDeep)
        {
            const double Depth=Sea-Probe(Beach,ECC_Pawn).ImpactPoint.Z;
            AddInfo(FString::Printf(TEXT("Depth below datum after 300 strokes %.2f cm"),Depth));
            TestTrue(TEXT("The hollow can extend below wading depth"),Depth>70.);
            Capture(TEXT("deep.png"));
        }
    }
    return true;
}
#endif
