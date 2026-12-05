#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "InputKeyEventArgs.h"
#include "SailingExplorer.h"
#include "SailingJetSki.h"
#include "SailingMegaIsland.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#if WITH_EDITOR
#include "StaticMeshCompiler.h"
#endif

using namespace Sailing::Meridian;

namespace
{
// Locate a visible side in the actual mesh, then run a world-space character
// sweep across that face. A material, a bounding box or a collision flag alone
// is not evidence that the cooked Chaos geometry can stop a character.
bool HasSolidSide(UStaticMeshComponent& Mesh,const FTransform& Placement,const FCollisionQueryParams& Query)
{
    const FBox Local=Mesh.GetStaticMesh()->GetBoundingBox();
    for (double Level : {.22,.52,.72})
        for (int32 Axis : {0,1})
            for (double Offset : {0.,-.23,.23})
            {
                FVector A=Local.GetCenter();
                A.Z=FMath::Lerp(Local.Min.Z,Local.Max.Z,Level);
                A[1-Axis]+=Local.GetSize()[1-Axis]*Offset;
                FVector B=A;
                A[Axis]=Local.Min[Axis]-Local.GetSize()[Axis]*.25;
                B[Axis]=Local.Max[Axis]+Local.GetSize()[Axis]*.25;
                FHitResult Surface;
                if (!Mesh.LineTraceComponent(Surface,Placement.TransformPosition(A),Placement.TransformPosition(B),Query) ||
                    FMath::Abs(Surface.ImpactNormal.Z)>.82) continue;
                FHitResult Contact;
                if (Mesh.GetWorld()->SweepSingleByChannel(Contact,Surface.ImpactPoint+Surface.ImpactNormal*77.,
                    Surface.ImpactPoint-Surface.ImpactNormal*38.,FQuat::Identity,ECC_Pawn,
                    FCollisionShape::MakeCapsule(23.,50.),Query) && Contact.GetComponent()==&Mesh) return true;
            }
    return false;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianCharacterCollision,"Sailing.Meridian.CharacterCollision",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FMeridianCharacterCollision::RunTest(const FString&)
{
    UWorld* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!Yacht || !Yacht->Meridian()) { AddError(TEXT("Collision checks require the playable Coral Pass map")); return false; }
    auto& City=*Yacht->Meridian();
    auto& Explorer=Yacht->Explorer();
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianCharacterTest),true,Yacht);
    if (!Explorer.Away()) Yacht->ToggleExplorer();
    ON_SCOPE_EXIT { Explorer.ClearInput(); if (Explorer.Away()) Yacht->ToggleExplorer(); };
    auto Place=[&](FVector Feet,double Heading,bool bLand=true)
    {
        Explorer.Arrive(*Yacht,Feet,bLand);
        Explorer.Advance(*Yacht,1.f/60.f);
        Explorer.Look(FMath::FindDeltaAngleDegrees(Explorer.GetComponentRotation().Yaw,Heading)/.13,
            -Explorer.GetComponentRotation().Pitch/.13);
        Explorer.Advance(*Yacht,1.f/60.f);
    };
    auto Walk=[&](int32 Steps,bool bFast=true)
    {
        Explorer.SetMovement({1.,0.},bFast,false,false);
        for (int32 I=0;I<Steps;++I) Explorer.Advance(*Yacht,.067f);
        Explorer.ClearInput();
    };
    auto Tap=[&](FKey Key)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1.f));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0.f));
    };
    TInlineComponentArray<UInstancedStaticMeshComponent*> BuildingsInWorld(&City);
    TSet<FName> Expected;
    for (const auto& Lot : Buildings) if (Lot.SkylineMesh) Expected.Add(FName(*FString::Printf(TEXT("SM_%s"),Lot.SkylineMesh)));
    for (const TCHAR* Name : {TEXT("SM_Lighthouse"),TEXT("SM_Warehouse"),TEXT("SM_Crane"),TEXT("SM_TownHall"),TEXT("SM_Apartment")})
        Expected.Add(Name);
    TSet<FName> Confirmed;
    for (auto* Mesh : BuildingsInWorld)
    {
        if (!Mesh->GetStaticMesh()) continue;
        const FName Name=Mesh->GetStaticMesh()->GetFName();
        if (!Expected.Contains(Name) || Confirmed.Contains(Name)) continue;
        for (int32 I=0;I<Mesh->GetInstanceCount();++I)
        {
            FTransform Placement;
            Mesh->GetInstanceTransform(I,Placement,true);
            if (HasSolidSide(*Mesh,Placement,Query)) { Confirmed.Add(Name);break; }
        }
    }
    for (FName Name : Expected)
        TestTrue(FString::Printf(TEXT("A character capsule hits the visible side of %s"),*Name.ToString()),Confirmed.Contains(Name));
    int32 Stations=0;
    for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
    {
        auto* Mesh=It->GetStaticMeshComponent();
        if (!Mesh || !Mesh->GetStaticMesh()) continue;
        const FName Name=Mesh->GetStaticMesh()->GetFName();
        if (Name==TEXT("SM_LightStation") || Name==TEXT("SM_SirensLight"))
        {
            ++Stations;
            TestTrue(FString::Printf(TEXT("The offshore landmark %s stops the player"),*Name.ToString()),HasSolidSide(*Mesh,Mesh->GetComponentTransform(),Query));
        }
    }
    TestEqual(TEXT("Both original lighthouse stations were present"),Stations,2);
    int32 Watercraft=0;
    for (ASailingJetSki* Ski : Yacht->JetSkis())
    {
        if (!Ski || Ski->IsHarbourLaunch() || Ski->IsExpedition()) continue;
        auto* Mesh=Cast<UStaticMeshComponent>(Ski->GetRootComponent());
        if (Mesh && Mesh->GetStaticMesh())
        {
            ++Watercraft;
            TestTrue(FString::Printf(TEXT("Swimmers meet the hull of %s"),*Mesh->GetStaticMesh()->GetName()),
                HasSolidSide(*Mesh,Mesh->GetComponentTransform(),Query));
        }
    }
    TestTrue(TEXT("Tested the original island watercraft"),Watercraft>0);

    // Use real sprint input against shut glass, through the opened doorway,
    // and against an adjacent opaque panel in every flagship. Restore the door.
    int32 Doors=0;
    for (const auto& Site : Buildings)
    {
        const FStringView Id(Site.Id);
        if (Site.SkylineMesh || Id==TEXT("town-hall") || Id==TEXT("hotel-sails")) continue;
        const FVector Door=At(Site.Center-FVector2D(0.,Site.Size.Y*.5),SampleCoast(OriginM+Site.Center).GroundM+.12);
        const FVector Outside=Door-FVector(0,170.,0);
        Place(Outside,90.);
        City.Advance(*Yacht,.55f);
        if (City.ExplorerPrompt(*Yacht).Contains(TEXT("Close door"))) { Tap(EKeys::E); Place(Outside-FVector(0,170.,0),90.); City.Advance(*Yacht,.6f); Place(Outside,90.); }
        Walk(15);
        TestTrue(FString::Printf(TEXT("Running stops outside the closed %s door"),Site.Id),
            Explorer.ShoreFooting().Y<Door.Y-20. && Explorer.ShoreFooting().Y>Door.Y-100.);
        Tap(EKeys::E);
        City.Advance(*Yacht,.6f);
        Walk(9,false);
        TestTrue(FString::Printf(TEXT("The open %s doorway admits the character"),Site.Id),Explorer.ShoreFooting().Y>Door.Y+70.);
        const FVector Wall=Door+FVector(Site.Size.X*25.,0,0);
        Place(Wall-FVector(0,180.,0),90.);
        Explorer.Jump();
        Walk(15);
        TestTrue(FString::Printf(TEXT("A running jump cannot cross the %s wall"),Site.Id),Explorer.ShoreFooting().Y<Wall.Y-20.);
        Place(Wall-FVector(0,180.,0),90.);
        Explorer.CrouchOrDive(*Yacht);
        Walk(24,false);
        TestTrue(FString::Printf(TEXT("Crouching cannot cross the %s wall"),Site.Id),Explorer.ShoreFooting().Y<Wall.Y-20.);
        Explorer.CrouchOrDive(*Yacht);
        Place(Outside,90.);
        Tap(EKeys::E);
        Place(Outside-FVector(0,170.,0),90.);
        City.Advance(*Yacht,.6f);
        ++Doors;
    }
    TestEqual(TEXT("Walked into all six flagship buildings"),Doors,6);

    const FVector Quay=At({0.,-392.},-.15);
    Place(Quay-FVector(0,430.,0),90.,false);
    Walk(50);
    TestTrue(TEXT("The swimmer reaches the quay and stays on its seaward side"),
        Explorer.Mode()==ESkipperMode::Swim && Explorer.GetComponentLocation().Y<Quay.Y-20. && Explorer.GetComponentLocation().Y>Quay.Y-115.);

    const FVector2D Office(-322.,-265.);
    const FVector Clerk=At(Office+FVector2D(0,18.*.18+1.15),SampleCoast(OriginM+Office).GroundM+.13);
    Place(Clerk+FVector(167.,0,0),180.);
    for (int32 I=0;I<12;++I) City.Advance(*Yacht,.13f);
    TInlineComponentArray<UCapsuleComponent*> People(&City);
    UCapsuleComponent* ClerkBody=nullptr;
    for (auto* Body : People)
        if (Body->IsQueryCollisionEnabled() && FVector::DistSquared2D(Body->GetComponentLocation(),Clerk)<FMath::Square(45.)) ClerkBody=Body;
    if (TestNotNull(TEXT("The visible port clerk has a physical body"),ClerkBody))
    {
        Walk(24);
        const double Gap=Explorer.ShoreFooting().X-ClerkBody->GetComponentLocation().X;
        TestTrue(FString::Printf(TEXT("The player stops at the clerk's shoulder (%.1f cm)"),Gap),Gap>=49. && Gap<72.);
        TestTrue(TEXT("The physical body leaves conversation targeting available"),
            ClerkBody->GetCollisionResponseToChannel(ECC_Visibility)==ECR_Ignore && City.ExplorerPrompt(*Yacht).Contains(TEXT("Talk")));
    }
    TInlineComponentArray<UStaticMeshComponent*> Traffic(&City);
