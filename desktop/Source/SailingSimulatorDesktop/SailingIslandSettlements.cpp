#include "SailingMegaIsland.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "SailingTreeCollision.h"
#include "SailingBodyCollision.h"
#include "SailingCollection.h"
#include "SailingMooringComponent.h"
#include "SailingTrial.h"

using namespace Sailing::Meridian;
using namespace Sailing::Islands;

namespace
{
constexpr double CoastalPalmSpacingM=11.;
constexpr double GlassLiftApproachY=4.55;
constexpr double CoastalPalmHeightCm=800.;
const FVector CoastalPalmScale(1.17,1.17,1.35);
const FName SinglePalm(TEXT("Coastal_CoconutPalm1"));

// Soil, scrub and trees share one irregular boundary across the radial mesh seam.
double GroveNoise(FVector2D P)
{
    return FMath::PerlinNoise2D(P*.036)+.43*FMath::PerlinNoise2D(P*.094);
}

double GroveCover(double Height,double Inland,double Patch)
{
    constexpr double Beach = Sailing::FShoreMap::BeachWidthM;
    return FMath::SmoothStep(.62,1.12,Height)*FMath::SmoothStep(Beach,Beach+7.,Inland+FMath::Min(0.,8.*Patch));
}

enum class EHouseDesign : uint8 { Pilot, Modern15, Haus };

struct FHousePlacement
{
    const TCHAR* Island;
    FVector2D Centre, Landing;
    double Yaw;
    FIntVector FindKey;
    FVector2D FindOffset;
    Sailing::Cargo::EItem Item;
    EHouseDesign Design;
};

struct FHouseDoorPlacement
{
    const TCHAR* Mesh;
    FVector Hinge, UsePoint;
    double ClosedYaw;
};

const FHouseDoorPlacement PilotDoors[] = {
    {TEXT("SM_PilotHouseFrontDoor"),{.421,-3.505,0.},{0.,-3.47,1.2},0.}
};

// Modern 15 mesh origins are at the authored hinges, with each closed leaf aligned along local X.
const FHouseDoorPlacement Modern15Doors[] = {
    {TEXT("SM_M15_FrontDoor"),{4.,-1.2,0.},{4.,-.72,1.2},90.},
    {TEXT("SM_M15_GlassDoorA"),{-4.,-.1,-.1},{-4.,-.85,1.2},-90.},
    {TEXT("SM_M15_GlassDoorB"),{-2.5,-1.6,-.1},{-3.25,-1.6,1.2},180.},
    {TEXT("SM_M15_InteriorDoorA"),{2.1,0.,-.1},{1.85,0.,1.2},180.},
    {TEXT("SM_M15_InteriorDoorB"),{1.1,0.,-.1},{1.35,0.,1.2},0.}
};

constexpr double HausEntryY=-.72885;
const FHouseDoorPlacement HausDoors[] = {
    {TEXT("SM_SuppliedHausDoor"),{4.6759,-1.15652,0.},{4.70,HausEntryY,1.2},90.}
};

// House find keys are part of the saved collection state.
const FIntVector MoonShellFindKey(-35,144,-1);
constexpr double Modern15EntryY=-.4625;
const FHousePlacement HousePlacements[] = {
    {TEXT("Moon Shell"),{-731.,476.},{-742.,449.},0.,MoonShellFindKey,{-.60,-1.34},Sailing::Cargo::EItem::Driftwood,EHouseDesign::Pilot},
    {TEXT("Moon Shell"),{-658.,476.},{-658.46,457.95},-90.,{-658,476,-2},{2.9,Modern15EntryY},Sailing::Cargo::EItem::Token,EHouseDesign::Modern15},
    {TEXT("Moon Shell"),{-663.,524.},{-646.36,523.27},0.,{-663,524,-3},{4.24,HausEntryY},Sailing::Cargo::EItem::Pendant,EHouseDesign::Haus},
    {TEXT("Juniper Cay"),{-768.,-20.},{-767.54,-7.},90.,{},{},Sailing::Cargo::EItem::None,EHouseDesign::Modern15},
    {TEXT("Juniper Cay"),{-603.,-26.},{-615.,-32.},210.,{},{},Sailing::Cargo::EItem::None,EHouseDesign::Haus},
    {TEXT("Mangrove Key"),{517.,-332.},{525.,-323.},135.,{},{},Sailing::Cargo::EItem::None,EHouseDesign::Pilot},
    {TEXT("Mangrove Key"),{424.,-323.},{431.,-312.},60.,{},{},Sailing::Cargo::EItem::None,EHouseDesign::Modern15}
};

bool ReservePalmPosition(TArray<FVector2D>& PlantedM,FVector2D PlaceM)
{
    if (PlantedM.ContainsByPredicate([&](FVector2D Other)
        { return FVector2D::DistSquared(PlaceM,Other)<FMath::Square(CoastalPalmSpacingM); })) return false;
    PlantedM.Add(PlaceM);
    return true;
}
}

void ASailingMegaIsland::SpaceOriginalPalms()
{
    auto* Singles=Batch(SinglePalm,NAME_None,false,105000);
    if (!Singles) return;
    TArray<UInstancedStaticMeshComponent*> Groves;
    for (TActorIterator<ASailingGrove> It(GetWorld()); It; ++It)
        if (auto* Grove=It->FindComponentByClass<UInstancedStaticMeshComponent>(); Grove &&
            Grove->GetStaticMesh() && Grove->GetStaticMesh()->GetName().StartsWith(TEXT("SM_CoconutPalm")))
            Groves.Add(Grove);
    Groves.Sort([](const UInstancedStaticMeshComponent& A,const UInstancedStaticMeshComponent& B)
        { return A.GetOwner()->GetFName().LexicalLess(B.GetOwner()->GetFName()); });
    TArray<FVector2D> PlantedM;
    for (auto* Grove : Groves)
    {
        TArray<int32> Remove;
        for (int32 I=0;I<Grove->GetInstanceCount();++I)
        {
            FTransform Palm;
            if (!Grove->GetInstanceTransform(I,Palm,true) || Palm.GetLocation().Z>CoastalPalmHeightCm) continue;
            Remove.Add(I);
            if (!ReservePalmPosition(PlantedM,FVector2D(Palm.GetLocation())*.01)) continue;
            Palm.SetScale3D(Palm.GetScale3D()*CoastalPalmScale);
            Singles->AddInstance(Palm,true);
        }
        if (!Remove.IsEmpty()) Grove->RemoveInstances(Remove);
    }
}

void USailingTreeCollision::BuildWood(FName Mesh)
{
    Wood=NewObject<UBodySetup>(this,NAME_None,RF_Transient);
    Wood->bNeverNeedsCookedCollisionData=true;
    Wood->CollisionTraceFlag=CTF_UseSimpleAsComplex;
    // Local centre lines in cm measured from the bark sections of LOD 0.
    // Each species shares one compound shape, with one body per planted tree.
    const auto Limb=[this](FVector A,FVector B,double Radius)
    {
        auto& Branch=Wood->AggGeom.SphylElems.AddDefaulted_GetRef();
        Branch.Center=(A+B)*.5;
        Branch.Rotation=FRotationMatrix::MakeFromZ(B-A).Rotator();
        Branch.Radius=Radius;
        Branch.Length=FMath::Max(1.,(B-A).Size()-Radius);
    };
    if (Mesh==TEXT("SM_IslandTree02"))
    {
        Limb({8,0,0},{10,8,102},47);
        Limb({10,8,86},{-10,54,133},38);
        Limb({-10,54,133},{-85,47,205},29);
        Limb({-85,47,205},{-124,216,330},21);
        Limb({-85,47,205},{-80,-42,321},18);
        Limb({-85,47,205},{-140,22,356},16);
        Limb({-10,54,130},{42,83,220},31);
        Limb({42,83,220},{86,218,320},23);
        Limb({42,83,220},{-9,215,320},17);
        Limb({42,83,220},{90,25,355},15);
        Limb({32,-20,80},{30,-15,172},18);
    }
    else if (Mesh==TEXT("SM_JacarandaTree"))
    {
        Limb({8,0,0},{16,-9,103},43);
        Limb({16,-9,88},{-25,-32,194},26);
        Limb({-25,-32,194},{-96,-164,284},17);
        Limb({-25,-32,194},{-174,6,340},19);
        Limb({-25,-32,194},{13,-61,380},14);
        Limb({22,-5,87},{67,14,163},28);
        Limb({67,14,163},{87,109,350},18);
        Limb({67,14,163},{181,-7,239},23);
        Limb({181,-7,239},{199,39,325},15);
        Limb({181,-7,239},{193,-95,325},15);
    }
    else if (Mesh==TEXT("SM_CoconutPalm"))
    {
        // The inland coconut mesh is a clump with several separate stems.
        Limb({-76,11,0},{-180,-124,200},30);
        Limb({-180,-124,200},{-71,-260,400},22);
        Limb({-68,0,0},{-150,89,200},30);
        Limb({-150,89,200},{-239,78,400},23);
        Limb({54,0,0},{-4,48,200},32);
        Limb({-4,48,200},{-135,-42,400},24);
        Limb({44,-30,0},{41,-61,200},29);
        Limb({41,-61,200},{-34,-47,300},23);
    }
    else
    {
        Limb({0,0,0},{12,-4,200},24);
        Limb({12,-4,200},{52,-13,470},19);
    }
}

