#include "SailingSeabed.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Materials/Material.h"
#include "SailingIslandCoast.h"
#include "UObject/ConstructorHelpers.h"

bool Sailing::Seabed::NaturalSurface(const FHitResult& Hit, FName& Name)
{
    if (Hit.GetComponent() && Hit.GetComponent()->ComponentHasTag(TEXT("IslandTerrain")))
    { Name=TEXT("IslandTerrain"); return true; }
    const auto* Mesh = Cast<UStaticMeshComponent>(Hit.GetComponent());
    if (!Mesh || !Mesh->GetStaticMesh()) return false;
    Name = Mesh->GetStaticMesh()->GetFName();
    if (Mesh->ComponentHasTag(TEXT("MeridianEarth")) || Sailing::Seabed::IsTerrain(Name)) return true;
    return Name == TEXT("SM_CloudHead") || Name == TEXT("SM_Volcano") || Name == TEXT("SM_Boulder") ||
        Name == TEXT("SM_CoastRocks") || Name == TEXT("SM_ReefShelf") ||
        (Name == TEXT("Cube") && Hit.ImpactPoint.Z < -3500.) || Name.ToString().EndsWith(TEXT("Cay")) ||
        (Name == TEXT("Sphere") && Mesh->GetMaterial(0) && Mesh->GetMaterial(0)->GetFName() == TEXT("M_TrialSand"));
}

bool SailingCoastalGround(const AActor& Owner, FVector2D XY, FVector& Point, FVector& Normal,
                         double TraceTopCm, FName* MeshName)
{
    FHitResult Hit;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(CoastalGround),true,&Owner);
    FName Name;
    if (!Owner.GetWorld()->LineTraceSingleByObjectType(Hit,FVector(XY,TraceTopCm),FVector(XY,Sailing::Seabed::TraceFloorCm),
        FCollisionObjectQueryParams(ECC_WorldStatic),Query) || Hit.ImpactNormal.Z < .75 || !Sailing::Seabed::NaturalSurface(Hit,Name)) return false;
    Point = Hit.ImpactPoint;
    Normal = Hit.ImpactNormal;
    if (MeshName) *MeshName = Name;
    return true;
}

bool Sailing::Seabed::ClearSwimVolume(const AActor& Yacht,const UStaticMeshComponent& Body,FVector StrokeRoomCm)
{
    // Sweep down from above the coast. An overlap at the final depth alone
    // misses a body already underneath a single-sided sand mesh.
    if (!Body.GetStaticMesh()) return false;
    const auto Bounds=Body.GetStaticMesh()->GetBounds();
    const auto& Pose=Body.GetComponentTransform();
    const FVector Centre=Pose.TransformPosition(Bounds.Origin);
    const FVector HalfSize=Bounds.BoxExtent*Pose.GetScale3D().GetAbs()+StrokeRoomCm;
    return !Yacht.GetWorld()->SweepTestByChannel(FVector(Centre.X,Centre.Y,8000.),Centre,Pose.GetRotation(),
        ECC_Visibility,FCollisionShape::MakeBox(HalfSize),FCollisionQueryParams(SCENE_QUERY_STAT(SwimVolume),true,&Yacht));
}

bool Sailing::Seabed::HabitatGround(const AActor& Owner,FVector2D XY,FVector& Point,FVector& Normal)
{
    // Object traces return every intersected component in distance order. A dock
    // can overhang habitat, but dry ground and the first rock surface cover it.
    TArray<FHitResult> Hits;
    Owner.GetWorld()->LineTraceMultiByObjectType(Hits,FVector(XY,30000.),FVector(XY,TraceFloorCm),
        FCollisionObjectQueryParams(ECC_WorldStatic),FCollisionQueryParams(SCENE_QUERY_STAT(SeabedHabitat),true,&Owner));
    for (int32 I=0; I<Hits.Num(); ++I)
    {
        const FHitResult& Hit = Hits[I];
        FName Name;
        if (!NaturalSurface(Hit,Name)) continue;
        if (Hit.ImpactNormal.Z < .65 || (I>0 && Hit.ImpactPoint.Z>=0.)) return false;
        Point = Hit.ImpactPoint;
        Normal = Hit.ImpactNormal;
        return true;
    }
    return false;
}