#if WITH_EDITOR
    // This synchronous test advances several districts within one engine frame.
    // Allow the same async mesh completion that an interactive visit receives.
    TArray<UStaticMesh*> Pending;
    for (auto* Mesh : Traffic)
        if (Mesh->Mobility==EComponentMobility::Movable && Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->IsCompiling())
            Pending.AddUnique(Mesh->GetStaticMesh());
    if (!Pending.IsEmpty()) FStaticMeshCompilingManager::Get().FinishCompilation(Pending);
#endif
    City.Advance(*Yacht,.14f);
    int32 TestedCars=0;
    for (auto* Mesh : Traffic)
    {
        if (Mesh->Mobility!=EComponentMobility::Movable || !Mesh->IsVisible() || !Mesh->GetStaticMesh()) continue;
        const FName Name=Mesh->GetStaticMesh()->GetFName();
        if (Name!=TEXT("SM_Taxi") && Name!=TEXT("SM_Bus") && Name!=TEXT("SM_Van")) continue;
        TestTrue(FString::Printf(TEXT("The body stops at the rendered %s (collision %d, Pawn %d, physics %d)"),*Name.ToString(),
            int32(Mesh->GetCollisionEnabled()),int32(Mesh->GetCollisionResponseToChannel(ECC_Pawn)),Mesh->IsPhysicsStateCreated()),
            HasSolidSide(*Mesh,Mesh->GetComponentTransform(),Query));
        ++TestedCars;
    }
    TestTrue(TEXT("The test exercised live street traffic"),TestedCars>0);
    // An actual walking resident passes a stationary player on the pavement.
    TMap<UCapsuleComponent*,FVector> Previous;
    for (auto* Body : People) if (Body->IsQueryCollisionEnabled()) Previous.Add(Body,Body->GetComponentLocation());
    City.Advance(*Yacht,.16f);
    bool bMetWalker=false;
    for (auto* Walker : People)
    {
        const auto* Before=Previous.Find(Walker);
        if (!Before || !Walker->IsQueryCollisionEnabled()) continue;
        const FVector Centre=Walker->GetComponentLocation(), Delta=Centre-*Before;
        if (Delta.Size2D()<8. || Delta.Size2D()>35.) continue;
        const FVector Direction=Delta.GetSafeNormal2D();
        const FVector Feet=Centre+Direction*164.-FVector(0,0,Walker->GetScaledCapsuleHalfHeight());
        if (World->OverlapBlockingTestByChannel(Feet+FVector(0,0,88),FQuat::Identity,ECC_Pawn,FCollisionShape::MakeCapsule(24,76),Query)) continue;
        Place(Feet,0.);
        const FVector Standing=Explorer.ShoreFooting();
        if (FMath::Abs(Standing.Z-Feet.Z)>45.) continue;
        double Nearest=DBL_MAX, Passed=0.;
        for (int32 I=0;I<114;++I)
        {
            City.Advance(*Yacht,.05f);
            Nearest=FMath::Min(Nearest,FVector::Dist2D(Walker->GetComponentLocation(),Standing));
            Passed=FMath::Max(Passed,FVector::DotProduct(Walker->GetComponentLocation()-Standing,Direction));
        }
        if (Nearest>116. || Passed<65.) continue;
        TestTrue(FString::Printf(TEXT("A moving resident passes outside the player's body at %.1f cm"),Nearest),Nearest>=51.);
        bMetWalker=true;
        break;
    }
    TestTrue(TEXT("A resident walked past while the player held position"),bMetWalker);

    // Follow the delivery van on its straight freight-apron lane. Use its
    // visible bounds and the normal traffic simulation to measure bumper clearance.
    Place(At({0.,-318.},SampleCoast(OriginM+FVector2D(0.,-318.)).GroundM),0.);
    auto* Freight=City.Cars.FindByPredicate([](const auto& Vehicle){ return Vehicle.bLoose; });
    if (TestNotNull(TEXT("The apron has a delivery van"),Freight))
    {
        const double Distance=Freight->Distance, Speed=Freight->Speed;
        ON_SCOPE_EXIT { Freight->Distance=Distance; Freight->Speed=Speed; };
        Freight->Distance=27.;
        Freight->Speed=2.5;
        City.Advance(*Yacht,.13f);
        auto* Delivery=Freight->Mesh;
        const FVector Start=Delivery->Bounds.Origin;
        for (int32 I=0;I<10;++I) City.Advance(*Yacht,.05f);
        const FVector Forward=(Delivery->Bounds.Origin-Start).GetSafeNormal2D();
        const double HalfLength=242.5;
        const FVector Front=Delivery->Bounds.Origin+Forward*HalfLength;
        FVector Feet=Front+Forward*540.;
        Feet.Z=Delivery->Bounds.GetBox().Min.Z;
        Place(Feet,0.);
        const FVector Standing=Explorer.ShoreFooting();
        double Nearest=DBL_MAX;
        for (int32 I=0;I<100;++I)
        {
            City.Advance(*Yacht,.05f);
            Nearest=FMath::Min(Nearest,FVector::DotProduct(Standing-Delivery->Bounds.Origin,Forward)-HalfLength);
        }
        TestTrue(FString::Printf(TEXT("The approaching van yields before its front bumper reaches the player (%.1f cm)"),Nearest),
            !Forward.IsNearlyZero() && Nearest>=24. && Nearest<480.);
        const FVector Stopped=Delivery->Bounds.Origin;
        Place(Standing+FVector::CrossProduct(FVector::UpVector,Forward)*380.,0.);
        for (int32 I=0;I<42;++I) City.Advance(*Yacht,.05f);
        TestTrue(TEXT("The van resumes when its lane clears"),FVector::DotProduct(Delivery->Bounds.Origin-Stopped,Forward)>100.);

        const FVector Van=Delivery->Bounds.Origin;
        FHitResult Roof;
        if (TestTrue(TEXT("The delivery van has a walkable roof"),
            World->LineTraceSingleByChannel(Roof,Van+FVector(0,0,250.),Van,ECC_Pawn,Query) &&
            Roof.GetComponent()==Delivery && Roof.ImpactNormal.Z>.68))
        {
            Place(Roof.ImpactPoint,0.);
            for (int32 I=0;I<60;++I)
            {
                City.Advance(*Yacht,1.f/60.f);
                Explorer.Advance(*Yacht,1.f/60.f);
            }
            TestTrue(TEXT("Standing on the roof carries the player and leaves the van moving"),
                FVector::Dist2D(Van,Delivery->Bounds.Origin)>180. &&
                FVector::Dist2D(Explorer.ShoreFooting(),Delivery->Bounds.Origin)<65.);
        }
    }
    Place(At({1800.,1800.},10.),0.);
    City.Advance(*Yacht,.2f);
    TestTrue(TEXT("Pooled residents release their bodies when the district unloads"),
        !People.ContainsByPredicate([](const auto* Body){return Body->IsQueryCollisionEnabled();}));
    TestTrue(TEXT("Hidden traffic releases its collision"),
        !Traffic.ContainsByPredicate([](const auto* C){return C->Mobility==EComponentMobility::Movable && !C->IsVisible() && C->IsQueryCollisionEnabled();}));
    AddInfo(FString::Printf(TEXT("Checked %d architectural meshes, %d offshore lighthouses, %d doorways and %d live traffic vehicles"),Confirmed.Num(),Stations,Doors,TestedCars));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianSwimPassages,"Sailing.Meridian.SwimPassages",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FMeridianSwimPassages::RunTest(const FString&)
{
    UWorld* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? World->GetFirstPlayerController() : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!Yacht || !Yacht->Meridian()) { AddError(TEXT("Swim passages need the playable Coral Pass map")); return false; }
    auto& Diver=Yacht->Explorer();
    if (!Diver.Away()) Yacht->ToggleExplorer();
    ON_SCOPE_EXIT { Diver.ClearInput(); if (Diver.Away()) Yacht->ToggleExplorer(); };
    constexpr float Frame=1.f/60.f;
    const auto StartSwim=[&](FVector Eye,double Heading)
    {
        Diver.Arrive(*Yacht,Eye-FVector(0,0,24.),false);
        Diver.Look(0.,0.);
        const FRotator View=Diver.GetComponentRotation();
        Diver.Look(FMath::FindDeltaAngleDegrees(View.Yaw,Heading)/.13,-View.Pitch/.13);
        Diver.SetMovement({},false,false,true);
        Diver.Advance(*Yacht,Frame);
    };
    const auto Cross=[&](const TCHAR* Site,FVector2D From,FVector2D To,double DepthM)
    {
        const FVector2D Axis=(To-From).GetSafeNormal();
        const double EyeZ=Yacht->RenderedSurfaceHeightM(OriginM+From)-DepthM;
        StartSwim(At(From,EyeZ),FVector(Axis,0.).Rotation().Yaw);
        Yacht->Meridian()->Advance(*Yacht,.35f);
        Diver.SetMovement({1.,0.},false,false,false);
        const FVector End=At(To,EyeZ);
        const int32 MaxFrames=FMath::CeilToInt((FVector2D::Distance(From,To)/2.6+1.)/Frame);
        double DriftZ=0.;
        for (int32 I=0; I<MaxFrames && Diver.Mode()==ESkipperMode::Swim &&
             FVector2D::DotProduct(FVector2D(End-Diver.GetComponentLocation()),Axis)>4.; ++I)
        {
            Diver.Advance(*Yacht,Frame);
            DriftZ=FMath::Max(DriftZ,FMath::Abs(Diver.GetComponentLocation().Z-End.Z));
        }
        const double Shortfall=FVector::Dist2D(Diver.GetComponentLocation(),End)*.01;
        TestTrue(FString::Printf(TEXT("%s at %.2f m: still swimming, %.2f m from exit, %.0f cm vertical drift"),Site,DepthM,Shortfall,DriftZ),
            Diver.Mode()==ESkipperMode::Swim && Shortfall<.12 && DriftZ<15.);
    };

    const double X=BerthU[4], SeaY=QuayV-PontoonOuterSetbackM, BerthY=QuayV-PontoonBerthEdgeSetbackM;
    Cross(TEXT("Between the outer pontoon piles"),{X,SeaY-2.},{X,BerthY+1.5},.68);
    Cross(TEXT("Between the piles in the other direction"),{X,BerthY+1.5},{X,SeaY-2.},1.23);
    Cross(TEXT("Along the row below the floating platforms"),{X-12.,SeaY+1.25},{X+12.,SeaY+1.25},.82);
    Cross(TEXT("Below a pontoon at depth"),{X+2.,SeaY-2.},{X+2.,BerthY+1.5},2.8);
    for (double Jetty : {WestVisitorPierX,EastVisitorPierX})
        Cross(TEXT("Under the long guest pier between concrete piles"),{Jetty-5.,-329.5},{Jetty+5.,-329.5},.76);
    Cross(TEXT("Across the sloping beach pier"),{240.,-547.},{252.,-547.},.67);
    Cross(TEXT("Under a bayfront finger"),{235.,-559.},{241.,-559.},1.08);
    const double CatX=EastVisitorPierX-VisitorPierWidthM*.5-.6-5.61*.5;
    Cross(TEXT("Along the water tunnel between the visitor catamaran hulls"),{CatX,-338.},{CatX,-354.},.47);

    // A direct approach must still stop against a real pile and the underside of the slab.
    StartSwim(At({X-9.,SeaY-2.},-.85),90.);
    Diver.SetMovement({1.,0.},true,false,false);
    for (int32 I=0; I<90; ++I) Diver.Advance(*Yacht,Frame);
    const double PileGap=SeaY+.35-.18-LocalXY(Diver.GetComponentLocation()).Y;
    TestTrue(FString::Printf(TEXT("The guide pile stops the swimmer at its face (gap %.2f m)"),PileGap),
        Diver.Mode()==ESkipperMode::Swim && PileGap>.20 && PileGap<.27);
    StartSwim(At({WestVisitorPierX,-329.5},-1.8),0.);
    Diver.SetMovement({},false,true,false);
    for (int32 I=0; I<135; ++I) Diver.Advance(*Yacht,Frame);
    const double RoofGap=(VisitorDeckM-.32)*100.-Diver.GetComponentLocation().Z;
    TestTrue(FString::Printf(TEXT("Surfacing meets the jetty underside (gap %.1f cm)"),RoofGap),
        Diver.Mode()==ESkipperMode::Swim && RoofGap>21. && RoofGap<28.);

    // A shallow shelf with a low roof admits a swimmer, then has room to stand beyond the roof.
    AActor* Shelf=World->SpawnActor<AActor>();
    if (!TestNotNull(TEXT("Shallow covered passage"),Shelf)) return false;
    ON_SCOPE_EXIT { Shelf->Destroy(); };
    const FVector2D ShelfXY(-244.,-371.);
    const double Water=Yacht->RenderedSurfaceHeightM(OriginM+ShelfXY);
    const auto Box=[&](FVector Center,FVector Extent)
    {
        auto* Body=NewObject<UBoxComponent>(Shelf);
        if (auto* Root=Shelf->GetRootComponent()) Body->SetupAttachment(Root);
        else Shelf->SetRootComponent(Body);
        Body->SetBoxExtent(Extent);
        Body->SetCollisionProfileName(TEXT("BlockAll"));
        Body->SetWorldLocation(Center);
        Body->RegisterComponent();
    };
    Box(At(ShelfXY,Water-1.),{650.,180.,12.});
    Box(At(ShelfXY-FVector2D(2.,0.),Water-.15),{240.,180.,8.});
    const FVector Start=At(ShelfXY-FVector2D(3.2,0.),Water-.56);
    StartSwim(Start,0.);
    Diver.SetMovement({1.,0.},false,false,false);
    for (int32 I=0; I<54; ++I) Diver.Advance(*Yacht,Frame);
    const FVector Under=Diver.GetComponentLocation();
    TestTrue(TEXT("Low headroom retains swimming and permits forward travel below the roof"),
        Diver.Mode()==ESkipperMode::Swim && Under.X>Start.X+125. && Under.Z<=Water*100.-45.);
    for (int32 I=0; I<100 && Diver.Mode()==ESkipperMode::Swim; ++I) Diver.Advance(*Yacht,Frame);
    TestTrue(TEXT("The swimmer stands on the shallow shelf after clearing its roof"),
        Diver.Mode()==ESkipperMode::Shore && Diver.ShoreFooting().X>At(ShelfXY).X+40. &&
        FMath::Abs(Diver.ShoreFooting().Z-(Water-.88)*100.)<2.);
    return true;
}
#endif