void ASailingMegaIsland::FinishVegetation(const Sailing::FShoreMap& ShoreMap)
{
    // Filter the cooked groves and the generated batches in the same world
    // space before building their render trees and the player's obstacles.
    TMap<FName,TArray<FTransform>> Trunks;
    const auto IsTree=[](FName Mesh)
    {
        return Mesh==TEXT("SM_IslandTree02") || Mesh==TEXT("SM_JacarandaTree") ||
            Mesh.ToString().StartsWith(TEXT("SM_CoconutPalm"));
    };
    const auto Filter=[&](UInstancedStaticMeshComponent* Plants)
    {
        if (!Plants || !Plants->GetStaticMesh()) return;
        const FName Mesh=Plants->GetStaticMesh()->GetFName();
        const bool Tree=IsTree(Mesh);
        if (!Tree && Mesh!=TEXT("SM_DuneGrass") && Mesh!=TEXT("SM_Fern02") && Mesh!=TEXT("SM_Anthurium")) return;
        TArray<int32> Remove;
        for (int32 I=Plants->GetInstanceCount()-1; I>=0; --I)
        {
            FTransform Root;
            if (!Plants->GetInstanceTransform(I,Root,true)) continue;
            if (!ShoreMap.CanPlant(FVector2D(Root.GetLocation())*.01)) Remove.Add(I);
            else if (Tree) Trunks.FindOrAdd(Mesh).Add(Root);
        }
        if (!Remove.IsEmpty()) Plants->RemoveInstances(Remove,true);
    };
    for (TActorIterator<ASailingGrove> It(GetWorld()); It; ++It)
        Filter(It->FindComponentByClass<UInstancedStaticMeshComponent>());
    for (const auto& Entry : Batches)
    {
        Filter(Entry.Value);
        Entry.Value->BuildTreeIfOutdated(false,true);
    }
    for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
    {
        auto* Component=It->GetStaticMeshComponent();
        if (!Component || !Component->GetStaticMesh()) continue;
        const FName Mesh=Component->GetStaticMesh()->GetFName();
        if (!IsTree(Mesh)) continue;
        Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        if (ShoreMap.CanPlant(FVector2D(Component->GetComponentLocation())*.01))
            Trunks.FindOrAdd(Mesh).Add(Component->GetComponentTransform());
        else Component->SetVisibility(false);
    }
    for (const auto& Group : Trunks)
    {
        auto* Stems=NewObject<USailingTreeCollision>(this);
        Stems->SetupAttachment(GetRootComponent());
        Stems->SetMobility(EComponentMobility::Static);
        Stems->SetStaticMesh(Asset(TEXT("Cylinder")));
        Stems->BuildWood(Group.Key);
        Stems->SetVisibility(false);
        Stems->SetCastShadow(false);
        Stems->ComponentTags.Add(TEXT("TreeTrunks"));
        Sailing::SetExplorerObstacle(*Stems);
        // Register the island transform before converting world-space roots to local space.
        Stems->RegisterComponent();
        Stems->AddInstances(Group.Value,false,true,false);
    }
}

void ASailingMegaIsland::PopulateBeach(const TArray<FVector>& Trail,int32 Count)
{
    if (Trail.Num()<2) return;
    const int32 Path=Paths.Num();
    Paths.AddDefaulted_GetRef().Build({TEXT("Beach"),Trail.GetData(),Trail.Num(),2.8,true,false},0.);
    FRandomStream Pace(1193+Path);
    for (int32 I=0; I<Count; ++I)
    {
        auto& W=Walkers.AddDefaulted_GetRef();
        W.Path=Path;
        W.Phase=Paths[Path].Length*(I+.35)/Count;
        W.Position=Paths[Path].At(W.Phase,W.Direction);
        W.Pace=W.Speed=Pace.FRandRange(.83,1.43);
        if (Count>=5 && I==1)
        {
            const int32 Lead=Walkers.Num()-2;
            W.Partner=Lead; W.bFollower=true;
            W.Phase=FMath::Max(0.,Walkers[Lead].Phase-.76);
            W.Speed=W.Pace=Walkers[Lead].Speed;
            W.LaneOffset=.54; Walkers[Lead].LaneOffset=-.54;
            Walkers[Lead].Partner=Lead+1;
            W.Position=Paths[Path].At(W.Phase,W.Direction);
        }
    }
}

void ASailingMegaIsland::PopulateOriginalIslands()
{
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(IslandBeachWalk),true);
    for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
    {
        auto* Mesh=It->GetStaticMeshComponent();
        if (!Mesh || !Mesh->GetStaticMesh()) continue;
        const FString Name=Mesh->GetStaticMesh()->GetName();
        if (!Name.EndsWith(TEXT("Cay")) && Name!=TEXT("SM_CloudHead") && Name!=TEXT("SM_Volcano")) continue;
        const FVector Centre=Mesh->GetComponentLocation();
        const double Top=Mesh->Bounds.Origin.Z+Mesh->Bounds.BoxExtent.Z+100.;
        TArray<FVector> Trail;
        for (int32 I=0; I<=16; ++I)
        {
            const double Angle=.38+I*.068;
            const FVector2D Direction(FMath::Cos(Angle),FMath::Sin(Angle));
            double Near=0.,Far=Mesh->Bounds.SphereRadius*1.2;
            FHitResult Ground;
            for (int32 Step=0; Step<11; ++Step)
            {
                const double R=(Near+Far)*.5;
                const FVector2D XY=FVector2D(Centre)+Direction*R;
                if (Mesh->LineTraceComponent(Ground,FVector(XY,Top),FVector(XY,100.),Query)) Near=R;
                else Far=R;
            }
            const FVector2D XY=FVector2D(Centre)+Direction*Near*.96;
            if (Mesh->LineTraceComponent(Ground,FVector(XY,Top),FVector(XY,20.),Query))
                Trail.Add(FVector(LocalXY(Ground.ImpactPoint),Ground.ImpactPoint.Z*.01-.2));
        }
        PopulateBeach(Trail,Name==TEXT("SM_LightCay") ? 2 : 5);
    }
}