namespace Sailing::Seabed
{
namespace
{
constexpr const TCHAR* MeshNames[] = {
    TEXT("SM_SeabedShelf"), TEXT("SM_SeabedPlain"), TEXT("SM_SeabedHollow"), TEXT("SM_SeabedTrench"), TEXT("SM_SeabedCave"),
};
static_assert(UE_ARRAY_COUNT(MeshNames) == int32(EKind::Count));
uint32 Seed(FIntPoint Cell)
{
    return HashCombineFast(GetTypeHash(Cell.X), GetTypeHash(Cell.Y)) ^ 0x693BD71Bu;
}
}

EKind Kind(FIntPoint Tile)
{
#define SEABED_SITE(X, Y, Habitat) if (Tile == FIntPoint(X, Y)) return EKind::Habitat;
#include "SeabedSites.inl"
#undef SEABED_SITE

    const float Roll = FRandomStream(Seed(Tile)).FRand();
    if (Roll < .014f) return EKind::Trench;
    if (Roll < .104f) return EKind::Hollow;
    if (Roll < .334f) return EKind::Plain;
    return EKind::Shelf;
}

FTransform TilePose(FIntPoint Tile)
{
    const int32 QuarterTurn = FRandomStream(Seed(Tile) ^ 0x23dd7b41u).RandRange(0,3);
    return FTransform(FRotator(0., 90. * QuarterTurn, 0.), FVector((Tile.X + .5) * TileCm, (Tile.Y + .5) * TileCm, 0.));
}

FIntPoint TileAt(FVector WorldPosition)
{
    const FIntPoint Tile(FMath::FloorToInt(WorldPosition.X/TileCm), FMath::FloorToInt(WorldPosition.Y/TileCm));
    return Tile;
}

FName MeshName(EKind Kind) { return FName(MeshNames[int32(Kind)]); }

bool IsTerrain(FName Name)
{
    for (const TCHAR* Candidate : MeshNames)
        if (Name == Candidate) return true;
    return false;
}

FDeposit Deposit(FIntPoint Tile, EKind Type, int32 Slot)
{
    using enum Cargo::EItem;
    FRandomStream Random(Seed(Tile) ^ (Slot == 0 ? 0xbf61243bu : 0x863edadfu));
    const FVector2D Jitter(Random.FRandRange(-135.f,135.f), Random.FRandRange(-100.f,100.f));
    switch (Type)
    {
    case EKind::Plain:
        if (Slot == 0 && Random.FRand() < .28f) return {FVector2D(210.,-340.) + Jitter, Kelp};
        break;
    case EKind::Hollow:
        return {(Slot == 0 ? FVector2D(-620.,310.) : FVector2D(815.,-335.)) + Jitter,
            Slot == 0 ? Wire : (Random.FRand() < .35f ? EmptyFlask : Nacre)};
    case EKind::Trench:
        if (Slot == 0) return {FVector2D(-685.,-160.) + Jitter, Random.FRand() < .65f ? Token : Pendant};
        if (Random.FRand() < .40f) return {FVector2D(555.,290.) + Jitter, Pendant};
        break;
    case EKind::Cave:
        // Two pockets on the floor inside the walkable cavity.
        return {Slot == 0 ? FVector2D(377.,-85.) : FVector2D(925.,61.), Slot == 0 ? Pearl : Token};
    default:
        break;
    }
    return {};
}
}

USailingSeabed::USailingSeabed()
{
    using namespace Sailing::Seabed;
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Sediment(
        TEXT("/Game/Coastal/Materials/MI_OffshoreSediment"), LOAD_NoWarn);
    OffshoreSediment=Sediment.Get();
    for (int32 Index = 0; Index < int32(EKind::Count); ++Index)
    {
        const FString Name = MeshName(EKind(Index)).ToString();
        const FString Path = FString::Printf(TEXT("/Game/Coastal/Meshes/Seabed/%s.%s"), *Name, *Name);
        ConstructorHelpers::FObjectFinder<UStaticMesh> Model(*Path);
        Models.Add(Model.Object);
    }
    const TCHAR* Names[]={TEXT("SeaFronds"),TEXT("SeaGrass"),TEXT("ReefCoral"),TEXT("ReefHead"),TEXT("RockUrchin")};
    static_assert(UE_ARRAY_COUNT(Names)==int32(EGrowth::Count));
    for (int32 I=0; I<UE_ARRAY_COUNT(Names); ++I)
    {
        const FString Path=FString::Printf(TEXT("/Game/Coastal/Meshes/SM_%s"),Names[I]);
        const ConstructorHelpers::FObjectFinder<UStaticMesh> Model(*Path);
        GrowthModels[I]=Model.Object;
    }
}

