#if WITH_DEV_AUTOMATION_TESTS
#include "SailingSandFlow.h"
#include "SailingArchipelago.h"
#include "SailingExplorer.h"
#include "SailingIslandCoast.h"
#include "SailingPlayerController.h"
#include "SailingPortState.h"
#include "SailingSand.h"
#include "SailingTrial.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "ProceduralMeshComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingFlowTest,"Sailing.Coast.SandFlow",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSailingFlowTest::RunTest(const FString&)
{
    using namespace Sailing;
    // A wet reservoir and a deep excavated bowl behind a high sill.
    // Sea level is fixed here to separate transport from the breaker phase.
    auto* Ground=NewObject<UProceduralMeshComponent>();
    FProcMeshSection Section;
    constexpr int32 Stride=81;
    for (int32 Y=-24;Y<=24;++Y)
    for (int32 X=-40;X<=40;++X)
    {
        const uint32 I=Section.ProcVertexBuffer.Num();
        auto& V=Section.ProcVertexBuffer.AddDefaulted_GetRef();
        const double Bed=X<=-10 ? -22. : (FMath::Square(X-11)+Y*Y<70 ? -30. : 85.);
        V.Position=FVector(X*8.,Y*8.,Bed);
        V.UV3.X=X<=-10 ? 0. : Bed-85.;
        Section.SectionLocalBox+=V.Position;
        if (X<40 && Y<24) Section.ProcIndexBuffer.Append({I,I+Stride,I+1,I+1,I+Stride,I+Stride+1});
    }
    Ground->SetProcMeshSection(0,Section);
    Sand::FBeachFlow Flow;
    const FVector2D Bottom(.88,0.);
    const auto Advance=[&](int32 Frames)
    {
        for (int32 I=0;I<Frames;++I) Flow.Advance(1.f/30.f,{0,0},Bottom);
    };
    const auto Level=[&](){return Flow.Height(Bottom,0.);};
    Flow.Track(*Ground,nullptr);
    Advance(60);
    TestTrue(TEXT("Isolated cut below datum stays dry"),Level()<-.30);
    auto& V=Ground->GetProcMeshSection(0)->ProcVertexBuffer;
    const auto Sill=[&](bool bOpen)
    {
        for (auto& Vertex : V)
        {
            auto& P=Vertex.Position;
            if (P.X<=-80. || P.X>40. || FMath::Abs(P.Y)>16.) continue;
            P.Z=bOpen || FMath::Abs(P.X)>12. ? -16. : 85.;
            Vertex.UV3.X=P.Z-85.;
        }
        Flow.Track(*Ground,nullptr,TEXT("TestBeach"));
    };
    Sill(true);
    Advance(4);
    TestTrue(TEXT("Front enters the mouth first"),Flow.Height({-.64,0},0)>-.16 && Level()<-.30);
    // The sill is 16 cm deep and 40 cm across. Allow time to supply
    // the roughly 400 L bowl as well as the empty connecting channel.
    Advance(101);
    const double Partial=Level();
    TestTrue(TEXT("Water travels down the trench and pools"),Partial>-.30 && Partial<-.005);
    Advance(615);
    const double Filled=Level();
    TestTrue(TEXT("Filling slows toward equilibrium"),Filled>Partial && FMath::Abs(Filled)<.045);
    Sill(false);
    Advance(90);
    TestTrue(TEXT("Closing the channel retains water"),Level()>-.07);
    AddInfo(FString::Printf(TEXT("Pool at 3.5 s, 24 s, after closure: %.3f %.3f %.3f m"),Partial,Filled,Level()));
    auto* Profile=NewObject<USailingPortSave>();
    auto& Saved=Profile->Beaches.Add(TEXT("TestBeach"));
    Saved.VertexCount=V.Num();
    Flow.Save(*Profile);
    Sand::FBeachFlow Restored;
    Restored.Track(*Ground,nullptr,TEXT("TestBeach"),Saved.PoolMm);
    TestEqual(TEXT("The trapped column survives a new grid"),Restored.Height(Bottom,0.),Level(),.00051);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingTrenchTest,"SailingProbe.Trench",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSailingTrenchTest::RunTest(const FString&)
{
    using namespace Sailing;
    if (!FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile"))) return false;
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("Playable Coral Pass"),Yacht)) return false;
    TActorIterator<ASailingSea> Sea(World);
    if (!Sea) return false;
    const auto& Cay=Islands::Cays()[0];
    const FVector Pit=Meridian::At(Cay.Rim(2.4,-1.8));
    const FVector Out=(Meridian::At(Cay.Rim(2.4))-Pit).GetSafeNormal2D();
    const auto Probe=[&](FVector P)
    {
        FHitResult Hit;
        const FVector Up(0,0,400);
        World->LineTraceSingleByChannel(Hit,P+Up,P-Up,ECC_Visibility,FCollisionQueryParams(SCENE_QUERY_STAT(Trench),true));
        return Hit.ImpactPoint;
    };
    const auto Cut=[&](FVector P,double Z)
    {
        for (int32 I=0;I<32;++I)
        {
            const FVector Floor=Probe(P);
            if (Floor.Z<Z) return true;
            const FVector From=Floor+FVector(0,0,164)-Out*56.;
            if (!Sand::Dig(*World,From,Floor-From)) break;
        }
        AddError(FString::Printf(TEXT("Could not reach %.1f cm at %s"),Z,*Probe(P).ToString()));
        return false;
    };
    auto& Explorer=Yacht->Explorer();
    if (!Explorer.Away()) Yacht->ToggleExplorer();
    ON_SCOPE_EXIT { if (Explorer.Away()) Yacht->ToggleExplorer(); };
    Explorer.Arrive(*Yacht,Probe(Pit-Out*113.+FVector(Out.Y,-Out.X,0.)*72.),true);
    auto* Camera=Player->PlayerCameraManager.Get();
    const auto Look=(Pit+Out*73.-Explorer.GetComponentLocation()).Rotation();
    const auto Delta=(Look-Explorer.GetComponentRotation()).GetNormalized();
    Explorer.Look(Delta.Yaw/Explorer.LookDegreesPerCount,Delta.Pitch/Explorer.LookDegreesPerCount);
    Camera->UpdateCamera(1.f/60.f);
    FString Folder,FramesFolder;
    FParse::Value(FCommandLine::Get(),TEXT("SailingTrenchShots="),Folder);
    FParse::Value(FCommandLine::Get(),TEXT("SailingTrenchFrames="),FramesFolder);
    const auto Render=[&](const FString& Path,const FString& Name,int32 Warmup)
    {
        if (Path.IsEmpty() || !FApp::CanEverRender()) return;
        World->SendAllEndOfFrameUpdates();
        auto* Viewport=World->GetGameViewport()->Viewport;
        for (int32 I=0;I<Warmup;++I) Viewport->Draw(false);
        FScreenshotRequest::RequestScreenshot(FPaths::Combine(Path,Name),false,false);
        Viewport->Draw(false);
    };
    const auto Capture=[&](const TCHAR* Name){ Render(Folder,Name,6); };
    int32 Frame=0;
    bool bRecord=false;
    const auto Advance=[&](int32 Frames)
    {
        for (int32 I=0;I<Frames;++I)
        {
            Sea->Tick(1.f/30.f);
            if (bRecord && !FramesFolder.IsEmpty())
                Render(FramesFolder,FString::Printf(TEXT("flow-%04d.png"),Frame++),1);
        }
    };
    const auto Water=[&](){return Yacht->RenderedSurfaceHeightM(FVector2D(Pit)*.01)*100.;};
    if (!Cut(Pit,-19.)) return false;
    Advance(60);
    AddInfo(FString::Printf(TEXT("Isolated floor %.2f cm, surface %.2f cm"),Probe(Pit).Z,Water()));
    TestTrue(TEXT("A real excavated bowl is dry behind an intact berm"),Water()<Probe(Pit).Z);
    Capture(TEXT("dry.png"));
    const double Length=FVector::Dist2D(Pit,Meridian::At(Cay.Rim(2.4,.55)));
    for (double D=23.;D<Length;D+=23.)
        if (!Cut(Pit+Out*D,-13.)) return false;
    bRecord=true;
    Advance(3);
    const double Start=Water(), Bed=Probe(Pit).Z;
    TestTrue(TEXT("Opening the trench does not flood the whole cut at once"),Start<Bed);
    Advance(13);
    Capture(TEXT("inlet.png"));
    Advance(22);
    const double Mid=Water();
    Capture(TEXT("front.png"));
    Advance(120);
    Capture(TEXT("pool.png"));
    AddInfo(FString::Printf(TEXT("Bed %.2f cm, water at 0.1 / 1.27 / 5.27 s: %.2f, %.2f, %.2f cm"),Bed,Start,Mid,Water()));
    TestTrue(TEXT("Connected pool fills from the ocean"),Water()>Bed+6. && Water()>Mid);
    return true;
}
#endif
