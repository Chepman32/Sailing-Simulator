#if WITH_DEV_AUTOMATION_TESTS
#include "SailingLocalization.h"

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
#include "Misc/Parse.h"
#include "SailingExplorer.h"
#include "SailingHarbourFX.h"
#include "SailingJetSki.h"
#include "SailingMegaIsland.h"
#include "PhysicsEngine/BodySetup.h"
#include "ProceduralMeshComponent.h"
#include "Misc/ScopeExit.h"
#include "SailingPlayerController.h"
#include "SailingPortState.h"
#include "SailingPortBalance.h"
#include "SailingPortMissions.h"
#include "SailingShoreGuard.h"
#include "SailingTrial.h"
#include "SailingWallet.h"

using namespace Sailing::Meridian;
using namespace Sailing::Islands;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianVoyageSafety,"Sailing.Meridian.VoyageSafety",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianVoyageSafety::RunTest(const FString&)
{
    UWorld* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Boat=World ? Cast<ASailingYachtPawn>(UGameplayStatics::GetPlayerPawn(World,0)) : nullptr;
    if (!TestNotNull(TEXT("The regular Coral Pass yacht is running"),Boat) ||
        !TestNotNull(TEXT("Navigation obstacles were surveyed"),Boat->ShoreGeometry())) return false;
    const auto& Shore=*Boat->ShoreGeometry();
    const auto& Cay=FirstStop(EMeridianService::Port);
    const FVector2D Centre=OriginM+Cay.Centre, Sea=OriginM+Cay.Pier()-FVector2D(0.,24.);
    TestFalse(TEXT("Travel cannot cross island land"),Shore.CorridorClear(Sea,Centre,0.));
    TestTrue(TEXT("A hull in the island registers contact"),Shore.AtHull(Centre,{1.,0.}).ClearanceM<0.);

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
    const FVector2D Water=Sea;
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
    ON_SCOPE_EXIT {
        Mesh->DestroyComponent();
        City.Paths.Pop();
        if (Explorer.Away()) Boat->ToggleExplorer();
    };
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianDeckJump,"Sailing.Meridian.DeckJump",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMeridianDeckJump::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Boat=World ? Cast<ASailingYachtPawn>(UGameplayStatics::GetPlayerPawn(World,0)) : nullptr;
    if (!Boat || !Boat->Meridian()) return false;
    const FVector2D Head=FirstStop(EMeridianService::Port).Pier();
    const FVector Below=At(Head+FVector2D(5.,0.),-1.);
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(PierFenderTest),false,Boat);
    for (auto Channel : {ECC_PhysicsBody,ECC_Pawn})
    {
        const bool Hit=World->SweepTestByChannel(Below-FVector(0,400,0),Below+FVector(0,220,0),
            FQuat::Identity,Channel,FCollisionShape::MakeSphere(24.),Query);
        TestEqual(TEXT("Only vessels collide with the pier between piles in a trough"),Hit,Channel==ECC_PhysicsBody);
    }
    auto* Hull=CastChecked<UPrimitiveComponent>(Boat->GetRootComponent());
    const FTransform Original=Boat->GetActorTransform();
    const FVector Speed=Boat->GetVelocity(), Spin=Hull->GetPhysicsAngularVelocityInRadians();
    auto& Walker=Boat->Explorer();
    if (!Walker.Away()) Boat->ToggleExplorer();
    ON_SCOPE_EXIT {
        if (Walker.Away()) Boat->ToggleExplorer();
        Boat->SetActorTransform(Original,false,nullptr,ETeleportType::TeleportPhysics);
        Hull->SetPhysicsLinearVelocity(Speed);
        Hull->SetPhysicsAngularVelocityInRadians(Spin);
    };
    Boat->SetActorLocationAndRotation(At(Head-FVector2D(0.,PierHalfWidth+3.42),0.),
        FRotator::ZeroRotator,false,nullptr,ETeleportType::TeleportPhysics);
    Hull->SetPhysicsLinearVelocity(FVector::ZeroVector);
    Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
    Walker.BoardAtHelm(*Boat);
    Walker.SetMovement({0.,1.},false,false,false);
    for (int32 I=0;I<3;++I) Walker.Advance(*Boat,1.f/60);
    Walker.Jump();
    for (int32 I=0;I<90;++I)
    {
        if (I==36) Walker.ClearInput();
        Walker.Advance(*Boat,1.f/60);
    }
    const FVector Foot=Walker.ShoreFooting();
    AddInfo(FString::Printf(TEXT("Landing %s, eye offset %.1f cm, mode %d"),
        *LocalXY(Foot).ToString(),Walker.GetComponentLocation().Z-Foot.Z,int32(Walker.Mode())));
    TestTrue(TEXT("Jump from the deck lands standing on timber without using E"),
        Walker.Mode()==ESkipperMode::Shore && FMath::Abs(Foot.Z-VisitorDeckM*100.)<2. &&
        Walker.GetComponentLocation().Z-Foot.Z>158. && !Walker.ShowAirGauge());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianPierImpact,"Sailing.Meridian.PierImpact",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianPierImpact::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Boat=World ? Cast<ASailingYachtPawn>(UGameplayStatics::GetPlayerPawn(World,0)) : nullptr;
    if (!Boat || !Boat->Meridian()) return false;
    auto* Hull=CastChecked<UPrimitiveComponent>(Boat->GetRootComponent());
    const FTransform Original=Boat->GetActorTransform();
    const FVector Speed=Boat->GetVelocity(), Spin=Hull->GetPhysicsAngularVelocityInRadians();
    const FVector Edge=At(FirstStop(EMeridianService::Port).Pier()-FVector2D(0.,PierHalfWidth),0.);
    const double Length=Sailing::HullHalfLengthM*100.;
    const auto& PierMap=*Boat->ShoreGeometry();
    const FVector Contact=(Edge-FVector(0.,Length,0.))*.01;
    TestTrue(TEXT("The bow overlaps the pier steering zone"), PierMap.ByPier(FVector2D(Contact)));
    TestFalse(TEXT("The approach still uses normal sailing controls"), PierMap.ByPier(FVector2D(Contact)-FVector2D(0.,30.)));
    for (const double Gear : {-1.,1.})
    {
        const FVector Alongside=Edge*.01-FVector(0.,Sailing::HullHalfBeamM+.02,0.);
        Sailing::FRigidState State{Alongside,Alongside,FQuat::Identity,FVector::ZeroVector,FVector::ZeroVector};
        Sailing::FHelm Helm;
        Helm.bByPier=Helm.bEngineOn=true;
        Helm.Throttle=Gear;
        auto Loads=Sailing::CalculateLoads(State,Helm,0.,0.);
        Sailing::FShoreGuard Guard;
        Guard.Constrain(PierMap,State,Helm,1./60.,Loads);
        TestTrue(TEXT("Power clears the fender and retains thrust in the selected gear"),
            Loads.ForceN.Y< -1000. && Gear*Loads.ForceN.X>4000.);
    }
    for (const double Throttle : {0.,.5,-.5})
    {
        Sailing::FHelm Helm;
        Helm.bByPier=PierMap.ByPier(FVector2D(Contact));
        Helm.bEngineOn=Throttle!=0.;
        Helm.Throttle=Throttle;
        Sailing::FRigidState State{Contact,Contact,FRotator(0,90,0).Quaternion(),{0.,-.6,0.},FVector::ZeroVector};
        for (const double Rudder : {-1.,1.})
        {
            Helm.Rudder=Rudder;
            auto Loads=Sailing::CalculateLoads(State,Helm,0.,0.);
            Sailing::FShoreGuard Guard;
            Guard.Constrain(PierMap,State,Helm,1./60.,Loads);
            TestTrue(TEXT("Only a selected reverse gear reverses helm response on rebound"),
                Rudder*Loads.TorqueNm.Z*(Throttle<0. ? -1. : 1.)>0.);
        }
    }
    // Drive straight at the timber in a trough, with real Chaos steps and no mooring.
    Boat->SetActorLocationAndRotation(Edge-FVector(0.,Length+160.,60.),FRotator(0,90,0),
        false,nullptr,ETeleportType::TeleportPhysics);
    Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
    Hull->SetPhysicsLinearVelocity(FVector(0,800,0));
    const double End=World->GetTimeSeconds()+1.2;
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=,this, Closest=DBL_MAX]() mutable
    {
        Closest=FMath::Min(Closest,Edge.Y-Boat->GetActorLocation().Y-Length);
        if (World->GetTimeSeconds()<End) return false;
        AddInfo(FString::Printf(TEXT("Closest bow clearance at 8 m/s: %.1f cm"),Closest));
        TestTrue(TEXT("The bow reaches the pier and stays on the seaward side"),Closest<40. && Closest>-20.);
        Boat->SetActorTransform(Original,false,nullptr,ETeleportType::TeleportPhysics);
        Hull->SetPhysicsLinearVelocity(Speed);
        Hull->SetPhysicsAngularVelocityInRadians(Spin);
        return true;
    }));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianHouseWalk,"Sailing.Meridian.HouseWalk",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::NonNullRHI|EAutomationTestFlags::EngineFilter)

