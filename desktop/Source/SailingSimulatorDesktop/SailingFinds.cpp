#include "SailingFinds.h"
#include "SailingCoastalVisibility.h"
#include "Chaos/TriangleMeshImplicitObject.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "SailingExplorer.h"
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

FVector2D PatchLocation(FIntPoint Cell, FRandomStream& Random)
{
    Random.Initialize(GetTypeHash(Cell) ^ 0x31a7f4d9u);
    return FVector2D((Cell.X + Random.FRandRange(.18f, .82f)) * PatchCm,
                     (Cell.Y + Random.FRandRange(.18f, .82f)) * PatchCm);
}

bool PatchFloor(const AActor& Owner, FVector2D XY, FVector& Ground, FVector& Normal)
{
    FName Bed;
    if (!SailingCoastalGround(Owner, XY, Ground, Normal, 420., &Bed) ||
        Sailing::Seabed::IsTerrain(Bed) || Bed == TEXT("Cube")) return false;
    return Ground.Z <= 315. && (Ground.Z >= -16. || Ground.Z <= -105.);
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
    auto* Island=Yacht.Meridian();
    const FVector Focus = Yacht.CoastalViewLocation();
    const FIntPoint Centre(FMath::FloorToInt(Focus.X / PatchCm), FMath::FloorToInt(Focus.Y / PatchCm));
    if (Props.IsEmpty())
    {
        Props.SetNum(SiteCount);
        if (Island)
            if (auto* Instance=GetWorld()->GetGameInstance())
                if (auto* Wallet=Instance->GetSubsystem<USailingWallet>())
                    Island->InitFieldCollection(*Wallet);
    }
    if (!LastCell || *LastCell != Centre)
    {
        LastCell = Centre;
        using FHouseFind = ASailingMegaIsland::FHouseFind;
        const FHouseFind* LegacyFind=nullptr;
        TArray<const FHouseFind*,TInlineAllocator<4>> NearbyHouses;
        if (Island)
        {
            const FVector2D Min(Centre.X*PatchCm,Centre.Y*PatchCm);
            const FVector2D Max=Min+FVector2D(PatchCm,PatchCm);
            for (const auto& Find : Island->HouseFinds)
            {
                if (Find.Key.Z==-1)
                {
                    LegacyFind=&Find;
                    continue;
                }
                const FVector2D XY(Find.FloorCm);
                const FVector2D Closest(FMath::Clamp(XY.X,Min.X,Max.X),FMath::Clamp(XY.Y,Min.Y,Max.Y));
                if (FVector2D::DistSquared(XY,Closest)<=FMath::Square(double(Sailing::CoastalVisibility::RetireCm)))
                    NearbyHouses.Add(&Find);
            }
            NearbyHouses.Sort([&](const FHouseFind& A,const FHouseFind& B)
            {
                return FVector::DistSquared2D(Focus,A.FloorCm)<FVector::DistSquared2D(Focus,B.FloorCm);
            });
        }

        const auto PlaceHouseFind=[&](int32 I,const FHouseFind& Find)
        {
            auto& Site=Sites[I];
            if (Site.Key==Find.Key) return true;
            const auto* Shell=Find.Shell.Get();
            FHitResult Floor;
            if (!Shell ||
                !GetWorld()->LineTraceSingleByChannel(Floor,Find.FloorCm+FVector(0.,0.,100.),
                    Find.FloorCm-FVector(0.,0.,80.),ECC_Visibility,
                    FCollisionQueryParams(SCENE_QUERY_STAT(IslandHouseFind),true,GetOwner())) ||
                Floor.GetComponent()!=Shell) return false;

            Site={Find.Key,EItem::None,true};
            if (Props[I]) Props[I]->SetVisibility(false);
            if (!Taken.Contains(Site.Key) && !Island->IsArtifactSiteTaken(Site.Key))
                Show(I,Find.Item,Floor.ImpactPoint,Floor.ImpactNormal,Find.Yaw);
            return true;
        };

        // The four corner cells are beyond the find fade range for the entire
        // centre cell. Reuse their slots without discarding visible coast finds.
        constexpr int32 Radius=Side/2;
        constexpr double CornerGapCm=(Radius-1)*PatchCm;
        static_assert(2.*CornerGapCm*CornerGapCm>FMath::Square(double(Sailing::CoastalVisibility::RetireCm)));
        int32 NextHouse=0;
        for (int32 Dy=-Radius; Dy<=Radius; ++Dy)
        for (int32 Dx=-Radius; Dx<=Radius; ++Dx)
        {
            const FIntPoint Cell=Centre+FIntPoint(Dx,Dy);
            const int32 I=RingIndex(Cell,Side);
            const FHouseFind* Find=nullptr;
            if (LegacyFind && FIntVector(Cell.X,Cell.Y,-1)==LegacyFind->Key)
                Find=LegacyFind;
            else if (FMath::Abs(Dx)==Radius && FMath::Abs(Dy)==Radius && NearbyHouses.IsValidIndex(NextHouse))
                Find=NearbyHouses[NextHouse++];
            if (Find && PlaceHouseFind(I,*Find)) continue;
            if (Sites[I].Key!=FIntVector(Cell.X,Cell.Y,0)) Place(I,Cell);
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
    FRandomStream Random;
    const FVector2D XY = PatchLocation(Cell, Random);
    FVector Ground, Normal;
    if (!PatchFloor(*GetOwner(), XY, Ground, Normal)) return;
    Site.bShore = Ground.Z >= -16.;
    const EItem Item = RollFind(Site.bShore ? ESource::Beach : ESource::Reef, Random);
    Show(I, Item, Ground, Normal, Random.FRandRange(-180.f, 180.f));
}

TOptional<FVector> USailingFinds::OrderFind(EItem Item, FVector From) const
{
    if ((Item != EItem::SeaGlass && Item != EItem::Nacre) || !ModelFor(Item)) return {};
    TOptional<FVector> Best;
    double RangeSq = FMath::Square(14400.);
    for (int32 I = 0; I < Props.Num(); ++I)
    {
        const auto* Prop = Props[I].Get();
        if (Sites[I].Item != Item || !Prop || !Prop->IsVisible()) continue;
        const double D = FVector::DistSquared(From, Prop->Bounds.Origin);
        if (D >= RangeSq) continue;
        RangeSq = D;
        Best = Prop->Bounds.Origin;
    }
    // The streamed 9 x 9 ring covers 40 m around the camera. Its live sites
    // also include the separate seabed deposits, including nacre in hollows.
    const FIntPoint Centre(FMath::FloorToInt(From.X/PatchCm), FMath::FloorToInt(From.Y/PatchCm));
    if (Best && LastCell && *LastCell == Centre && RangeSq < FMath::Square(Sailing::CoastalVisibility::FadeEndCm)) return Best;
    const bool Shore = Item == EItem::SeaGlass;
    struct FCandidate { FVector2D XY; double DistSq; };
    TArray<FCandidate, TInlineAllocator<128>> Pending;
    for (int32 Y = -12; Y <= 12; ++Y)
    for (int32 X = -12; X <= 12; ++X)
    {
        const FIntPoint Cell = Centre + FIntPoint(X, Y);
        const FIntVector Key(Cell.X, Cell.Y, 0);
        if (Sites[RingIndex(Cell, Side)].Key == Key || Taken.Contains(Key)) continue;
        FRandomStream Random;
        const FVector2D XY = PatchLocation(Cell, Random);
        const double D = FVector2D::DistSquared(FVector2D(From), XY);
        if (D >= RangeSq || RollFind(Shore ? ESource::Beach : ESource::Reef, Random) != Item) continue;
        const auto Coast = Sailing::Meridian::SampleCoast(XY * .01);
        if (Coast.Coverage > .9 && (Shore ? Coast.GroundM < -.8 || Coast.GroundM > 4. : Coast.GroundM > -.5)) continue;
        Pending.Add({XY, D});
    }
    Pending.Sort([](const FCandidate& A, const FCandidate& B) { return A.DistSq < B.DistSq; });
    // Only the nearest matching seeds need actual collision queries. Unloaded
    // terrain and sites on the wrong side of the waterline never become pins.
    for (int32 I = 0; I < FMath::Min(10, Pending.Num()) && Pending[I].DistSq < RangeSq; ++I)
    {
        FVector Ground, Normal;
        if (!PatchFloor(*GetOwner(), Pending[I].XY, Ground, Normal) || Shore != (Ground.Z >= -16.)) continue;
        const double D = FVector::DistSquared(From, Ground);
        if (D >= RangeSq) continue;
        RangeSq = D;
        Best = Ground;
    }
    return Best;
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

    constexpr double ReachCm=300.;
    constexpr double BelowFeetCm=70., AboveEyeCm=55.;
    const double RayLength=FVector::Dist(Aim.Eye,Aim.ReachOrigin)+ReachCm;
    const UWorld& World=*GetWorld();
    const FCollisionQueryParams ReachQuery(SCENE_QUERY_STAT(SailingFindReach),true);
    const FVector Hand=bShore ? FMath::Lerp(Aim.ReachOrigin,Aim.Eye,.58) : Aim.Eye;
    const auto ReachDistanceSquared=[&](FVector Point)
    {
        FVector Body=Aim.ReachOrigin;
        Body.Z=FMath::Clamp(Point.Z,Body.Z,Aim.Eye.Z);
        return FVector::DistSquared(Body,Point);
    };
    const auto Blocked=[&](FVector From,FVector To)
    {
        return World.LineTraceTestByChannel(From,To,ECC_Visibility,ReachQuery) ||
            World.LineTraceTestByChannel(From,To,ECC_Pawn,ReachQuery);
    };

    const FVector Right=FVector::CrossProduct(FVector::UpVector,Aim.Forward).GetSafeNormal();
    const FVector Up=FVector::CrossProduct(Aim.Forward,Right);
    constexpr double Assist=.90;
    const FVector2D Cone(Assist*Aim.TanHalfFov,Assist*Aim.TanHalfFov/Aim.AspectRatio);
    for (int32 I=0; I<SiteCount; ++I)
    {
        const auto& Site=Sites[I];
        const auto* Prop=Props[I].Get();
        if (Site.Item==EItem::None || Site.bShore!=bShore || !Prop || !Prop->IsVisible()) continue;
        const FBoxSphereBounds& Bounds=Prop->Bounds;
        const FVector ToCentre=Bounds.Origin-Aim.Eye;
        if (ReachDistanceSquared(Bounds.Origin)>FMath::Square(ReachCm+Bounds.SphereRadius) ||
            (bShore && (Bounds.Origin.Z+Bounds.BoxExtent.Z<Aim.ReachOrigin.Z-BelowFeetCm ||
                Bounds.Origin.Z-Bounds.BoxExtent.Z>Aim.Eye.Z+AboveEyeCm)) ||
            FVector::DotProduct(ToCentre,Aim.Forward)+Bounds.SphereRadius<=0.) continue;
        const UStaticMesh* Mesh=Prop->GetStaticMesh();
        const auto* Body=Mesh ? Mesh->GetBodySetup() : nullptr;
        if (!Body || Body->TriMeshGeometries.IsEmpty()) continue;

        // Finds stay out of scene collision. Raycast their cooked triangles
        // directly, then validate the surface hit against the world.
        const FTransform& Pose=Prop->GetComponentTransform();
        const FVector LocalEye=Pose.InverseTransformPosition(Aim.Eye);
        const auto TryRay=[&](const FVector& Direction,bool bDirect=false)
        {
            const FVector Ray=Pose.InverseTransformVector(Direction*RayLength);
            const double Length=Ray.Size();
            if (Length<=UE_SMALL_NUMBER) return false;
            const FVector UnitRay=Ray/Length;
            Chaos::FReal Nearest=Length;
            bool bHit=false;
            for (const auto& Geometry : Body->TriMeshGeometries)
            {
                Chaos::FReal Time;
                Chaos::FVec3 Position,Normal;
                int32 Face;
                if (Geometry && Geometry->Raycast(LocalEye,UnitRay,Nearest,0.,Time,Position,Normal,Face) && Time>UE_SMALL_NUMBER)
                {
                    bHit=true;
                    Nearest=Time;
                }
            }
            if (!bHit) return false;

            const FVector Point=Aim.Eye+Direction*(RayLength*Nearest/Length);
            if (ReachDistanceSquared(Point)>FMath::Square(ReachCm) ||
                (bShore && (Point.Z<Aim.ReachOrigin.Z-BelowFeetCm || Point.Z>Aim.Eye.Z+AboveEyeCm))) return false;
            const double Depth=FVector::DotProduct(Direction,Aim.Forward);
            if (Depth<=UE_SMALL_NUMBER) return false;
            const double OffsetSquared=FMath::Square(FVector::DotProduct(Direction,Right)/(Depth*Cone.X)) +
                FMath::Square(FVector::DotProduct(Direction,Up)/(Depth*Cone.Y));
            if (OffsetSquared>1. || Blocked(Aim.Eye,Point) || (Hand!=Aim.Eye && Blocked(Hand,Point))) return false;

            // A surface directly under the crosshair always wins over aim assist.
            const double Alignment=bDirect ? 1. : .999/(1.+FMath::Square(Assist)*OffsetSquared);
            const Sailing::FPickupTarget Candidate{I,Alignment,FVector::DistSquared(Aim.Eye,Point)};
            if (Candidate.IsCloserToAimThan(Best)) Best=Candidate;
            return true;
        };

        if (TryRay(Aim.Forward,true) || Best.Alignment>=1.) continue;
        if (TryRay(ToCentre.GetSafeNormal())) continue;

        // Project the bounds only to limit where to look for exposed triangles.
        FBox2D Screen(ForceInit);
        for (int32 Corner=0; Corner<8; ++Corner)
        {
            const FVector Offset=Bounds.BoxExtent*FVector(Corner&1 ? 1. : -1.,Corner&2 ? 1. : -1.,Corner&4 ? 1. : -1.);
            const FVector ToCorner=Bounds.Origin+Offset-Aim.Eye;
            const double Depth=FVector::DotProduct(ToCorner,Aim.Forward);
            if (Depth<=UE_SMALL_NUMBER)
            {
                Screen=FBox2D(-Cone,Cone);
                break;
            }
            Screen+=FVector2D(FVector::DotProduct(ToCorner,Right),FVector::DotProduct(ToCorner,Up))/Depth;
        }
        const FVector2D Min(FMath::Max(Screen.Min.X,-Cone.X),FMath::Max(Screen.Min.Y,-Cone.Y));
        const FVector2D Max(FMath::Min(Screen.Max.X,Cone.X),FMath::Min(Screen.Max.Y,Cone.Y));
        if (Min.X>Max.X || Min.Y>Max.Y) continue;
        constexpr double Samples[]={.02,.15,.30,.45,.55,.70,.85,.98};
        for (double Row : Samples)
        {
            const double Y=FMath::Lerp(Min.Y,Max.Y,Row);
            for (double Column : Samples)
            {
                const double X=FMath::Lerp(Min.X,Max.X,Column);
                TryRay((Aim.Forward+Right*X+Up*Y).GetSafeNormal());
            }
        }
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
