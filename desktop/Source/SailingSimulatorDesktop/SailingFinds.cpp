#include "SailingFinds.h"
#include "SailingCoastalVisibility.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "SailingTrial.h"
#include "SailingMegaIsland.h"
#include "SailingWallet.h"
#include "UObject/ConstructorHelpers.h"

using namespace Sailing::Cargo;
namespace
{
constexpr double PatchCm = 1200.;
int32 RingIndex(FIntPoint Cell, int32 Width)
{
    return (Cell.X % Width + Width) % Width + Width * ((Cell.Y % Width + Width) % Width);
}
}

bool SailingCaveFloor(const AActor& Owner, FVector2D XY, FVector& Point, FVector& Normal)
{
    // The cave has double-sided collision. From below, its first triangle is the
    // floor even if the ceiling rises or dips between the two treasure pockets.
    TArray<FHitResult> Hits;
    Owner.GetWorld()->LineTraceMultiByObjectType(Hits, FVector(XY, Sailing::Seabed::TraceFloorCm), FVector(XY, 0.),
        FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(CaveFloor), true, &Owner));
    const FName Cave = Sailing::Seabed::MeshName(Sailing::Seabed::EKind::Cave);
    for (const auto& Hit : Hits)
    {
        const auto* Mesh = Cast<UStaticMeshComponent>(Hit.GetComponent());
        if (Mesh && Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetFName() == Cave)
        {
            Point = Hit.ImpactPoint;
            Normal = Hit.ImpactNormal * (Hit.ImpactNormal.Z < 0. ? -1. : 1.);
            return true;
        }
    }
    return false;
}

USailingFinds::USailingFinds()
{
    const struct { EItem Item; const TCHAR* Name; } Assets[] = {
        {EItem::Driftwood, TEXT("Driftwood")}, {EItem::Fibre, TEXT("Fibre")},
        {EItem::Sailcloth, TEXT("Sailcloth")}, {EItem::Salt, TEXT("Salt")},
        {EItem::Kelp, TEXT("Kelp")}, {EItem::Resin, TEXT("Resin")}, {EItem::Cork, TEXT("Cork")},
        {EItem::Wire, TEXT("Wire")}, {EItem::EmptyFlask, TEXT("Cylinder")},
        {EItem::SeaGlass, TEXT("SeaGlass")}, {EItem::Nacre, TEXT("Nacre")},
        {EItem::Token, TEXT("Token")}, {EItem::Pearl, TEXT("Pearl")}, {EItem::Pendant, TEXT("Pendant")},
    };
    Models.SetNum(ItemCount);
    for (const auto& Asset : Assets)
    {
        const FString Path = FString::Printf(TEXT("/Game/Coastal/Meshes/Finds/SM_Find%s.SM_Find%s"), Asset.Name, Asset.Name);
        ConstructorHelpers::FObjectFinder<UStaticMesh> Model(*Path);
        Models[int32(Asset.Item)] = Model.Object;
    }
}

const UStaticMesh* USailingFinds::ModelFor(EItem Item) const
{
    return Models.IsValidIndex(int32(Item)) ? Models[int32(Item)].Get() : nullptr;
}
void USailingFinds::Update(const ASailingYachtPawn& Yacht)
{
    if (!Yacht.HasCoralCoast()) return;
    static_assert((Side / 2) * PatchCm >= Sailing::CoastalVisibility::RetireCm);
    const FVector Focus = Yacht.CoastalViewLocation();
    const FIntPoint Centre(FMath::FloorToInt(Focus.X / PatchCm), FMath::FloorToInt(Focus.Y / PatchCm));
    if (Props.IsEmpty())
    {
        Props.SetNum(SiteCount);
        if (auto* Island=Yacht.Meridian())
            if (auto* Instance=GetWorld()->GetGameInstance())
                if (auto* Wallet=Instance->GetSubsystem<USailingWallet>())
                    Island->InitFieldCollection(*Wallet);
    }
    if (!LastCell || *LastCell != Centre)
    {
        LastCell = Centre;
        for (int32 Dy = -Side/2; Dy <= Side/2; ++Dy)
        for (int32 Dx = -Side/2; Dx <= Side/2; ++Dx)
        {
            const FIntPoint Cell = Centre + FIntPoint(Dx, Dy);
            const int32 I = RingIndex(Cell, Side);
            if (Sites[I].Key != FIntVector(Cell.X, Cell.Y, 0)) Place(I, Cell);
        }
    }
    using namespace Sailing::Seabed;
    const FIntPoint Tile = TileAt(Focus);
    if (LastTile && *LastTile == Tile) return;
    LastTile = Tile;
    for (int32 Dy = -DepositSide/2; Dy <= DepositSide/2; ++Dy)
    for (int32 Dx = -DepositSide/2; Dx <= DepositSide/2; ++Dx)
    {
        const FIntPoint Cell = Tile + FIntPoint(Dx, Dy);
        for (int32 Slot = 0; Slot < FindSlots; ++Slot)
        {
            const int32 I = PatchCount + RingIndex(Cell, DepositSide) * FindSlots + Slot;
            if (Sites[I].Key != FIntVector(Cell.X, Cell.Y, Slot + 1)) PlaceDeposit(I, Cell, Slot);
        }
    }
}
void USailingFinds::Place(int32 I, FIntPoint Cell)
{
    auto& Site = Sites[I];
    Site = {};
    Site.Key = FIntVector(Cell.X, Cell.Y, 0);
    if (Props[I]) Props[I]->SetVisibility(false);
    if (Taken.Contains(Site.Key)) return;
    const auto* Yacht=Cast<ASailingYachtPawn>(GetOwner());
    if (Yacht && Yacht->Meridian() && Yacht->Meridian()->IsArtifactSiteTaken(Site.Key)) return;
    FRandomStream Random(GetTypeHash(Cell) ^ 0x31a7f4d9u);
    const FVector2D XY((Cell.X + Random.FRandRange(.18f, .82f)) * PatchCm,
                       (Cell.Y + Random.FRandRange(.18f, .82f)) * PatchCm);
    FVector Ground, Normal;
    FName Bed;
    if (!SailingCoastalGround(*GetOwner(), XY, Ground, Normal, 420., &Bed) ||
        Sailing::Seabed::IsTerrain(Bed) || Bed == TEXT("Cube")) return;
    const double Z = Ground.Z;
    if (Z > 315. || (Z < -16. && Z > -105.)) return;
    Site.bShore = Z >= -16.;
    const EItem Item = RollFind(Site.bShore ? ESource::Beach : ESource::Reef, Random);
    Show(I, Item, Ground, Normal, Random.FRandRange(-180.f, 180.f));
}