bool FMeridianHouseWalk::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!Yacht || !Yacht->Meridian()) return false;
    auto& Explorer=Yacht->Explorer();
    if (!Explorer.Away()) Yacht->ToggleExplorer();
    ON_SCOPE_EXIT { Explorer.ClearInput(); if (Explorer.Away()) Yacht->ToggleExplorer(); };
    TInlineComponentArray<UStaticMeshComponent*> Meshes(Yacht->Meridian());
    int32 Count=0, Casters=0;
    for (auto* Door : Meshes)
    {
        const UStaticMesh* Mesh=Door->GetStaticMesh();
        if (!Mesh) continue;
        const FName Name=Mesh->GetFName();
        if (Door->bCastHiddenShadow && Mesh->GetPathName().Contains(TEXT("/IslandHouses/"))) ++Casters;
        const bool Pilot=Name==TEXT("SM_PilotHouseFrontDoor");
        const bool Modern=Name==TEXT("SM_M15_FrontDoor");
        if (!Pilot && !Modern && Name!=TEXT("SM_SuppliedHausDoor")) continue;
        ++Count;
        const FVector In=Door->GetRightVector();
        const FVector Threshold=Door->GetComponentLocation()+Door->GetForwardVector()*(Pilot ? -42.1 : Modern ? 73.75 : 42.765);
        const FVector Porch=Threshold-In*150.;
        FHitResult Floor;
        const FString Id=Mesh->GetName()+TEXT(" at ")+LocalXY(Threshold).ToString();
        if (!TestTrue(Id+TEXT(" has a dry approach"),World->LineTraceSingleByChannel(Floor,
            Porch+FVector(0,0,45),Porch-FVector(0,0,95),ECC_Visibility))) continue;
        Explorer.Arrive(*Yacht,Floor.ImpactPoint,true);
        const FRotator View=Explorer.GetComponentRotation();
        Explorer.Look(FMath::FindDeltaAngleDegrees(View.Yaw,In.Rotation().Yaw)/.13,-View.Pitch/.13);
        if (!TestEqual(Id+TEXT(" offers entry"),Explorer.Prompt(*Yacht),FString(TEXT("E   Open door")))) continue;
        const auto Tap=[&]()
        {
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::E,IE_Pressed,1.f));
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::E,IE_Released,0.f));
        };
        Tap();
        for (double Direction : {1.,-1.})
        {
            Explorer.SetMovement({Direction,0.},false,false,false);
            for (int32 Frame=0;Frame<120;++Frame)
            {
                Explorer.Advance(*Yacht,1.f/60.f);
                if (Direction*FVector::DotProduct(Explorer.ShoreFooting()-Threshold,In)>(Direction>0. ? 65. : 135.)) break;
            }
            Explorer.ClearInput();
            const double Travel=Direction*FVector::DotProduct(Explorer.ShoreFooting()-Threshold,In);
            TestTrue(Id+FString::Printf(TEXT(" crosses threshold (%+.0f, %.1f cm)"),Direction,Travel),
                Explorer.Mode()==ESkipperMode::Shore && Travel>60.);
        }
        if (Explorer.Prompt(*Yacht)==TEXT("E   Close door")) Tap();
        TestTrue(Id+TEXT(" closes again"),Door->GetRightVector().Equals(In,.001));
    }
    TestEqual(TEXT("All seven homes have usable front doors"),Count,7);
    TestEqual(TEXT("Every shell and interior has a single shadow caster"),Casters,14);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianPierApproach,"Sailing.Meridian.PierApproach",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianPierApproach::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Boat=World ? Cast<ASailingYachtPawn>(UGameplayStatics::GetPlayerPawn(World,0)) : nullptr;
    if (!Boat || !Boat->Meridian() || Boat->Explorer().Away()) return false;
    auto* Hull=CastChecked<UPrimitiveComponent>(Boat->GetRootComponent());
    const FTransform Original=Boat->GetActorTransform();
    const FVector Speed=Boat->GetVelocity(), Spin=Hull->GetPhysicsAngularVelocityInRadians();
    Hull->SetPhysicsLinearVelocity(FVector::ZeroVector);
    Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
    int32 Count=0;
    for (int32 I=0; I<Cays().Num(); ++I)
    {
        if (!Cays()[I].HasPier()) continue;
        for (double Side : {-1.,1.})
        {
            const FVector2D BowIn=BerthCenter(I)+FVector2D(5.*Side,-2.42);
            Boat->SetActorLocationAndRotation(FVector(BowIn,.05)*100.,FRotator(0.,90.+33.*Side,0.),
                false,nullptr,ETeleportType::TeleportPhysics);
            TestTrue(FString::Printf(TEXT("Bow-in approach at %s, side %.0f offers E"),Cays()[I].Name,Side),
                Boat->Meridian()->HelmPrompt(*Boat).StartsWith(TEXT("E ")));
            ++Count;
        }
    }
    AddInfo(FString::Printf(TEXT("Checked %d angled approaches"),Count));
    Boat->SetActorTransform(Original,false,nullptr,ETeleportType::TeleportPhysics);
    Hull->SetPhysicsLinearVelocity(Speed);
    Hull->SetPhysicsAngularVelocityInRadians(Spin);
    return Count>0;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianPierDeparture,"Sailing.Meridian.PierDeparture",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianPierDeparture::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Boat=World ? Cast<ASailingYachtPawn>(UGameplayStatics::GetPlayerPawn(World,0)) : nullptr;
    if (!Boat || !Boat->Meridian() || Boat->Explorer().Away() || Boat->ReadHelm().Mooring.Active()) return false;
    auto* Hull=CastChecked<UPrimitiveComponent>(Boat->GetRootComponent());
    const FTransform Original=Boat->GetActorTransform();
    const FVector Speed=Boat->GetVelocity(), Spin=Hull->GetPhysicsAngularVelocityInRadians();
    const auto Helm=Boat->ReadHelm();
    const FVector Edge=At(FirstStop(EMeridianService::Port).Pier()-FVector2D(0.,PierHalfWidth),0.);
    const FVector Start=Edge-FVector(0.,Sailing::HullHalfBeamM*100.+2.,0.);
    const auto Depart=[=](double Gear)
    {
        Boat->SetActorLocationAndRotation(Start,FRotator::ZeroRotator,false,nullptr,ETeleportType::TeleportPhysics);
        Hull->SetPhysicsLinearVelocity(FVector::ZeroVector);
        Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
        Boat->SetRudder(0.);
        Boat->SetEngineRunning(true);
        Boat->SetThrottle(Gear);
        Hull->WakeRigidBody();
    };
    Depart(1.);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=,this,Gear=1.,End=World->GetTimeSeconds()+2.]() mutable
    {
        if (World->GetTimeSeconds()<End) return false;
        const double Travel=Gear*(Boat->GetActorLocation().X-Start.X);
        const double Gap=Edge.Y-Boat->GetActorLocation().Y-Sailing::HullHalfBeamM*100.;
        const double Surge=Gear*Boat->GetVelocity().X;
        AddInfo(FString::Printf(TEXT("Gear %.0f after 2s: %.1f cm, %.1f cm/s, clearance %.1f cm"),Gear,Travel,Surge,Gap));
        TestTrue(TEXT("Both gears accelerate alongside and clear the fenders"),Travel>50. && Surge>55. && Gap>15.);
        if (Gear>0.)
        {
            Gear=-1.;
            Depart(Gear);
            End=World->GetTimeSeconds()+2.;
            return false;
        }
        Boat->SetEngineRunning(Helm.bEngineOn);
        Boat->SetThrottle(Helm.Throttle);
        Boat->SetRudder(Helm.Rudder);
        Boat->SetActorTransform(Original,false,nullptr,ETeleportType::TeleportPhysics);
        Hull->SetPhysicsLinearVelocity(Speed);
        Hull->SetPhysicsAngularVelocityInRadians(Spin);
        return true;
    }));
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
    Rails.RemoveAll([](auto* Mesh){return !Mesh->ComponentHasTag(TEXT("PierLadder"));});
    int32 PierCount=0;
    for (const auto& Cay : Cays()) PierCount+=Cay.HasPier();
    if (!TestEqual(TEXT("Every wooden pier has a ladder"),Rails.Num(),PierCount)) return false;
    for (auto* Rail : Rails)
    {
        const FTransform Frame=Rail->GetComponentTransform();
        const auto AtRail=[&](FVector Local){return Frame.TransformPositionNoScale(Local);};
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
        if (Rail==Rails[0])
        {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::I,IE_Pressed,1.f));
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::I,IE_Released,0.f));
            if (!TestTrue(TEXT("Both hands stay on the rails"),PC->GetPanel()==ESailingPanel::None && Explorer.Climbing())) return false;
        }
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
    }
    return true;
}

