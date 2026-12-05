#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "Camera/CameraTypes.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "SailingExplorer.h"
#include "SailingHarbourFX.h"
#include "SailingJetSki.h"
#include "SailingMegaIsland.h"
#include "PhysicsEngine/BodySetup.h"
#include "ProceduralMeshComponent.h"
#include "Misc/ScopeExit.h"
#include "SailingPlayerController.h"
#include "SailingPortState.h"
#include "SailingShoreGuard.h"
#include "SailingTrial.h"
#include "SailingWallet.h"
#include "SailingWeather.h"

using namespace Sailing::Meridian;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianVoyageSafety,"Sailing.Meridian.VoyageSafety",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianVoyageSafety::RunTest(const FString&)
{
    UWorld* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Boat=World ? Cast<ASailingYachtPawn>(UGameplayStatics::GetPlayerPawn(World,0)) : nullptr;
    if (!TestNotNull(TEXT("The regular Coral Pass yacht is running"),Boat) ||
        !TestNotNull(TEXT("Navigation obstacles were surveyed"),Boat->ShoreGeometry())) return false;
    const auto& Shore=*Boat->ShoreGeometry();
    const FVector2D Buoy=OriginM+ChannelBuoy(0,1.);
    TestFalse(TEXT("Travel cannot cross a port marker"),Shore.CorridorClear(Buoy-FVector2D(0.,7.),Buoy+FVector2D(0.,7.),0.));
    const auto Contact=Shore.AtHull(Buoy+FVector2D(-2.,2.63),FVector2D(1.,0.));
    TestTrue(TEXT("A buoy against the middle of the hull registers between the old survey stations"),Contact.ClearanceM<0.);

    const bool bOpenedDeck=!Boat->Explorer().Away();
    if (bOpenedDeck) Boat->ToggleExplorer();
    ON_SCOPE_EXIT { if (bOpenedDeck) Boat->ToggleExplorer(); };
    auto* Swimmer=NewObject<USailingExplorer>(Boat,TEXT("SafetyCheckExplorer"));
    Swimmer->RegisterComponent();
    ON_SCOPE_EXIT { Swimmer->DestroyComponent(); };
    Swimmer->Injure(.35f);
    Swimmer->Advance(*Boat,2.f);
    TestEqual(TEXT("Damage leaves a window before regeneration"),Swimmer->HealthFraction(),.65f,.001f);
    Swimmer->Advance(*Boat,.21f);
    const float Before=Swimmer->HealthFraction();
    Swimmer->Advance(*Boat,1.f);
    TestEqual(TEXT("Health recovers by three percentage points in one second"),Swimmer->HealthFraction(),Before+.03f,.001f);
    Swimmer->BoardAtHelm(*Boat);
    Swimmer->Injure(1.f);
    for (int32 I=0; I<144; ++I) Swimmer->Advance(*Boat,1.f/60.);
    TestTrue(TEXT("The blackout transitions into waking up aboard"),Swimmer->Incapacitated() &&
        FVector::Dist2D(Swimmer->GetComponentLocation(),Boat->GetActorLocation())<630.);
    for (int32 I=0; I<90 && Swimmer->Incapacitated(); ++I) Swimmer->Advance(*Boat,1.f/60.);
    TestTrue(TEXT("The skipper is on deck and can move after recovery"),Swimmer->Mode()==ESkipperMode::Deck &&
        !Swimmer->Incapacitated() && Swimmer->HealthFraction()>.3f);
    const FVector2D Water=OriginM+FVector2D(-255.,-481.);
    Swimmer->Arrive(*Boat,FVector(Water*100.,100.*Boat->RenderedSurfaceHeightM(Water)-110.),false);
    Swimmer->SetMovement(FVector2D(1.,0.),false,true,false);
    for (int32 I=0; I<180; ++I) Swimmer->Advance(*Boat,1.f/60.f);
    TestTrue(TEXT("Active swimming emits timed strokes"),Swimmer->SwimStrokeSequence()>=2);
    const FVector Eye=Swimmer->GetComponentLocation();
    const double EyeAboveWaves=Eye.Z-100.*Boat->RenderedSurfaceHeightM(FVector2D(Eye)*.01);
    TestTrue(TEXT("Surfacing puts a moving swimmer's eyes within 35 cm of the waves"),
        Swimmer->Mode()==ESkipperMode::Swim && EyeAboveWaves>=-5. && EyeAboveWaves<35. && Swimmer->SwimSpeedCmS()>55.);
    Swimmer->SetMovement(FVector2D::ZeroVector,false,false,false);
    const uint32 LastStroke=Swimmer->SwimStrokeSequence();
    for (int32 I=0; I<60; ++I) Swimmer->Advance(*Boat,1.f/60.f);
    TestEqual(TEXT("Wave bob without input emits no strokes"),Swimmer->SwimStrokeSequence(),LastStroke);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianTrafficTest,"Sailing.Meridian.TrafficPedestrian",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)
