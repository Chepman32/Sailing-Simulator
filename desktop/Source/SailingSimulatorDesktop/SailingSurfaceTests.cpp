#if WITH_DEV_AUTOMATION_TESTS
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodySetup.h"
#include "ProceduralMeshComponent.h"
#include "SailingGroundCover.h"
#include "SailingHullComponent.h"
#include "SailingMegaIsland.h"
#include "SailingPhysics.h"
#include "SailingSeabed.h"
#include "SailingTrial.h"
#include "SailingWeather.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingHullContacts,"Sailing.Yacht.HullContacts",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSailingHullContacts::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    if (!TestNotNull(TEXT("Playable world"),World)) return false;
    TActorIterator<ASailingYachtPawn> Yacht(World);
    auto* Body=Yacht ? Cast<USailingHullComponent>(Yacht->GetRootComponent()) : nullptr;
    if (!TestNotNull(TEXT("The yacht uses the compound body"),Body)) return false;
    TestTrue(TEXT("The active body uses continuous collision detection"),Body->IsSimulatingPhysics() && Body->BodyInstance.bUseCCD);
    const FTransform Pose=Body->GetComponentTransform();
    const FVector Centre=Pose.InverseTransformPosition(Body->GetCenterOfMass());
    AddInfo(FString::Printf(TEXT("Measured mass %.1f kg, local COM in cm %s"),Body->GetMass(),*Centre.ToString()));
    TestEqual(TEXT("Loaded displacement in Chaos"),Body->GetMass(),float(Sailing::MassKg),.2f);
    TestTrue(TEXT("The loaded COM is 30 cm below the waterline"),Centre.Equals(FVector(0,0,-30),1.));
    auto* Skin=Body->BodyInstance.GetSimplePhysicalMaterial();
    TestTrue(TEXT("Gelcoat on simple contacts"),Skin && Skin->SurfaceType==SurfaceType11);
    TestTrue(TEXT("The hull limits rebound against harder materials"),Skin &&
        Skin->bOverrideRestitutionCombineMode && Skin->RestitutionCombineMode==EFrictionCombineMode::Min);
    const auto Hit=[&](FVector From,FVector To)
    {
        FHitResult Result;
        return Body->LineTraceComponent(Result,Pose.TransformPosition(From),Pose.TransformPosition(To),
            FCollisionQueryParams(SCENE_QUERY_STAT(SailingHullTest),false));
    };
    TestFalse(TEXT("Water passage is clear"),Hit({-640,0,0},{640,0,0}));
    TestTrue(TEXT("The roof of the passage blocks upward movement"),Hit({0,0,0},{0,0,125}));
    for (double Y : {-200.,200.})
        TestTrue(TEXT("The curved bow blocks the waterline"),Hit({610,Y,0},{425,Y,0}));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingWaterTiles,"Sailing.Coast.WaterTiles",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSailingWaterTiles::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    if (!TestNotNull(TEXT("Playable world"),World)) return false;
    TActorIterator<ASailingSea> Sea(World);
    if (!TestTrue(TEXT("Ocean loaded"),bool(Sea))) return false;
    TInlineComponentArray<UProceduralMeshComponent*> Tiles(*Sea);
    TMap<FVector,FVector2D> Footprints;
    int32 Triangles=0, CentreTiles=0;
    for (auto* Tile : Tiles)
    {
        const auto* Section=Tile->GetProcMeshSection(0);
        if (!TestNotNull(TEXT("Every ocean tile has a section"),Section)) return false;
        TestTrue(TEXT("Every tile uses the shared wave material"),Tile->GetMaterial(0)==Sea->SurfaceMaterial());
        TestFalse(TEXT("No empty ocean draws"),Section->ProcIndexBuffer.IsEmpty());
        const FBox& Bounds=Section->SectionLocalBox;
        if (Bounds.IsInsideOrOn(FVector::ZeroVector)) ++CentreTiles;
        TestTrue(TEXT("Bounds include wave displacement"),Bounds.Min.Z<=-1800. && Bounds.Max.Z>=1800.);
        Triangles+=Section->ProcIndexBuffer.Num()/3;
        for (const auto& Vertex : Section->ProcVertexBuffer)
        {
            const FVector2D& UV=Footprints.FindOrAdd(Vertex.Position,Vertex.UV0);
            if (UV!=Vertex.UV0)
            {
                AddError(TEXT("Wave footprints differ on a shared tile edge"));
                return false;
            }
        }
    }
    TestEqual(TEXT("Only one tile contains the camera anchor"),CentreTiles,1);
    // The 128-cell grid keeps the 20.16 m half-width. The offshore rings
    // halve their perimeter three times as radial spacing increases.
    constexpr int32 NearPositions=129*129;
    constexpr int32 HorizonEdges=64;
    constexpr int32 Positions=NearPositions+28*512+59*256+10*128+HorizonEdges;
    int32 NearCount=0, HorizonCount=0;
    for (const auto& Entry : Footprints)
    {
        const double RadiusCm=FMath::Max(FMath::Abs(Entry.Key.X),FMath::Abs(Entry.Key.Y));
        if (RadiusCm<=2016.01) ++NearCount;
        if (FMath::IsNearlyEqual(RadiusCm,3800000.,.5)) ++HorizonCount;
    }
    TestEqual(TEXT("The complete high density patch surrounds the camera"),NearCount,NearPositions);
    TestEqual(TEXT("The last ring closes at 38 km"),HorizonCount,HorizonEdges);
    TestEqual(TEXT("The tiles retain all water positions"),Footprints.Num(),Positions);
    // A triangulated disk with V vertices and B boundary edges has 2V-2-B faces.
    TestEqual(TEXT("The tiles retain all water triangles"),Triangles,2*Positions-2-HorizonEdges);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingSeabedLighting,"Sailing.Coast.SeabedLighting",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSailingSeabedLighting::RunTest(const FString&)
{
    using namespace Sailing::Seabed;
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    if (!TestNotNull(TEXT("Playable world"),World)) return false;
    int32 Count=0;
    for (TActorIterator<AActor> Actor(World); Actor; ++Actor)
    {
        TInlineComponentArray<UInstancedStaticMeshComponent*> Layers(*Actor);
        for (auto* Layer : Layers)
        {
            const UStaticMesh* Mesh=Layer->GetStaticMesh();
            if (!Mesh || !IsTerrain(Mesh->GetFName())) continue;
            bool bFoundGround=false;
            for (int32 Slot=0;Slot<Mesh->GetStaticMaterials().Num();++Slot)
            {
                UMaterialInterface* Original=Mesh->GetMaterial(Slot);
                auto* Bound=Layer->GetMaterial(Slot);
                if (!Original || Original->GetFName()!=TEXT("M_CoastalGround"))
                {
                    TestTrue(TEXT("Cave rock keeps its original material"),Original==Bound);
                    continue;
                }
                bFoundGround=true;
                if (!TestNotNull(TEXT("Offshore material"),Bound)) return false;
                TestEqual(TEXT("Deep tiles select only sediment"),Bound->GetFName(),FName(TEXT("MI_OffshoreSediment")));
                TestTrue(TEXT("Wet and dry beach share the original clear coat lighting"),
                    Original->GetShadingModels().HasOnlyShadingModel(MSM_ClearCoat));
                TestTrue(TEXT("Only the submerged instance omits the coat lobe"),
                    Bound->GetShadingModels().HasOnlyShadingModel(MSM_DefaultLit));
                TestTrue(TEXT("Sediment uses the same ground and physical surface"),
                    Bound->GetMaterial()==Original && Bound->GetPhysicalMaterial()==Original->GetPhysicalMaterial());
            }
            TestTrue(TEXT("Seabed has ground"),bFoundGround);
            for (int32 I=0; I<Layer->GetInstanceCount(); ++I)
            {
                FTransform Pose;
                if (!TestTrue(TEXT("Even the highest point uses full sediment"),
                    Layer->GetInstanceTransform(I,Pose,true) &&
                    Mesh->GetBoundingBox().TransformBy(Pose).Max.Z<=FullSedimentZCm)) return false;
                ++Count;
            }
        }
    }
    TestEqual(TEXT("All surveyed seabed tiles are present"),Count,4*Extent*Extent);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingSurfaceBindings,"Sailing.Coast.PhysicalSurfaces",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSailingSurfaceBindings::RunTest(const FString&)
{
    const TCHAR* Finishes[]={
        TEXT("MegaIsland/Materials/M_Asphalt"), TEXT("MegaIsland/Materials/M_Timber"),
        TEXT("Coastal/Materials/M_CoastalGround"), TEXT("Coastal/Materials/M_DuneGrass"),
        TEXT("MegaIsland/Materials/M_Marble"), TEXT("MegaIsland/Materials/M_Rail"),
        TEXT("MegaIsland/Materials/M_Concrete"), TEXT("Coastal/Materials/M_TidalRock"),
        TEXT("MegaIsland/Materials/M_Ground"), TEXT("Coastal/Materials/M_CoralWater"),
        TEXT("Coastal/Materials/M_SaltwaterGelcoat"), TEXT("Coastal/Materials/M_VolcanicRock")
    };
    for (int32 I=0; I<UE_ARRAY_COUNT(Finishes); ++I)
    {
        auto* M=LoadObject<UMaterialInterface>(nullptr,*FString::Printf(TEXT("/Game/%s"),Finishes[I]));
        auto* P=M ? M->GetPhysicalMaterial() : nullptr;
        if (!TestNotNull(Finishes[I],P)) continue;
        TestTrue(Finishes[I],int32(P->SurfaceType)==I+1 && P->Density>0.f && P->Friction>=0.f &&
            P->StaticFriction>=P->Friction && P->Restitution>=0.f && P->Restitution<.2f);
        if (P->SurfaceType==SurfaceType8 || P->SurfaceType==SurfaceType10)
            TestTrue(TEXT("Wet surfaces limit grip"),P->bOverrideFrictionCombineMode &&
                P->FrictionCombineMode==EFrictionCombineMode::Min);
        if (P->SurfaceType==SurfaceType10)
            TestEqual(TEXT("The density matches the buoyancy model in g/cm3"),P->Density,1.025f,.0001f);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingBeachTrees,"Sailing.Coast.BeachTrees",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSailingBeachTrees::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    if (!TestNotNull(TEXT("Playable world"),World)) return false;
    TActorIterator<ASailingYachtPawn> Yacht(World);
    if (!Yacht || !Yacht->Meridian() || !Yacht->ShoreGeometry()) return false;
    const auto& Map=*Yacht->ShoreGeometry();
    const auto& Cay=Sailing::Islands::Cays()[0];
    const FVector2D Centre=Sailing::Meridian::OriginM+Cay.Centre;
    TestTrue(TEXT("The island interior can grow trees"),Map.CanPlant(Centre));
    for (int32 I=0; I<96; ++I)
    {
        const FVector2D Rim=Sailing::Meridian::OriginM+Cay.Rim(I*UE_TWO_PI/96.);
        if (!TestFalse(TEXT("The first 15 metres of beach stay bare"),
            Map.CanPlant(Rim+(Centre-Rim).GetSafeNormal()*14.99))) return false;
    }

    TInlineComponentArray<UInstancedStaticMeshComponent*> Layers(Yacht->Meridian());
    for (TActorIterator<ASailingGrove> Grove(World); Grove; ++Grove)
        Layers.Add(Grove->FindComponentByClass<UInstancedStaticMeshComponent>());
    int32 Trees=0, Hits=0, Stems=0, ForkHits=0;
    for (const auto* Layer : Layers)
    {
        if (!Layer || !Layer->GetStaticMesh()) continue;
        if (Layer->ComponentHasTag(TEXT("TreeTrunks")))
        {
            Stems+=Layer->GetInstanceCount();
            TestTrue(TEXT("Trunks do not intercept interactions or boats"),
                Layer->GetCollisionResponseToChannel(ECC_Visibility)==ECR_Ignore &&
                Layer->GetCollisionResponseToChannel(ECC_PhysicsBody)==ECR_Ignore);
            continue;
        }
        const FString Name=Layer->GetStaticMesh()->GetName();
        const bool Tree=Name.StartsWith(TEXT("SM_CoconutPalm")) || Name==TEXT("SM_IslandTree02") || Name==TEXT("SM_JacarandaTree");
        if (!Tree && Name!=TEXT("SM_DuneGrass") && Name!=TEXT("SM_Fern02") && Name!=TEXT("SM_Anthurium")) continue;
        for (int32 I=0; I<Layer->GetInstanceCount(); ++I)
        {
            FTransform Root;
            Layer->GetInstanceTransform(I,Root,true);
            if (!Map.CanPlant(FVector2D(Root.GetLocation())*.01))
            {
                AddError(FString::Printf(TEXT("Beach plant %s at %s"),*Name,*Root.GetLocation().ToString()));
                return false;
            }
            if (!Tree) continue;
            ++Trees;
            if (Name==TEXT("SM_IslandTree02") && ForkHits<12)
            {
                // Probe a branch outside the former straight trunk in both directions.
                const FVector Fork=Root.TransformPosition({-96,108,253});
                const FVector Across=Root.TransformVector({90,0,0});
                for (double Side : {-1.,1.})
                {
                    FHitResult Contact;
                    if (World->SweepSingleByChannel(Contact,Fork+Side*Across,Fork,FQuat::Identity,ECC_Pawn,
                        FCollisionShape::MakeSphere(12.),FCollisionQueryParams(NAME_None,true)) &&
                        Contact.GetComponent()->ComponentHasTag(TEXT("TreeTrunks"))) ++ForkHits;
                }
            }
            if (Hits>=20 || Root.GetScale3D().Z<.7) continue;
            const FVector Chest=Root.GetLocation()+FVector(0,0,110);
            FHitResult Hit;
            if (World->SweepSingleByChannel(Hit,Chest+FVector(120,0,0),Chest,FQuat::Identity,ECC_Pawn,
                FCollisionShape::MakeCapsule(28.,60.),FCollisionQueryParams(NAME_None,true)) &&
                Hit.GetComponent() && Hit.GetComponent()->ComponentHasTag(TEXT("TreeTrunks"))) ++Hits;
        }
    }
    AddInfo(FString::Printf(TEXT("%d trees, %d trunks, %d walking contacts"),Trees,Stems,Hits));
    TestTrue(TEXT("Every surviving tree has a stem"),Trees>0 && Stems>=Trees);
    TestEqual(TEXT("The walking capsule stops at trunks"),Hits,20);
    TestTrue(TEXT("Low forks are solid from both sides on multiple trees"),ForkHits>=12);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingUnderstory,"Sailing.Coast.GroundCover",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSailingUnderstory::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    if (!TestNotNull(TEXT("Playable world"),World)) return false;
    TActorIterator<ASailingWeather> Weather(World);
    auto* Cover=Weather ? Weather->FindComponentByClass<USailingGroundCover>() : nullptr;
    if (!TestNotNull(TEXT("Weather owns the terrain detail"),Cover)) return false;
    TActorIterator<ASailingYachtPawn> Yacht(World);
    if (!Yacht || !Yacht->ShoreGeometry()) return false;
    const FVector Eye(34850.,10950.,560.);
    const auto Fill=[&](FVector Camera)
    {
        for (int32 Step=0;Step<289;++Step) Cover->Advance(Camera,3,false);
    };
    Cover->Advance(Eye,0,false);
    Fill(Eye);
    TInlineComponentArray<UInstancedStaticMeshComponent*> Layers(*Weather);
    Layers.RemoveAll([](const auto* Layer){return !Layer->ComponentHasTag(TEXT("IslandGroundCover"));});
    TestEqual(TEXT("Grass, fern, broadleaf, stone and branch layers"),Layers.Num(),5);
    TMap<UInstancedStaticMeshComponent*,FTransform> First;
    for (auto* Layer : Layers)
    {
        TestFalse(TEXT("Ground cover never blocks the player"),Layer->IsCollisionEnabled());
        AddInfo(FString::Printf(TEXT("%s instances %d"),*Layer->GetStaticMesh()->GetName(),Layer->GetInstanceCount()));
        FTransform Root;
        const FName Mesh=Layer->GetStaticMesh()->GetFName();
        if (Mesh!=TEXT("SM_Boulder") && Mesh!=TEXT("SM_FindDriftwood"))
            for (int32 I=0; I<Layer->GetInstanceCount(); ++I)
                if (!TestTrue(TEXT("Streamed plants stay clear of the beach"),Layer->GetInstanceTransform(I,Root,true) &&
                    Yacht->ShoreGeometry()->CanPlant(FVector2D(Root.GetLocation())*.01))) return false;
        if (TestTrue(TEXT("Long Cay has this layer"),Layer->GetInstanceTransform(0,Root,true))) First.Add(Layer,Root);
    }
    Fill(Eye+FVector(1350.,900.,0.));
    // Evict even the far side of the retained ring before testing regeneration.
    Fill(Eye+FVector(12000.,0.,0.));
    Fill(Eye);
    for (const auto& Pair : First)
    {
        FTransform Root;
        TestTrue(TEXT("Eviction and return preserve rooted placement"),
            Pair.Key->GetInstanceTransform(0,Root,true) && Pair.Value.Equals(Root,.01));
    }
    Cover->Advance(Eye,3,true);
    for (auto* Layer : Layers)
        TestTrue(TEXT("Fast Ultra keeps detail beyond twenty metres"),Layer->InstanceEndCullDistance>=2000);
    Cover->Advance(Eye,0,false);
    for (auto* Layer : Layers) TestEqual(TEXT("Low releases the whole window"),Layer->GetInstanceCount(),0);
    return true;
}
#endif
