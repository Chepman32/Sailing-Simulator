#include "SailingGroundCover.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "SailingSeabed.h"
#include "SailingTrial.h"
#include "GameFramework/PlayerController.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr double CellCm = 600.;
constexpr int32 CoverRadius(int32 Profile) { return 4+Profile; }

// Match the ground material's world-space meadow breakup. Persistent
// clearings and ground colour therefore follow the same patch boundaries.
double MeadowPatch(FVector2D Metres)
{
    const double Broad=FMath::Sin(.37*Metres.X+.22*Metres.Y+.74*FMath::Sin(.31*Metres.Y))
                      *FMath::Cos(.28*Metres.Y-.19*Metres.X);
    const double Fine=FMath::Sin(1.37*Metres.X-.83*Metres.Y)*FMath::Cos(.91*Metres.Y+.51*Metres.X);
    return FMath::Clamp(.50+.30*Broad+.16*Fine,0.,1.);
}

double WalkingTrailClearance(FVector2D XY)
{
    const FVector2D LongCay=XY*.01-FVector2D(368.,178.);
    if (LongCay.X<=-45. || LongCay.X>=78.) return 1000.;
    const double Across=LongCay.Y+74.-.18*(LongCay.X+32.)-4.*FMath::Sin((LongCay.X+32.)/13.);
    return FMath::Abs(Across)-1.57;
}

bool IsWalkingTrail(FVector2D XY)
{
    return WalkingTrailClearance(XY)<0.;
}

bool SoilAt(const AActor& Owner, FVector2D XY, FVector& Point, FVector& Up)
{
    FName Surface;
    // First hit from above also excludes roofs, decking and paths built over the terrain.
    return SailingCoastalGround(Owner,XY,Point,Up,10000.,&Surface) && Point.Z>58. && Up.Z>.84 &&
        Surface!=TEXT("SM_Boulder") && Surface!=TEXT("SM_CoastRocks") && Surface!=TEXT("SM_Volcano");
}
}

