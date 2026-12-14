#include "SailingGroundCover.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "SailingSeabed.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr double CellCm = 600.;

bool SoilAt(const AActor& Owner, FVector2D XY, FVector& Point, FVector& Up)
{
    FName Surface;
    // First hit from above also excludes roofs, decking and paths built over the terrain.
    return SailingCoastalGround(Owner,XY,Point,Up,10000.,&Surface) && Point.Z>105. && Up.Z>.84 &&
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
        // Finish the material fade before a cell can leave the window.
        const int32 End=Profile==3 ? 1710 : Profile==2 ? 1150 : 820;
        Layer->SetCullDistances(End*2/3,End);
        if (I==Branch) Layer->SetCustomPrimitiveDataFloat(12,End);
        Layer->SetCastShadow(Profile>1 || I==Fern || I==Broadleaf);
    }
}

void USailingGroundCover::Plant(FIntPoint Cell)
{
    FPatch& Patch=Patches.Add(Cell);
    const FVector2D Origin(Cell.X*CellCm,Cell.Y*CellCm);
    FVector P,Up;
    // Cache empty ocean cells for the duration of the visit.
    bool bLand=false;
    for (double X : {.25,.75})
        for (double Y : {.25,.75})
            if (!bLand) bLand=SoilAt(*GetOwner(),Origin+FVector2D(X,Y)*CellCm,P,Up);
    if (!bLand) return;

    TArray<FTransform> Poses[LayerCount];
    const int32 Samples=Profile==3 ? 76 : Profile==2 ? 56 : 36;
    for (int32 I=0; I<Samples; ++I)
    {
        // Each sample has its own stream. Changing profile keeps all shared roots fixed.
        FRandomStream R(HashCombineFast(GetTypeHash(Cell),uint32(I)+19391u));
        const FVector2D Jitter{R.FRand(),R.FRand()};
        const FVector2D XY=Origin+Jitter*CellCm;
        if (!SoilAt(*GetOwner(),XY,P,Up)) continue;
        // Keep the authored Long Cay walking trail clear (create_coral_pass.plant_grass).
        const FVector2D LongCay=XY*.01-FVector2D(368.,178.);
        if (LongCay.X>-45. && LongCay.X<78. &&
            FMath::Abs(LongCay.Y+74.-.18*(LongCay.X+32.)-4.*FMath::Sin((LongCay.X+32.)/13.))<1.3) continue;
        const double Green=FMath::SmoothStep(110.,295.,P.Z)*FMath::SmoothStep(.84,.96,Up.Z);
        const double Patchiness=.5+.5*FMath::PerlinNoise2D(XY*.0028);
        const double Roll=R.FRand();
        ELayer Kind=Grass;
        if (Roll<.047) Kind=Pebble;
        else if (Roll<.061 && Green>.40) Kind=Branch;
        else if (R.FRand()>Green*(.12+1.42*Patchiness)) continue;
        else if (Patchiness>.53 && Roll<.115) Kind=Roll<.097 ? Fern : Broadleaf;
        const FQuat Align=FQuat::FindBetweenNormals(FVector::UpVector,Up);
        const auto Add=[&](FVector At,FVector Scale,double SinkCm)
        {
            const FQuat Rotation=Align*FQuat(FVector::UpVector,R.FRand()*UE_TWO_PI);
            Poses[Kind].Emplace(Rotation,At-Up*SinkCm,Scale);
        };
        if (Kind==Grass)
        {
            const double Size=R.FRandRange(.25f,.51f);
            const double Height=Size*(.55+1.17*Patchiness)*R.FRandRange(.76f,1.16f);
            Add(P,FVector(Size,Size,Height),2.8);
            // Short blades fill the gaps in the taller tussock on the same tangent plane.
            const FVector Offset=Align.RotateVector({R.FRandRange(-21.f,21.f),R.FRandRange(-21.f,21.f),0.});
            Add(P+Offset,FVector(Size*.67,Size*.61,Height*.59),1.9);
        }
        else if (Kind==Pebble)
        {
            const double Size=R.FRandRange(.038f,.145f);
            Add(P,FVector(Size,Size*.85,Size*.60),Size*18.);
        }
        else if (Kind==Branch) Add(P,FVector(R.FRandRange(.65f,1.4f),.37,.16),1.);
        else Add(P,FVector(R.FRandRange(.25f,.56f)),3.);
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
    const FIntPoint Block(FMath::FloorToInt(EyeCm.X/CellCm),FMath::FloorToInt(EyeCm.Y/CellCm));
    if (!Centre || *Centre!=Block)
    {
        const int32 Radius=Profile==3 ? 3 : 2;
        Centre=Block;
        Pending.Reset();
        for (auto It=Patches.CreateIterator(); It; ++It)
        {
            const FIntPoint D=It.Key()-Block;
            if (FMath::Abs(D.X)<=Radius && FMath::Abs(D.Y)<=Radius) continue;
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
    if (!Pending.IsEmpty()) Plant(Pending.Pop(EAllowShrinking::No));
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