void USailingSeabed::Populate(bool bCoralPass)
{
    using namespace Sailing::Seabed;
    if (Terrain || Models.Contains(nullptr)) return;
    // Water movement queries ignore the player's yacht and its own components.
    Terrain = GetWorld()->SpawnActor<AActor>();
    if (!Terrain) return;
    TArray<FTransform> Tiles[int32(EKind::Count)];
    for (int32 Y = -Extent; Y < Extent; ++Y)
        for (int32 X = -Extent; X < Extent; ++X)
        {
            FTransform Pose=TilePose({X,Y});
            if (!bCoralPass) Pose.AddToTranslation(FVector(0,0,-1560.));
            Tiles[int32(Kind({X,Y}))].Add(Pose);
        }

    for (int32 Index = 0; Index < Models.Num(); ++Index)
    {
        auto* Bed = NewObject<UInstancedStaticMeshComponent>(Terrain);
        Terrain->AddInstanceComponent(Bed);
        Bed->SetMobility(EComponentMobility::Static);
        Bed->SetStaticMesh(Models[Index]);
        // A draw shares one material across all its instances. Check the
        // upper bound of every tile, including the cave roof, before omitting
        // shoreline shading. Leave rock slots and mixed-depth meshes alone.
        const FBox Local=Models[Index]->GetBoundingBox();
        if (OffshoreSediment && Local.IsValid && !Tiles[Index].ContainsByPredicate(
            [&Local](const FTransform& Pose) { return Local.TransformBy(Pose).Max.Z > FullSedimentZCm; }))
        {
            for (int32 Slot=0; Slot<Models[Index]->GetStaticMaterials().Num(); ++Slot)
            {
                if (Models[Index]->GetMaterial(Slot)==OffshoreSediment->GetMaterial())
                    Bed->SetMaterial(Slot,OffshoreSediment);
            }
        }
        Bed->SetCollisionObjectType(ECC_WorldStatic);
        Bed->SetCollisionResponseToAllChannels(ECR_Ignore);
        Bed->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
        Bed->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
        Bed->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
        Bed->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Bed->SetCanEverAffectNavigation(false);
        Bed->SetGenerateOverlapEvents(false);
        Bed->SetCullDistances(35000, 47000);
        Bed->SetCastShadow(Index == int32(EKind::Cave));
        Bed->AddInstances(Tiles[Index], false);
        Bed->RegisterComponent();
    }

    constexpr int32 Ranges[][2]={{0,5300},{0,5100},{7300,12600},{8200,14200},{1300,2450}};
    for (int32 I=0; I<int32(EGrowth::Count); ++I)
    {
        if (!GrowthModels[I]) continue;
        auto* Mesh=NewObject<UInstancedStaticMeshComponent>(Terrain);
        Terrain->AddInstanceComponent(Mesh);
        Mesh->SetMobility(EComponentMobility::Movable);
        Mesh->SetStaticMesh(GrowthModels[I]);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetGenerateOverlapEvents(false);
        Mesh->SetAffectDistanceFieldLighting(false);
        Mesh->SetAffectDynamicIndirectLighting(false);
        Mesh->SetVisibleInRayTracing(false);
        Mesh->SetCullDistances(Ranges[I][0],Ranges[I][1]);
        if (I==int32(EGrowth::Coral) || I==int32(EGrowth::Reef))
        {
            Mesh->SetBoundsScale(1.12f);
            Mesh->bAllowCullDistanceVolume=false;
        }
        Mesh->SetWorldPositionOffsetDisableDistance(3300);
        Mesh->SetCastShadow(I!=int32(EGrowth::Urchin));
        Mesh->ComponentTags.Add(TEXT("SailingSeabedGrowth"));
        Mesh->RegisterComponent();
        Growth[I]=Mesh;
    }

    // Older Coral Pass maps still carry the original flat backing mesh.
    if (!bCoralPass) return;
    for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
    {
        auto* Component = It->GetStaticMeshComponent();
        if (It->GetActorLocation().Z > -3950. || !Component || !Component->GetStaticMesh() ||
            Component->GetStaticMesh()->GetFName() != TEXT("Cube") ||
            It->GetActorScale3D().X < 6000.) continue;
        Component->SetVisibility(false);
        Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }
    // Earlier maps also contain baked rows of vegetation. Keep the surveyed rocks
    // and let the streaming habitat own all the seagrass and coral placement.
    for (TActorIterator<AActor> It(GetWorld()); It; ++It)
        if (It->ActorHasTag(TEXT("SailingReefGrowth")) && !It->ActorHasTag(TEXT("SailingRock")))
            It->SetActorHiddenInGame(true);
}