USailingGroundCover::USailingGroundCover()
{
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Ground(TEXT("/Game/Coastal/Materials/M_CoastalGround"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Palm(TEXT("/Game/Coastal/Materials/M_CoconutPalm_0"));
    FloorFinish=Ground.Object;
    PalmFinish=Palm.Object;
    static const TCHAR* Paths[]={
        TEXT("/Game/Coastal/Meshes/SM_DuneGrass"),TEXT("/Game/Coastal/Meshes/SM_Fern02"),
        TEXT("/Game/Coastal/Meshes/SM_Anthurium"),TEXT("/Game/Coastal/Meshes/SM_Boulder"),
        TEXT("/Game/Coastal/Meshes/Finds/SM_FindDriftwood")
    };
    static_assert(UE_ARRAY_COUNT(Paths)==LayerCount && UE_ARRAY_COUNT(Models)==LayerCount);
    for (int32 I=0; I<LayerCount; ++I)
    {
        ConstructorHelpers::FObjectFinder<UStaticMesh> Mesh(Paths[I]);
        Models[I]=Mesh.Object;
    }
}

void USailingGroundCover::Configure(int32 NewProfile)
{
    Profile=NewProfile;
    Centre.Reset();
    Pending.Reset();
    Patches.Reset();
    for (int32 I=0; I<LayerCount; ++I)
    {
        auto* Layer=Layers[I].Get();
        if (Layer) Layer->ClearInstances();
        if (!Profile || !Models[I]) continue;
        if (!Layer)
        {
            Layer=NewObject<UInstancedStaticMeshComponent>(GetOwner());
            Layers[I]=Layer;
            Layer->SetMobility(EComponentMobility::Movable);
            Layer->SetStaticMesh(Models[I]);
            Layer->SetRemoveSwap();
            Layer->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Layer->SetGenerateOverlapEvents(false);
            Layer->SetCanEverAffectNavigation(false);
            Layer->SetAffectDistanceFieldLighting(false);
            Layer->SetAffectDynamicIndirectLighting(false);
            Layer->SetVisibleInRayTracing(false);
            Layer->ComponentTags.Add(TEXT("IslandGroundCover"));
            Layer->RegisterComponent();
        }
        // Let the larger plants bridge into the middle distance. Small loose
        // details stay near the viewer, where they can actually read.
        const bool bCanopyEdge=I==Fern || I==Broadleaf;
        const bool bLooseDetail=I==Pebble || I==Branch;
        const int32 End=CoverRadius(Profile)*int32(CellCm)-(bCanopyEdge ? 0 : bLooseDetail ? 950 : 200);
        Layer->SetCullDistances(End*65/100,End);
        if (I==Branch) Layer->SetCustomPrimitiveDataFloat(12,End);
        Layer->SetCastShadow(Profile>1 || I==Fern || I==Broadleaf);
    }
}

void USailingGroundCover::Plant(FIntPoint Cell, const Sailing::FShoreMap& Coast)
{
    FPatch& Patch=Patches.Add(Cell);
    const FVector2D Origin(Cell.X*CellCm,Cell.Y*CellCm);
    FVector P,Up;
    // Cache empty ocean cells for the duration of the visit.
    bool bLand=false;
    for (double X : {.25,.75})
        for (double Y : {.25,.75})
            if (!bLand) bLand=SoilAt(*GetOwner(),Origin+FVector2D(X,Y)*CellCm,P,Up);
    if (!bLand && Profile>1)
    {
        // A diagonal sliver of soil at a cell edge may miss all four
        // interior probes. Keep continuity across those narrow banks.
        const FVector2D EdgeProbes[]={{.50,.50},{.09,.50},{.91,.50},{.50,.09},{.50,.91}};
        for (const FVector2D& Edge : EdgeProbes)
            if ((bLand=SoilAt(*GetOwner(),Origin+Edge*CellCm,P,Up))) break;
    }
    if (!bLand) return;

    TArray<FTransform> Poses[LayerCount];
    const int32 Samples=Profile==3 ? 94 : Profile==2 ? 65 : 36;
    for (int32 I=0; I<Samples; ++I)
    {
        // Each sample has its own stream. Changing profile keeps all shared roots fixed.
        FRandomStream R(HashCombineFast(GetTypeHash(Cell),uint32(I)+19391u));
        const FVector2D Jitter{R.FRand(),R.FRand()};
        const FVector2D XY=Origin+Jitter*CellCm;
        // Reject points in the authored footpath before tracing the terrain.
        const double TrailClearance=WalkingTrailClearance(XY);
        if (TrailClearance<0. || !SoilAt(*GetOwner(),XY,P,Up)) continue;
        // Trampled shoulder: keep the actual trail clear, then fade from
        // small shoots at its edge to full canopy width farther off the path.
        const double Verge=FMath::SmoothStep(.08,.75,TrailClearance);
        const double Green=FMath::SmoothStep(110.,295.,P.Z)*FMath::SmoothStep(.84,.96,Up.Z);
        const double Patchiness=MeadowPatch(XY*.01);
        const double Cover=FMath::SmoothStep(.24,.68,Patchiness);
        const double Margin=(1.-FMath::SmoothStep(.29,.56,Patchiness))*FMath::SmoothStep(.12,.29,Patchiness);
        const double Roll=R.FRand();
        const bool bPioneer=P.Z<112.;
        if (bPioneer)
        {
            // An intermittent fringe of low dune grass, above the active
            // swash. Keep bare sand between patches; no woodland here.
            const double Band=FMath::SmoothStep(60.,112.,P.Z);
            const double Sheltered=FMath::SmoothStep(.89,.99,Up.Z);
            if (Roll>(.10+.19*Cover)*Band*Sheltered) continue;
        }
        ELayer Kind=Grass;
        if (!bPioneer)
        {
            if (Roll<.047) Kind=Pebble;
            else if (Roll<.061 && Green>.40) Kind=Branch;
            else if (R.FRand()>Green*(.065+.86*Cover+.10*Margin)) continue;
            else if (Margin>.22 && Roll<.19)
            {
                // Broad leaves favour low, level margins; ferns take over higher
                // and on sloping pockets instead of both layers alternating blindly.
                const double Low=1.-FMath::SmoothStep(235.,520.,P.Z);
                const double Level=FMath::SmoothStep(.85,.99,Up.Z);
                const double BroadleafShare=FMath::Lerp(.16,.71,Low*Level);
                Kind=R.FRand()<BroadleafShare ? Broadleaf : Fern;
            }
        }
        const FQuat Align=FQuat::FindBetweenNormals(FVector::UpVector,Up);
        const auto Add=[&](FVector At,FVector Scale,double SinkCm,FVector Normal)
        {
            // Plants bias towards gravity; stones and driftwood lie on the
            // actual plane. Sink each pivot along the surface normal.
            const double Upright=Kind==Grass ? .42 : Kind==Fern || Kind==Broadleaf ? .71 : 0.;
            const FVector Stem=FMath::Lerp(Normal,FVector::UpVector,Upright).GetSafeNormal();
            const FQuat Root=FQuat::FindBetweenNormals(FVector::UpVector,Stem);
            const FQuat Rotation=Root*FQuat(FVector::UpVector,R.FRand()*UE_TWO_PI);
            const FVector RootCm=At-Normal*SinkCm;
            if (Kind!=Pebble && Kind!=Branch && !Coast.CanPlant(FVector2D(RootCm)*.01)) return;
            Poses[Kind].Emplace(Rotation,RootCm,Scale);
        };
        if (Kind==Grass)
        {
            const double Size=R.FRandRange(.29f,.58f)*(bPioneer ? .73 : 1.);
            const double Height=Size*(.53+.89*Cover)*R.FRandRange(.68f,1.17f)*(bPioneer ? .55 : 1.);
            const double Width=Size*FMath::Lerp(.48,1.,Verge);
            Add(P,FVector(Width*1.14,Width*.94,Height*FMath::Lerp(.35,1.,Verge)),3.1,Up);
            // Short basal blades are local to the core of a tuft, not a second
            // uniform layer over every bare patch.
            if (!bPioneer && Cover>.50 && Profile>1 && TrailClearance>.32)
            {
                const FVector Offset=Align.RotateVector({R.FRandRange(-18.f,18.f),R.FRandRange(-18.f,18.f),0.});
                const FVector2D Footprint(P+Offset);
                FVector Root,RootNormal;
                // The companion cannot float over a terrain seam or cross
                // from the verge onto decking/paths.
                if (!IsWalkingTrail(Footprint) && SoilAt(*GetOwner(),Footprint,Root,RootNormal) &&
                    FMath::Abs(Root.Z-(P.Z+Offset.Z))<11. && FVector::DotProduct(RootNormal,Up)>.91)
                    Add(Root,FVector(Size*.78,Size*.70,Height*.47),2.5,RootNormal);
            }
        }
        else if (Kind==Pebble)
        {
            const double Size=R.FRandRange(.038f,.145f);
            Add(P,FVector(Size,Size*.85,Size*.60),Size*18.,Up);
            // Broken fragments collect on the downhill side of larger stones.
            // Sample each new root so a cluster cannot bridge a step or a path.
            if (Profile>1 && Size>.083 && Cover<.72)
            {
                const double Azimuth=Up.Z<.998 ? FMath::Atan2(Up.Y,Up.X) : R.FRand()*UE_TWO_PI;
                for (int32 Chip=0; Chip<Profile-1; ++Chip)
                {
                    const double Angle=Azimuth+R.FRandRange(-1.f,1.f);
                    const double Reach=Size*(155.+Chip*99.+R.FRandRange(0.f,63.f));
                    const FVector2D Spot=XY+FVector2D(FMath::Cos(Angle),FMath::Sin(Angle))*Reach;
                    FVector Root,Normal;
                    if (IsWalkingTrail(Spot) || !SoilAt(*GetOwner(),Spot,Root,Normal) ||
                        FMath::Abs(FVector::DotProduct(Root-P,Up))>5. || FVector::DotProduct(Up,Normal)<.95) continue;
                    const double Scale=Size*R.FRandRange(.24f,.54f);
                    Add(Root,FVector(Scale,Scale*.78,Scale*.54),Scale*17.,Normal);
                }
            }
        }
        else if (Kind==Branch)
        {
            const double Length=R.FRandRange(.62f,1.36f);
            Add(P,FVector(Length,R.FRandRange(.28f,.47f),R.FRandRange(.12f,.20f)),1.,Up);
        }
        else
        {
            const double Crown=R.FRandRange(.26f,.58f);
            const double Height=Crown*R.FRandRange(Kind==Fern ? .54f : .91f,Kind==Fern ? .82f : 1.24f);
            const double Width=Crown*R.FRandRange(.79f,1.21f);
            const double Skirt=FMath::Lerp(.38,1.,Verge);
            Add(P,FVector(Crown*Skirt,Width*Skirt,Height*FMath::Lerp(.58,1.,Verge)),3.,Up);
        }
    }
    for (int32 I=0; I<LayerCount; ++I)
        if (Layers[I] && Poses[I].Num())
            Patch.Ids[I]=Layers[I]->AddInstancesById(Poses[I],true,false);
}

void USailingGroundCover::Advance(FVector EyeCm, int32 Quality, bool bTarget60)
{
    const int32 Wanted=Quality<2 || EyeCm.Z<-120. || EyeCm.Z>6500. ? 0 : bTarget60 ? 1 : Quality;
    if (Profile!=Wanted) Configure(Wanted);
    if (!Profile) return;
    const auto* Player=GetWorld()->GetFirstPlayerController();
    const auto* Yacht=Player ? Cast<ASailingYachtPawn>(Player->GetPawn()) : nullptr;
    const auto* Coast=Yacht ? Yacht->ShoreGeometry() : nullptr;
    if (!Coast) return;
    const FIntPoint Block(FMath::FloorToInt(EyeCm.X/CellCm),FMath::FloorToInt(EyeCm.Y/CellCm));
    if (!Centre || *Centre!=Block)
    {
        // Seed one full cell beyond the longest fade. At sprint speed a
        // newly exposed row must be ready before it comes into view.
        const int32 Radius=CoverRadius(Profile)+1;
        // Hold one extra cell ring behind the active view. A quick turn or
        // short backtrack should not erase and reseed an already faded patch.
        const int32 Retain=Radius+1;
        Centre=Block;
        Pending.Reset();
        for (auto It=Patches.CreateIterator(); It; ++It)
        {
            const FIntPoint D=It.Key()-Block;
            if (FMath::Abs(D.X)<=Retain && FMath::Abs(D.Y)<=Retain) continue;
            for (int32 I=0; I<LayerCount; ++I)
                if (It.Value().Ids[I].Num()) Layers[I]->RemoveInstancesById(It.Value().Ids[I],false);
            It.RemoveCurrent();
        }
        for (int32 Y=-Radius; Y<=Radius; ++Y)
            for (int32 X=-Radius; X<=Radius; ++X)
            {
                const FIntPoint Key=Block+FIntPoint(X,Y);
                if (!Patches.Contains(Key)) Pending.Add(Key);
            }
        Pending.Sort([Block](FIntPoint A,FIntPoint B){return (A-Block).SizeSquared()>(B-Block).SizeSquared();});
    }
    // Bound traces during a fast arrival. No queries at all for a settled camera.
    const double Start=FPlatformTime::Seconds();
    for (int32 Count=0; Count<5 && !Pending.IsEmpty(); ++Count)
    {
        Plant(Pending.Pop(EAllowShrinking::No),*Coast);
        if (FPlatformTime::Seconds()-Start>.0015) break;
    }
    // These maps use metre-scale world projections. Mesh UV density alone
    // underestimates their footprint on an island-sized terrain section.
    // Use timed streaming requests so leaving the shore releases the mips.
    if (Profile>=2 && Layers[Grass] && Layers[Grass]->GetInstanceCount()>0 &&
        FPlatformTime::Seconds()>=NextSurfaceRequest)
    {
        NextSurfaceRequest=FPlatformTime::Seconds()+4.;
        if (FloorFinish) FloorFinish->SetForceMipLevelsToBeResident(false,false,8.f);
        if (PalmFinish) PalmFinish->SetForceMipLevelsToBeResident(false,false,8.f);
    }
}