void ASailingMegaIsland::BuildIsland(const FCay& Cay,int32 Index)
{
    const auto Ground=[&](FVector2D Local){return Cay.Height(Local,Cay.Distance(Local));};
    TGuardValue<int32> DrawLimit(IslandDrawLimitCm,Cay.TowerMesh ? FMath::RoundToInt(LandmarkDrawDistanceM*100.) : 0);
    auto* TerrainMesh=NewObject<UProceduralMeshComponent>(this);
    if (IslandDrawLimitCm) TerrainMesh->SetCullDistance(IslandDrawLimitCm);
    TerrainMesh->SetupAttachment(GetRootComponent());
    TerrainMesh->SetRelativeLocation(FVector(Cay.Centre,0.)*100.);
    TerrainMesh->SetMobility(EComponentMobility::Static);
    TerrainMesh->SetCollisionProfileName(TEXT("BlockAll"));
    TerrainMesh->SetCanEverAffectNavigation(false);
    TerrainMesh->ComponentTags.Add(TEXT("IslandTerrain"));

    TArray<FVector> Vertices,Normals;
    TArray<FVector2D> UV;
    TArray<FLinearColor> Colours;
    TArray<int32> Faces;
    const auto Vertex=[&](FVector2D Local) {
        const double Inland=-Cay.Distance(Local);
        const double Z=Cay.Height(Local,-Inland);
        const FVector2D Relative=Local-Cay.Centre;
        Vertices.Add(FVector(Relative,Z)*100.);
        UV.Add(Relative*.25);
        const double Dx=Ground(Local+FVector2D(.5,0.))-Ground(Local-FVector2D(.5,0.));
        const double Dy=Ground(Local+FVector2D(0.,.5))-Ground(Local-FVector2D(0.,.5));
        const FVector N=FVector(-Dx,-Dy,1.).GetSafeNormal();
        Normals.Add(N);
        Colours.Add(FLinearColor(FMath::SmoothStep(.10,.49,1.-N.Z),GroveCover(Z,Inland,GroveNoise(Local)),0,1));
    };
    constexpr int32 Sectors=96, InlandRings=24, ShelfRings=20;
    Vertex(Cay.Centre);
    for (int32 Ring=1; Ring<=InlandRings+ShelfRings; ++Ring)
    {
        const double D=Ring<=InlandRings ? Cay.Radii.GetMin()*(double(Ring)/InlandRings-1.) : (Ring-InlandRings)*4.5;
        const int32 Start=Vertices.Num();
        for (int32 S=0; S<Sectors; ++S)
        {
            Vertex(Cay.Rim(S*UE_TWO_PI/Sectors,D));
            const int32 A=Start+S, B=Start+(S+1)%Sectors;
            if (Ring==1) Faces.Append({0,B,A});
            else Faces.Append({A-Sectors,B,A, A-Sectors,B-Sectors,B});
        }
    }
    TerrainMesh->CreateMeshSection_LinearColor(0,Vertices,Faces,Normals,UV,Colours,{},true,false);
    TerrainMesh->SetMaterial(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Coastal/Materials/M_CoastalGround")));
    TerrainMesh->RegisterComponent();

    if (Cay.TowerMesh)
    {
        const auto Z=Cay.TowerHeights();
        Box(TEXT("Concrete"),FVector(Cay.Centre,(Z.X+Z.Y)*.5),{Cay.TowerSize.X,Cay.TowerSize.Y,Z.Y-Z.X+.32},true);
        const int32 DrawDistance=IslandDrawLimitCm;
        Model(Cay.TowerMesh,FVector(Cay.Centre,Z.Y+.16),Cay.TowerSize,0.,true,DrawDistance);
        if (auto* Tower=Batch(Cay.TowerMesh,NAME_None,true,DrawDistance,true))
            Tower->SetCullDistance(DrawDistance);
        if (FCString::Strcmp(Cay.TowerMesh,TEXT("Sky_London"))==0) BuildGlassLift(Cay,Z.Y+.16);
    }

    const auto PlaceHouseMesh=[&](UStaticMesh* Mesh,FVector Position,FRotator Rotation,bool bMoving=false)
    {
        auto* Component=NewObject<UStaticMeshComponent>(this);
        Component->SetupAttachment(GetRootComponent());
        Component->SetMobility(bMoving ? EComponentMobility::Movable : EComponentMobility::Static);
        Component->SetRelativeLocationAndRotation(Position*100.,Rotation);
        // Modern 15 mixes transparent panes and opaque walls in a single mesh.
        // Its supplied materials and their fallback geometry must stay together.
        Component->bDisallowNanite=Mesh->GetName().StartsWith(TEXT("SM_M15_"));
        Component->SetStaticMesh(Mesh);
        if (Component->bDisallowNanite && ClearPane)
            for (int32 Slot=0;Slot<Mesh->GetStaticMaterials().Num();++Slot)
                if (const auto* Surface=Mesh->GetMaterial(Slot); Surface && Surface->GetFName()==TEXT("Glass"))
                    Component->SetMaterial(Slot,ClearPane);
        Component->SetCollisionProfileName(bMoving ? TEXT("BlockAllDynamic") : TEXT("BlockAll"));
        Component->SetGenerateOverlapEvents(false);
        Component->SetCanEverAffectNavigation(false);
        Component->RegisterComponent();
        return Component;
    };

    // Seat the visible foundation into the landscape without changing any
    // of the existing slabs, ramps, door collision or interaction points.
    TArray<FVector> ApronVertices,ApronNormals;
    TArray<FVector2D> ApronUV;
    TArray<FLinearColor> ApronPaint;
    TArray<int32> ApronFaces;
    const auto DressFoundation=[&](FVector2D Centre,FVector2D Half,FRotator Facing,double FoundationTop,
                                    FVector2D EntranceApproach,int32 Seed)
    {
        auto* Stone=Batch(TEXT("Coastal_CoastRocks"),NAME_None,false,5100,false,TEXT("HouseFootingStone"));
        auto* Gravel=Batch(TEXT("Coastal_Boulder"),NAME_None,false,3100,false,TEXT("HouseFootingGravel"));
        if (!Stone || !Gravel) return;
        Gravel->SetAffectDistanceFieldLighting(false);
        Gravel->SetVisibleInRayTracing(false);
        const auto Put=[&](UHierarchicalInstancedStaticMeshComponent& Instances,FVector Foot,
                           const FQuat& Rotation,FVector DimensionsM)
        {
            const FBox Bounds=Instances.GetStaticMesh()->GetBoundingBox();
            const FVector Scale=DimensionsM*100./Bounds.GetSize().ComponentMax(FVector(1.));
            const FVector Base(Bounds.GetCenter().X,Bounds.GetCenter().Y,Bounds.Min.Z);
            Instances.AddInstance(FTransform(Rotation,Foot-Rotation.RotateVector(Base*Scale),Scale));
        };
        FRandomStream Detail(Seed);
        FCollisionQueryParams Query;
        Query.bTraceComplex=true;
        const FVector Origin=GetActorLocation();
        const auto Sample=[&](FVector2D At,FHitResult& Hit)
        {
            const FVector Probe=Origin+FVector(At,FoundationTop)*100.;
            return TerrainMesh->LineTraceComponent(Hit,Probe+FVector(0,0,180),Probe-FVector(0,0,230),Query) &&
                Hit.ImpactNormal.Z>.77;
        };
        for (int32 Edge=0;Edge<4;++Edge)
        {
            const bool bSide=Edge<2;
            const double Sign=Edge%2 ? 1. : -1.;
            const double Run=bSide ? Half.Y : Half.X;
            const int32 Segments=FMath::Clamp(FMath::CeilToInt(Run*1.35),5,16);
            for (int32 I=0;I<Segments;++I)
            {
                const double U=(I+.5+Detail.FRandRange(-.30,.30))*2.*Run/Segments-Run;
                // Keep the central part of every face as well as the actual
                // entrance corridor free; exterior-only imports can have doors
                // on any facade.
                if (FMath::Abs(U)<1.50) continue;
                const double Flare=Detail.FRandRange(.09,.24);
                const FVector Local=bSide ? FVector(Sign*(Half.X+Flare),U,0.) : FVector(U,Sign*(Half.Y+Flare),0.);
                const FVector2D Spot=Centre+FVector2D(Facing.RotateVector(Local));
                if (FMath::PointDistToSegment(FVector(Spot,0.),FVector(EntranceApproach,0.),FVector(Centre,0.))<2.1) continue;
                FHitResult Hit;
                if (!Sample(Spot,Hit)) continue;
                const double Gap=FoundationTop-(Hit.ImpactPoint.Z-Origin.Z)*.01;
                const FRotator Along(0.,Facing.Yaw+(bSide ? 90. : 0.)+Detail.FRandRange(-14.,14.),0.);
                if (Gap>.12 && Gap<.65)
                {
                    // A low, irregular shoulder joins the footing to the
                    // actual ground triangles. It sits within a boot sole
                    // of the existing floor collision, not above the route.
                    const FVector Out=Facing.RotateVector(bSide ? FVector(Sign,0,0) : FVector(0,Sign,0));
                    const FVector AlongEdge=Facing.RotateVector(bSide ? FVector(0,1,0) : FVector(1,0,0));
                    const double HalfRun=.66*Run/Segments;
                    const double Width=Detail.FRandRange(.31,.59);
                    const FVector2D L=Spot-FVector2D(AlongEdge)*HalfRun, R=Spot+FVector2D(AlongEdge)*HalfRun;
                    const FVector2D LW=FVector2D(Out)*(Width*Detail.FRandRange(.79,1.20));
                    const FVector2D RW=FVector2D(Out)*(Width*Detail.FRandRange(.79,1.20));
                    const FVector2D Rows[]={L,R,L+LW*.49,R+RW*.49,L+LW,R+RW};
                    FHitResult Contacts[6];
                    bool bSupported=true;
                    for (int32 K=0;K<6 && bSupported;++K)
                        bSupported=Sample(Rows[K],Contacts[K]) &&
                            FMath::Abs(Contacts[K].ImpactPoint.Z-Hit.ImpactPoint.Z)<24. &&
                            FVector::DotProduct(Contacts[K].ImpactNormal,Hit.ImpactNormal)>.82;
                    if (bSupported)
                    {
                        const int32 V=ApronVertices.Num();
                        const double WallHeight=Detail.FRandRange(3.0,6.0);
                        for (int32 K=0;K<6;++K)
                        {
                            const double T=double(K/2)*.5;
                            const FVector LocalPoint=Contacts[K].ImpactPoint-Origin;
                            // Sink the outer row just beneath the sampled terrain.
                            // Ending above it leaves an exposed floating rim and
                            // a hard line in grazing light even with matching paint.
                            const double Lift=FMath::Lerp(WallHeight,-1.7,FMath::SmoothStep(0.,1.,T));
                            ApronVertices.Add(LocalPoint+FVector(0,0,Lift));
                            ApronNormals.Add(Contacts[K].ImpactNormal);
                            ApronUV.Add(FVector2D(LocalPoint)*.0025);
                            const float Rock=float(FMath::Lerp(.46,.0,T));
                            const float Plant=float(FMath::Lerp(.05,.20,T));
                            ApronPaint.Add(FLinearColor(Rock,Plant,0.,1.));
                        }
                        // Follow the midpoint slope instead of spanning it
                        // with a flat triangle; feather the outer material.
                        for (int32 RowIndex=0;RowIndex<2;++RowIndex)
                        {
                            const int32 A=V+RowIndex*2;
                            if (FVector::CrossProduct(ApronVertices[A+1]-ApronVertices[A],
                                ApronVertices[A+2]-ApronVertices[A]).Z>0.)
                                ApronFaces.Append({A,A+2,A+1,A+1,A+2,A+3});
                            else ApronFaces.Append({A,A+1,A+2,A+1,A+3,A+2});
                        }
                    }
                }
                if (Gap>.09 && Gap<.76 && Detail.FRand()>.23)
                {
                    const double Rise=FMath::Min(.49,Gap+.055);
                    Put(*Stone,Hit.ImpactPoint-FVector(0,0,6.),Along.Quaternion(),
                        FVector(Detail.FRandRange(.44,.82),Detail.FRandRange(.24,.42),Rise));
                }
                // Concentrate fine gravel in the shadow of the base rather
                // than paving a crisp continuous rectangle around the house.
                const FVector2D Out(Facing.RotateVector(bSide ? FVector(Sign,0,0) : FVector(0,Sign,0)));
                const FVector2D Grit=Spot+Out*Detail.FRandRange(.24,.52);
                FHitResult SeedHit;
                if (Detail.FRand()>.31 &&
                    FMath::PointDistToSegment(FVector(Grit,0.),FVector(EntranceApproach,0.),FVector(Centre,0.))>=2.1 &&
                    Sample(Grit,SeedHit))
                {
                    const double Width=Detail.FRandRange(.11,.29);
                    const FQuat Tilt=FQuat::FindBetweenNormals(FVector::UpVector,SeedHit.ImpactNormal);
                    Put(*Gravel,SeedHit.ImpactPoint-SeedHit.ImpactNormal*(Width*12.),
                        Tilt*FQuat(FVector::UpVector,Detail.FRandRange(0.,UE_TWO_PI)),FVector(Width,Width*.77,Width*.34));
                }
            }
        }
    };

    TArray<const FHousePlacement*,TInlineAllocator<3>> BuiltHouses;
    for (const FHousePlacement& House : HousePlacements)
    {
        if (Cay.TowerMesh || FCString::Strcmp(Cay.Name,House.Island)!=0) continue;
        const bool bModern=House.Design==EHouseDesign::Modern15;
        const bool bHaus=House.Design==EHouseDesign::Haus;
        const bool bPilot=House.Design==EHouseDesign::Pilot;
        const auto LoadPart=[&](const TCHAR* Name)
        {
            const FString Path=bHaus ?
                FString::Printf(TEXT("/Game/MegaIsland/IslandHouses/Haus/Haus/StaticMeshes/%s.%s"),Name,Name) : bModern ?
                FString::Printf(TEXT("/Game/MegaIsland/IslandHouses/Modern15/StaticMeshes/%s.%s"),Name,Name) :
                FString::Printf(TEXT("/Game/MegaIsland/IslandHouses/PilotHouse/%s/StaticMeshes/%s.%s"),Name,Name,Name);
            return LoadObject<UStaticMesh>(nullptr,*Path);
        };
        auto* ShellMesh=LoadPart(bHaus ? TEXT("SM_SuppliedHausShell") : bModern ? TEXT("SM_M15_Shell") : TEXT("SM_PilotHouseShell"));
        auto* InteriorMesh=LoadPart(bHaus ? TEXT("SM_SuppliedHausInterior") : bModern ? TEXT("SM_M15_Interior") : TEXT("SM_PilotHouseInterior"));
        if (!ShellMesh || !InteriorMesh) continue;

        const auto DoorLayout=bHaus ? MakeArrayView(HausDoors) : bModern ? MakeArrayView(Modern15Doors) : MakeArrayView(PilotDoors);
        TArray<UStaticMesh*,TInlineAllocator<5>> DoorMeshes;
        for (const FHouseDoorPlacement& Leaf : DoorLayout)
        {
            auto* Mesh=LoadPart(Leaf.Mesh);
            if (!Mesh) break;
            DoorMeshes.Add(Mesh);
        }
        if (DoorMeshes.Num()!=DoorLayout.Num()) continue;

        const FRotator Facing(0.,House.Yaw,0.);
        const auto Position=[&](FVector Offset) { return FVector(House.Centre,0.)+Facing.RotateVector(Offset); };
        const FVector2D Footprint=bHaus ? FVector2D(9.70,11.50) : bModern ? FVector2D(8.34,3.52) : FVector2D(8.15,10.05);
        const int32 SamplesY=bModern ? 4 : 5;
        double Floor=Ground(House.Centre), Low=Floor;
        for (int32 X=-4;X<=4;++X)
            for (int32 Y=-SamplesY;Y<=SamplesY;++Y)
            {
                const double Z=Ground(FVector2D(Position({X*Footprint.X/8.,Y*Footprint.Y/(2.*SamplesY),0.})));
                Floor=FMath::Max(Floor,Z);
                Low=FMath::Min(Low,Z);
            }
        if (!bPilot && (Low<.70 || Floor-Low>.40)) continue;
        Floor+=.04;
        const double SlabBottom=Floor-(bHaus ? .22 : bModern ? .18 : .45);
        if (SlabBottom>Low)
            Box(TEXT("Concrete"),FVector(House.Centre,(Low+SlabBottom)*.5-.055),
                {Footprint.X,Footprint.Y,SlabBottom-Low+.11},true,House.Yaw);

        const auto Part=[&](UStaticMesh* Mesh,FVector Offset,FRotator Rotation,bool bMoving=false)
        {
            return PlaceHouseMesh(Mesh,Position(Offset)+FVector(0.,0.,Floor),Rotation,bMoving);
        };
        auto* Shell=Part(ShellMesh,FVector::ZeroVector,Facing);
        if (bPilot) Shell->ComponentTags.Add(TEXT("PilotHouseShell"));
        auto* Interior=Part(InteriorMesh,FVector::ZeroVector,Facing);
        // One opaque section per part keeps local lights from submitting every
        // material slot to all six shadow faces. Keep the detailed collision.
        const auto CastSolid=[&](UStaticMeshComponent* Visible)
        {
            const FString Path=Visible->GetStaticMesh()->GetPathName();
            FString Package,Name;
            Path.Split(TEXT("."),&Package,&Name);
            auto* Proxy=LoadObject<UStaticMesh>(nullptr,*(Package+TEXT("Shadow.")+Name+TEXT("Shadow")));
            if (!Proxy) return;
            auto* Caster=NewObject<UStaticMeshComponent>(this);
            Caster->SetupAttachment(Visible);
            Caster->SetMobility(EComponentMobility::Static);
            Caster->SetStaticMesh(Proxy);
            Caster->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Caster->SetCanEverAffectNavigation(false);
            Caster->SetGenerateOverlapEvents(false);
            Caster->SetHiddenInGame(true);
            Caster->SetCastHiddenShadow(true);
            Caster->SetCastShadow(true);
            Caster->RegisterComponent();
            Visible->SetCastShadow(false);
        };
        CastSolid(Shell);
        CastSolid(Interior);
        if (bModern)
        {
            // In SM_M15_Interior the ceiling bulbs are at 2.63–2.79 m.
            // Mount the emitters just below them, clear of the housings.
            AddRoomLight(Position({.33,-.58,Floor+2.58}),455.);
            AddRoomLight(Position({-2.68,-.48,Floor+2.58}),390.);
            // The metal wall fitting runs from Z .889 to 1.191 m.
            AddRoomLight(Position({2.706,-1.90,Floor+.87}),248.,-1);
            AddRoomLight(Position({2.706,-1.90,Floor+1.21}),225.,1);
        }
        else AddRoomLight(Position({0.,0.,Floor+2.22}),630.);

        for (int32 I=0;I<DoorLayout.Num();++I)
        {
            const FHouseDoorPlacement& Leaf=DoorLayout[I];
            const double Yaw=House.Yaw+Leaf.ClosedYaw;
            auto* Door=Part(DoorMeshes[I],Leaf.Hinge,FRotator(0.,Yaw,0.),true);
            if (bPilot) Door->ComponentTags.Add(TEXT("PilotHouseDoor"));
            const int32 DoorIndex=Doors.Add({Door,Door->GetRelativeLocation(),0.f,false,FName(TEXT("Wood"))});
            Doors[DoorIndex].HingeYaw=Yaw;
            Points.Add({At(Position(Leaf.UsePoint+FVector(0.,0.,Floor))),{},EUse::Door,EMeridianService::None,DoorIndex});
        }

        if (bHaus)
        {
            const FVector2D RampStart(Position({6.10,HausEntryY,0.}));
            const FVector2D Threshold(Position({4.58,HausEntryY,0.}));
            Bar(TEXT("Concrete"),FVector(RampStart,Ground(RampStart)-.06),
                FVector(Threshold,Floor-.06),1.10,.10,true);
        }
        else if (bModern)
        {
            const FVector2D RampStart(Position({5.98,Modern15EntryY,0.}));
            const FVector2D Threshold(Position({3.97,Modern15EntryY,0.}));
            Bar(TEXT("Concrete"),FVector(RampStart,Ground(RampStart)-.06),
                FVector(Threshold,Floor-.06),1.2,.10,true);
        }
        else
        {
            // The imported sill has a steep 2 cm bevel on its inside edge.
            // Cover it with a level tread below the 19 cm walk-down limit.
            Box(TEXT("Timber"),Position({0.,-3.445,Floor+.09}),{.83,.19,.18},true,House.Yaw);
            const FVector2D Step(Position({-.75,-5.62,0.}));
            const FVector2D RampStart=Step-FVector2D(Facing.RotateVector({0.,1.8,0.}));
            Bar(TEXT("Concrete"),FVector(RampStart,Ground(RampStart)-.05),
                FVector(Step,Floor-.38),1.8,.16,true);
        }
        DressFoundation(House.Centre,Footprint*.5,Facing,Floor-.035,House.Landing,
            26921+Index*331+BuiltHouses.Num()*79);
        BuiltHouses.Add(&House);

        using Sailing::Cargo::EItem;
        if (House.Item==EItem::None) continue;
        const bool bArchivedItem=House.Item==EItem::Driftwood || Sailing::Collection::IsArtifact(House.Item);
        if (ensureMsgf(bArchivedItem && (House.FindKey==MoonShellFindKey || House.FindKey.Z<-1) &&
            !HouseFinds.ContainsByPredicate([&](const FHouseFind& Find){ return Find.Key==House.FindKey; }),
            TEXT("House finds require an archived item and a unique house key on %s"),Cay.Name))
            HouseFinds.Add({Shell,At(Position(FVector(House.FindOffset,Floor))),House.FindKey,House.Item,float(House.Yaw+24.)});
    }
    if (ApronFaces.Num()>0)
    {
        auto* Aprons=NewObject<UProceduralMeshComponent>(this);
        Aprons->SetupAttachment(GetRootComponent());
        Aprons->SetMobility(EComponentMobility::Static);
        Aprons->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Aprons->SetGenerateOverlapEvents(false);
        Aprons->SetCanEverAffectNavigation(false);
        Aprons->SetCastShadow(false);
        Aprons->CreateMeshSection_LinearColor(0,ApronVertices,ApronFaces,ApronNormals,ApronUV,ApronPaint,{},false,false);
        Aprons->SetMaterial(0,TerrainMesh->GetMaterial(0));
        Aprons->SetCullDistance(6700);
        Aprons->RegisterComponent();
    }

    // Keep the eastern walk to the lift free of both stems and low forks.
    const bool bGlassLift=Cay.TowerMesh && FCString::Strcmp(Cay.TowerMesh,TEXT("Sky_London"))==0;
    const auto ClearHouseApproach=[&](FVector2D Place)
    {
        if (bGlassLift && Place.X>Cay.Centre.X+Cay.TowerSize.X*.5 &&
            FMath::Abs(Place.Y-Cay.Centre.Y-GlassLiftApproachY)<3.5) return true;
        return BuiltHouses.ContainsByPredicate([&](const FHousePlacement* House)
        {
            const FRotator Facing(0.,House->Yaw,0.);
            const FVector Offset=Facing.UnrotateVector(FVector(Place-House->Centre,0.));
            return (FMath::Abs(Offset.X)<7. && FMath::Abs(Offset.Y)<8.) ||
                FMath::PointDistToSegment(FVector(Place,0.),FVector(House->Landing,0.),FVector(House->Centre,0.))<3.;
        });
    };

    // Keep walking routes on the dry shoulder east of the landing. FPath
    // adds its own 20 cm road offset; a beach has no raised kerb.
    TArray<FVector> Trail;
    for (int32 I=0; I<=20; ++I)
    {
        const FVector2D P=Cay.Rim(-1.38+.062*I,-8.);
        Trail.Add(FVector(P,Ground(P)-.20));
    }
    PlantIsland(Cay,Index,Trail,ClearHouseApproach);
    PopulateBeach(Trail,Cay.HasPier() ? 6 : 3);
    if (!Cay.HasPier()) return;
    auto& Clerk=Walkers.AddDefaulted_GetRef();
    Clerk.Path=INDEX_NONE;
    Clerk.Position=Cay.Counter();
    Clerk.Direction=FVector(0.,-1.,0.);
    Clerk.Job=Cay.Service==EMeridianService::Yard || Cay.Service==EMeridianService::Garage ?
        EPerformance::Workshop : EPerformance::Counter;
    Points.Add({At(Clerk.Position+FVector(0.,0.,1.44)),{},EUse::Service,Cay.Service});
    const FVector2D Head=Cay.Pier(), Beach=Cay.Rim(-UE_HALF_PI);
    const FVector2D End=Beach+FVector2D(0.,9.);
    const double Deck=VisitorDeckM;
    const int32 Type=Index%4;
    const FName Timber(TEXT("Timber")), Tag(TEXT("ClimbablePierDeck"));
    const double MidDeck=Deck-.5*PierThickness;
    Bar(Timber,FVector(Head,MidDeck),FVector(Beach,MidDeck),3.2,PierThickness,true,Tag);
    Bar(Timber,FVector(Beach,MidDeck),FVector(End,Ground(End)-.10),3.2,PierThickness,true,Tag);
    Bar(Timber,FVector(Head-FVector2D(PierHalfLength,0.),MidDeck),FVector(Head+FVector2D(PierHalfLength,0.),MidDeck),
        2.*PierHalfWidth,PierThickness,true,Tag);
    for (double Y : {0.,9.,18.})
        for (double X : {-1.28,1.28})
        {
            const FVector2D P=Head+FVector2D(X,Y);
            const double Bottom=Ground(P)-.5;
            Box(Timber,FVector(P,(Bottom+Deck)*.5),{.34,.34,Deck-Bottom},true);
        }
    // Short guarded runs on the narrow walk. Leave the tee, the boat slips
    // and the gaps between runs open for boarding or climbing out of the sea.
    for (double X : {-1.48,1.48})
    {
        for (double Y : {5.,18.5})
        {
            if (Type==1 && X>0. && Y<10.) continue; // Cruiser boarding side.
            const FVector A(Head+FVector2D(X,Y),Deck);
            // Leave a boarding gap beside the launch console at Y=9 m.
            const bool bLaunchSlip=&Cay==&FirstStop(EMeridianService::Yard) && X<0. && Y<10.;
            const FVector B=A+FVector(0.,bLaunchSlip ? 2. : 4.5,0.);
            for (const FVector& Foot : {A,(A+B)*.5,B})
                Box(Timber,Foot+FVector(0.,0.,.47),{.18,.18,.94},true);
            for (double H : {.49,.89})
            {
                const FVector Offset(FMath::Sign(X)*.108,0.,H);
                Bar(Timber,A+Offset,B+Offset,.055,.115,true);
            }
        }
    }
    for (double X : {-9.5,9.5})
    {
        const FVector2D P=Head+FVector2D(X,.35);
        const double Bottom=Ground(P)-.5;
        Box(Timber,FVector(P,(Bottom+Deck)*.5),{.41,.41,Deck-Bottom},true);
        Model(TEXT("Bollard"),FVector(P,Deck),{.32,.32,.43},0.,false,21000);
    }
    if (&Cay==&FirstStop(EMeridianService::Yard))
    {
        Bar(Timber,FVector(Head-FVector2D(10.,0.),MidDeck),FVector(Head-FVector2D(YardPierReach,0.),MidDeck),4.8,PierThickness,true,Tag);
        for (double X : {16.,28.,40.,52.})
            for (double Y : {-1.8,1.8})
            {
                const FVector2D P=Head+FVector2D(-X,Y);
                const double Bottom=Ground(P)-.5;
                Box(Timber,FVector(P,(Bottom+Deck)*.5),{.43,.43,Deck-Bottom},true);
            }
    }
    AddPierLadder(FVector(Head+FVector2D(PierHalfLength,0.),Deck),{-1.,0.});

    const TCHAR* Boats[]={TEXT("MarinaMotorboat"),TEXT("MarinaCruiser"),TEXT("Workboat"),TEXT("MarinaYacht")};
    const FVector Sizes[]={{6.01,2.35,1.79},{10.24,3.14,4.01},{5.4,1.94,1.40},{11.40,3.51,3.64}};
    if (Type==3)
    {
        // Keep the visitor face free. The stern clears the walkway and the bow
        // points past the right-hand end, away from the yard's launch slip.
        const FVector2D Boat=Head+FVector2D(8.2,PierHalfWidth+Sizes[Type].Y*.5+.60);
        MoorBoat(Boats[Type],{Boat,Head+FVector2D(3.,1.45),Head+FVector2D(10.,1.45),
            {1.,0.},Sizes[Type],0.,.78});
        return;
    }
    if (Type==0 || Type==2)
    {
        // Leave the seaward face free for the player's yacht and point out of the berth.
        const FVector2D Boat=Head+FVector2D(-7.,PierHalfWidth+Sizes[Type].Y*.5+.55);
        MoorBoat(Boats[Type],{Boat,Head+FVector2D(-10.,1.45),Head+FVector2D(-4.,1.45),
            {0.,-1.},Sizes[Type],180.,.39});
        return;
    }
    const double Side=Index%2 ? 1. : -1.;
    const FVector2D Boat=Head+FVector2D(Side*(1.6+Sizes[Type].Y*.5+.6),10.);
    MoorBoat(Boats[Type],{Boat,Head+FVector2D(1.45*Side,6.),Head+FVector2D(1.45*Side,14.),{0.,-1.},
        Sizes[Type],-90.,.39});


}

void ASailingMegaIsland::PlantIsland(const FCay& Cay,int32 Index,TConstArrayView<FVector> Trail,
    TFunctionRef<bool(FVector2D)> ClearHouseApproach)
{
    const auto Ground=[&](FVector2D Local){return Cay.Height(Local,Cay.Distance(Local));};
    FRandomStream Plants(83291+Index*157);
    TArray<FVector2D> PlantedPalms;
    const FName Canopy[]={TEXT("Coastal_CoconutPalm"),TEXT("Coastal_IslandTree02"),TEXT("Coastal_JacarandaTree")};
    const double Density=Cay.Rise<6. ? .004 : .012;
    const int32 Tries=FMath::RoundToInt(Cay.Radii.X*Cay.Radii.Y*Density);
    for (int32 I=0; I<Tries; ++I)
    {
        const FVector2D Offset(Plants.FRandRange(-Cay.Radii.X,Cay.Radii.X),Plants.FRandRange(-Cay.Radii.Y,Cay.Radii.Y));
        const FVector2D P=Cay.Centre+Offset;
        const double Z=Ground(P);
        if (Z<.8 || (Cay.HasPier() && FMath::Abs(Offset.X)<8. && Offset.Y<0.)) continue;
        if (Cay.TowerMesh && FMath::Abs(Offset.X)<Cay.TowerSize.X*.5+5. && FMath::Abs(Offset.Y)<Cay.TowerSize.Y*.5+5.) continue;
        const int32 Kind=I%9==0 ? 2 : (I+Index)%3==0 || Z<2. ? 0 : 1;
        const bool bCoastalPalm=Kind==0 && Z*100.<CoastalPalmHeightCm;
        if (auto* Trees=Batch(bCoastalPalm ? SinglePalm : Canopy[Kind],NAME_None,false,105000))
        {
            const FRotator Rotation(0.,Plants.FRandRange(0.,360.),0.);
            const double Scale=Plants.FRandRange(.54,1.05);
            const bool bSpaced=!bCoastalPalm || ReservePalmPosition(PlantedPalms,P);
            if (bSpaced && !ClearHouseApproach(P))
                Trees->AddInstance(FTransform(Rotation,FVector(P,Z-.15)*100.,
                    bCoastalPalm ? CoastalPalmScale*Scale : FVector(Scale)));
        }
        if (I%3==0)
        {
            const FVector2D Rock=P+FVector2D(1.6,1.2);
            if (!ClearHouseApproach(Rock))
                Model(TEXT("Coastal_Boulder"),FVector(Rock,Ground(Rock)-.3),{2.2,1.6,1.3},I*37.,false,38000);
        }
    }

    // Leave the approach from the pier, the service counter and the beach walk open.
    const auto OnPath=[&](FVector2D P)
    {
        const FVector2D Offset=P-Cay.Centre;
        if (Cay.HasPier() && Offset.Y<0. && FMath::Abs(Offset.X)<6.) return true;
        if (Cay.TowerMesh && FMath::Abs(Offset.X)<Cay.TowerSize.X*.5+5. &&
            FMath::Abs(Offset.Y)<Cay.TowerSize.Y*.5+5.) return true;
        if (ClearHouseApproach(P)) return true;
        for (int32 I=1; I<Trail.Num(); ++I)
            if (FMath::PointDistToSegment(FVector(P,0.),FVector(FVector2D(Trail[I-1]),0.),
                FVector(FVector2D(Trail[I]),0.))<2.4) return true;
        return false;
    };
    // Independent seed keeps the older palm and boulder locations stable. Large
    // crowns carry the island silhouette while low growth fades out much closer.
    FRandomStream Woods(51671+Index*1031);
    auto* Broadleaf=Batch(Canopy[1],NAME_None,false,145000);
    auto* Tall=Batch(Canopy[2],NAME_None,false,145000);
    auto* Scrub=Batch(Canopy[1],NAME_None,false,42000);
    auto* Palms=Batch(SinglePalm,NAME_None,false,105000);
    const double Shelter=FMath::Lerp(.42,.88,FMath::SmoothStep(2.,12.,Cay.Rise));
    const FVector2D Extent=Cay.Radii*1.36;
    for (double X=-Extent.X; X<Extent.X; X+=5.8)
        for (double Y=-Extent.Y; Y<Extent.Y; Y+=5.8)
        {
            const FVector2D P=Cay.Centre+FVector2D(X+Woods.FRandRange(0.,5.8),Y+Woods.FRandRange(0.,5.8));
            const double Inland=-Cay.Distance(P);
            const double Z=Cay.Height(P,-Inland);
            if (Z<.76) continue;
            const double Patch=GroveNoise(P);
            const double Edge=GroveCover(Z,Inland,Patch);
            const double DensityAtPoint=FMath::Clamp(Shelter+.92*Patch,0.,1.);
            if (Edge<.12 || Woods.FRand()>DensityAtPoint*FMath::Min(1.,3.*Edge) || OnPath(P)) continue;
            // Wind-exposed crowns rise above an uneven, much lower fringe.
            // A few inland clearings interrupt the canopy even on lush cays.
            const double Fringe=1.-FMath::SmoothStep(9.,24.,Inland);
            if (Palms && Z*100.<CoastalPalmHeightCm && Woods.FRand()<.08+.61*Fringe &&
                ReservePalmPosition(PlantedPalms,P))
            {
                const FRotator Lean(Woods.FRandRange(-8.,8.),Woods.FRandRange(0.,360.),Woods.FRandRange(-6.,6.));
                Palms->AddInstance(FTransform(Lean,FVector(P,Z-.22)*100.,CoastalPalmScale*Woods.FRandRange(.78,1.24)));
                continue;
            }
            const bool bTall=Edge>.8 && Woods.FRand()<.24*DensityAtPoint*(1.-Fringe);
            auto* Stand=bTall ? Tall : Broadleaf;
            if (!Stand) continue;
            const double Height=Woods.FRandRange(.72,1.3)*FMath::Lerp(.43,1.14,Edge)*(1.-.52*Fringe);
            const double Span=Height*Woods.FRandRange(.96,1.26);
            Stand->AddInstance(FTransform(FRotator(0.,Woods.FRandRange(0.,360.),0.),
                FVector(P,Z-.24)*100.,FVector(Span,Span,Height)));
            if (!Scrub || (Edge>.9 && Woods.FRand()>.42)) continue;
            const FVector2D Q=P+FVector2D(Woods.FRandRange(-3.,3.),Woods.FRandRange(-3.,3.));
            const double Base=Ground(Q);
            if (Base<.72 || OnPath(Q)) continue;
            const double Size=Woods.FRandRange(.32,.68);
            Scrub->AddInstance(FTransform(FRotator(0.,Woods.FRandRange(0.,360.),0.),
                FVector(Q,Base-.18)*100.,FVector(Size,Size,Size*.62)));
        }
    // Exposed points carry broken rock ribs above the tide. Keep each one on
    // land, away from the landing, the swimming channel and the walking route.
    FRandomStream Rocks(32003+Index*173);
    for (int32 I=0; I<12; ++I)
    {
        const double Angle=UE_TWO_PI*(I+Rocks.FRandRange(.12,.88))/12.;
        if (Cay.ShoreScale(Angle)<1.08 || Cay.Rise<4.) continue;
        const FVector2D Axis=(Cay.Rim(Angle+.015)-Cay.Rim(Angle-.015)).GetSafeNormal();
        const double Yaw=FMath::RadiansToDegrees(FMath::Atan2(Axis.Y,Axis.X));
        const double Reach=Rocks.FRandRange(4.8,8.6);
        for (int32 J=-1; J<=1; ++J)
        {
            const FVector2D P=Cay.Rim(Angle,-3.3)+Axis*(J*Reach*.57);
            const double Width=J==0 ? Reach : Reach*Rocks.FRandRange(.38,.75);
            const double Height=Width*Rocks.FRandRange(.31,.56);
            if (Cay.Distance(P)>-2.4 || OnPath(P) || OnPath(P-Axis*Width*.5) || OnPath(P+Axis*Width*.5)) continue;
            Model(TEXT("Coastal_Boulder"),FVector(P,Ground(P)-Height*.54),{Width,Width*.48,Height},
                Yaw+Rocks.FRandRange(-13.,13.),false,65000);
        }
    }
}

void ASailingMegaIsland::BuildGlassLift(const FCay& Cay,double PlinthZ)
{
    auto* Cube=Asset(TEXT("Cube"));
    if (!Cube) return;

    auto& Lift=GlassLift;
    const double East=Cay.Centre.X+Cay.TowerSize.X*.5;
    const FVector Base(East+2.,Cay.Centre.Y-3.,PlinthZ+.004);
    const FVector Roof=Base+FVector(0,0,Cay.TowerSize.Z+.36);
    Lift.Stops[0]=Base;
    Lift.Stops[1]=Roof;
    const FName Steel(TEXT("Rail")), Glass(TEXT("sky_lobby_glass")), Deck(TEXT("Concrete")), Button(TEXT("Yellow"));

    // The eastern ramp meets the plinth north of the lift. Leave the
    // hillside at Y +2 m and the gap beside the north post clear.
    constexpr double ApproachWidth=2.30, SlabThickness=.28;
    const double ApproachY=Cay.Centre.Y+GlassLiftApproachY;
    const auto Ground=[&](FVector2D XY) { return Cay.Height(XY,Cay.Distance(XY)); };
    const double FootX=East+7.60, EntryX=East+8.80;
    const double EntryZ=Ground({EntryX,ApproachY})+.22;
    Bar(Deck,{FootX,ApproachY,EntryZ-.24},{EntryX,ApproachY,EntryZ-.24},
        ApproachWidth,.48,true,TEXT("GlassLiftApproach"));

    // Overlap the ends under the flat floors so there is no gap at either seam.
    const FVector High(East-.12,ApproachY,PlinthZ+.025);
    const FVector Low(FootX+.08,ApproachY,EntryZ-.025);
    const FVector SlabOffset=FVector::CrossProduct(Low-High,FVector::RightVector).GetSafeNormal()*(SlabThickness*.5);
    Bar(Deck,High-SlabOffset,Low-SlabOffset,ApproachWidth,SlabThickness,true,TEXT("GlassLiftApproach"));
    for (double Along : {.26,.68})
    {
        const FVector P=FMath::Lerp(High,Low,Along);
        const double Bottom=Ground(FVector2D(P))-.22;
        const double SupportTop=P.Z-.15;
        Box(Deck,{P.X,P.Y,(Bottom+SupportTop)*.5},{.48,2.06,SupportTop-Bottom},true);
    }
    for (double Side : {-1.,1.})
    {
        const FVector RailOffset(0.,Side*(ApproachWidth*.5-.05),.90);
        const FVector First=FMath::Lerp(High,Low,.05), Last=FMath::Lerp(High,Low,.97);
        Bar(Steel,First+RailOffset,Last+RailOffset,.064,.064,true);
        for (const FVector& Post : {First,FMath::Lerp(First,Last,.5),Last})
            Box(Steel,Post+RailOffset-FVector(0.,0.,.45),{.074,.074,.90},true);
    }

    auto* Cabin=NewObject<USceneComponent>(this,TEXT("GlassCayLiftCabin"));
    Cabin->SetupAttachment(GetRootComponent());
    Cabin->SetMobility(EComponentMobility::Movable);
    Cabin->SetRelativeLocation(Base*100.);
    Cabin->RegisterComponent();
    Lift.Cabin=Cabin;

    const auto MovingBox=[&](USceneComponent& Parent,FName Surface,FVector Centre,FVector Size,bool bSolid=true)
    {
        auto* Part=NewObject<UStaticMeshComponent>(this);
        Part->SetupAttachment(&Parent);
        Part->SetMobility(EComponentMobility::Movable);
        Part->SetStaticMesh(Cube);
        Part->SetCullDistance(IslandDrawLimitCm);
        Part->SetMaterial(0,Finish(Surface));
        Part->SetCollisionProfileName(bSolid ? TEXT("BlockAllDynamic") : TEXT("NoCollision"));
        Part->SetCanEverAffectNavigation(false);
        Part->SetRelativeTransform(FTransform(FRotator::ZeroRotator,Centre*100.,Size));
        Part->RegisterComponent();
        return Part;
    };
    const double Width=2.*FGlassLift::HalfWidth, Length=2.*FGlassLift::HalfLength;
    const double Height=FGlassLift::DoorHeight;
    Lift.Floor=MovingBox(*Cabin,Steel,{0,0,-.09},{Length,Width,.18});
    MovingBox(*Cabin,Steel,{0,0,Height+.08},{Length,Width,.16});
    MovingBox(*Cabin,Glass,{FGlassLift::HalfLength-.045,0,Height*.5},{.09,Width,Height});
    for (double Side : {-1.,1.})
    {
        MovingBox(*Cabin,Glass,{0,Side*(FGlassLift::HalfWidth-.045),Height*.5},{Length,.09,Height});
        MovingBox(*Cabin,Steel,{-1.28,Side*1.13,Height*.5},{.05,.86,Height});
    }
    const FVector InsideButton(1.18,.49,1.35);
    Lift.CabinButton=(InsideButton-FVector(.06,0,0))*100.;
    MovingBox(*Cabin,Button,InsideButton,{.05,.16,.25},false);
    for (int32 Leaf=0; Leaf<2; ++Leaf)
        Lift.CabinDoors[Leaf]=MovingBox(*Cabin,Steel,{FGlassLift::CabinDoorX,0,Height*.5},{.075,FGlassLift::DoorWidth,Height});

    const double Pit=Cay.Height(FVector2D(Base),Cay.Distance(FVector2D(Base)))-.50;
    const double ShaftTop=Roof.Z+Height+.34, ShaftHeight=ShaftTop-Pit, MidZ=(ShaftTop+Pit)*.5;
    for (double Side : {-1.,1.})
    {
        Box(Glass,{Base.X,Base.Y+Side*1.64,MidZ},{2.96,.08,ShaftHeight},true);
        for (double End : {-1.,1.})
            Box(Steel,{Base.X+End*1.53,Base.Y+Side*1.70,MidZ},{.19,.19,ShaftHeight},true);
        for (int32 Tie=1; Tie<7; ++Tie)
        {
            const double Z=Base.Z+Cay.TowerSize.Z*Tie/7.;
            Bar(Steel,{Cay.Centre.X+9.,Base.Y+Side*1.64,Z},{Base.X-1.52,Base.Y+Side*1.64,Z},.32,.32,true);
        }
    }
    Box(Glass,{Base.X+1.45,Base.Y,MidZ},{.10,3.28,ShaftHeight},true);
    Box(Deck,{Base.X,Base.Y,Pit+.28},{3.54,3.70,.56},true);
    Box(Steel,{Base.X,Base.Y,ShaftTop+.09},{3.34,3.54,.18},true);
    for (const FVector2D Span : {FVector2D(Pit,Base.Z),FVector2D(Base.Z+Height,Roof.Z),FVector2D(Roof.Z+Height,ShaftTop)})
        Box(Glass,{Base.X-1.46,Base.Y,(Span.X+Span.Y)*.5},{.10,3.30,Span.Y-Span.X},true);

    for (int32 Stop=0; Stop<2; ++Stop)
    {
        const FVector Level=Lift.Stops[Stop];
        // Floors meet at the sill. Both door sets slide out of the walking lane.
        const double Sill=Level.X-FGlassLift::HalfLength;
        const double Land=Stop==0 ? East-.045 : Sill-FGlassLift::BridgeLength;
        Box(Steel,{(Land+Sill)*.5,Level.Y,Level.Z-.10},{Sill-Land,3.08,.20},true);
        const double RailStart=Stop==0 ? East-1.85 : Land;
        for (double Side : {-1.,1.})
        {
            Box(Glass,{(RailStart+Sill)*.5,Level.Y+Side*1.52,Level.Z+.55},{Sill-RailStart,.08,1.10},true);
            Box(Steel,{Level.X-1.46,Level.Y+Side*1.178,Level.Z+Height*.5},{.10,.944,Height},true);
        }
        const FVector Call=Level+FVector(-1.58,.99,1.35);
        Lift.CallButtons[Stop]=At(Call-FVector(.04,0,0));
        Box(Button,Call,{.05,.16,.25});
        Sign(Stop==0 ? TEXT("ROOF LIFT") : TEXT("PLINTH LIFT"),Level+FVector(-1.55,.04,2.44),.15,180.);
        for (int32 Leaf=0; Leaf<2; ++Leaf)
            Lift.LandingDoors[Stop][Leaf]=MovingBox(*GetRootComponent(),Steel,
                Level+FVector(FGlassLift::LandingDoorX,0,Height*.5),{.075,FGlassLift::DoorWidth,Height});
    }

    const double BridgeEnd=Roof.X-FGlassLift::HalfLength-FGlassLift::BridgeLength;
    const double DeckEnd=BridgeEnd-FGlassLift::RoofLandingLength;
    Box(Steel,{(DeckEnd+BridgeEnd)*.5,Roof.Y,Roof.Z-.10},{BridgeEnd-DeckEnd,4.08,.20},true);
    Box(Glass,{DeckEnd,Roof.Y,Roof.Z+.55},{.08,4.08,1.10},true);
    for (double Side : {-1.,1.})
    {
        Box(Glass,{(DeckEnd+BridgeEnd)*.5,Roof.Y+Side*2.02,Roof.Z+.55},{BridgeEnd-DeckEnd,.08,1.10},true);
        Box(Glass,{BridgeEnd,Roof.Y+Side*1.78,Roof.Z+.55},{.08,.50,1.10},true);
        Bar(Steel,{Roof.X-1.53,Roof.Y+Side*1.36,Roof.Z-4.1},
            {DeckEnd+.24,Roof.Y+Side*1.36,Roof.Z-.24},.24,.24,true);
    }
    PositionGlassLiftDoors();
}
