#include "SailingFinds.h"
#include "Components/BillboardComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "SailingExplorer.h"
#include "SailingTrial.h"
#include "SailingWallet.h"
#include "UObject/ConstructorHelpers.h"

using namespace Sailing::Cargo;
namespace { constexpr double PatchCm = 1200.; }

bool SailingCoastalGround(const AActor& Owner, FVector2D XY, FVector& Point, FVector& Normal)
{
    FHitResult Hit;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(CoastalGround), true, &Owner);
    if (!Owner.GetWorld()->LineTraceSingleByObjectType(Hit, FVector(XY, 420.), FVector(XY, -4300.),
        FCollisionObjectQueryParams(ECC_WorldStatic), Query)) return false;
    const auto* Mesh = Cast<UStaticMeshComponent>(Hit.Component.Get());
    if (!Mesh || !Mesh->GetStaticMesh() || Hit.ImpactNormal.Z < .75) return false;
    const FName Name = Mesh->GetStaticMesh()->GetFName();
    if (Name != TEXT("SM_CloudHead") && Name != TEXT("SM_Volcano") && Name != TEXT("SM_Boulder") &&
        Name != TEXT("SM_CoastRocks") && Name != TEXT("SM_ReefShelf") && !(Name == TEXT("Cube") && Hit.ImpactPoint.Z < -3500.) &&
        !Name.ToString().EndsWith(TEXT("Cay"))) return false;
    Point = Hit.ImpactPoint;
    Normal = Hit.ImpactNormal;
    return true;
}
USailingFinds::USailingFinds()
{
    static ConstructorHelpers::FObjectFinder<UTexture2D> Art(TEXT("/Game/Coastal/Interface/InventoryCargo"));
    Atlas = Art.Object;
}
void USailingFinds::Update(const ASailingYachtPawn& Yacht)
{
    const auto Mode = Yacht.Explorer().Mode();
    if (!Yacht.HasCoralCoast() || (Mode != ESkipperMode::Shore && Mode != ESkipperMode::Swim))
    {
        if (LastCell)
        {
            for (const auto& Sprite : Sprites) Sprite->SetVisibility(false);
            LastCell.Reset();
        }
        return;
    }
    const FVector Focus = Yacht.Explorer().GetComponentLocation();
    const FIntPoint Centre(FMath::FloorToInt(Focus.X / PatchCm), FMath::FloorToInt(Focus.Y / PatchCm));
    if (LastCell && *LastCell == Centre) return;
    const bool bShowAgain = !LastCell;
    LastCell = Centre;
    if (Sprites.IsEmpty())
    {
        for (int32 J = 0; J < Side * Side; ++J)
        {
            auto* Sprite = NewObject<UBillboardComponent>(GetOwner());
            Sprite->SetMobility(EComponentMobility::Movable);
            Sprite->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Sprite->SetVisibility(false);
            Sprite->SetHiddenInGame(false);
            Sprite->RegisterComponent();
            Sprite->SetWorldScale3D(FVector(.65));
            Sprites.Add(Sprite);
        }
    }
    for (int32 Dy = -1; Dy <= 1; ++Dy)
    for (int32 Dx = -1; Dx <= 1; ++Dx)
    {
        const FIntPoint Cell = Centre + FIntPoint(Dx, Dy);
        const int32 I = (Cell.X % Side + Side) % Side + Side * ((Cell.Y % Side + Side) % Side);
        if (Sites[I].Cell != Cell) Place(I, Cell);
        else if (bShowAgain) Sprites[I]->SetVisibility(Sites[I].Item != EItem::None);
    }
}
void USailingFinds::Place(int32 I, FIntPoint Cell)
{
    auto& Site = Sites[I];
    Site = {};
    Site.Cell = Cell;
    auto* Sprite = Sprites[I].Get();
    Sprite->SetVisibility(false);
    if (Taken.Contains(Cell)) return;
    FRandomStream Random(GetTypeHash(Cell) ^ 0x31a7f4d9u);
    const FVector2D XY((Cell.X + Random.FRandRange(.18f, .82f)) * PatchCm,
                       (Cell.Y + Random.FRandRange(.18f, .82f)) * PatchCm);
    FVector Normal;
    if (!SailingCoastalGround(*GetOwner(), XY, Site.Position, Normal)) return;
    const double Z = Site.Position.Z;
    if (Z > 315. || (Z < -16. && Z > -105.)) return;
    Site.bShore = Z >= -16.;
    Site.Item = RollFind(Site.bShore ? ESource::Beach : Z <= -1200. ? ESource::Deep : ESource::Reef, Random);
    const int32 Tile = int32(Site.Item) - GearCount;
    constexpr int32 Pixels = 128;
    Sprite->SetSpriteAndUV(Atlas, Tile % 6 * Pixels, Pixels, Tile / 6 * Pixels, Pixels);
    Sprite->SetWorldLocation(Site.Position + Normal * 14.);
    Sprite->SetVisibility(true);
}
int32 USailingFinds::WithinReach(FVector From, bool bShore) const
{
    if (!LastCell) return INDEX_NONE;
    for (int32 I = 0; I < Side * Side; ++I)
    {
        const auto& Site = Sites[I];
        if (Site.Item != EItem::None && Site.bShore == bShore && FVector::DistSquared(Site.Position, From) <= FMath::Square(185.))
            return I;
    }
    return INDEX_NONE;
}
bool USailingFinds::Collect(int32 I, USailingWallet& Wallet)
{
    if (I < 0 || I >= Side * Side || !Wallet.Add(Sites[I].Item)) return false;
    Taken.Add(Sites[I].Cell);
    Sites[I].Item = EItem::None;
    Sprites[I]->SetVisibility(false);
    return true;
}