bool FMeridianTrafficTest::RunTest(const FString&)
{
    UWorld* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Boat=World ? Cast<ASailingYachtPawn>(UGameplayStatics::GetPlayerPawn(World,0)) : nullptr;
    if (!Boat || !Boat->Meridian()) { AddError(TEXT("Traffic test needs Coral Pass")); return false; }
    auto& City=*Boat->Meridian();
    auto& Explorer=Boat->Explorer();
    const FVector A(40.,140.,120.), B(180.,140.,120.);
    const FVector Lane[]={A,B};
    const int32 Path=City.Paths.Num();
    City.Paths.AddDefaulted_GetRef().Build({TEXT("Traffic test"),Lane,UE_ARRAY_COUNT(Lane),6.2,false,false},0.);
    auto* Mesh=City.MovingMesh(TEXT("Taxi"),NAME_None,false);
    if (!TestNotNull(TEXT("The traffic test taxi has its normal mesh"),Mesh))
    {
        City.Paths.Pop();
        return false;
    }
    ON_SCOPE_EXIT { Mesh->DestroyComponent(); City.Paths.Pop(); Explorer.BoardAtHelm(*Boat); };
    const TGuardValue<FVector2D> Focus(City.LastWorldFocus,FVector2D(A));
    const TGuardValue<double> LifeUpdate(City.NextLifeUpdate,DBL_MAX);
    const TGuardValue<TArray<ASailingMegaIsland::FCar>> Cars(City.Cars,{});
    auto& Car=City.Cars.Add_GetRef({Mesh,Path,0.,9.,{4.73,1.84,1.49}});
    const double Nose=Car.Size.X*.5+.32;
    const auto Place=[&](double Clearance,double Side=0.)
    {
        Explorer.Arrive(*Boat,At(A+FVector(Car.Distance+Nose+Clearance,Side,.20)),true);
    };
    Explorer.SetFrozen(false);
    for (int32 I=0;I<250 && Explorer.Incapacitated();++I) Explorer.Advance(*Boat,.02f);
    const float Health=Explorer.HealthFraction();
    Place(21.);
    City.AdvanceLife(*Boat,.02f);
    TestFalse(TEXT("A pedestrian outside 20 m does not trigger braking"),Car.bPlayerEncounter);
    Place(19.9);
    City.AdvanceLife(*Boat,.02f);
    TestTrue(FString::Printf(TEXT("The taxi yields at 20 m (mode %d, HP %.2f, travelled %.2f m)"),
        int32(Explorer.Mode()),Explorer.HealthFraction(),Car.Distance),Car.bPlayerEncounter && Car.bYieldToPlayer);
    const double BrakeStarted=Car.Speed;
    for (int32 I=0;I<350;++I) City.AdvanceLife(*Boat,.02f);
    TestTrue(TEXT("The taxi slows to a standstill before the pedestrian"),BrakeStarted>4. && Car.Speed<.2 &&
        FMath::IsNearlyEqual((Explorer.ShoreFooting()-At(A)).X*.01-Car.Distance-Nose,1.,.15));
    TestEqual(TEXT("Yielding does not injure the pedestrian"),Explorer.HealthFraction(),Health);
    Place(1.,4.);
    for (int32 I=0;I<50;++I) City.AdvanceLife(*Boat,.02f);
    TestTrue(TEXT("Traffic resumes once the pedestrian clears the lane"),Car.Speed>3.);
    Place(10.);
    City.AdvanceLife(*Boat,.02f);
    TestTrue(TEXT("A sudden entry at 10 m is too late to yield"),Car.bPlayerEncounter && !Car.bYieldToPlayer);
    for (int32 I=0;I<120 && !Explorer.Incapacitated();++I) City.AdvanceLife(*Boat,.02f);
    TestTrue(TEXT("Bumper contact knocks the pedestrian down and deals damage"),Explorer.Incapacitated() &&
        Explorer.HealthFraction()<Health && Explorer.HealthFraction()>0.f);
    for (int32 I=0;I<195;++I) Explorer.Advance(*Boat,.02f);
    TestTrue(TEXT("The pedestrian survives a single hit and stands up ashore"),Explorer.Mode()==ESkipperMode::Shore &&
        !Explorer.Incapacitated());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianPierArrival,"Sailing.Meridian.PierArrival",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianPierArrival::RunTest(const FString&)
{
    UWorld* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* PC=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Boat=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!Boat || !Boat->Meridian()) { AddError(TEXT("Pier arrival needs Coral Pass")); return false; }
    auto& City=*Boat->Meridian();
    auto& Explorer=Boat->Explorer();
    if (!Explorer.Away()) Boat->ToggleExplorer();
    ON_SCOPE_EXIT { if (Explorer.Away()) Boat->ToggleExplorer(); };
    TInlineComponentArray<UProceduralMeshComponent*> Rails(&City);
    Rails.RemoveAll([](auto* Mesh){
        return !Mesh->ComponentHasTag(TEXT("PierLadder")) || LocalXY(Mesh->GetComponentLocation()).Y<-650.;
    });
    if (!TestEqual(TEXT("Ladders serve all eight concrete quay berths and the cargo quay"),Rails.Num(),20)) return false;
    UProceduralMeshComponent* CityLadder=nullptr;
    for (auto* Rail : Rails)
    {
        const FTransform Frame=Rail->GetComponentTransform();
        const auto AtRail=[&](FVector Local){return Frame.TransformPositionNoScale(Local);};
        const double Wall=LocalXY(Rail->GetComponentLocation()).Y;
        TestTrue(TEXT("Each ladder is fixed to a concrete quay face"),FMath::IsNearlyEqual(Wall,QuayV,.01) ||
            FMath::IsNearlyEqual(Wall,-392.,.01));
        FVector Water=AtRail({-110,0,0});
        Water.Z=100.*Boat->RenderedSurfaceHeightM(FVector2D(Water)*.01)+6.;
        Explorer.Arrive(*Boat,Water,false);
        Explorer.SetWorldRotation(Frame.Rotator());
        if (!TestTrue(*FString::Printf(TEXT("Water-side prompt at %s"),*LocalXY(Rail->GetComponentLocation()).ToString()),
            City.ExplorerPrompt(*Boat).Contains(TEXT("ladder")))) return false;
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::E,IE_Pressed,1.f));
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::E,IE_Released,0.f));
        if (!TestTrue(*FString::Printf(TEXT("E takes hold of the rails at %s"),*LocalXY(Rail->GetComponentLocation()).ToString()),
            Explorer.Mode()==ESkipperMode::PierLadder)) return false;
        auto* Hands=Cast<UProceduralMeshComponent>(Boat->FindComponentByTag(UProceduralMeshComponent::StaticClass(),TEXT("ClimbingHands")));
        if (!TestTrue(TEXT("The player sees both animated hands"),Hands && Hands->IsVisible() && Hands->GetProcMeshSection(0))) return false;
        const auto InitialVertex=Hands->GetProcMeshSection(0)->ProcVertexBuffer[0].Position;
        FVector Prev=Explorer.GetComponentLocation();double Biggest=0.,Roll=0.;
        for (int32 I=0;I<185 && Explorer.Mode()==ESkipperMode::PierLadder;++I)
        {
            Explorer.Advance(*Boat,1.f/30.f);
            Biggest=FMath::Max(Biggest,FVector::Dist(Prev,Explorer.GetComponentLocation()));
            Prev=Explorer.GetComponentLocation();
            Roll=FMath::Max(Roll,FMath::Abs(Explorer.GetComponentRotation().Roll));
        }
        if (!TestTrue(TEXT("Climb is continuous, with head sway and animated arm geometry"),Biggest<18. && Roll>.5 &&
            !InitialVertex.Equals(Hands->GetProcMeshSection(0)->ProcVertexBuffer[0].Position,1.))) return false;
        if (!TestTrue(TEXT("The landing supports the player and releases the hands"),
            Explorer.Mode()==ESkipperMode::Shore && !Hands->IsVisible() && FVector::Dist(Explorer.ShoreFooting(),AtRail({81,0,0}))<16.)) return false;
        if (FMath::Abs(LocalXY(Rail->GetComponentLocation()).X-(BerthU[6]+QuayLadderRightM))<.2) CityLadder=Rail;
    }
    if (!TestNotNull(TEXT("City-side berth"),CityLadder)) return false;
    Explorer.Arrive(*Boat,CityLadder->GetComponentTransform().TransformPositionNoScale({81,0,0}),true);
    City.Advance(*Boat,.1f);
    Explorer.Advance(*Boat,1.f/60.f);
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianPierFooting),true,Boat);
    const auto CheckDeck=[&](FVector2D P,double Height)
    {
        FHitResult Hit;
        const bool bDeck=World->LineTraceSingleByChannel(Hit,At(P,Height+.28),At(P,Height-.28),ECC_Visibility,Query);
        TestTrue(*FString::Printf(TEXT("Walkable deck at %.2f, %.2f (%.2f m)"),P.X,P.Y,Height),
            bDeck && Hit.GetActor()==&City && Hit.ImpactNormal.Z>.85 && FMath::Abs(Hit.ImpactPoint.Z*.01-Height)<.16);
    };
    for (double X : BerthU)
    {
        const double Deck=PontoonDeckM+Boat->SurfaceHeightM(OriginM+FVector2D(X,QuayV-FloatSetbackM));
        CheckDeck({X,QuayV-PontoonBerthEdgeSetbackM-.20},Deck);
        CheckDeck({X,QuayV-PontoonBerthEdgeSetbackM-4.80},Deck);
        for (double Side : {-1.,1.})
            CheckDeck({X+PontoonRampOffsetM+Side*1.15,QuayV+(1.6-FloatSetbackM)*.5},(QuayZ+Deck)*.5);
    }
    for (double X : {WestVisitorPierX,EastVisitorPierX})
        for (double Side : {-1.,1.})
            CheckDeck({X+Side*3.25,-340.},VisitorDeckM);
    // The outer edge of the beach boardwalk must carry across its sharpest bend.
    CheckDeck({167.80,-523.48},1.945);
    const double LadderX=BerthU[6]+QuayLadderRightM;
    const FVector2D Stops[]={{LadderX,QuayV+3.},{LadderX,-282.},{LadderX+4.,-282.}};
    double WalkM=0.;
    for (const FVector2D P : Stops)
    {
        const FVector Target=At(P);
        for (int32 Frame=0;Frame<300 && FVector::DistSquared2D(Explorer.ShoreFooting(),Target)>FMath::Square(37.);++Frame)
        {
            const FVector Foot=Explorer.ShoreFooting();
            Explorer.Look(FMath::FindDeltaAngleDegrees(Explorer.GetComponentRotation().Yaw,(Target-Foot).Rotation().Yaw)/.13,0.);
            Explorer.SetMovement({1.,0.},false,false,false);
            Explorer.Advance(*Boat,1.f/60.f);
            WalkM+=FVector::Dist2D(Foot,Explorer.ShoreFooting())*.01;
        }
        if (!TestTrue(*FString::Printf(TEXT("Walker reaches %s from the pier, ended at %s"),*P.ToString(),*LocalXY(Explorer.ShoreFooting()).ToString()),
            Explorer.Mode()==ESkipperMode::Shore && FVector::Dist2D(Explorer.ShoreFooting(),Target)<44.)) return false;
    }
    TestTrue(TEXT("The concrete ladder lands directly on the route to the quayside street"),WalkM<15.);
    AddInfo(FString::Printf(TEXT("Climbed %d ladders and walked %.1f m from the landing to Quayside arcade."),Rails.Num(),WalkM));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianPierMantle,"Sailing.Meridian.PierMantle",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianPierMantle::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* PC=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Boat=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("Meridian boat"),Boat ? Boat->Meridian() : nullptr)) return false;
    auto& Explorer=Boat->Explorer();
    if (!Explorer.Away()) Boat->ToggleExplorer();
    ON_SCOPE_EXIT { if (Explorer.Away()) Boat->ToggleExplorer(); };
    const auto Swim=[&](FVector2D XY,double Yaw)
    {
        Explorer.Arrive(*Boat,At(XY,Boat->RenderedSurfaceHeightM(OriginM+XY)+.15),false);
        Explorer.Look(FMath::FindDeltaAngleDegrees(Explorer.GetComponentRotation().Yaw,Yaw)/.13,
            -Explorer.GetComponentRotation().Pitch/.13);
    };
    const auto Jump=[&] {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::SpaceBar,IE_Pressed,1.f));
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::SpaceBar,IE_Released,0.f));
    };
    const FVector2D Pontoon(BerthU[6]+5.5,QuayV-PontoonOuterSetbackM);
    const FVector2D Jetty(WestVisitorPierX+VisitorPierWidthM*.5,-333.);
    for (const FVector2D Edge : {Pontoon,Jetty})
    {
        const bool bFloat=Edge==Pontoon;
        const FVector2D Inland=bFloat ? FVector2D(0.,1.) : FVector2D(-1.,0.);
        Swim(Edge-Inland*.89,bFloat ? 90. : 180.);
        Jump();
        if (!TestTrue(TEXT("Space takes hold of a wooden lip without a ladder"),Explorer.Mode()==ESkipperMode::PierMantle))
            return false;
        auto* Hands=Cast<UProceduralMeshComponent>(Boat->FindComponentByTag(UProceduralMeshComponent::StaticClass(),TEXT("ClimbingHands")));
        if (!TestTrue(TEXT("Visible hands reach the wood in their cooked finish"),Hands && Hands->IsVisible() &&
            Hands->GetProcMeshSection(0) && Hands->GetMaterial(0) && Hands->GetMaterial(0)->GetFName()==TEXT("M_ClimbHands")))
            return false;
        const auto Initial=Hands->GetProcMeshSection(0)->ProcVertexBuffer[0].Position;
        const double InitialPitch=Explorer.GetComponentRotation().Pitch;
        double Roll=0.,Tilt=0.,Biggest=0.;
        FVector Previous=Explorer.GetComponentLocation();
        for (int32 Frame=0; Frame<90 && Explorer.Mode()==ESkipperMode::PierMantle; ++Frame)
        {
            Explorer.Advance(*Boat,1.f/60.f);
            Roll=FMath::Max(Roll,FMath::Abs(Explorer.GetComponentRotation().Roll));
            Tilt=FMath::Max(Tilt,FMath::Abs(Explorer.GetComponentRotation().Pitch-InitialPitch));
            Biggest=FMath::Max(Biggest,FVector::Dist(Previous,Explorer.GetComponentLocation()));
            Previous=Explorer.GetComponentLocation();
        }
        TestTrue(TEXT("The mantle changes the arm pose and pitches and rolls the eye continuously"),
            !Initial.Equals(Hands->GetProcMeshSection(0)->ProcVertexBuffer[0].Position,1.) && Roll>2. && Tilt>20. && Biggest<16.);
        if (!TestTrue(TEXT("The skipper finishes standing on the actual wood and releases the grip"),
            Explorer.Mode()==ESkipperMode::Shore && !Hands->IsVisible() &&
            FVector2D::DistSquared(LocalXY(Explorer.ShoreFooting()),Edge+Inland*.73)<.035)) return false;
    }

    Swim(Jetty+FVector2D(.89,0.),180.);
    Jump();
    if (!TestTrue(TEXT("The visitor pier can be grabbed again"),Explorer.Mode()==ESkipperMode::PierMantle)) return false;
    auto* Obstacle=World->SpawnActor<AActor>();
    ON_SCOPE_EXIT { Obstacle->Destroy(); };
    auto* Box=NewObject<UBoxComponent>(Obstacle);
    Obstacle->SetRootComponent(Box);
    Box->InitBoxExtent({28.,42.,72.});
    Box->SetCollisionProfileName(TEXT("BlockAllDynamic"));
    Box->RegisterComponent();
    Obstacle->SetActorLocation(At(Jetty-FVector2D(.73,0.),VisitorDeckM+.75));
    for (int32 Frame=0; Frame<164 && Explorer.Mode()==ESkipperMode::PierMantle; ++Frame) Explorer.Advance(*Boat,1.f/60.f);
    TestTrue(TEXT("An occupied landing sends the player back into the water on the same side"),
        Explorer.Mode()==ESkipperMode::Swim && LocalXY(Explorer.GetComponentLocation()).X>Jetty.X+.4);

    Swim({BerthU[6]+QuayLadderRightM,QuayV-.94},90.);
    Jump();
    TestTrue(TEXT("The high concrete face is climbed by its ladder"),Explorer.Mode()==ESkipperMode::Swim);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianSkylineTest,"Sailing.Meridian.Skyline",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMeridianSkylineTest::RunTest(const FString&)
{
    TSet<FName> Placed;
    for (const auto& Lot : Buildings)
    {
        const FStringView Id(Lot.Id);
        if (!Id.StartsWith(TEXT("tower-")) && !Id.StartsWith(TEXT("bay-"))) continue;
        if (!TestNotNull(Lot.Id,Lot.SkylineMesh)) continue;
        const FName Name(Lot.SkylineMesh);
        TestFalse(TEXT("Each skyline shell occupies exactly one lot"),Placed.Contains(Name));
        Placed.Add(Name);
        const FString Path=FString::Printf(TEXT("/Game/MegaIsland/Meshes/SM_%s"),Lot.SkylineMesh);
        auto* Mesh=LoadObject<UStaticMesh>(nullptr,*Path);
        if (!TestNotNull(Path,Mesh)) continue;
        TestTrue(TEXT("The mesh retains intact geometry on raster and ray-tracing fallbacks"),
            Mesh->GetNaniteSettings().bEnabled && Mesh->GetNaniteSettings().FallbackPercentTriangles==1.f);
        TestTrue(TEXT("The authored facade is solid"),Mesh->GetBodySetup() &&
            Mesh->GetBodySetup()->CollisionTraceFlag==CTF_UseComplexAsSimple);
        double Height=Mesh->GetBoundingBox().GetSize().Z*.01;
        TestTrue(TEXT("The shell matches its building height"),FMath::Abs(Height-(Lot.Height-(Name==TEXT("Sky_Needle") ? 6.05 : 0.)))<.2);
        for (const auto& Slot : Mesh->GetStaticMaterials())
            TestTrue(TEXT("Every visible architectural slot has a skyline finish"),Slot.MaterialInterface &&
                Slot.MaterialInterface->GetName().StartsWith(TEXT("M_sky_")));
    }
    TestEqual(TEXT("Sixteen imported towers and sixteen waterfront designs each occupy one lot"),Placed.Num(),32);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianSurveyTest,"Sailing.Meridian.Survey",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMeridianSurveyTest::RunTest(const FString&)
{
    TestEqual(TEXT("The coast field has its complete set of quantized samples"),CoastTexels().Num(),FieldWidth*FieldWidth);
    const auto Gate=SampleCoast(OriginM+FVector2D(-258,-520));
    TestTrue(TEXT("The entrance preserves nine metres of clearance over its sediment relief"),
        FMath::IsWithinInclusive(Gate.GroundM,-9.75,-8.97));
    TestTrue(TEXT("The entrance transmits an intermediate wave amplitude"),Gate.Transmission>.45 && Gate.Transmission<.65);
    double MinDepth=100;
    for (int32 X=-40; X<=40; X+=4)
        for (int32 Y=-40; Y<=40; Y+=4)
        {
            if (X*X+Y*Y>1600) continue;
            MinDepth=FMath::Min(MinDepth,-SampleCoast(OriginM+FVector2D(-232+X,-370+Y)).GroundM);
        }
    TestTrue(TEXT("The 80 m turn circle remains deep"),MinDepth>5.9);
    TestTrue(TEXT("Cargo ships have a separate deep approach"),SampleCoast(OriginM+FVector2D(15,-410)).GroundM<=-13.4);
    for (const FVector2D Cut : {FVector2D(410.,385.),FVector2D(-313.,370.)})
    {
        double Steepest=0.;
        for (int32 Y=-29; Y<=29; Y+=2)
        {
            const FVector2D P=OriginM+Cut+FVector2D(0.,Y);
            const double Rise=SampleCoast(P+FVector2D(0.,2.)).GroundM-SampleCoast(P).GroundM;
            Steepest=FMath::Max(Steepest,FMath::Abs(Rise)/2.);
        }
        TestTrue(TEXT("The ring road meets both high ridges on graded slopes"),Steepest<1.8);
    }
    for (int32 I=0; I<UE_ARRAY_COUNT(BerthU); ++I)
    {
        const FVector2D P=BerthCenter(I);
        const auto Berthed=SampleCoast(P);
        TestTrue(TEXT("A berth has at least 4.5 m depth with shallow sediment relief"),
            FMath::IsWithinInclusive(Berthed.GroundM,-5.35,-4.5));
        TestTrue(TEXT("A berth is sheltered from the main wave field"),Berthed.Transmission>=.12 && Berthed.Transmission<=.23);
        TestTrue(TEXT("Either longways heading can moor"),CanMoor(P,{-1,0},{.3,-.2},I) && CanMoor(P,{1,0},{.3,.2},I));
        TestFalse(TEXT("A fast or perpendicular approach cannot moor"),CanMoor(P,{0,1},{.1,0},I) || CanMoor(P,{1,0},{.9,0},I));
    }
    const FVector2D Mid=OriginM+FVector2D(-258,-473.8);
    const auto Cross=SampleCoast(Mid);
    const double E=.05;
    const auto North=SampleCoast(Mid+FVector2D(0,E));
    const auto South=SampleCoast(Mid-FVector2D(0,E));
    TestEqual(TEXT("The bilinear sample returns the local transmission slope"),Cross.TransmissionSlope.Y,
        (North.Transmission-South.Transmission)/(2*E),.0001);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianStreetSurfaceTest,"Sailing.Meridian.StreetSurfaces",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianStreetSurfaceTest::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? World->GetFirstPlayerController() : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("Meridian"),Yacht ? Yacht->Meridian() : nullptr)) return false;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianCrosswalk),true,Yacht);
    for (int32 I=0; I<UE_ARRAY_COUNT(BoulevardCrossings); ++I)
    {
        const auto Gate=StreetCrossing(I);
        const FVector2D Along(-Gate.Across.Y,Gate.Across.X);
        for (double Y : {-1.1,0.,1.1})
            for (double X=-6.45; X<=6.46; X+=1.075)
            {
                const FVector2D XY=Gate.Centre+Gate.Across*X+Along*Y;
                const double Grade=SampleCoast(OriginM+XY).GroundM;
                FHitResult Hit;
                const bool bHit=World->LineTraceSingleByChannel(Hit,At(XY,Grade+.7),At(XY,Grade-.5),ECC_Visibility,Query);
                if (!TestTrue(TEXT("Every painted crossing stripe rests on the collision surface of the asphalt"),
                    bHit && Hit.GetComponent()->ComponentHasTag(TEXT("MeridianRoadway")) && Hit.ImpactNormal.Z>.9)) return false;
            }
    }
    auto* City=Yacht->Meridian();
    for (const FVector2D Place : {FVector2D(129.,-175.5),FVector2D(353.,-274.),FVector2D(107.,-176.),FVector2D(105.,-98.)})
    {
        const double Height=SampleCoast(OriginM+Place).GroundM;
        FHitResult Hit;
        const bool bHit=World->LineTraceSingleByChannel(Hit,At(Place,Height+3.),At(Place,Height-2.),ECC_Visibility,Query);
        const auto* Surface=Cast<UMeshComponent>(Hit.GetComponent());
        AddInfo(FString::Printf(TEXT("Ground at %s, %.2f m surveyed: %s at %.2f m on %s"),*Place.ToString(),
            Height,*GetNameSafe(Hit.GetComponent()),Hit.ImpactPoint.Z*.01,*GetNameSafe(Surface ? Surface->GetMaterial(0) : nullptr)));
        TestTrue(TEXT("Lawn and pedestrian bridge approaches have solid walkable terrain"),bHit && Hit.ImpactNormal.Z>.66);
    }
    auto& Explorer=Yacht->Explorer();
    if (!Explorer.Away()) Yacht->ToggleExplorer();
    ON_SCOPE_EXIT { if (Explorer.Away()) Yacht->ToggleExplorer(); };
    const FVector2D Verge(129.,-175.5);
    const FVector Foot=At(Verge,SampleCoast(OriginM+Verge).GroundM);
    FHitResult Footing;
    if (!World->LineTraceSingleByChannel(Footing,Foot+FVector(0,0,90.),Foot-FVector(0,0,90.),ECC_Visibility,Query)) return false;
    Explorer.Arrive(*Yacht,Footing.ImpactPoint,true);
    City->Advance(*Yacht,.05f);
    TInlineComponentArray<UInstancedStaticMeshComponent*> Components(City);
    const auto* Lawn=Components.FindByPredicate([](const auto* Mesh) {
        return Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetFName()==TEXT("SM_LawnBlades");
    });
    if (!TestTrue(TEXT("The grass mesh is present in the playable island"),Lawn!=nullptr)) return false;
    AddInfo(FString::Printf(TEXT("%d lawn patches in the city"),(*Lawn)->GetInstanceCount()));
    TestTrue(TEXT("Instanced blades grow on lawn verges without obstructing walking"),
        (*Lawn)->GetInstanceCount()>600 && !(*Lawn)->IsQueryCollisionEnabled());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianTripTest,"Sailing.Meridian.Transactions",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMeridianTripTest::RunTest(const FString&)
{
    FSailingPortProgress Trip;
    TestTrue(TEXT("A blank state starts a valid port profile"),Trip.Valid());
    TestTrue(TEXT("The office can accept an offer"),Trip.Accept());
    TestFalse(TEXT("The offer cannot be taken twice"),Trip.Accept());
    TestFalse(TEXT("Travel cannot record a manual delivery"),Trip.Deliver());
    Trip.Trip=EPortTrip::Departed;
    TestTrue(TEXT("A real delivery unlocks the independent manual route"),Trip.Deliver() && Trip.Visited==1 && Trip.ManualRoutes==1);
    TestFalse(TEXT("The reward is held until return"),Trip.CanClaim());
    Trip.Trip=EPortTrip::Returned;
    TestTrue(TEXT("An arrived shipment is claimable"),Trip.CanClaim());
    Trip.Trip=EPortTrip::Claimed;
    Trip.Active=INDEX_NONE;
    TestFalse(TEXT("A claimed contract cannot pay again"),Trip.CanClaim());
    Trip.Route=0;
    TestFalse(TEXT("A route requires a licence, captain and vessel"),Trip.Valid());
    Trip.LicensedRoutes=1;
    Trip.bWorkboat=Trip.bCaptain=true;
    TestTrue(TEXT("A registered route and its payout clock serialize together"),Trip.Valid());
    auto& Line=Trip.AdditionalLines.AddDefaulted_GetRef();
    Line.Destination=0; Line.Due=360.; Trip.ExtraCrews=1;
    TestFalse(TEXT("Two crews cannot earn on the same licence"),Trip.Valid());
    Line.Destination=1; Trip.ManualRoutes|=2; Trip.LicensedRoutes|=2;
    TestTrue(TEXT("Separate licensed lines persist with their individual deadlines"),Trip.Valid() && Trip.LineRunning(1));
    Trip.bCarLanded=Trip.bCarAboard=Trip.bOffroad=true; Trip.ExpeditionTier=1;
    TestFalse(TEXT("A saved vehicle cannot be both ashore and on deck"),Trip.Valid());

    auto* Record=NewObject<USailingPortSave>();
    Record->State.LastAuctionLot=22;
    Record->State.AuctionCollection=5;
    Record->State.AuctionStamps=3;
    Record->State.AuctionHistory={0,2,0,2,2};
    TArray<uint8> Bytes;
    if (!TestTrue(TEXT("The auction ledger serializes with the port"),UGameplayStatics::SaveGameToMemory(Record,Bytes))) return false;
    auto* Reloaded=Cast<USailingPortSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
    if (!TestTrue(TEXT("The auction ledger reloads"),Reloaded && Reloaded->State.Valid())) return false;
    TestTrue(TEXT("A reload keeps both the claimed lot and its prizes and stamps"),Reloaded->State.LastAuctionLot==22 &&
        Reloaded->State.AuctionHistory==Record->State.AuctionHistory && Reloaded->State.AuctionStamps==3);
    Reloaded->State.AuctionHistory[0]=7;
    TestFalse(TEXT("Invalid auction prizes cannot enter the hold after reload"),Reloaded->State.Valid());

    auto* Wallet=NewObject<USailingWallet>(NewObject<UGameInstance>(GEngine));
    TestTrue(TEXT("Port income uses the same 64-bit wallet"),Wallet->Credit(int64(MAX_int32)+5));
    TArray<int32> Cargo;
    Wallet->Add(Sailing::Cargo::EItem::Ticket);
    Wallet->ReadSnapshot(Cargo);
    const int64 Before=Wallet->Balance();
    Cargo[1]=-1;
    TestFalse(TEXT("A corrupt snapshot is rejected atomically"),Wallet->RestoreSnapshot(100,Cargo));
    TestEqual(TEXT("A failed restore retains the balance"),Wallet->Balance(),Before);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianMooringTest,"Sailing.Meridian.MooringLoads",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMeridianMooringTest::RunTest(const FString&)
{
    const FVector2D P=BerthCenter(0);
    Sailing::FMooring Lines;
    Lines.Berth=0;
    Lines.CenterM=P;
    Lines.Advance(.8);
    Sailing::FRigidState Boat{FVector(P+FVector2D(0,-.8),.45),FVector(P,0),FQuat::Identity,FVector::ZeroVector,FVector::ZeroVector};
    Sailing::FLoads Loads;
    Lines.Apply(Boat,Loads);
    TestTrue(TEXT("An outward drift tensions both lines"),Loads.ForceN.Y>2500.);
    TestEqual(TEXT("Lines leave heave to buoyancy"),Loads.ForceN.Z,0.);
    Lines.bReleasing=true;
    Lines.Advance(.25);
    Sailing::FLoads Half;
    Lines.Apply(Boat,Half);
    TestEqual(TEXT("Casting off eases the load"),Half.ForceN.Y,Loads.ForceN.Y*.5,.0001);
    Lines.Advance(.25);
    TestFalse(TEXT("The mooring is cleared after half a second"),Lines.Active());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianPlayableTest,"Sailing.Meridian.CoralPass",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianPlayableTest::RunTest(const FString&)
{
    UWorld* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? World->GetFirstPlayerController() : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("The normal Coral Pass yacht is present"),Yacht) ||
        !TestNotNull(TEXT("It owns the live city"),Yacht->Meridian())) return false;
    const auto* Guard=Yacht->ShoreGeometry();
    if (!TestNotNull(TEXT("The coastal barriers are ready before play"),Guard)) return false;
    TestTrue(TEXT("The channel clears a yacht with maneuvering room"),
        Guard->CorridorClear(OriginM+FVector2D(-258,-575),OriginM+FVector2D(-253,-422),10.));
    TestFalse(TEXT("The western breakwater stops a crosswise approach"),
        Guard->CorridorClear(OriginM+FVector2D(-365,-525),OriginM+FVector2D(-365,-435),2.));
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianTest),true,Yacht);
    for (const FVector2D Local : {FVector2D(-258,-520),FVector2D(-232,-370),FVector2D(15,-414)})
    {
        FHitResult Bed;
        if (TestTrue(TEXT("The cooked seabed responds to a depth trace"),
            World->LineTraceSingleByChannel(Bed,At(Local,.7),At(Local,-28.),ECC_Visibility,Query)))
            TestEqual(TEXT("The seabed and field agree in the navigable channel"),Bed.ImpactPoint.Z*.01,
                SampleCoast(OriginM+Local).GroundM,.19);
    }
    for (const FVector Local : {FVector(-322,-265,2.4),FVector(-353,-205,5.5),FVector(454,-86,10.5),FVector(119,-181,8.4)})
    {
        FHitResult Floor;
        TestTrue(TEXT("An interior or paved street has a walkable floor"),World->LineTraceSingleByChannel(Floor,
            At(Local+FVector(0,0,1.0)),At(Local-FVector(0,0,1.0)),ECC_Visibility,Query) && Floor.ImpactNormal.Z>.70);
    }
    for (const TCHAR* Role : {TEXT("Walker"),TEXT("Worker"),TEXT("Resident"),TEXT("Office")})
    {
        const auto* Person=LoadObject<USkeletalMesh>(nullptr,*FString::Printf(TEXT("/Game/MegaIsland/People/SK_%s"),Role));
        const auto* Walk=LoadObject<UAnimSequence>(nullptr,*FString::Printf(TEXT("/Game/MegaIsland/People/A_%s_walk"),Role));
        if (TestNotNull(TEXT("Civilian has a cooked rig"),Person) && TestNotNull(TEXT("Civilian has a walking clip"),Walk))
        {
            TestTrue(TEXT("The clip and mesh share a valid skeleton"),Person->GetSkeleton() && Person->GetSkeleton()==Walk->GetSkeleton());
            for (const auto& Slot : Person->GetMaterials())
                TestNotNull(TEXT("Each civilian section has its authored skin or clothing material"),Slot.MaterialInterface.Get());
        }
    }
    for (FVector2D P : {FVector2D(-274.7,-92.),FVector2D(-271.8,-90.35),FVector2D(-339.8,-217.8),
                         FVector2D(-8.,-328.),FVector2D(40.,172.),FVector2D(447.,-281.)})
    {
        const double H=SampleCoast(OriginM+P).GroundM;
        FHitResult Floor;
        const auto Eye=At(P,H+.60);
        const bool bGround=World->LineTraceSingleByChannel(Floor,Eye,Eye-FVector(0,0,285.),ECC_Visibility,Query);
        TestTrue(*FString::Printf(TEXT("The survey and the walkable ground agree at %.1f, %.1f (%.2fm, hit %.2fm)"),
            P.X,P.Y,H,Floor.ImpactPoint.Z*.01),bGround && Floor.ImpactNormal.Z>.4 && FMath::Abs(Floor.ImpactPoint.Z*.01-H)<.66);
    }
    const auto& City=*Yacht->Meridian();
    Yacht->Meridian()->Advance(*Yacht,.35f);
    const TInlineComponentArray<UStaticMeshComponent*> PortMeshes(&City);
    for (const TCHAR* Name : {TEXT("SM_MarinaYacht"),TEXT("SM_MarinaCruiser"),TEXT("SM_MarinaMotorboat")})
    {
        int32 Count=0;
        for (const auto* Component : PortMeshes)
        {
            const UStaticMesh* Mesh=Component->GetStaticMesh();
            if (!Mesh || Mesh->GetFName()!=FName(Name)) continue;
            ++Count;
            const FBox Bounds=Component->Bounds.GetBox();
            const FVector2D Center=LocalXY(Bounds.GetCenter());
            const double Water=Yacht->SurfaceHeightM(OriginM+Center)*100.;
            const double JettyX=FMath::Abs(Center.X-WestVisitorPierX)<FMath::Abs(Center.X-EastVisitorPierX)
                ? WestVisitorPierX : EastVisitorPierX;
            const double HullGap=FMath::Abs(Center.X-JettyX)-(VisitorPierWidthM*.5+Bounds.GetExtent().X*.01);
            TestTrue(TEXT("The imported boat floats alongside with clearance from the jetty edge"),
                Bounds.Min.Z<Water && Water<Bounds.Max.Z && HullGap>.15 && HullGap<1.);
            TestTrue(TEXT("The imported boat has distance levels and a hull for swimmer traces"),
                Mesh->GetNumLODs()>=3 && Component->GetCollisionResponseToChannel(ECC_Pawn)==ECR_Block);
            if (Mesh->GetFName()==TEXT("SM_MarinaYacht"))
            {
                TestTrue(TEXT("The motoryacht is afloat at the marina-facing end of the western guest pier"),
                    JettyX==WestVisitorPierX && Center.X>JettyX && FMath::IsNearlyEqual(Center.Y,-351.,1.) &&
                    SampleCoast(OriginM+Center).GroundM < Bounds.Min.Z*.01-2.);
                const FVector Cabin(Bounds.GetCenter().X,Bounds.GetCenter().Y,Bounds.Max.Z-100.);
                TestTrue(TEXT("The motoryacht's cabin can be seen from the entrance channel"),
                    Component->IsVisible() && !World->LineTraceTestByChannel(At({-258.,-520.},2.5),Cabin,ECC_Visibility,Query));
            }
        }
        TestEqual(*FString::Printf(TEXT("One %s is moored in the port"),Name),Count,1);
    }
    const FVector InsideOffice=At({-322,-265},4.);
    TestTrue(TEXT("Rain skips the office interior"),City.UnderRoof(InsideOffice));
    TestFalse(TEXT("Rain reaches the quay"),City.UnderRoof(At({-322,-282},4.)));
    TestTrue(TEXT("The street-side rain shader receives the nearby interior bounds"),
        City.NearestRainShelter(At({-322,-282},4.)).IsInside(InsideOffice));
    TestFalse(TEXT("Roof spray remains exposed above the building"),City.UnderRoof(At({-322,-265},12.)));
    auto* Particles=City.FindComponentByClass<USailingHarbourFX>();
    if (TestNotNull(TEXT("The harbour has the pooled weather and fire system"),Particles))
    {
        TestEqual(TEXT("The harbour effects share one mesh section"),Particles->GetNumSections(),1);
        const auto* Material=Particles->GetMaterial(0);
        TestTrue(TEXT("The pooled section uses its translucent material"),Material && Material->GetFName()==TEXT("M_HarbourParticles"));
        if (TActorIterator<ASailingWeather> Weather(World); Weather)
        {
            for (int32 I=0; I<90; ++I) Particles->Advance(*Yacht,**Weather,1.f/60);
            TestTrue(TEXT("The live weather simulation produces a bounded set of particles"),
                Particles->VisibleParticles()>0 && Particles->VisibleParticles()<=560);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianLookUpTest,"Sailing.Meridian.LookUp",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianLookUpTest::RunTest(const FString&)
{
    UWorld* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* PC=World ? World->GetFirstPlayerController() : nullptr;
    auto* Yacht=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("The normal yacht is present"),Yacht)) return false;
    auto* Arm=Yacht->FindComponentByClass<USpringArmComponent>();
    if (!TestNotNull(TEXT("The exterior camera has its spring arm"),Arm)) return false;
    const EYachtView Previous=Yacht->CurrentView();
    ON_SCOPE_EXIT { Yacht->SelectView(Previous); };
    for (EYachtView Mode : {EYachtView::Helm,EYachtView::Chase,EYachtView::Orbit,EYachtView::Drone})
    {
        Yacht->SelectView(Mode);
        Yacht->OrbitView({0.,-1400.});
        Yacht->Tick(0.f);
        Arm->TickComponent(0.f,LEVELTICK_All,&Arm->PrimaryComponentTick);
        FMinimalViewInfo View;
        Yacht->CalcCamera(0.f,View);
        const double Pitch=Mode==EYachtView::Helm
            ? Yacht->GetActorQuat().UnrotateVector(View.Rotation.Vector()).Rotation().Pitch : View.Rotation.Pitch;
        TestTrue(*FString::Printf(TEXT("%s can look up 80 to 85 degrees (%.1f)"),Yacht->ViewName(),Pitch),
                 Pitch>=80. && Pitch<=85.);
        if (Mode!=EYachtView::Helm)
            TestTrue(TEXT("Looking up keeps the exterior lens above the sea"),
                     View.Location.Z>Yacht->SurfaceHeightM(FVector2D(View.Location)*.01)*100.);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianVisitTest,"Sailing.Meridian.Visit",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianVisitTest::RunTest(const FString&)
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))
    {
        AddInfo(TEXT("Run with -SailingMeridianVolatile to visit the city with an isolated port profile."));
        return true;
    }
    UWorld* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!Yacht || !Yacht->Meridian()) { AddError(TEXT("This voyage needs the playable Coral Pass map")); return false; }
    auto& City=*Yacht->Meridian();
    auto& Explorer=Yacht->Explorer();
    auto* Hull=CastChecked<UPrimitiveComponent>(Yacht->GetRootComponent());
    const auto Tap=[&](FKey Key)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1.f));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0.f));
    };
    const FTransform Original=Yacht->GetActorTransform();
    const auto Place=[&](FVector2D P,double Yaw,double Speed=0.)
    {
        Yacht->SetActorLocationAndRotation(FVector(P,Yacht->SurfaceHeightM(P)+.06)*100.,FRotator(0,Yaw,0),false,nullptr,ETeleportType::TeleportPhysics);
        Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
        Hull->SetPhysicsLinearVelocity(FVector(Speed,0,0));
    };
    for (int32 Run=0; Run<20; ++Run)
    {
        const int32 Berth=Run%UE_ARRAY_COUNT(BerthU);
        Place(BerthCenter(Berth),Run%2==0 ? 0. : 180.);
        City.Advance(*Yacht,.02f);
        Tap(EKeys::E);
        if (!TestEqual(TEXT("E secures the selected berth"),Yacht->ReadHelm().Mooring.Berth,Berth)) return false;
        for (int32 I=0; I<10; ++I) Yacht->Tick(.1f);
        Tap(EKeys::T);
        if (!TestTrue(TEXT("T places the skipper on the cockpit deck"),Explorer.Mode()==ESkipperMode::Deck)) return false;
        Tap(EKeys::E);
        if (!TestTrue(TEXT("The deck and pontoon support a gangway crossing"),Explorer.Mode()==ESkipperMode::Gangway))
        {
            AddInfo(FString::Printf(TEXT("Berth %d, heading %.0f, feet %s, prompt %s"),Berth,Yacht->GetActorRotation().Yaw,
                *Explorer.ShoreFooting().ToCompactString(),*City.ExplorerPrompt(*Yacht)));
            return false;
        }
        Explorer.Advance(*Yacht,.51f);
        if (!TestTrue(TEXT("The skipper reaches the floating pontoon"),Explorer.Mode()==ESkipperMode::Shore)) return false;
        Tap(EKeys::E);
        Explorer.Advance(*Yacht,.51f);
        if (!TestTrue(TEXT("The same gangway leads back aboard"),Explorer.Mode()==ESkipperMode::Deck)) return false;
        Tap(EKeys::T);
        Tap(EKeys::E);
        for (int32 I=0; I<6; ++I) Yacht->Tick(.1f);
        if (!TestFalse(TEXT("The helm regains control after casting off"),Yacht->ReadHelm().Mooring.Active())) return false;
    }

    Tap(EKeys::T);
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianVisit),true,Yacht);
    for (const auto& Site : Buildings)
    {
        const FStringView Id(Site.Id);
        if (Site.SkylineMesh || Id==TEXT("town-hall") || Id==TEXT("hotel-sails")) continue;
        const double Z=SampleCoast(OriginM+Site.Center).GroundM+.12;
        const FVector Door=At(Site.Center-FVector2D(0.,Site.Size.Y*.5),Z);
        const FVector Street=Door-FVector(0,147.,0), Hall=Door+FVector(0,147.,0);
        Explorer.Arrive(*Yacht,Street,true);
        Explorer.SetWorldRotation(FRotator(0.,90.,0.));
        if (!TestTrue(*FString::Printf(TEXT("%s front door is usable"),Site.Id),City.ExplorerPrompt(*Yacht).Contains(TEXT("Open door")))) return false;
        Tap(EKeys::E);
        City.Advance(*Yacht,.51f);
        // The garage entrance meets a raised sidewalk. Follow the same legal curb
        // as the walker before checking a capsule at the height of the threshold.
        double Threshold=Street.Z;
        for (int32 I=0; I<=6; ++I)
        {
            FHitResult Floor;
            const FVector XY=FMath::Lerp(Street,Hall,I/6.);
            if (!World->LineTraceSingleByChannel(Floor,XY+FVector(0,0,36.),XY-FVector(0,0,46.),ECC_Visibility,Query) ||
                Floor.ImpactNormal.Z<.72 || FMath::Abs(Floor.ImpactPoint.Z-Threshold)>32.)
            {
                AddError(FString::Printf(TEXT("%s entrance has an impassable step"),Site.Id));
                return false;
            }
            Threshold=FMath::Max(Threshold,Floor.ImpactPoint.Z);
        }
        const FVector Headroom(0,0,Threshold-Street.Z+93.);
        FHitResult Obstacle;
        if (World->SweepSingleByChannel(Obstacle,Street+Headroom,Hall+Headroom,FQuat::Identity,ECC_Visibility,
            FCollisionShape::MakeCapsule(28.,82.),Query))
        {
            const auto* Component=Obstacle.GetComponent();
            AddError(FString::Printf(TEXT("%s doorway blocked by %s / %s, at %s, normal %s"),
                Site.Id,*GetNameSafe(Component),*GetNameSafe(Component ? Component->GetMaterial(0) : nullptr),
                *Obstacle.ImpactPoint.ToCompactString(),*Obstacle.ImpactNormal.ToCompactString()));
            return false;
        }
        Explorer.Arrive(*Yacht,At(Site.Center+FVector2D(0.,Site.Size.Y*.18-1.80),Z),true);
        Explorer.SetWorldRotation(FRotator(-11.,90.,0.));
        Tap(EKeys::E);
        if (!TestTrue(*FString::Printf(TEXT("%s offers its own service panel"),Site.Id),Player->GetPanel()==ESailingPanel::Meridian)) return false;
        if (Id==TEXT("harbor-office")) Tap(EKeys::One);
        Tap(EKeys::E);
    }
    for (const auto& Site : Buildings)
    {
        const FStringView Id(Site.Id);
        const bool bHotel=Id==TEXT("hotel-sails");
        if (!bHotel && Id!=TEXT("harbor-office") && Id!=TEXT("meridian-tower")) continue;
        const double Z=SampleCoast(OriginM+Site.Center).GroundM+.12;
        const FVector2D Lift=bHotel ? FVector2D(2.5,1.2) : Site.Size*FVector2D(.31,.23);
        Explorer.Arrive(*Yacht,At(Site.Center+Lift-FVector2D(0,1.),Z),true);
        Explorer.SetWorldRotation(FRotator(-15.,90.,0.));
        const FString Prompt=City.ExplorerPrompt(*Yacht);
        Tap(EKeys::E);
        const double Height=Explorer.ShoreFooting().Z*.01-Z;
        if (!TestTrue(*FString::Printf(TEXT("%s lift reaches its upper landing (height %.2f m, prompt %s)"),Site.Id,Height,*Prompt),
            Height>(bHotel ? 22. : Id==TEXT("meridian-tower") ? 135. : 4.))) return false;
        Explorer.SetWorldRotation(FRotator(-12.,90.,0.));
        Tap(EKeys::E);
        if (!TestTrue(TEXT("The lift returns to the lobby"),FMath::Abs(Explorer.ShoreFooting().Z*.01-Z)<.35)) return false;
    }
    Tap(EKeys::T);
    auto& Wallet=*World->GetGameInstance()->GetSubsystem<USailingWallet>();
    if (!TestTrue(TEXT("The office contract has a charted destination"),City.ContractLocation().IsSet())) return false;
    const FVector2D Destination=*City.ContractLocation();
    const auto Claim=[&]()
    {
        const FVector2D Counter(-322.,-265.+18.*.18-1.8);
        Tap(EKeys::T);
        Explorer.Arrive(*Yacht,At(Counter,2.40),true);
        Explorer.SetWorldRotation(FRotator(-11.,90.,0.));
        Tap(EKeys::E);
        Tap(EKeys::One);
        Tap(EKeys::E);
        Tap(EKeys::T);
    };
    const auto Marina=OriginM+FVector2D(-242.,-382.);
    Place(Marina,0.);
    City.Advance(*Yacht,.1f);
    City.OnTravel(Wallet);
    Place(Destination,0.,180.);
    City.Advance(*Yacht,.1f);
    Tap(EKeys::E);
    if (!TestTrue(TEXT("Fast travel cannot deliver an accepted contract"),City.ContractLocation().IsSet())) return false;
    Place(Marina,0.);
    City.Advance(*Yacht,.1f);
    Place(OriginM+FVector2D(-258.,-832.),-90.,210.);
    City.Advance(*Yacht,.1f);
    Place(Destination,0.);
    Tap(EKeys::E);
    if (!TestFalse(TEXT("A manual arrival registers the delivery"),City.ContractLocation().IsSet())) return false;
    Place(Marina,0.);
    City.Advance(*Yacht,.1f);
    const int64 StartingBalance=Wallet.Balance();
    Claim();
    const int64 Paid=Wallet.Balance();
    if (!TestTrue(TEXT("Returning to the office pays the real wallet"),Paid>StartingBalance)) return false;
    Claim();
    TestEqual(TEXT("Revisiting the counter does not duplicate the payout"),Wallet.Balance(),Paid);
    const auto Service=[&](EMeridianService Which,int32 Button){ return City.ServiceAction(Which,Button,*Yacht,Wallet); };
    // The second visit accepted a fresh contract. Cycle to each remaining island at the desk.
    Service(EMeridianService::Port,1);
    for (int32 I=1; I<UE_ARRAY_COUNT(Outposts); ++I)
    {
        Service(EMeridianService::Port,1);
        Service(EMeridianService::Port,0);
        const auto Site=City.ContractLocation();
        if (!TestTrue(TEXT("Each island offers a distinct delivery"),Site && Site->Equals(Outposts[I].Position,.01))) return false;
        Place(Marina,0.);
        City.Advance(*Yacht,.1f);
        Place(OriginM+FVector2D(-258.,-832.),-90.,230.);
        City.Advance(*Yacht,.1f);
        Place(*Site,0.);
        Tap(EKeys::E);
        Place(Marina,0.);
        City.Advance(*Yacht,.1f);
        Claim();
        TestTrue(TEXT("The delivered island grants free return travel"),City.FreeArrival(FVector(*Site,0)*100.));
    }
    const int64 BeforeGallery=Wallet.Balance();
    Service(EMeridianService::Gallery,1);
    TestEqual(TEXT("Exhibiting the complete set pays once"),Wallet.Balance(),BeforeGallery+8500);
    Service(EMeridianService::Gallery,1);
    TestEqual(TEXT("The exhibited set remains claimed"),Wallet.Balance(),BeforeGallery+8500);
    Service(EMeridianService::Yard,0);
    TestTrue(TEXT("The purchased sonar reveals real survey sites"),City.HasSonar());
    // Seed the purchase budget to exercise the licensed fleet and construction in the same visit.
    Wallet.Credit(80000);
    Service(EMeridianService::Yard,1);
    Service(EMeridianService::Lounge,0);
    Service(EMeridianService::Port,2);
    City.Advance(*Yacht,.1f);
    bool bLaunch=false;
    for (const auto& Boat : Yacht->JetSkis()) if (Boat && Boat->IsHarbourLaunch()) bLaunch=Boat->HasWaterClearance();
    TestTrue(TEXT("Registration launches the player's speedboat in navigable water"),bLaunch);
    const int64 Financed=Wallet.Balance();
    City.Advance(*Yacht,360.f);
    const int64 Payment=Wallet.Balance()-Financed;
    TestTrue(TEXT("An assigned captain and boat earn route income"),Payment>0);
    City.Advance(*Yacht,360.f);
    TestEqual(TEXT("The second cycle settles one further payment"),Wallet.Balance(),Financed+2*Payment);
    const FVector2D Terrace(234.,-267.);
    const double Deck=SampleCoast(OriginM+Terrace).GroundM+.20;
    Service(EMeridianService::Tower,1);
    FHitResult Project;
    TestTrue(TEXT("The funded research terrace has a new walkable deck"),
        World->LineTraceSingleByChannel(Project,At(Terrace,Deck+.6),At(Terrace,Deck-.1),ECC_Visibility,Query));
    Wallet.Credit(160000);
    Service(EMeridianService::Yard,3);
    Service(EMeridianService::Yard,4);
    for (int32 Chapter=0; Chapter<4; ++Chapter)
    {
        Service(EMeridianService::Tower,2);
        const auto Target=City.ResearchLocation();
        if (!TestTrue(TEXT("The commission places a field target on the chart"),Target.IsSet())) return false;
        const bool Sub=Chapter%2==1;
        Place(*Target+FVector2D(0,Chapter==2 ? 204. : 12.),-90);
        Explorer.BoardAtHelm(*Yacht);
        const FVector Operator=Explorer.ShoreFooting();
        const FString Deployment=Service(EMeridianService::Yard,Sub ? 4 : 3);
        if (!TestTrue(*FString::Printf(TEXT("Chapter %d deploys the equipped craft: %s"),Chapter+1,*Deployment),City.Surveying())) return false;
        TestFalse(TEXT("A survey camera cannot move the skipper by fast travel"),Yacht->FindTravelSpot(*Target).IsSet());
        for (int32 Step=0; Step<450 && City.ExplorerPrompt(*Yacht)!=TEXT("E   Record survey"); ++Step)
        {
            const FVector Eye=Explorer.GetComponentLocation()*.01;
            const double Cruise=Chapter==2 ? 110. : Sub ? (Chapter==1 ? -9. : -3.5) : 17.;
            City.VerticalInput=FMath::Clamp((Cruise-Eye.Z)*.6,-1.,1.);
            City.CarInput.X=Chapter==2 && Eye.Z>97. ? FMath::Clamp((Eye.Y-Target->Y)*.055,-1.,1.) : 0.;
            City.Advance(*Yacht,.1f);
        }
        if (!TestTrue(*FString::Printf(TEXT("The pilot can reach field target %d, eye %s"),Chapter+1,*Explorer.GetComponentLocation().ToCompactString()),
            City.ExplorerPrompt(*Yacht)==TEXT("E   Record survey"))) return false;
        Tap(EKeys::E);
        TestFalse(TEXT("The recorded observation clears its field marker"),City.ResearchLocation().IsSet());
        Tap(EKeys::E);
        TestTrue(TEXT("Recall returns control to the operator's place on the deck"),Explorer.Mode()==ESkipperMode::Deck && Explorer.ShoreFooting().Equals(Operator,1.));
        const int64 BeforeReport=Wallet.Balance();
        Service(EMeridianService::Tower,2);
        TestTrue(TEXT("A completed field report earns its payout"),Wallet.Balance()>BeforeReport);
        const int64 AfterReport=Wallet.Balance();
        Service(EMeridianService::Tower,2);
        TestEqual(TEXT("The same field report cannot pay twice"),Wallet.Balance(),AfterReport);
    }
    Wallet.Credit(4200000);
    Service(EMeridianService::Lounge,2);
    Service(EMeridianService::Port,1);
    Service(EMeridianService::Port,2);
    const int64 TwoCrews=Wallet.Balance();
    City.Advance(*Yacht,360.f);
    TestTrue(TEXT("Two independent crews settle both working routes"),Wallet.Balance()-TwoCrews>2300);
    const int64 Equity=Wallet.Balance();
    Service(EMeridianService::Tower,3);
    TestEqual(TEXT("The player can purchase a stake in the shipping company"),Wallet.Balance(),Equity-68000);
    if (Explorer.Away()) Tap(EKeys::T);
    for (int32 I=0; I<14; ++I)
    {
        Service(EMeridianService::Port,0);
        const auto Point=City.ContractLocation();
        if (!Point) return false;
        Place(Marina,0.); City.Advance(*Yacht,.1f);
        Place(OriginM+FVector2D(-258.,-832.),-90.,210.); City.Advance(*Yacht,.1f);
        Place(*Point,0.); Tap(EKeys::E);
        Place(Marina,0.); City.Advance(*Yacht,.1f);
        Service(EMeridianService::Port,0);
    }
    Service(EMeridianService::Tower,4);
    Service(EMeridianService::Tower,5);
    Service(EMeridianService::Yard,5);
    ASailingJetSki* Ship=nullptr;
    for (const auto& Boat : Yacht->JetSkis()) if (Boat && Boat->IsExpedition()) Ship=Boat;
    if (!TestTrue(TEXT("The commissioned expedition ship has a navigable berth"),Ship && Ship->HasWaterClearance())) return false;
    Service(EMeridianService::Garage,4);
    City.StopDriving();
    Explorer.Arrive(*Yacht,At({17.8,-389.0},3.23),true);
    Service(EMeridianService::Garage,5);
    const auto ReachDavit=[&] { Explorer.Arrive(*Yacht,Ship->GetActorTransform().TransformPositionNoScale({-825.,170.,219.}),true); };
    ReachDavit();
    const auto WorkDavit=[&](const TCHAR* Action)
    {
        const auto Prompt=City.ExplorerPrompt(*Yacht);
        if (!TestEqual(TEXT("The deck winch offers the correct transfer"),Prompt,FString(Action))) return false;
        Tap(EKeys::E);
        for (int32 Step=0; Step<61; ++Step) City.Advance(*Yacht,.1f);
        return true;
    };
    if (!WorkDavit(TEXT("E   Sling the 4×4 aboard"))) return false;
    TArray<UStaticMeshComponent*> PortMeshes;
    City.GetComponents(PortMeshes);
    UStaticMeshComponent* LoadedCar=nullptr;
    for (auto* Mesh : PortMeshes)
        if (Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetFName()==TEXT("SM_Offroad") &&
            FVector::DistSquared2D(Mesh->Bounds.Origin,Ship->GetActorLocation())<FMath::Square(1600.)) LoadedCar=Mesh;
    if (!TestNotNull(TEXT("The loaded 4×4 is physical deck cargo"),LoadedCar)) return false;
    const FVector BeforeSailing=Ship->GetActorLocation();
    const auto CargoOnDeck=[&] { return LoadedCar->GetComponentTransform().GetRelativeTransform(Ship->GetActorTransform()); };
    const FTransform OnDeck=CargoOnDeck();
    Explorer.Arrive(*Yacht,Ship->GetActorTransform().TransformPositionNoScale({320.,-126.,367.}),true);
    Tap(EKeys::E);
    if (!TestTrue(TEXT("Boarding the expedition bridge transfers real helm control"),Explorer.MountedJetSki()==Ship)) return false;
    Ship->SetInput(1.,0.);
    for (int32 I=0; I<240; ++I) { Ship->Advance(*Yacht,1.f/60); City.Advance(*Yacht,1.f/60); }
    TestTrue(TEXT("The loaded displacement hull makes way along the quay"),FVector::Dist2D(BeforeSailing,Ship->GetActorLocation())>260.);
    const FTransform Underway=CargoOnDeck();
    TestEqual(TEXT("The car stays in its deck slot underway"),Underway.GetLocation(),OnDeck.GetLocation(),2.);
    TestTrue(TEXT("The secured wheels pitch and roll with the deck"),Underway.GetRotation().Equals(OnDeck.GetRotation(),.001));
    Ship->SetInput(0.,0.);
    for (int32 I=0; I<510; ++I) { Ship->Advance(*Yacht,1.f/60); City.Advance(*Yacht,1.f/60); }
    Tap(EKeys::E);
    if (!TestTrue(TEXT("Leaving the expedition helm puts the skipper back on her deck"),Explorer.Mode()==ESkipperMode::Shore)) return false;
    ReachDavit();
    if (!WorkDavit(TEXT("E   Lower the 4×4 onto the quay"))) return false;
    Explorer.Arrive(*Yacht,LoadedCar->Bounds.Origin+FVector(0,140.,-83.),true);
    TestTrue(TEXT("The deposited vehicle can be driven off the quay"),City.ExplorerPrompt(*Yacht)==TEXT("E   Drive the 4×4"));
    const int64 Refit=Wallet.Balance();
    Service(EMeridianService::Yard,5);
    TestEqual(TEXT("The unlocked megayacht refit is installed once"),Wallet.Balance(),Refit-560000);
    City.Advance(*Yacht,.1f);
    Explorer.Arrive(*Yacht,Ship->GetActorTransform().TransformPositionNoScale({1050.,120.,516.}),true);
    Tap(EKeys::E);
    if (!TestTrue(TEXT("The flight deck launches the owner's survey drone"),City.Surveying())) return false;
    Tap(EKeys::E);
    TestTrue(TEXT("Recall returns the skipper to the megayacht"),Explorer.Mode()==ESkipperMode::Shore &&
        FVector::DistSquared(Explorer.ShoreFooting(),Ship->GetActorTransform().TransformPositionNoScale({1050.,120.,516.}))<100.);
    Service(EMeridianService::Tower,5);
    TestTrue(TEXT("The purchased penthouse can be visited"),Explorer.ShoreFooting().Z>14000.);
    Tap(EKeys::T);
    TActorIterator<ASailingWeather> Weather(World);
    if (!Weather) { AddError(TEXT("The archipelago events require the world weather")); return false; }
    const int32 Lighting=Weather->LightingChoice();
    Weather->SelectLighting(2);
    Weather->Tick(4.f);
    int32 DemandCount=0, DriftCount=0, SprintCount=0;
    for (int32 Window=0; Window<10; ++Window)
    {
        for (int32 Advance=0; !City.EventLocation() && Advance<51; ++Advance) City.Advance(*Yacht,30.f);
        const auto Event=City.EventLocation();
        if (!TestTrue(TEXT("Simulation time opens the next scheduled event"),Event.IsSet())) return false;
        const FString Kind=City.EventName();
        if (Kind==TEXT("Floating cargo"))
        {
            ++DriftCount;
            Place(*Event,0.);
            const int64 Before=Wallet.Balance();
            Tap(EKeys::E); Tap(EKeys::E);
            TestEqual(TEXT("A floating cargo batch pays exactly once"),Wallet.Balance(),Before+2600);
        }
        else if (Kind==TEXT("Triple cargo demand"))
        {
            ++DemandCount;
            int32 DemandRoute=INDEX_NONE;
            for (int32 I=0; I<UE_ARRAY_COUNT(Outposts); ++I) if (Outposts[I].Position.Equals(*Event,1.)) DemandRoute=I;
            for (int32 I=0; I<UE_ARRAY_COUNT(Outposts); ++I)
            {
                Service(EMeridianService::Port,0);
                if (City.ContractLocation() && City.ContractLocation()->Equals(*Event,1.)) break;
                Service(EMeridianService::Port,1); Service(EMeridianService::Port,1);
            }
            if (DemandRoute==INDEX_NONE || !City.ContractLocation() || !City.ContractLocation()->Equals(*Event,1.))
            { AddError(TEXT("Demand must match an actual accessible cargo contract")); return false; }
            Place(Marina,0.); City.Advance(*Yacht,.1f);
            Place(OriginM+FVector2D(-258.,-832.),-90.,210.); City.Advance(*Yacht,.1f);
            Place(*Event,0.); Tap(EKeys::E); Place(Marina,0.); City.Advance(*Yacht,.1f);
            const int64 Before=Wallet.Balance();
            Service(EMeridianService::Port,0);
            constexpr int32 Base[]={3600,4800,5700,6600};
            TestEqual(TEXT("Demand triples the completed, on-time cargo batch"),Wallet.Balance()-Before,int64(Base[DemandRoute])*9/2);
        }
        else
        {
            ++SprintCount;
            const int64 Before=Wallet.Balance();
            for (int32 Gate=0; Gate<6; ++Gate)
            {
                const auto Buoy=City.EventLocation();
                if (!Buoy) { AddError(TEXT("The night race lost its next buoy")); return false; }
                Place(*Buoy,0.,270.); City.Advance(*Yacht,.1f);
            }
            TestEqual(TEXT("The six-buoy race awards its purse on the sixth gate"),Wallet.Balance()-Before,int64(14500));
        }
        if (!TestFalse(TEXT("A claimed event remains closed"),City.EventLocation().IsSet())) return false;
    }
    TestTrue(TEXT("Ten windows include cargo, rush orders and night races"),DemandCount>=3 && DriftCount>=3 && SprintCount>=3);
    const FString EmptyLedger=Service(EMeridianService::Lounge,4);
    TArray<int32> OriginalCargo;
    Wallet.ReadSnapshot(OriginalCargo);
    const int64 AuctionBalance=Wallet.Balance();
    TArray<int32> Packed=OriginalCargo;
    for (int32 I=0; I<Packed.Num(); I+=2) { Packed[I]=int32(Sailing::Cargo::EItem::Wire); Packed[I+1]=Sailing::Cargo::StackLimit; }
    Wallet.RestoreSnapshot(AuctionBalance,Packed);
    Service(EMeridianService::Lounge,3);
    TestTrue(TEXT("A full hold retains the money and unopened lot"),Wallet.Balance()==AuctionBalance && Service(EMeridianService::Lounge,4)==EmptyLedger);
    Wallet.RestoreSnapshot(0,OriginalCargo);
    Service(EMeridianService::Lounge,3);
    TestTrue(TEXT("An unaffordable lot remains sealed"),Wallet.Balance()==0 && Service(EMeridianService::Lounge,4)==EmptyLedger);
    Wallet.RestoreSnapshot(AuctionBalance,OriginalCargo);
    for (int32 Lot=0; Lot<7; ++Lot)
    {
        City.Advance(*Yacht,601.f);
        const int64 Before=Wallet.Balance();
        Service(EMeridianService::Lounge,3); Service(EMeridianService::Lounge,3);
        TestEqual(TEXT("A lot charges once even if the counter is pressed twice"),Wallet.Balance(),Before-180);
    }
    TArray<FString> Recent;
    Service(EMeridianService::Lounge,4).ParseIntoArray(Recent,TEXT(" · "));
    TestEqual(TEXT("The bar shows the five most recent prizes"),Recent.Num(),5);
    const auto Pendants=[&] { const int32 I=Wallet.Find(Sailing::Cargo::EItem::Pendant); return I==INDEX_NONE ? 0 : Wallet.Slot(I).Count; };
    const int32 BeforeExchange=Pendants();
    Service(EMeridianService::Lounge,5);
    TestEqual(TEXT("Repeat finds can be exchanged for a physical shell pendant"),Pendants(),BeforeExchange+1);
    Weather->SelectLighting(Lighting);
    Yacht->SetActorTransform(Original,false,nullptr,ETeleportType::TeleportPhysics);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianTraversalTest,"Sailing.Meridian.Traversal",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)
