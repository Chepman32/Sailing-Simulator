#include "SailingSeabed.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "UObject/ConstructorHelpers.h"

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
    for (int32 Index = 0; Index < int32(EKind::Count); ++Index)
    {
        const FString Name = MeshName(EKind(Index)).ToString();
        const FString Path = FString::Printf(TEXT("/Game/Coastal/Meshes/Seabed/%s.%s"), *Name, *Name);
        ConstructorHelpers::FObjectFinder<UStaticMesh> Model(*Path);
        Models.Add(Model.Object);
    }
}

void USailingSeabed::Populate()
{
    using namespace Sailing::Seabed;
    if (Terrain || Models.Contains(nullptr)) return;
    // Water movement queries ignore the player's yacht and its own components.
    Terrain = GetWorld()->SpawnActor<AActor>();
    if (!Terrain) return;
    TArray<FTransform> Tiles[int32(EKind::Count)];
    for (int32 Y = -Extent; Y < Extent; ++Y)
        for (int32 X = -Extent; X < Extent; ++X)
            Tiles[int32(Kind({X,Y}))].Add(TilePose({X,Y}));

    for (int32 Index = 0; Index < Models.Num(); ++Index)
    {
        auto* Bed = NewObject<UInstancedStaticMeshComponent>(Terrain);
        Terrain->AddInstanceComponent(Bed);
        Bed->SetMobility(EComponentMobility::Static);
        Bed->SetStaticMesh(Models[Index]);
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

    // Older Coral Pass maps still carry the original flat backing mesh.
    for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
    {
        auto* Component = It->GetStaticMeshComponent();
        if (It->GetActorLocation().Z > -3950. || !Component || !Component->GetStaticMesh() ||
            Component->GetStaticMesh()->GetFName() != TEXT("Cube") ||
            It->GetActorScale3D().X < 6000.) continue;
        Component->SetVisibility(false);
        Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }
}

void USailingSeabed::EndPlay(const EEndPlayReason::Type Reason)
{
    if (Reason == EEndPlayReason::Destroyed && IsValid(Terrain)) Terrain->Destroy();
    Super::EndPlay(Reason);
}