// Exercise the rendered hands through the normal player tick as well as the
// synchronous per-pier traversal. Optional captures use the phone review path.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianHandView,"Sailing.Meridian.HandView",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::NonNullRHI|EAutomationTestFlags::EngineFilter)
bool FMeridianHandView::RunTest(const FString&)
{
    auto* World=GEngine->GetCurrentPlayWorld();
    auto* PC=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Boat=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestTrue(TEXT("Run on volatile Coral Pass"),Boat && Boat->Meridian() &&
        FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))) return false;
    auto* Rail=Boat->Meridian()->FindComponentByTag(UProceduralMeshComponent::StaticClass(),TEXT("PierLadder"));
    if (!TestNotNull(TEXT("Pier ladder"),Rail)) return false;
    const auto Frame=CastChecked<UProceduralMeshComponent>(Rail)->GetComponentTransform();
    FVector Water=Frame.TransformPositionNoScale({-110,0,0});
    Water.Z=100.*Boat->RenderedSurfaceHeightM(FVector2D(Water)*.01)+6.;
    auto& Explorer=Boat->Explorer();
    if (!Explorer.Away()) Boat->ToggleExplorer();
    Explorer.Arrive(*Boat,Water,false);
    Explorer.SetWorldRotation(Frame.Rotator());
    PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::E,IE_Pressed,1.f));
    PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::E,IE_Released,0.f));
    TestTrue(TEXT("Hands take hold"),Explorer.Climbing());
    FString Dir;
    FParse::Value(FCommandLine::Get(),TEXT("SailingPhoneShots="),Dir);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=,this,Last=0,Start=World->GetTimeSeconds()]() mutable
    {
        const double Time=World->GetTimeSeconds()-Start;
        if (Boat->Explorer().Climbing() && Time<8.)
        {
            if (!Dir.IsEmpty() && Last<4 && Time>.43+Last*.61)
                FScreenshotRequest::RequestScreenshot(Dir/FString::Printf(TEXT("Rail%d.png"),++Last),false,false);
            return false;
        }
        TestTrue(TEXT("Hands release on the pier"),Boat->Explorer().Mode()==ESkipperMode::Shore);
        if (Boat->Explorer().Away()) Boat->ToggleExplorer();
        return true;
    }));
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
    const FVector2D Head=FirstStop(EMeridianService::Port).Pier();
    const FVector2D Jetty=Head+FVector2D(1.6,17.);
    for (const FVector2D Edge : {Head+FVector2D(5.,-PierHalfWidth),Jetty})
    {
        const bool bHead=Edge!=Jetty;
        const FVector2D Inland=bHead ? FVector2D(0.,1.) : FVector2D(-1.,0.);
        Swim(Edge-Inland*.89,bHead ? 90. : 180.);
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

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianShoreMantle,"Sailing.Meridian.ShoreMantle",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianShoreMantle::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Boat=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("Coral Pass is running"),Boat ? Boat->Meridian() : nullptr)) return false;
    auto& Explorer=Boat->Explorer();
    if (!Explorer.Away()) Boat->ToggleExplorer();
    ON_SCOPE_EXIT { Player->FlushPressedKeys(); if (Explorer.Away()) Boat->ToggleExplorer(); };

    const auto Key=[&](FKey Input,bool bDown)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Input,bDown ? IE_Pressed : IE_Released,bDown ? 1.f : 0.f));
        // Deliver the release before a second synthetic press in the same world frame.
        if (!bDown && Input!=EKeys::SpaceBar) Player->PlayerTick(1.f/60.f);
    };
    const auto Place=[&](FVector Feet,double Yaw)
    {
        Player->FlushPressedKeys();
        Explorer.Arrive(*Boat,Feet,true);
        const FRotator View=Explorer.GetComponentRotation();
        Explorer.Look(FMath::FindDeltaAngleDegrees(View.Yaw,Yaw)/.13,-View.Pitch/.13);
    };
    const auto Step=[&]
    {
        Player->PlayerTick(1.f/60.f);
        Explorer.Advance(*Boat,1.f/60.f);
    };
    const auto Jump=[&]{ Key(EKeys::SpaceBar,true); Key(EKeys::SpaceBar,false); };
    const auto TryJump=[&](FKey Toward)
    {
        Key(Toward,true);
        Jump();
        for (int32 I=0; I<30 && Explorer.Mode()!=ESkipperMode::PierMantle; ++I) Step();
        Key(Toward,false);
        return Explorer.Mode()==ESkipperMode::PierMantle;
    };

    // The fixture is clear of the existing Coral Pass terrain and buildings.
    const FVector Base=At({-155.,-545.},34.);
    TArray<AActor*,TInlineAllocator<7>> Fixture;
    ON_SCOPE_EXIT { for (auto* Actor : Fixture) Actor->Destroy(); };
    const auto MakeBox=[&](FVector Centre,FVector Extent)
    {
        auto* Actor=World->SpawnActor<AActor>();
        Fixture.Add(Actor);
        auto* Mesh=NewObject<UBoxComponent>(Actor);
        Actor->SetRootComponent(Mesh);
        Mesh->InitBoxExtent(Extent);
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));
        Mesh->RegisterComponent();
        Actor->SetActorLocation(Base+Centre);
        return Mesh;
    };
    auto* FixtureFloor=MakeBox({0,0,-25},{800,500,25});
    auto* Ledge=MakeBox({150,0,70},{150,110,70});
    const FVector FixtureApproach=Base+FVector(-89.,0,0);
    Place(FixtureApproach,0.);
    Key(EKeys::W,true);
    bool bWalkedIntoMantle=false;
    for (int32 I=0; I<28; ++I)
    {
        Step();
        bWalkedIntoMantle|=Explorer.Mode()==ESkipperMode::PierMantle;
    }
    Key(EKeys::W,false);
    TestTrue(TEXT("Walking into a dry facade neither climbs nor passes it"),
        !bWalkedIntoMantle && Explorer.Mode()==ESkipperMode::Shore && Explorer.ShoreFooting().X<Base.X);

    Place(FixtureApproach,90.);
    if (!TestTrue(TEXT("A Space jump toward the dry ledge with A grabs it sideways"),TryJump(EKeys::A))) return false;
    auto* Hands=Cast<UProceduralMeshComponent>(Boat->FindComponentByTag(UProceduralMeshComponent::StaticClass(),TEXT("ClimbingHands")));
    if (!TestTrue(TEXT("The dry jump uses the visible climbing hands"),Hands && Hands->IsVisible() &&
        Hands->GetProcMeshSection(0))) return false;
    const auto InitialHand=Hands->GetProcMeshSection(0)->ProcVertexBuffer[0].Position;
    const double InitialPitch=Explorer.GetComponentRotation().Pitch;
    double Tilt=0., LargestStep=0.;
    FVector LastEye=Explorer.GetComponentLocation();
    for (int32 I=0; I<105 && Explorer.Mode()==ESkipperMode::PierMantle; ++I)
    {
        Step();
        Tilt=FMath::Max(Tilt,FMath::Abs(Explorer.GetComponentRotation().Pitch-InitialPitch));
        LargestStep=FMath::Max(LargestStep,FVector::Dist(LastEye,Explorer.GetComponentLocation()));
        LastEye=Explorer.GetComponentLocation();
    }
    TestTrue(TEXT("Hands and camera animate on the dry ledge without a positional snap"),Tilt>20. &&
        LargestStep<18. && !InitialHand.Equals(Hands->GetProcMeshSection(0)->ProcVertexBuffer[0].Position,1.));
    TestTrue(TEXT("The dry ledge supports the player after the hands release"),
        Explorer.StandingOn(*Ledge) && !Hands->IsVisible() && Explorer.ShoreFooting().Equals(Base+FVector(73.,0,140.),3.));

    auto* Ceiling=MakeBox({89.,0,278.},{68.,100.,12.});
    Place(FixtureApproach,0.);
    TestFalse(TEXT("The same ledge rejects a grab under a low ceiling"),TryJump(EKeys::W));
    TestTrue(TEXT("The ceiling keeps the player on the approach side"),Explorer.ShoreFooting().X<Base.X);
    Ceiling->SetCollisionEnabled(ECollisionEnabled::NoCollision);

    auto* HandObstruction=MakeBox({-4.,27.,145.},{9.,2.,11.});
    Place(FixtureApproach,0.);
    TestFalse(TEXT("A protrusion in the hand path stops the grab while the standing area is open"),TryJump(EKeys::W));
    HandObstruction->SetCollisionEnabled(ECollisionEnabled::NoCollision);

    Place(FixtureApproach,0.);
    if (!TestTrue(TEXT("The dry ledge is available once the obstructions are removed"),TryJump(EKeys::W))) return false;
    for (int32 I=0; I<26; ++I) Step();
    Ledge->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Step();
    TestTrue(TEXT("Losing the dry support drops the player into shore movement"),Explorer.Mode()==ESkipperMode::Shore &&
        !Hands->IsVisible());
    for (int32 I=0; I<60; ++I) Step();
    TestTrue(TEXT("The player recovers on the ground below the vanished ledge"),
        Explorer.Mode()==ESkipperMode::Shore && FMath::IsNearlyEqual(Explorer.ShoreFooting().Z,Base.Z,2.));

    const FVector Flat=Base+FVector(-190.,240.,0.);
    Place(Flat,0.);
    Jump();
    double Apex=0.;
    for (int32 I=0; I<65; ++I)
    {
        Step();
        Apex=FMath::Max(Apex,Explorer.ShoreFooting().Z-Flat.Z);
    }
    TestTrue(TEXT("An ordinary Space jump reaches its usual apex and lands normally on flat ground"),
        Apex>80. && Apex<95. && Explorer.Mode()==ESkipperMode::Shore && Explorer.ShoreFooting().Equals(Flat,2.));
    Jump();
    for (int32 I=0; I<48; ++I) Step();
    const double Descending=Explorer.ShoreFooting().Z;
    Jump();
    Step();
    TestTrue(TEXT("An early landing input does not jump in mid-air"),Explorer.ShoreFooting().Z<Descending);
    for (int32 I=0; I<12; ++I) Step();
    TestTrue(TEXT("A jump pressed just before landing fires on ground contact"),Explorer.ShoreFooting().Z>Flat.Z+30.);

    // Same 60 Hz controller and floor for each run-up. Add a take-off
    // platform for the drops and time the first actual floor contact.
    for (const double Drop : {0.,75.,150.})
    {
        auto* Platform=Drop>0. ? MakeBox({-550.,370.,Drop*.5},{210.,90.,Drop*.5}) : nullptr;
        for (const bool Sprint : {false,true})
        {
            Place(Base+FVector(-735.,370.,Drop),0.);
            Key(EKeys::LeftShift,Sprint);
            Key(EKeys::W,true);
            for (int32 N=0; N<120 && Explorer.ShoreFooting().X<Base.X-370.; ++N) Step();
            const FVector Launch=Explorer.ShoreFooting();
            Jump();
            int32 Frames=0;
            do { Step(); ++Frames; } while (Frames<100 && !Explorer.StandingOn(*FixtureFloor));
            const double Distance=FVector::Dist2D(Launch,Explorer.ShoreFooting())*.01;
            const double Time=Frames/60.;
            AddInfo(FString::Printf(TEXT("Shore jump %s from %.2f m: %.3f s, %.2f m"),
                Sprint ? TEXT("run") : TEXT("walk"),Drop*.01,Time,Distance));
            const double Vz=Sprint ? 3.18 : 4.26;
            TestTrue(TEXT("Flight time follows gravity at this height"),
                FMath::Abs(Time-(Vz+FMath::Sqrt(Vz*Vz+2.*9.81*Drop*.01))/9.81)<.05);
            TestTrue(TEXT("Flight respects take-off pace"),FMath::Abs(Distance-Time*(Sprint ? 8.64 : 3.6))<.25);
            Key(EKeys::W,false);
            Key(EKeys::LeftShift,false);
        }
        if (Platform) Platform->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }

    auto* StepTop=MakeBox({90.,-252.,17.},{90.,65.,17.});
    auto* StepRoof=MakeBox({94.,-252.,196.},{120.,65.,10.});
    const FVector StepStart=Base+FVector(-72.,-252.,0.);
    const auto WalkFor=[&](int32 Frames)
    {
        Key(EKeys::W,true);
        for (int32 I=0; I<Frames; ++I) Step();
        Key(EKeys::W,false);
    };
    Place(StepStart,0.);
    WalkFor(24);
    TestTrue(TEXT("Walking refuses a low step when stepping up would hit the roof"),
        Explorer.ShoreFooting().X<=Base.X && FMath::IsNearlyEqual(Explorer.ShoreFooting().Z,Base.Z,2.));
    StepRoof->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Place(StepStart,0.);
    WalkFor(21);
    TestTrue(TEXT("The same height is an ordinary walkable step with headroom"),Explorer.StandingOn(*StepTop));

    auto* Ramp=MakeBox({190.,315.,100.},{160.,62.,9.});
    Ramp->SetWorldRotation(FRotator(-12.,0.,0.));
    const FVector TopOfSlope=Ramp->GetComponentTransform().TransformPosition({45.,0.,9.});
    Place(TopOfSlope,0.);
    Key(EKeys::W,true);
    bool bDescendedOnRamp=false, bFell=false, bRebounded=false;
    for (int32 I=0; I<70 && !bFell; ++I)
    {
        Step();
        bDescendedOnRamp|=Explorer.StandingOn(*Ramp) && Explorer.ShoreFooting().Z<TopOfSlope.Z-9.;
        if (bDescendedOnRamp && !Explorer.StandingOn(*Ramp) && Explorer.ShoreFooting().Z>Base.Z+35.)
        {
            bFell=true;
            const double BeforeJump=Explorer.ShoreFooting().Z;
            Jump();
            Step();
            bRebounded=Explorer.ShoreFooting().Z>BeforeJump+.5 || Explorer.Mode()==ESkipperMode::PierMantle;
        }
    }
    Key(EKeys::W,false);
    for (int32 I=0; I<70; ++I) Step();
    TestTrue(TEXT("A descent keeps footing until the lip, then becomes a fall without an extra jump"),
        bDescendedOnRamp && bFell && !bRebounded);
    TestTrue(TEXT("The controlled drop settles on the level below"),
        Explorer.StandingOn(*FixtureFloor) && FMath::IsNearlyEqual(Explorer.ShoreFooting().Z,Base.Z,2.));

    // Walk and jump from the higher eastern terrain on the existing island.
    const auto& Tower=FirstStop(EMeridianService::Gallery);
    const FVector2D Edge=Tower.Centre+FVector2D(Tower.TowerSize.X*.5,2.);
    const double PlinthZ=Tower.TowerHeights().Y+.16;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(GlassCayMantle),true,Boat);
    const FVector2D StartEast=Edge+FVector2D(5.,0.);
    FHitResult Ground, Facade;
    if (!TestTrue(TEXT("The Glass Cay approach starts on the existing island terrain"),
        World->LineTraceSingleByChannel(Ground,At(StartEast,PlinthZ+2.),At(StartEast,0.),ECC_Visibility,Query) &&
        Ground.GetComponent() && Ground.GetComponent()->ComponentHasTag(TEXT("IslandTerrain")))) return false;
    Place(Ground.ImpactPoint,180.);
    const double EdgeX=At(Edge).X;
    Key(EKeys::W,true);
    for (int32 I=0; I<90 && Explorer.ShoreFooting().X>EdgeX+91.; ++I) Step();
    Key(EKeys::W,false);
    const FVector ApproachFoot=Explorer.ShoreFooting();
    const FVector Chest=ApproachFoot+FVector(0,0,100.);
    if (!TestTrue(TEXT("W walks to within jumping range of the real east plinth"),
        ApproachFoot.X>EdgeX && ApproachFoot.X<=EdgeX+96. &&
        World->LineTraceSingleByChannel(Facade,Chest,Chest-FVector(130.,0,0),ECC_Visibility,Query) &&
        Facade.GetActor()==Boat->Meridian())) return false;
    const double Rise=PlinthZ-ApproachFoot.Z*.01;
    AddInfo(FString::Printf(TEXT("Glass Cay east approach: concrete lip %.2f m above the player's feet"),Rise));
    if (!TestTrue(TEXT("W and Space take hold of the real eastern ledge"),TryJump(EKeys::W))) return false;
    for (int32 I=0; I<105 && Explorer.Mode()==ESkipperMode::PierMantle; ++I) Step();
    if (!TestTrue(TEXT("The player finishes on the real plinth"),Explorer.Mode()==ESkipperMode::Shore &&
        FMath::IsNearlyEqual(Explorer.ShoreFooting().Z,PlinthZ*100.,3.) && Explorer.ShoreFooting().X<EdgeX-55.))
        return false;
    const FVector OnPlinth=Explorer.ShoreFooting();
    WalkFor(30); // Half a second at the on-foot pace, including acceleration.
    TestTrue(TEXT("W continues along the top without a second grab"),Explorer.Mode()==ESkipperMode::Shore &&
        Explorer.ShoreFooting().X<OnPlinth.X-115. && FMath::IsNearlyEqual(Explorer.ShoreFooting().Z,OnPlinth.Z,3.));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianGlassLift,"Sailing.Meridian.GlassCayLift",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianGlassLift::RunTest(const FString&)
{
    if (!TestTrue(TEXT("Use a volatile Coral Pass profile"),FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile"))))
        return false;
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Boat=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    auto* Island=Boat ? Boat->Meridian() : nullptr;
    if (!TestNotNull(TEXT("Coral Pass is running"),Island)) return false;
    auto& Lift=Island->GlassLift;
    auto* Cabin=Lift.Cabin.Get();
    auto* Floor=Lift.Floor.Get();
    if (!TestTrue(TEXT("Glass Cay starts with a physical cabin at the plinth"),Cabin && Floor && Lift.Stop==0)) return false;
    using EPhase=ASailingMegaIsland::FGlassLift::EPhase;

    auto& Explorer=Boat->Explorer();
    if (!Explorer.Away()) Boat->ToggleExplorer();
    ON_SCOPE_EXIT { Player->FlushPressedKeys(); if (Explorer.Away()) Boat->ToggleExplorer(); };
    const auto Key=[&](FKey Input,bool bDown)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Input,bDown ? IE_Pressed : IE_Released,bDown ? 1.f : 0.f));
    };
    const auto Tap=[&](FKey Input){ Key(Input,true); Key(Input,false); };
    const auto Step=[&](float Dt=1.f/60.f)
    {
        Player->PlayerTick(Dt);
        Island->AdvanceGlassLift(Explorer,Dt);
        Explorer.Advance(*Boat,Dt);
    };
    const auto LookAt=[&](FVector Target)
    {
        const FRotator Current=Explorer.GetComponentRotation();
        const FRotator Wanted=(Target-Explorer.GetComponentLocation()).Rotation();
        Explorer.Look(FMath::FindDeltaAngleDegrees(Current.Yaw,Wanted.Yaw)/.13,(Wanted.Pitch-Current.Pitch)/.13);
    };
    const auto WalkTo=[&](FVector Goal,int32 Frames=600)
    {
        Key(EKeys::W,true);
        for (int32 Frame=0; Frame<Frames && FVector::DistSquared2D(Explorer.ShoreFooting(),Goal)>FMath::Square(13.); ++Frame)
        {
            LookAt({Goal.X,Goal.Y,Explorer.GetComponentLocation().Z});
            Step();
        }
        Key(EKeys::W,false);
        for (int32 Frame=0; Frame<12; ++Frame) Step();
        return FVector::DistSquared2D(Explorer.ShoreFooting(),Goal)<FMath::Square(25.) &&
            FMath::Abs(Explorer.ShoreFooting().Z-Goal.Z)<4.;
    };
    const auto CabinButton=[&]{ return Cabin->GetComponentTransform().TransformPositionNoScale(Lift.CabinButton); };
    const auto AwaitOpen=[&](int32 Stop,bool bRide)
    {
        const double StartZ=Cabin->GetComponentLocation().Z;
        bool bHeldOn=true, bCheckedGate=false;
        for (int32 Frame=0; Frame<490 && (Lift.Stop!=Stop || Lift.Phase!=EPhase::Open); ++Frame)
        {
            Step(.10f);
            if (bRide && Lift.Phase==EPhase::Travelling)
            {
                bHeldOn&=Explorer.StandingOn(*Floor) &&
                    FMath::Abs(Explorer.ShoreFooting().Z-Cabin->GetComponentLocation().Z)<4.;
                if (!bCheckedGate && FMath::Abs(Cabin->GetComponentLocation().Z-StartZ)>500.)
                {
                    const FVector Eye=Cabin->GetComponentLocation()+FVector(0,0,106.);
                    const FCollisionQueryParams Query(SCENE_QUERY_STAT(GlassLiftCabinGate),true,Boat);
                    FHitResult Hit;
                    TestTrue(TEXT("The cabin doors physically block exit between floors"),
                        World->SweepSingleByChannel(Hit,Eye,Eye-FVector(250.,0,0),FQuat::Identity,ECC_Pawn,
                            FCollisionShape::MakeCapsule(23.,65.),Query) &&
                        (Hit.GetComponent()==Lift.CabinDoors[0].Get() || Hit.GetComponent()==Lift.CabinDoors[1].Get()));
                    for (int32 Landing : {0,1})
                    {
                        const FVector Threshold=At(Lift.Stops[Landing])+FVector(-218.,0,106.);
                        FHitResult Gate;
                        TestTrue(TEXT("An empty landing stays guarded while the cabin travels"),
                            World->SweepSingleByChannel(Gate,Threshold,Threshold+FVector(165.,0,0),FQuat::Identity,
                                ECC_Pawn,FCollisionShape::MakeCapsule(23.,65.),Query) &&
                            (Gate.GetComponent()==Lift.LandingDoors[Landing][0].Get() ||
                                Gate.GetComponent()==Lift.LandingDoors[Landing][1].Get()));
                    }
                    bCheckedGate=true;
                }
            }
        }
        if (bRide) TestTrue(TEXT("The moving floor supports the rider throughout the trip"),bHeldOn && bCheckedGate);
        return Lift.Stop==Stop && Lift.Phase==EPhase::Open &&
            FMath::IsNearlyEqual(Cabin->GetComponentLocation().Z,At(Lift.Stops[Stop]).Z,.1);
    };

    const auto& Cay=FirstStop(EMeridianService::Gallery);
    const double Plinth=Cay.TowerHeights().Y+.16, East=Cay.Centre.X+Cay.TowerSize.X*.5;
    const FVector2D LiftFootpathStart(East+.89,Cay.Centre.Y+2.);
    const FCollisionQueryParams GroundQuery(SCENE_QUERY_STAT(GlassLiftApproach),true,Boat);
    FHitResult Ground;
    if (!TestTrue(TEXT("The lift route starts on the real east hillside"),
        World->LineTraceSingleByChannel(Ground,At(LiftFootpathStart,Plinth+.5),At(LiftFootpathStart,0.),ECC_Visibility,GroundQuery) &&
        Ground.GetComponent() && Ground.GetComponent()->ComponentHasTag(TEXT("IslandTerrain")))) return false;
    Explorer.Arrive(*Boat,Ground.ImpactPoint,true);
    LookAt(Explorer.GetComponentLocation()-FVector(100,0,0));
    Key(EKeys::W,true);
    Tap(EKeys::SpaceBar);
    for (int32 I=0; I<36 && Explorer.Mode()!=ESkipperMode::PierMantle; ++I) Step();
    Key(EKeys::W,false);
    if (!TestTrue(TEXT("W and Space reach the actual east plinth"),Explorer.Mode()==ESkipperMode::PierMantle)) return false;
    for (int32 I=0; I<100 && Explorer.Mode()==ESkipperMode::PierMantle; ++I) Step();
    if (!TestTrue(TEXT("The route arrives on the existing plinth"),Explorer.Mode()==ESkipperMode::Shore &&
        FMath::IsNearlyEqual(Explorer.ShoreFooting().Z,Plinth*100.,4.))) return false;

    const FVector Lower=At(Lift.Stops[0]), Upper=At(Lift.Stops[1]);
    const double TurningX=At({East-2.65,Cay.Centre.Y},Plinth).X;
    Tap(EKeys::C); // Walk slowly enough to stop precisely beside the controls.
    if (!TestTrue(TEXT("Walking from the east plinth reaches the cabin through the open gate"),
        WalkTo({TurningX,Explorer.ShoreFooting().Y,Lower.Z}) && WalkTo({TurningX,Lower.Y,Lower.Z}) &&
        WalkTo(Lower-FVector(64.,0,0)) && Explorer.StandingOn(*Floor))) return false;
    LookAt(CabinButton());
    Tap(EKeys::E);
    if (!TestTrue(TEXT("E on the cabin control begins closing the doors"),Lift.Phase==EPhase::Closing)) return false;
    Key(EKeys::S,true);
    for (int32 I=0; I<30 && Lift.Phase==EPhase::Closing; ++I) Step();
    Key(EKeys::S,false);
    if (!TestTrue(TEXT("Moving back into the doorway reopens it without departure"),Lift.Phase==EPhase::Opening &&
        FMath::IsNearlyEqual(Cabin->GetComponentLocation().Z,Lower.Z,.1))) return false;
    if (!TestTrue(TEXT("The interrupted trip leaves the cabin available to board again"),AwaitOpen(0,false) && WalkTo(Lower)))
        return false;

    LookAt(CabinButton());
    Tap(EKeys::E);
    Tap(EKeys::E);
    if (!TestTrue(TEXT("One E request takes the rider to roof level"),AwaitOpen(1,true))) return false;
    const FVector RoofPlatform=Upper-FVector((ASailingMegaIsland::FGlassLift::HalfLength+
        ASailingMegaIsland::FGlassLift::BridgeLength+1.20)*100.,0,0);
    if (!TestTrue(TEXT("The rider can walk across the bridge onto the roof landing and back"),
        WalkTo(RoofPlatform) && !Explorer.StandingOn(*Floor) && WalkTo(Upper) && Explorer.StandingOn(*Floor)))
        return false;
    LookAt(CabinButton());
    Tap(EKeys::E);
    if (!TestTrue(TEXT("E returns the rider to the plinth"),AwaitOpen(0,true))) return false;
    if (!TestTrue(TEXT("The lower landing can be exited on foot"),WalkTo({TurningX,Lower.Y,Lower.Z}) &&
        !Explorer.StandingOn(*Floor))) return false;

    // Stage at the other landing to exercise an empty call at each end.
    for (int32 Stop : {1,0})
    {
        const FVector Level=At(Lift.Stops[Stop]);
        Explorer.Arrive(*Boat,Level-FVector(220.,0,0),true);
        LookAt(Lift.CallButtons[Stop]);
        Tap(EKeys::E);
        Tap(EKeys::E);
        if (!TestTrue(TEXT("Repeated E queues one empty call from the other landing"),Lift.PendingCall==Stop &&
            AwaitOpen(Stop,false))) return false;
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianSkylineTest,"Sailing.Meridian.Skyline",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMeridianSkylineTest::RunTest(const FString&)
{
    TSet<FName> Placed;
    for (const auto& Lot : Cays())
    {
        if (!Lot.TowerMesh) continue;
        for (const auto& Other : Cays())
        {
            if (&Other==&Lot || !Other.TowerMesh) continue;
            const double IslandReach=1.36*Lot.Radii.GetMax();
            const double FacadeReach=.5*FVector2D(Other.TowerSize).Size();
            TestTrue(TEXT("No landmark is in view from another tower island"),
                FVector2D::Distance(Lot.Centre,Other.Centre)>FMath::Max(1650.,LandmarkDrawDistanceM+IslandReach+FacadeReach));
        }
        const auto Ground=SampleCoast(OriginM+Lot.Centre);
        TestTrue(TEXT("Relocated islands are in the shared shoaling survey"),Ground.Coverage>.99 && Ground.GroundM>0.);
        const FName Name(Lot.TowerMesh);
        TestFalse(TEXT("Each skyline shell occupies exactly one lot"),Placed.Contains(Name));
        Placed.Add(Name);
        const FString Path=FString::Printf(TEXT("/Game/MegaIsland/Meshes/SM_%s"),Lot.TowerMesh);
        auto* Mesh=LoadObject<UStaticMesh>(nullptr,*Path);
        if (!TestNotNull(Path,Mesh)) continue;
        TestTrue(TEXT("The mesh retains intact geometry on raster and ray-tracing fallbacks"),
            Mesh->GetNaniteSettings().bEnabled && Mesh->GetNaniteSettings().FallbackPercentTriangles==1.f);
        TestTrue(TEXT("The authored facade is solid"),Mesh->GetBodySetup() &&
            Mesh->GetBodySetup()->CollisionTraceFlag==CTF_UseComplexAsSimple);
        double Height=Mesh->GetBoundingBox().GetSize().Z*.01;
        TestTrue(TEXT("The shell matches its building height"),Height>45. && Lot.TowerSize.Z>45.);
        for (const auto& Slot : Mesh->GetStaticMaterials())
            TestTrue(TEXT("Every visible architectural slot has a skyline finish"),Slot.MaterialInterface &&
                Slot.MaterialInterface->GetName().StartsWith(TEXT("M_sky_")));
    }
    TestEqual(TEXT("Three different landmark buildings occupy three islands"),Placed.Num(),3);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianSurveyTest,"Sailing.Meridian.Survey",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMeridianSurveyTest::RunTest(const FString&)
{
    TestEqual(TEXT("The coast field has its complete set of quantized samples"),CoastTexels().Num(),FieldWidth*FieldWidth);
    TSet<FString> Names;
    for (int32 I=0; I<Cays().Num(); ++I)
    {
        const auto& Cay=Cays()[I];
        Names.Add(Cay.Name);
        TestTrue(Cay.Name,SampleCoast(OriginM+Cay.Centre).GroundM>1.);
        for (int32 Angle=0; Angle<12; ++Angle)
        {
            const double A=Angle*UE_TWO_PI/12.;
            TestTrue(TEXT("The shared waterline follows the visible island"),
                FMath::Abs(SampleCoast(OriginM+Cay.Rim(A)).GroundM)<.28);
        }
        if (!Cay.HasPier()) continue;
        const FVector2D P=BerthCenter(I);
        TestTrue(Cay.Name,SampleCoast(P).GroundM< -3. && Sailing::InPortWater(P));
    }
    TestEqual(TEXT("Every new island has a distinct name"),Names.Num(),33);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianPierWater,"Sailing.Meridian.PierWater",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMeridianPierWater::RunTest(const FString&)
{
    double Highest=-DBL_MAX, Lowest=DBL_MAX;
    const auto Check=[&](FVector2D P) {
        for (float Scale : {1.f,Sailing::HurricaneSeaScale})
            for (int32 I=0; I<80; ++I)
            {
                const double Z=Sailing::SeaHeight(P,{I*.375f,Scale},true);
                Highest=FMath::Max(Highest,Z);
                Lowest=FMath::Min(Lowest,Z);
            }
    };
    for (const auto& Cay : Cays())
    {
        if (!Cay.HasPier()) continue;
        const FVector2D Head=OriginM+Cay.Pier();
        for (double Side : {-1.,1.})
        {
            for (double X : {-PierHalfLength,0.,PierHalfLength}) Check(Head+FVector2D(X,Side*PierHalfWidth));
            for (double Y : {6.,18.,24.}) Check(Head+FVector2D(Side*1.6,Y));
            if (&Cay==&FirstStop(EMeridianService::Yard))
                for (double X : {-YardPierReach,-33.,-10.}) Check(Head+FVector2D(X,Side*2.4));
        }
    }
    AddInfo(FString::Printf(TEXT("Pier water range %.3f to %.3f m"),Lowest,Highest));
    TestTrue(TEXT("Crests clear the underside of the timber deck"),Highest<VisitorDeckM-PierThickness);
    TestTrue(TEXT("Sheltered water still moves"),Highest-Lowest>.20);
    const FVector2D Head=OriginM+FirstStop(EMeridianService::Port).Pier();
    TestTrue(TEXT("A coincident wake cannot push water through the deck"),
        Sailing::SeaHeight(Head,{8.f,Sailing::HurricaneSeaScale},true,1.5)<VisitorDeckM-PierThickness);
    TestEqual(TEXT("Open water retains the original wave field"),SampleCoast(Head-FVector2D(0.,30.)).Transmission,1.);
    const FVector2D P=Head-FVector2D(.37,14.53);
    constexpr double Dt=.0001, Time=6.1;
    const auto Gauge=[](FVector2D At,double T) { return Sailing::SampleSea(At,T,0.,3.9,true); };
    const auto Water=Gauge(P,Time);
    const FVector2D Dy(0.,Dt);
    TestEqual(TEXT("The normal follows the transition out of shelter"),Water.Gradient.Y,
        (Gauge(P+Dy,Time).HeightM-Gauge(P-Dy,Time).HeightM)/(2*Dt),1.e-5);
    TestEqual(TEXT("Sheltered velocity follows the changing surface"),Water.SurfaceRiseMps,
        (Gauge(P,Time+Dt).HeightM-Gauge(P,Time-Dt).HeightM)/(2*Dt),1.e-5);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianTripTest,"Sailing.Meridian.Transactions",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMeridianTripTest::RunTest(const FString&)
{
    using namespace Sailing::Balance;
    for (int32 Chapter=0; Chapter<UE_ARRAY_COUNT(ExpeditionRewards); ++Chapter)
    {
        const auto Caption=Sailing::Missions::SurveyTitle(Chapter);
        const auto Hint=Sailing::Missions::SurveyDirections(Chapter);
        TestTrue(TEXT("Each field target has a concise phone card"),!Caption.IsEmpty() && Caption.Len()<=24 &&
            Hint.Contains(TEXT("E")) && Hint.Len()<=72);
    }
    TestTrue(TEXT("A completed survey has no further instructions"),Sailing::Missions::SurveyDirections(4).IsEmpty());
    FSailingPortProgress Trip;
    TestTrue(TEXT("A blank state starts a valid port profile"),Trip.Valid());
    TestTrue(TEXT("The office can accept an offer"),Trip.Accept());
    TestFalse(TEXT("The offer cannot be taken twice"),Trip.Accept());
    TestFalse(TEXT("Travel cannot record a manual delivery"),Trip.Deliver());
    Trip.Trip=EPortTrip::Departed;
    TestTrue(TEXT("An outbound leg alone cannot unlock free travel or a licence"),
        Trip.Deliver() && !Trip.Visited && !Trip.ManualRoutes);
    TestFalse(TEXT("The reward is held until return"),Trip.CanClaim());
    Trip.Trip=EPortTrip::Returned;
    TestTrue(TEXT("An arrived shipment is claimable"),Trip.CanClaim());
    Trip.Trip=EPortTrip::Claimed;
    Trip.Active=INDEX_NONE;
    TestFalse(TEXT("A claimed contract cannot pay again"),Trip.CanClaim());
    Trip.Route=0;
    TestFalse(TEXT("A route requires a licence, captain and vessel"),Trip.Valid());
    Trip.LicensedRoutes=Trip.ManualRoutes=1;
    Trip.bWorkboat=Trip.bCaptain=true;
    TestTrue(TEXT("A registered route and its payout clock serialize together"),Trip.Valid());
    auto& Line=Trip.AdditionalLines.AddDefaulted_GetRef();
    Line.Destination=0; Line.Due=360.; Trip.ExtraCrews=1;
    TestFalse(TEXT("Two crews cannot earn on the same licence"),Trip.Valid());
    Line.Destination=1; Trip.ManualRoutes|=2; Trip.LicensedRoutes|=2;
    TestTrue(TEXT("Separate licensed lines persist with their individual deadlines"),Trip.Valid() && Trip.LineRunning(1));
    Trip.bCarLanded=Trip.bCarAboard=Trip.bOffroad=true; Trip.ExpeditionTier=1;
    TestFalse(TEXT("A saved vehicle cannot be both ashore and on deck"),Trip.Valid());

    for (int32 Route=0; Route<UE_ARRAY_COUNT(Outposts); ++Route)
    {
        const int32 Base=DeliveryRewards[Route], Par=DeliveryParSeconds[Route];
        TestEqual(TEXT("An unhurried trip still pays the quoted minimum"),DeliveryPay(Route,false,2.*Par),Base);
        TestEqual(TEXT("The speed award stops at 20 percent"),DeliveryPay(Route,false,0.),Base*6/5);
        TestEqual(TEXT("The first-trip award is independent of speed"),DeliveryPay(Route,true,Par),Base*6/5+FirstDeliveryBonus);
        TestEqual(TEXT("A slightly slower run retains part of the speed award"),DeliveryPay(Route,false,1.5*Par),Base*11/10);
    }

    auto* Record=NewObject<USailingPortSave>();
    auto& Account=Record->State;
    Account.Clock=70.;
    Account.ProjectStage=3;
    Account.CompanyShares=4;
    Account.bResort=true;
    Account.NextInvestmentPayout=280.;
    TestEqual(TEXT("Investments earn even without a captain"),PassiveIncome(Account),1180);
    TestEqual(TEXT("An independent dividend clock is visible"),NextPaymentIn(Account),210.);
    Account.bPenthouse=true;
    TestEqual(TEXT("A residence is not a fifth source of dividends"),PassiveIncome(Account),1180);
    Account.Route=0;
    Account.NextRoutePayout=310.;
    Account.ManualRoutes=Account.LicensedRoutes=15;
    Account.bCaptain=Account.bWorkboat=true;
    Account.ExtraCrews=3;
    for (int32 I=1; I<=3; ++I)
    {
        auto& Extra=Account.AdditionalLines.AddDefaulted_GetRef();
        Extra.Destination=I;
        Extra.Due=250.+10.*I;
    }
    TestTrue(TEXT("A fully funded fleet is a valid save"),Account.Valid());
    TestEqual(TEXT("Lines add fares without multiplying dividends"),PassiveIncome(Account),2400);
    TestEqual(TEXT("The closest individual payment is shown"),NextPaymentIn(Account),190.);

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
    TestEqual(TEXT("The investment clock survives a reload"),Reloaded->State.NextInvestmentPayout,Account.NextInvestmentPayout);
    TestEqual(TEXT("Reloading preserves all income streams"),PassiveIncome(Reloaded->State),PassiveIncome(Account));
    Reloaded->State.NextInvestmentPayout=-1.;
    TestFalse(TEXT("Reject a negative payment deadline"),Reloaded->State.Valid());
    Reloaded->State.NextInvestmentPayout=Account.NextInvestmentPayout;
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

    const Sailing::FMooringPose Here{P + FVector2D(-8.,-13.), 1.};
    const FVector2D Way = Here.Bow() * 3.;
    const auto Stop = Sailing::MooringStoppingPose(Here, Way, .2);
    TestTrue(TEXT("A yacht at almost six knots reserves a braking corridor"),
        FVector2D::DistSquared(Here.PositionM, Stop.PositionM) > FMath::Square(4.));
    TestFalse(TEXT("Position alone cannot secure a yacht that is still moving or turning"),
        Sailing::MooringAtRest(Way, 0.) || Sailing::MooringAtRest(FVector2D::ZeroVector, .2));
    TestFalse(TEXT("A skewed heading is outside the final tolerance"), Sailing::MooringReached({P, 1.}, {P, 0.}));
    Boat = {FVector(Here.PositionM, .45), FVector(Here.PositionM, .15),
        FQuat(FVector::UpVector, Here.HeadingRad), FVector(Way, .32), FVector(.1,.2,.22)};
    const Sailing::FMooringDrive Brake{Here, 0., 1.};
    Sailing::FLoads Braking;
    Braking.ForceN.Z = 415.;
    Braking.TorqueNm = FVector(92., 124., 0.);
    Brake.Apply(Boat, Braking);
    TestTrue(TEXT("The drive brakes headway and yaw"), FVector2D::DotProduct(FVector2D(Braking.ForceN), Way) < 0. && Braking.TorqueNm.Z < 0.);
    TestTrue(TEXT("Docking leaves heave and the righting moments to the water"),
        Braking.ForceN.Z == 415. && Braking.TorqueNm.X == 92. && Braking.TorqueNm.Y == 124.);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianAutoMooringTest, "Sailing.Meridian.AutoMooring",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianAutoMooringTest::RunTest(const FString&)
{
    if (!TestTrue(TEXT("Run in Coral Pass with -SailingMeridianVolatile"),
        FParse::Param(FCommandLine::Get(), TEXT("SailingMeridianVolatile")))) return false;
    UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player = World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestTrue(TEXT("The local skipper is at the Coral Pass helm"),
        Yacht && Yacht->Meridian() && !Yacht->Explorer().Away() && !Yacht->ReadHelm().Mooring.Active())) return false;

    const FVector2D Berth = BerthCenter(0);
    auto* Hull = CastChecked<UPrimitiveComponent>(Yacht->GetRootComponent());
    const FTransform Original = Yacht->GetActorTransform();
    const FVector OriginalVelocity = Yacht->GetVelocity();
    const FVector OriginalSpin = Hull->GetPhysicsAngularVelocityInRadians();
    auto* Obstruction = World->SpawnActor<AActor>();
    if (!TestNotNull(TEXT("A test obstruction can be placed in the berth"), Obstruction)) return false;
    auto* Box = NewObject<UBoxComponent>(Obstruction);
    Obstruction->SetRootComponent(Box);
    Box->SetBoxExtent(FVector(150.,110.,105.));
    Box->SetCollisionProfileName(TEXT("BlockAll"));
    Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Box->RegisterComponent();
    const auto Restore = [=]()
    {
        Obstruction->Destroy();
        Yacht->SetActorTransform(Original, false, nullptr, ETeleportType::TeleportPhysics);
        Hull->SetPhysicsLinearVelocity(OriginalVelocity);
        Hull->SetPhysicsAngularVelocityInRadians(OriginalSpin);
        Player->FlushPressedKeys();
    };
    bool bScheduled=false;
    ON_SCOPE_EXIT { if (!bScheduled) Restore(); };

    const auto Place = [=](FVector2D P, double Yaw, double Speed)
    {
        const FRotator Rotation(0., Yaw, 0.);
        Yacht->SetActorLocationAndRotation(FVector(P, Yacht->SurfaceHeightM(P)+.05)*100., Rotation,
            false, nullptr, ETeleportType::TeleportPhysics);
        Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
        Hull->SetPhysicsLinearVelocity(Rotation.Vector()*Speed);
    };
    const auto Tap = [=](FKey Key)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1.f));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Released, 0.f));
    };
    // Start each command from a stationary yacht at the same free berth.
    for (int32 Command=0; Command<6; ++Command)
    {
        Place(Berth,0.,0.);
        Tap(EKeys::E);
        for (int32 I=0; I<12; ++I) Yacht->Tick(.1f);
        if (!TestTrue(TEXT("The departure starts with secured lines"),Yacht->ReadHelm().Mooring.Strength>=.99)) return false;
        Yacht->ToggleExplorer();
        Yacht->DriveHelm(.016f,0,0,0);
        TestFalse(TEXT("Returning without a departure command keeps the lines"),Yacht->ReadHelm().Mooring.bReleasing);
        if (Command==0)
        {
            Tap(EKeys::E);
            TestTrue(TEXT("E can land again without releasing secured lines"),
                Yacht->Explorer().Mode()==ESkipperMode::Shore && !Yacht->ReadHelm().Mooring.bReleasing);
            Tap(EKeys::T);
        }
        else if (Command==1) Tap(EKeys::SpaceBar);
        else if (Command==2) Tap(EKeys::W);
        else if (Command==3) Tap(EKeys::S);
        else if (Command==4) Yacht->SetThrottle(-.42);
        else Tap(EKeys::T);
        TestTrue(TEXT("The departure command eases the lines at the helm"),
            !Yacht->Explorer().Away() && Yacht->ReadHelm().Mooring.bReleasing);
        if (Command>=1 && Command<=4)
            TestTrue(TEXT("The selected gear survives release"),Yacht->ReadHelm().bEngineOn &&
                Yacht->ReadHelm().Throttle*(Command>=3 ? -1. : 1.)>0.);
        for (int32 I=0; I<6; ++I) Yacht->Tick(.1f);
        Yacht->SetEngineRunning(false);
        Yacht->SetThrottle(0.);
        if (!TestFalse(TEXT("The helm regains control after casting off"),Yacht->ReadHelm().Mooring.Active())) return false;
    }

    const auto Refused = [&](const TCHAR* Reason)
    {
        const FTransform Before = Yacht->GetActorTransform();
        Tap(EKeys::E);
        return TestTrue(Reason, !Yacht->Explorer().Away() && !Yacht->MooringInProgress() &&
            !Yacht->ReadHelm().Mooring.Active() && Yacht->GetActorTransform().Equals(Before));
    };
    Place(Berth + FVector2D(0.,-43.), 65., 290.);
    if (!Refused(TEXT("A distant berth cannot disembark or acquire a yacht"))) return false;
    Place(OriginM + Cays()[0].Rim(-UE_DOUBLE_HALF_PI) - FVector2D(0.,2.), 0., 0.);
    const auto StepAshore = [&](const TCHAR* Reason)
    {
        const FTransform Before=Yacht->GetActorTransform();
        Tap(EKeys::E);
        if (!TestTrue(Reason,Yacht->Explorer().Mode()==ESkipperMode::Shore &&
            Yacht->MooringInterrupted() && Yacht->GetActorTransform().Equals(Before))) return false;
        Hull->SetPhysicsLinearVelocity(FVector::ZeroVector);
        Yacht->Tick(.1f);
        Tap(EKeys::T);
        return TestFalse(TEXT("The stopped yacht can be taken back"),Yacht->Explorer().Away());
    };
    if (!StepAshore(TEXT("E lands from the shore side without driving through the pier"))) return false;

    const auto Stage = [=]() { Place(Berth + FVector2D(-8.,-13.), 62., 300.); };
    Stage();
    const FString Offered=Yacht->Meridian()->HelmPrompt(*Yacht);
    TestTrue(TEXT("A clear approach offers the E action"),Offered.StartsWith(TEXT("E ")));
    Obstruction->SetActorLocation(FVector(Berth, .25)*100.);
    Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    TestTrue(TEXT("An obstruction leaves E available"),
        Yacht->Meridian()->HelmPrompt(*Yacht).StartsWith(TEXT("E ")));
    if (!StepAshore(TEXT("An occupied berth permits landing but prevents automatic docking"))) return false;
    Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    TestEqual(TEXT("Clearing the berth restores the prompt without a timer"),Yacht->Meridian()->HelmPrompt(*Yacht),Offered);

    const FVector2D Head = Cays()[0].Pier();
    Box->SetBoxExtent(FVector(690.,40.,90.));
    Obstruction->SetActorLocation(At(Head - FVector2D(0.,PierHalfWidth-.64), VisitorDeckM+.95));
    Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Stage();
    if (!StepAshore(TEXT("A blocked gangway redirects the skipper onto clear boards"))) return false;
    Stage();
    Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Box->SetBoxExtent(FVector(150.,110.,105.));
    Obstruction->SetActorLocation(FVector(Berth, .25)*100.);

    const FTransform Start = Yacht->GetActorTransform();
    const FVector Way = Yacht->GetVelocity();
    Tap(EKeys::E);
    const auto& Explorer = Yacht->Explorer();
    const FVector Landing = Explorer.ShoreFooting();
    const double Disembarked = World->GetTimeSeconds();
    TestTrue(TEXT("Return hint lasts through the first ten seconds"),Yacht->ShowReturnHint(Disembarked+9.99));
    TestFalse(TEXT("Return hint expires ten seconds after stepping ashore"),Yacht->ShowReturnHint(Disembarked+10.));
    if (!TestTrue(TEXT("E accepts the pier at 62 degrees and 5.8 knots, moving only the player"),
        Explorer.Mode()==ESkipperMode::Shore && Explorer.IsActive() && Yacht->MooringInProgress() &&
        !Yacht->ReadHelm().Mooring.Active() && Yacht->GetActorTransform().Equals(Start) &&
        Yacht->GetVelocity().Equals(Way, 1.) && Landing.Equals(Yacht->MooringLanding(), .1))) return false;
    Tap(EKeys::E);
    Tap(EKeys::T);
    TestTrue(TEXT("Repeated E and T during approach keep the skipper on the same pier"),
        Explorer.Mode()==ESkipperMode::Shore && Explorer.ShoreFooting().Equals(Landing, .1) && Yacht->MooringInProgress());

    // Add the obstacle after accepting the manoeuvre. Then run both recovery
    // and a second, free approach using the normal world and physics ticks.
    Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    bScheduled=true;
    const double Deadline = World->GetTimeSeconds() + 100.;
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [=, this, Phase = 0, Previous = Start.GetLocation(), LargestStep = 0.]() mutable
        {
            const FVector Current = Yacht->GetActorLocation();
            LargestStep = FMath::Max(LargestStep, FVector::Dist2D(Current, Previous));
            Previous = Current;
            if (World->GetTimeSeconds() >= Deadline)
            {
                AddError(TEXT("The manoeuvre did not finish with uninterrupted world and physics ticks"));
                Restore();
                return true;
            }
            if (Yacht->MooringInProgress()) return false;
            if (Phase==0)
            {
                const bool bStopped = TestTrue(TEXT("A new obstruction brakes in place without acquiring lines"),
                    Yacht->MooringInterrupted() && !Yacht->ReadHelm().Mooring.Active() && Yacht->GetVelocity().Size2D()<=24.);
                Tap(EKeys::T);
                const bool bReturned = TestTrue(TEXT("T returns to the helm when the aborted yacht is still"),
                    !Yacht->Explorer().Away());
                if (!bStopped || !bReturned) { Restore(); return true; }

                Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Stage();
                Previous=Yacht->GetActorLocation();
                Tap(EKeys::E);
                Phase=1;
                return false;
            }
            if (Phase==1)
            {
                const auto& Lines=Yacht->ReadHelm().Mooring;
                const bool bSecured = TestTrue(TEXT("The yacht reaches the free berth continuously and then makes fast"),
                    Lines.Berth==0 && Lines.Strength>=1. && FVector2D::DistSquared(FVector2D(Current)*.01, Berth)<FMath::Square(.65)
                    && FMath::Abs(Yacht->GetActorForwardVector().X)>.992 && LargestStep<160.);
                if (!bSecured) { Tap(EKeys::T); Restore(); return true; }
                Tap(EKeys::E);
                TestTrue(TEXT("The pier landing can board via the ordinary gangway"), Yacht->Explorer().Mode()==ESkipperMode::Gangway);
                Phase=2;
                return false;
            }
            if (Phase==2)
            {
                if (Yacht->Explorer().Mode()==ESkipperMode::Gangway) return false;
                TestTrue(TEXT("The gangway gets the player aboard"), Yacht->Explorer().Mode()==ESkipperMode::Deck);
                Tap(EKeys::T);
                TestTrue(TEXT("T returns to the wheel and eases the lines"), Yacht->ReadHelm().Mooring.bReleasing);
                Phase=3;
                return false;
            }
            if (Phase==4)
            {
                TestTrue(TEXT("The yacht pushes off, turns and secures the lines"),
                    Yacht->ReadHelm().Mooring.Strength>=.99 && !Yacht->MooringInterrupted());
                Tap(EKeys::T);
                Phase=5;
                return false;
            }
            if (Yacht->ReadHelm().Mooring.Active()) return false;
            TestFalse(TEXT("Cast-off returns control to the helm"), Yacht->Explorer().Away());
            if (Phase==3)
            {
                // Stop with a rounded bow touching the deck at an angle. The
                // rectangular sweep envelope already intersects the timber.
                Place(Berth+FVector2D(-5.,-2.42),57.,0.);
                Previous=Yacht->GetActorLocation();
                TestTrue(TEXT("The helm offers E with a bow against the fender"),Yacht->CanOfferMooring(0));
                Tap(EKeys::E);
                if (!TestTrue(TEXT("E puts the skipper ashore without teleporting the hull"),
                    Yacht->Explorer().Mode()==ESkipperMode::Shore && Yacht->MooringInProgress() &&
                    Previous.Equals(Yacht->GetActorLocation(),.01))) { Restore(); return true; }
                Phase=4;
                return false;
            }
            Restore();
            return true;
        }));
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
    TInlineComponentArray<UStaticMeshComponent*> IslandMeshes(Yacht->Meridian());
    TSet<FName> Casters;
    for (const auto* Mesh : IslandMeshes)
    {
        if (!Mesh->GetStaticMesh()) continue;
        const auto Name=Mesh->GetStaticMesh()->GetFName();
        if (Name!=TEXT("SM_M15_ShellShadow") && Name!=TEXT("SM_M15_InteriorShadow")) continue;
        const auto* Surface=Cast<UStaticMeshComponent>(Mesh->GetAttachParent());
        TestTrue(TEXT("The detailed house renders once and its opaque shadow does not block movement"),
            Surface && !Surface->CastShadow && Surface->IsVisible() &&
            Mesh->CastShadow && Mesh->bCastHiddenShadow && Mesh->bHiddenInGame &&
            !Mesh->IsCollisionEnabled() && Mesh->GetStaticMesh()->GetNumSections(0)==1);
        Casters.Add(Name);
    }
    TestEqual(TEXT("Both Modern 15 shadow meshes are present"),Casters.Num(),2);
    FSailingChart Chart;
    Chart.Open(*World,*Yacht);
    TestEqual(TEXT("The live chart contains all forty islands"),Chart.IslandCount(),40);
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(IslandGeography),true,Yacht);
    for (const auto& Cay : Cays())
    {
        const FVector2D Spot=Cay.Rim(.76,-9.);
        const double Height=Cay.Height(Spot,Cay.Distance(Spot));
        FHitResult Ground;
        TestTrue(Cay.Name,World->LineTraceSingleByChannel(Ground,At(Spot,Height+.75),At(Spot,Height-.75),ECC_Visibility,Query) &&
            FMath::Abs(Ground.ImpactPoint.Z*.01-Height)<.45);
        TestFalse(TEXT("Navigation routes around the same land"),Guard->CorridorClear(OriginM+Cay.Pier(),OriginM+Cay.Centre,1.));
        if (!Cay.HasPier()) continue;
        const auto Pier=Cay.Pier()+FVector2D(5.,0.);
        FHitResult Deck;
        TestTrue(Cay.Name,World->LineTraceSingleByChannel(Deck,At(Pier,VisitorDeckM+.3),At(Pier,VisitorDeckM-.4),ECC_Visibility,Query) &&
            Deck.GetComponent()->ComponentHasTag(TEXT("ClimbablePierDeck")));
        const FVector Walk=At(Cay.Pier(),VisitorDeckM+.95);
        TestFalse(FString::Printf(TEXT("%s has an open walk between its rails"),Cay.Name),
            World->SweepTestByChannel(Walk+FVector(0.,200.,0.),Walk+FVector(0.,2350.,0.),
                FQuat::Identity,ECC_Pawn,FCollisionShape::MakeCapsule(38.f,84.f),Query));
    }
    auto* City=Yacht->Meridian();
    TInlineComponentArray<UProceduralMeshComponent*> Sections(City);
    Sections.RemoveAll([](const auto* C){return !C->ComponentHasTag(TEXT("IslandTerrain"));});
    TestEqual(TEXT("All new islands have physical terrain"),Sections.Num(),33);
    TInlineComponentArray<UInstancedStaticMeshComponent*> Instances(City);
    int32 Towers=0;
    for (const auto* Mesh : Instances)
        if (Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetName().StartsWith(TEXT("SM_Sky_")))
            Towers+=Mesh->GetInstanceCount();
    TestEqual(TEXT("Exactly three skyline shells are present in the world"),Towers,3);
    TestTrue(TEXT("The former town hall is open water"),SampleCoast(OriginM+FVector2D(0.,-125.)).GroundM< -3.);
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
    // This zero-time limit check must not inherit a previous camera's lagged pose.
    const bool bLag=Arm->bEnableCameraLag, bRotationLag=Arm->bEnableCameraRotationLag;
    Arm->bEnableCameraLag=false;
    Arm->bEnableCameraRotationLag=false;
    ON_SCOPE_EXIT {
        Arm->bEnableCameraLag=bLag;
        Arm->bEnableCameraRotationLag=bRotationLag;
        Yacht->SelectView(Previous);
    };
    for (EYachtView Mode : {EYachtView::Helm,EYachtView::Chase,EYachtView::Orbit,EYachtView::Drone})
    {
        Yacht->SelectView(Mode);
        if (Mode==EYachtView::Helm)
        {
            FMinimalViewInfo Initial,Turned;
            Yacht->Tick(.016f);
            Yacht->CalcCamera(0.f,Initial);
            Yacht->OrbitView({800.,0.});
            Yacht->CalcCamera(0.f,Turned);
            TestEqual(TEXT("The skipper can immediately look past the beam at walking sensitivity"),
                FMath::FindDeltaAngleDegrees(Initial.Rotation.Yaw,Turned.Rotation.Yaw),104.,1.);
            Yacht->RecenterView();
        }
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
    using namespace Sailing::Balance;
    using namespace Sailing::Missions;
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
    const FVector Velocity=Yacht->GetVelocity(), Spin=Hull->GetPhysicsAngularVelocityInRadians();
    ON_SCOPE_EXIT {
        Player->FlushPressedKeys();
        if (Explorer.Away()) Yacht->ToggleExplorer();
        if (Yacht->ReadHelm().Mooring.Active())
        {
            Yacht->ReleaseMooring();
            for (int32 I=0; I<6; ++I) Yacht->Tick(.1f);
        }
        Yacht->SetActorTransform(Original,false,nullptr,ETeleportType::TeleportPhysics);
        Hull->SetPhysicsLinearVelocity(Velocity);
        Hull->SetPhysicsAngularVelocityInRadians(Spin);
    };
    const auto Place=[&](FVector2D P,double Yaw,double Speed=0.,bool bSettled=false)
    {
        const double Water=bSettled ? 0. : Yacht->SurfaceHeightM(P);
        Yacht->SetActorLocationAndRotation(FVector(P,Water+.06)*100.,FRotator(0,Yaw,0),false,nullptr,ETeleportType::TeleportPhysics);
        Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
        Hull->SetPhysicsLinearVelocity(FVector(Speed,0,0));
    };
    for (int32 Berth=0; Berth<Cays().Num(); ++Berth)
    {
        if (!Cays()[Berth].HasPier()) continue;
        // No physics frames elapse in this loop. Test a settled hull instead of
        // freezing the gangway at an arbitrary wave crest for the entire visit.
        Place(BerthCenter(Berth),Berth%2==0 ? 0. : 180.,0.,true);
        City.Advance(*Yacht,.02f);
        Tap(EKeys::E);
        if (!TestTrue(FString::Printf(TEXT("Visitor berth available at %s"),Cays()[Berth].Name),
            Explorer.Away())) return false;
        if (!TestTrue(TEXT("E disembarks onto the wooden pier"), Explorer.Mode()==ESkipperMode::Shore)) return false;
        for (int32 I=0; I<12; ++I) Yacht->Tick(.1f);
        if (!TestEqual(TEXT("The yacht secures the selected wooden pier"), Yacht->ReadHelm().Mooring.Berth, Berth)) return false;
        Tap(EKeys::E);
        if (!TestTrue(TEXT("The pier landing reaches the gangway"), Explorer.Mode()==ESkipperMode::Gangway))
        {
            AddInfo(FString::Printf(TEXT("Berth %d, heading %.0f, feet %s, prompt %s"), Berth, Yacht->GetActorRotation().Yaw,
                *Explorer.ShoreFooting().ToCompactString(), *City.ExplorerPrompt(*Yacht)));
            return false;
        }
        Explorer.Advance(*Yacht,.51f);
        if (!TestTrue(TEXT("The gangway leads back aboard"), Explorer.Mode()==ESkipperMode::Deck)) return false;
        Tap(EKeys::E);
        Explorer.Advance(*Yacht,.51f);
        if (!TestTrue(TEXT("The gangway also leads back to the pier"), Explorer.Mode()==ESkipperMode::Shore)) return false;
        Yacht->ToggleExplorer();
        Tap(EKeys::T);
        for (int32 I=0; I<6; ++I) Yacht->Tick(.1f);
        if (!TestFalse(TEXT("The helm regains control after casting off"),Yacht->ReadHelm().Mooring.Active())) return false;
    }

    Tap(EKeys::T);
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianVisit),true,Yacht);
    const auto Greet=[&](const FCay& Site)
    {
        Explorer.Arrive(*Yacht,At(Site.Counter()-FVector(0.,1.86,0.)),true);
        Explorer.SetWorldRotation(FRotator(-10.,90.,0.));
        City.Advance(*Yacht,.15f);
        Tap(EKeys::E);
    };
    for (const auto& Site : Cays())
    {
        if (!Site.HasPier()) continue;
        Greet(Site);
        const bool Market=Site.Service==EMeridianService::Market;
        if (!TestTrue(Site.Name,Market ? Player->GetPanel()==ESailingPanel::Gear && Player->InCatalogue() :
            Player->GetPanel()==ESailingPanel::Meridian)) return false;
        if (&Site==&FirstStop(EMeridianService::Port)) Tap(EKeys::One);
        Tap(Market ? EKeys::Tab : EKeys::E);
    }
    Tap(EKeys::T);
    auto& Wallet=*World->GetGameInstance()->GetSubsystem<USailingWallet>();
    if (!TestTrue(TEXT("The office contract has a charted destination"),City.ContractLocation().IsSet())) return false;
    const FVector2D Destination=*City.ContractLocation();
    Tap(EKeys::Q);
    Tap(EKeys::F);
    if (!TestTrue(TEXT("The chart plots the new delivery without a manual pin"),
        Player->ChartView().WaypointPosition()==City.ContractLocation() &&
        Player->ChartView().WaypointCaption()==Sailing::Localization::String(TEXT("Delivery")))) return false;
    Tap(EKeys::Q);
    const auto Claim=[&]()
    {
        Tap(EKeys::T);
        Greet(FirstStop(EMeridianService::Port));
        Tap(EKeys::One);
        Tap(EKeys::E);
        Tap(EKeys::T);
    };
    const auto Marina=BerthCenter(0);
    Place(Marina,0.);
    City.Advance(*Yacht,.1f);
    City.OnTravel(Wallet);
    Place(Destination,0.,180.);
    City.Advance(*Yacht,.1f);
    Tap(EKeys::E);
    if (!TestTrue(TEXT("Fast travel cannot deliver an accepted contract"),City.ContractLocation().IsSet())) return false;
    Place(Marina,0.);
    City.Advance(*Yacht,.1f);
    Place(Marina-FVector2D(0.,135.),-90.,210.);
    City.Advance(*Yacht,.1f);
    Place(Destination,0.);
    Tap(EKeys::E);
    if (!TestFalse(TEXT("A manual arrival registers the delivery"),City.ContractLocation().IsSet())) return false;
    Place(Marina,0.);
    City.Advance(*Yacht,.1f);
    const int64 StartingBalance=Wallet.Balance();
    Claim();
    const int64 Paid=Wallet.Balance();
    if (!TestEqual(TEXT("Returning to the office pays the first delivery exactly once"),
        Paid,StartingBalance+DeliveryPay(0,true,0.))) return false;
    TestTrue(TEXT("Collecting the reward opens the licence and the free return"),
        City.PhoneAccount().ManualRoutes==1 && City.FreeArrival(FVector(Destination,0)*100.));
    Claim();
    TestEqual(TEXT("Revisiting the counter does not duplicate the payout"),Wallet.Balance(),Paid);
    const auto Service=[&](EMeridianService Which,int32 Button){ return City.ServiceAction(Which,Button,*Yacht,Wallet); };
    // Take all remaining cargo assignments from the phone, without walking
    // back to a counter. A remote start still requires a genuine departure.
    Service(EMeridianService::Port,1);
    for (int32 I=1; I<UE_ARRAY_COUNT(Outposts); ++I)
    {
        Place(Outposts[I].Position,0.);
        Service(EMeridianService::Port,PhoneNext);
        Service(EMeridianService::Port,PhoneAccept);
        Service(EMeridianService::Port,PhoneNext);
        Service(EMeridianService::Port,4);
        TestTrue(TEXT("Ordering from the destination cannot bypass loading at a harbour"),
            City.PhoneAccount().Trip==EPortTrip::Accepted && !City.PhoneAccount().bDepartingFromMarina);
        TestTrue(TEXT("The suggested return point is within the harbour arrival radius"),
            NearPort(NearestHarbourM(*Yacht)-OriginM,HarbourRadiusM));
        const auto Site=City.ContractLocation();
        if (!TestTrue(TEXT("Each island offers a distinct delivery"),Site && Site->Equals(Outposts[I].Position,.01))) return false;
        Place(Marina,0.);
        City.Advance(*Yacht,.1f);
        Place(Marina-FVector2D(0.,135.),-90.,230.);
        City.Advance(*Yacht,.1f);
        Place(*Site,0.);
        Tap(EKeys::E);
        const int64 BeforeReturn=Wallet.Balance();
        Service(EMeridianService::Port,PhoneClaim);
        TestEqual(TEXT("An outstanding return leg blocks phone payment"),Wallet.Balance(),BeforeReturn);
        Place(Marina,0.);
        City.Advance(*Yacht,.1f);
        Place(*Site,0.);
        Service(EMeridianService::Port,PhoneClaim);
        TestEqual(TEXT("A returned crew must still be in port to collect by phone"),Wallet.Balance(),BeforeReturn);
        Place(Marina,0.);
        Service(EMeridianService::Port,PhoneClaim);
        Service(EMeridianService::Port,PhoneClaim);
        TestTrue(TEXT("Two phone taps pay one delivery and never start another"),
            Wallet.Balance()==BeforeReturn+DeliveryPay(I,true,0.) && City.PhoneAccount().Trip==EPortTrip::Claimed &&
            !City.ContractLocation() && !Explorer.Away());
        TestTrue(TEXT("The delivered island grants free return travel"),City.FreeArrival(FVector(*Site,0)*100.));
    }
    const int64 BeforeGallery=Wallet.Balance();
    Service(EMeridianService::Gallery,1);
    TestEqual(TEXT("Exhibiting the complete set pays once"),Wallet.Balance(),BeforeGallery+GalleryReward);
    Service(EMeridianService::Gallery,1);
    TestEqual(TEXT("The exhibited set remains claimed"),Wallet.Balance(),BeforeGallery+GalleryReward);
    const int64 BeforeSonar=Wallet.Balance();
    Service(EMeridianService::Yard,0);
    TestTrue(TEXT("The yard and phone have one sonar price"),City.HasSonar() && Wallet.Balance()==BeforeSonar-SonarPrice);
    Service(EMeridianService::Yard,0);
    TestEqual(TEXT("A second visit does not debit an owned sonar"),Wallet.Balance(),BeforeSonar-SonarPrice);
    // Seed the purchase budget to exercise the licensed fleet and construction in the same visit.
    Wallet.Credit(80000);
    const int64 BeforeFleet=Wallet.Balance();
    const int32 FirstLine=City.PhoneAccount().Offer;
    Service(EMeridianService::Yard,1);
    TestEqual(TEXT("Launch registration matches the phone"),Wallet.Balance(),BeforeFleet-LaunchPrice);
    Service(EMeridianService::Lounge,0);
    Service(EMeridianService::Port,2);
    City.Advance(*Yacht,.1f);
    bool bLaunch=false;
    for (const auto& Boat : Yacht->JetSkis()) if (Boat && Boat->IsHarbourLaunch()) bLaunch=Boat->HasWaterClearance();
    TestTrue(TEXT("Registration launches the player's speedboat in navigable water"),bLaunch);
    const int64 Financed=Wallet.Balance();
    TestEqual(TEXT("The crew and licence each debit once"),Financed,BeforeFleet-LaunchPrice-CaptainPrice-LicencePrices[FirstLine]);
    Service(EMeridianService::Port,2);
    TestEqual(TEXT("No duplicate bill for an active line"),Wallet.Balance(),Financed);
    City.Advance(*Yacht,360.f);
    const int64 Payment=Wallet.Balance()-Financed;
    TestEqual(TEXT("An assigned captain and boat earn route income"),Payment,int64(RouteIncome[FirstLine]));
    City.Advance(*Yacht,360.f);
    TestEqual(TEXT("The second cycle settles one further payment"),Wallet.Balance(),Financed+2*Payment);
    const FVector2D Terrace=FirstStop(EMeridianService::Market).Rim(-.8,-18.);
    const double Deck=SampleCoast(OriginM+Terrace).GroundM+.20;
    Service(EMeridianService::Tower,1);
    FHitResult Project;
    TestTrue(TEXT("The funded research terrace has a new walkable deck"),
        World->LineTraceSingleByChannel(Project,At(Terrace,Deck+.6),At(Terrace,Deck-.1),ECC_Visibility,Query));
    Wallet.Credit(160000);
    Service(EMeridianService::Tower,PhoneAccept);
    TestFalse(TEXT("The phone cannot launch a survey without its equipment"),City.ResearchLocation().IsSet());
    Service(EMeridianService::Yard,3);
    Service(EMeridianService::Yard,4);
    for (int32 Chapter=0; Chapter<4; ++Chapter)
    {
        Service(EMeridianService::Tower,PhoneAccept);
        Service(EMeridianService::Tower,PhoneClaim);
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
        Service(EMeridianService::Tower,PhoneAccept);
        TestEqual(TEXT("Accept cannot inadvertently cash in a pending report"),Wallet.Balance(),BeforeReport);
        Service(EMeridianService::Tower,PhoneClaim);
        TestEqual(TEXT("Send the report from the ship without visiting Signal Cay"),
            Wallet.Balance(),BeforeReport+ExpeditionRewards[Chapter]);
        const int64 AfterReport=Wallet.Balance();
        Service(EMeridianService::Tower,PhoneClaim);
        TestTrue(TEXT("A second submission neither pays nor starts the next survey"),
            Wallet.Balance()==AfterReport && City.PhoneAccount().SurveyStage==0 &&
            City.PhoneAccount().SurveyChapter==Chapter+1 && !City.ResearchLocation());
    }
    Wallet.Credit(4200000);
    Service(EMeridianService::Lounge,2);
    Service(EMeridianService::Port,1);
    Service(EMeridianService::Port,2);
    const int64 TwoCrews=Wallet.Balance();
    City.Advance(*Yacht,360.f);
    TestEqual(TEXT("Two crews and one project each pay once per interval"),
        Wallet.Balance()-TwoCrews,int64(PassiveIncome(City.PhoneAccount())));
    const double OriginalDue=City.PhoneAccount().NextInvestmentPayout;
    const int64 Equity=Wallet.Balance();
    Service(EMeridianService::Tower,3);
    TestEqual(TEXT("The player can purchase a stake in the shipping company"),Wallet.Balance(),Equity-StakePrices[0]);
    TestEqual(TEXT("Adding a stake preserves the project clock"),City.PhoneAccount().NextInvestmentPayout,OriginalDue);
    if (Explorer.Away()) Tap(EKeys::T);
    for (int32 I=0; I<14; ++I)
    {
        Service(EMeridianService::Port,0);
        const auto Point=City.ContractLocation();
        if (!Point) return false;
        Place(Marina,0.); City.Advance(*Yacht,.1f);
        Place(Marina-FVector2D(0.,135.),-90.,210.); City.Advance(*Yacht,.1f);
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
    Explorer.Arrive(*Yacht,At(ExpeditionBerth()+FVector2D(-9.,10.),VisitorDeckM+.03),true);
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
    TestEqual(TEXT("The unlocked megayacht refit is installed once"),Wallet.Balance(),Refit-RefitQuote(City.PhoneAccount()));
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
    // Current Coral Pass offers line guidance in place of the retired timed events.
    TestFalse(TEXT("Line guidance is available at the lounge"),Service(EMeridianService::Lounge,1).IsEmpty());
    const int64 BeforeDividends=Wallet.Balance();
    const int64 BeforePassive=Wallet.Total(ESailingFlow::Passive);
    const int64 Forecast=PassiveIncome(City.PhoneAccount());
    City.Advance(*Yacht,float(PayoutSeconds));
    TestEqual(TEXT("The displayed total matches six minutes of fleet and property payments"),Wallet.Balance()-BeforeDividends,Forecast);
    TestEqual(TEXT("Every payment reaches the passive category"),Wallet.Total(ESailingFlow::Passive)-BeforePassive,Forecast);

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
        TestEqual(TEXT("A lot charges once even if the counter is pressed twice"),Wallet.Balance(),Before-AuctionPrice);
    }
    TArray<FString> Recent;
    Service(EMeridianService::Lounge,4).ParseIntoArray(Recent,TEXT(" · "));
    TestEqual(TEXT("The bar shows the five most recent prizes"),Recent.Num(),5);
    const auto Pendants=[&] { const int32 I=Wallet.Find(Sailing::Cargo::EItem::Pendant); return I==INDEX_NONE ? 0 : Wallet.Slot(I).Count; };
    const int32 BeforeExchange=Pendants();
    Service(EMeridianService::Lounge,5);
    TestEqual(TEXT("Repeat finds can be exchanged for a physical shell pendant"),Pendants(),BeforeExchange+1);

    // All four garage pickups and the race start need navigable ground,
    // including the loaner before the player owns a sports car.
    for (const int32 Index : {2,0,1,3,4})
    {
        Service(EMeridianService::Garage,Index);
        City.CarInput={1.,0.};
        for (int32 Frame=0; Frame<36; ++Frame) City.Advance(*Yacht,1.f/60);
        TestTrue(FString::Printf(TEXT("Mango Cay vehicle %d can accelerate off the start"),Index),
            City.Driving() && City.RoadSpeedKph()>6.);
        City.StopDriving();
    }
    Explorer.BoardAtHelm(*Yacht);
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
    Wallet.Credit(Sailing::Balance::TraversalPrice);
    const int64 Balance=Wallet.Balance();
    City.ServiceAction(EMeridianService::Gallery,2,*Yacht,Wallet);
    City.ServiceAction(EMeridianService::Gallery,2,*Yacht,Wallet);
    TestTrue(TEXT("A single gallery purchase equips both devices"),City.HasTraversalKit() && Wallet.Balance()==Balance-Sailing::Balance::TraversalPrice);
    const bool bLeftHelm=!Explorer.Away();
    if (bLeftHelm) Yacht->ToggleExplorer();
    const auto& Cay=FirstStop(EMeridianService::Gallery);
    const FVector2D Outside=Cay.Centre+FVector2D(Cay.TowerSize.X*.5+4.,2.);
    const FVector Start=At(Outside,Cay.Height(Outside,Cay.Distance(Outside))+.10);
    Explorer.Arrive(*Yacht,Start,true);
    for (int32 I=0;I<12;++I) City.Advance(*Yacht,.12f);
    Explorer.SetWorldRotation(FRotator(48,180,0));
    const FString Cast=Explorer.UseTraversalKit(*Yacht,false);
    TestTrue(TEXT("The climbing line attaches to the Glass Cay tower wall"),Cast.IsEmpty());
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