namespace
{
constexpr double GrowthCellCm=355.;
constexpr int32 CellsPerBlock=3;
// Pad for block snapping, the 0.24-cell planting jitter and colony extents.
constexpr int32 LifeRadiusCells=44;
static_assert((LifeRadiusCells-3)*GrowthCellCm>14200.);
}

USailingSeabed::FPatch USailingSeabed::Plant(FIntPoint Cell) const
{
    FPatch Patch;
    FRandomStream Draw(GetTypeHash(Cell)^0x6ae72b41u);
    const FVector2D XY((Cell.X+Draw.FRandRange(-.24,1.24))*GrowthCellCm,
                       (Cell.Y+Draw.FRandRange(-.24,1.24))*GrowthCellCm);
    FVector Foot,Up;
    if (!Sailing::Seabed::HabitatGround(*GetOwner(),XY,Foot,Up) || Foot.Z> -46.) return Patch;
    const FVector2D Metres=XY*.01;
    const bool bPort=Sailing::InPortWater(Metres,2.5);
    const double Depth=-Foot.Z*.01;
    const double Shoal=1.-FMath::SmoothStep(10.,25.,Depth);
    const FVector2D Bed=Metres.GetRotated(29.);
    const double Meadow=FMath::SmoothStep(-.45,.49,FMath::PerlinNoise2D(Bed*.072)+
        .4*FMath::PerlinNoise2D(Bed.GetRotated(51.)*.177));
    const double Reef=FMath::SmoothStep(-.32,.41,double(FMath::PerlinNoise2D(Bed*.096+FVector2D(23.,-17.))));
    const auto Pose=[&](FVector Position,double Scale,double Height) {
        const FVector Along=FRotator(0,Draw.FRandRange(0.,360.),0).Vector();
        return FTransform(FRotationMatrix::MakeFromZX(Up,Along).ToQuat(),Position,
            FVector(Scale,Scale*Draw.FRandRange(.86,1.15),Scale*Height));
    };
    const double Roll=Draw.FRand();
    if (!bPort && Depth>=2.4 && Depth<39. && Up.Z>.79 && Roll<.07+.33*Reef)
    {
        const double Size=Draw.FRandRange(.60,1.57)*(1.+.33*Reef);
        Patch.Add(EGrowth::Reef,Pose(Foot-Up*11.,Size,Draw.FRandRange(.66,1.14)));
        if (Draw.FRand()<.83)
            Patch.Add(EGrowth::Coral,Pose(Foot+Up*(48.*Size),Draw.FRandRange(.44,.86)*Size,.90));
    }
    else if (Roll<.57+.36*Meadow)
    {
        const bool bGrass=Depth<19. && Draw.FRand()<(.14+.46*Meadow)*(.41+.59*Shoal);
        const double Size=Draw.FRandRange(.60,1.45)*(bPort ? .84 : 1.);
        double Height=bPort ? Draw.FRandRange(.30,.61) : Draw.FRandRange(.60,1.07);
        Height*=FMath::Clamp((Depth-.18)/.95,.22,1.);
        Patch.Add(bGrass ? EGrowth::Grass : EGrowth::Fronds,Pose(Foot-Up*4.,Size,Height));
    }
    if (Draw.FRand()<.22 && (Patch.Poses.IsEmpty() || bPort))
    {
        const FVector2D Offset=FVector2D(62.,0.).GetRotated(Draw.FRandRange(0.,360.));
        FVector Rock,Normal;
        if (Sailing::Seabed::HabitatGround(*GetOwner(),XY+Offset,Rock,Normal) && Rock.Z< -46.)
        {
            const double Size=Draw.FRandRange(.66,1.20);
            // The urchin is sampled away from the plant and has its own slope.
            FTransform Urchin=Pose(Rock+Normal*(.8*Size),Size,1.);
            Urchin.SetRotation(FRotationMatrix::MakeFromZX(Normal,Urchin.GetUnitAxis(EAxis::X)).ToQuat());
            Patch.Add(EGrowth::Urchin,Urchin);
        }
    }
    return Patch;
}