void USailingFinds::PlaceDeposit(int32 I, FIntPoint Tile, int32 Slot)
{
    using namespace Sailing::Seabed;
    FSite& Site = Sites[I];
    Site = {};
    Site.Key = FIntVector(Tile.X, Tile.Y, Slot + 1);
    if (Props[I]) Props[I]->SetVisibility(false);
    if (Taken.Contains(Site.Key)) return;

    const EKind Type = Kind(Tile);
    const FDeposit Find = Deposit(Tile, Type, Slot);
    if (Find.Item == EItem::None) return;
    const auto* Yacht=Cast<ASailingYachtPawn>(GetOwner());
    if (Yacht && Yacht->Meridian() && Yacht->Meridian()->IsArtifactSiteTaken(Site.Key)) return;
    const FTransform Pose = TilePose(Tile);
    const FVector2D XY(Pose.TransformPosition(FVector(Find.Offset,0.)));
    FVector Ground, Normal;
    FName Bed;
    if (Type == EKind::Cave)
    {
        if (!SailingCaveFloor(*GetOwner(), XY, Ground, Normal)) return;
    }
    else if (!SailingCoastalGround(*GetOwner(), XY, Ground, Normal, 420., &Bed) || Bed != MeshName(Type)) return;
    Show(I, Find.Item, Ground, Normal, Pose.Rotator().Yaw + Slot*27.);
}

void USailingFinds::Show(int32 I, EItem Item, FVector Ground, FVector Normal, float Yaw)
{
    if (!ModelFor(Item)) return;
    Sites[I].Item = Item;
    auto* Prop = Props[I].Get();
    if (!Prop)
    {
        Prop = NewObject<UStaticMeshComponent>(GetOwner(), MakeUniqueObjectName(GetOwner(),
            UStaticMeshComponent::StaticClass(), TEXT("CoastalFind")));
        Prop->SetMobility(EComponentMobility::Movable);
        Prop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Prop->SetGenerateOverlapEvents(false);
        Prop->SetCanEverAffectNavigation(false);
        Prop->SetAffectDistanceFieldLighting(false);
        Sailing::CoastalVisibility::SetDetailRange(*Prop);
        Prop->RegisterComponent();
        Props[I] = Prop;
    }
    Prop->SetStaticMesh(Models[int32(Item)]);
    const FVector Forward = FRotator(0., Yaw, 0.).Vector();
    const FQuat Rotation = FRotationMatrix::MakeFromZX(Normal, Forward).ToQuat();
    Prop->SetWorldLocationAndRotation(Ground + Normal * .6, Rotation);
    Prop->SetVisibility(true);
}
Sailing::FPickupTarget USailingFinds::Target(const Sailing::FPickupAim& Aim, bool bShore) const
{
    Sailing::FPickupTarget Best;
    if (!LastCell) return Best;
    for (int32 I = 0; I < SiteCount; ++I)
    {
        const auto& Site = Sites[I];
        if (Site.Item == EItem::None || Site.bShore != bShore) continue;
        const FBoxSphereBounds& Bounds = Props[I]->Bounds;
        const double Alignment=Aim.AlignmentTo(*GetWorld(),Bounds.Origin,185.);
        if (Alignment<=0.) continue;
        const Sailing::FPickupTarget Candidate{I,Alignment,FVector::DistSquared(Aim.Eye,Bounds.Origin)};
        if (Candidate.IsCloserToAimThan(Best)) Best=Candidate;
    }
    return Best;
}
bool USailingFinds::Collect(int32 I, USailingWallet& Wallet, int32* DiscoveryCredits)
{
    if (I < 0 || I >= SiteCount || Sites[I].Item==EItem::None) return false;
    int32 Credits=0;
    auto* Yacht=Cast<ASailingYachtPawn>(GetOwner());
    auto* Island=Yacht ? Yacht->Meridian() : nullptr;
    if (Island ? !Island->CollectFieldFind(Wallet,Sites[I].Item,&Sites[I].Key,Credits)
               : !Wallet.Add(Sites[I].Item)) return false;
    if (DiscoveryCredits) *DiscoveryCredits=Credits;
    Taken.Add(Sites[I].Key);
    Sites[I].Item = EItem::None;
    Props[I]->SetVisibility(false);
    return true;
}