bool FMeridianTraversalTest::RunTest(const FString&)
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile"))) { AddInfo(TEXT("Run in a volatile Meridian profile"));return true; }
    UWorld* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* PC=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!Yacht || !Yacht->Meridian()) { AddError(TEXT("Requires the playable port"));return false; }
    auto& City=*Yacht->Meridian();auto& Explorer=Yacht->Explorer();
    auto& Wallet=*World->GetGameInstance()->GetSubsystem<USailingWallet>();
    Wallet.Credit(6800);
    const int64 Balance=Wallet.Balance();
    City.ServiceAction(EMeridianService::Gallery,2,*Yacht,Wallet);
    City.ServiceAction(EMeridianService::Gallery,2,*Yacht,Wallet);
    TestTrue(TEXT("A single gallery purchase equips both devices"),City.HasTraversalKit() && Wallet.Balance()==Balance-6800);
    const bool bLeftHelm=!Explorer.Away();
    if (bLeftHelm) Yacht->ToggleExplorer();
    const FVector2D Outside(-307.35,-262.);
    const FVector Start=At(Outside,SampleCoast(OriginM+Outside).GroundM+.10);
    Explorer.Arrive(*Yacht,Start,true);
    for (int32 I=0;I<12;++I) City.Advance(*Yacht,.12f);
    Explorer.SetWorldRotation(FRotator(48,180,0));
    const FString Cast=Explorer.UseTraversalKit(*Yacht,false);
    TestTrue(TEXT("The climbing line attaches to the physical port-office wall"),Cast.IsEmpty());
    for (int32 I=0;I<46;++I) Explorer.Advance(*Yacht,1.f/60.f);
    TestTrue(TEXT("Reeling raises the player's footing"),Explorer.ShoreFooting().Z>Start.Z+35.);
    const FVector Launch=At(FVector2D(189.,69.),23.);
    Explorer.Arrive(*Yacht,Launch,true);
    const FString Open=Explorer.UseTraversalKit(*Yacht,true);
    TestTrue(TEXT("Canopy opens in free air"),Open.IsEmpty());
    for (int32 I=0;I<60;++I) Explorer.Advance(*Yacht,1.f/60.f);
    const FVector Land=Explorer.ShoreFooting();
    TestTrue(TEXT("A deployed glider makes forward progress at a controlled sink rate"),
        FVector::Dist2D(Launch,Land)>250. && Land.Z<Launch.Z && Land.Z>Launch.Z-310.);
    Explorer.ClearInput();
    if (bLeftHelm) Yacht->ToggleExplorer();
    return true;
}

#endif