bool USailingSeabed::OverlapsReef(FVector FootCm, double RadiusCm) const
{
    // Reef heads are visual instances without player collision. Use the same
    // streamed patches for foot clearance instead of adding thousands of bodies.
    const FIntPoint Cell(FMath::FloorToInt(FootCm.X/GrowthCellCm),FMath::FloorToInt(FootCm.Y/GrowthCellCm));
    const auto* Model=GrowthModels[int32(EGrowth::Reef)].Get();
    if (!Model) return false;
    for (int32 Y=-1; Y<=1; ++Y)
    for (int32 X=-1; X<=1; ++X)
    {
        const auto* Patch=Patches.Find(Cell+FIntPoint(X,Y));
        if (!Patch || Patch->Kinds.IsEmpty() || Patch->Kinds[0]!=EGrowth::Reef) continue;
        const auto& Pose=Patch->Poses[0];
        const auto Bounds=Model->GetBoundingBox().TransformBy(Pose);
        if (Bounds.ComputeSquaredDistanceToPoint(FootCm)<FMath::Square(RadiusCm)) return true;
    }
    return false;
}

void USailingSeabed::Advance(FVector Eye)
{
    constexpr double BlockCm=GrowthCellCm*CellsPerBlock;
    const FIntPoint Block(FMath::FloorToInt(Eye.X/BlockCm),FMath::FloorToInt(Eye.Y/BlockCm));
    if (!Terrain || Eye.Z>1600.) return;
    // Use the same fade in Nanite and fallback passes. The Nanite instance
    // stream does not always contain an interpolated PerInstanceFadeAmount.
    static const auto* ViewScale=IConsoleManager::Get().FindConsoleVariable(TEXT("r.ViewDistanceScale"));
    const float Scale=FMath::Min(1.f,ViewScale->GetFloat());
    if (Scale!=LastGrowthScale)
    {
        for (const auto Kind : {EGrowth::Coral,EGrowth::Reef})
            if (auto* Mesh=Growth[int32(Kind)].Get())
                Mesh->SetCustomPrimitiveDataFloat(12,Mesh->InstanceEndCullDistance*Scale*.97f);
        LastGrowthScale=Scale;
    }
    if (LastBlock && *LastBlock==Block) return;
    LastBlock=Block;
    const FIntPoint Centre=Block*CellsPerBlock+FIntPoint(1,1);
    TArray<FTransform> Transforms[int32(EGrowth::Count)];
    for (auto It=Patches.CreateIterator(); It; ++It)
        if (FMath::Abs(It.Key().X-Centre.X)>LifeRadiusCells || FMath::Abs(It.Key().Y-Centre.Y)>LifeRadiusCells)
            It.RemoveCurrent();
    for (int32 Y=-LifeRadiusCells; Y<=LifeRadiusCells; ++Y)
        for (int32 X=-LifeRadiusCells; X<=LifeRadiusCells; ++X)
        {
            const FIntPoint Key=Centre+FIntPoint(X,Y);
            auto* Patch=Patches.Find(Key);
            if (!Patch) Patch=&Patches.Add(Key,Plant(Key));
            for (int32 I=0; I<Patch->Poses.Num(); ++I)
            {
                const EGrowth Kind=Patch->Kinds[I];
                // Keep the extra outer band for reefs, without tripling the
                // grass and urchin buffers or drawing the square's corners.
                const bool Reef=Kind==EGrowth::Coral || Kind==EGrowth::Reef;
                if (X*X+Y*Y<=FMath::Square(Reef ? LifeRadiusCells : 19))
                    Transforms[int32(Kind)].Add(Patch->Poses[I]);
            }
        }
    for (int32 I=0; I<int32(EGrowth::Count); ++I)
        if (auto* Mesh=Growth[I].Get())
        {
            Mesh->ClearInstances();
            Mesh->AddInstances(Transforms[I],false,false,false);
            Mesh->UpdateBounds();
        }
}

void USailingSeabed::EndPlay(const EEndPlayReason::Type Reason)
{
    if (Reason == EEndPlayReason::Destroyed && IsValid(Terrain)) Terrain->Destroy();
    Super::EndPlay(Reason);
}
