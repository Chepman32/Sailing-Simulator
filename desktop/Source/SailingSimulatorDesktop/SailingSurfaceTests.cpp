#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodySetup.h"
#include "SailingGroundCover.h"
#include "SailingHullComponent.h"
#include "SailingPhysics.h"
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingUnderstory,"Sailing.Coast.GroundCover",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSailingUnderstory::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    if (!TestNotNull(TEXT("Playable world"),World)) return false;
    TActorIterator<ASailingWeather> Weather(World);
    auto* Cover=Weather ? Weather->FindComponentByClass<USailingGroundCover>() : nullptr;
    if (!TestNotNull(TEXT("Weather owns the terrain detail"),Cover)) return false;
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
