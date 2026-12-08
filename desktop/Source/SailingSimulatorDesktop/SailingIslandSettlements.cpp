#include "SailingMegaIsland.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "SailingMooringComponent.h"

using namespace Sailing::Meridian;
using namespace Sailing::Islands;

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
    auto* TerrainMesh=NewObject<UProceduralMeshComponent>(this);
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
        const double Z=Ground(Local);
        const FVector2D Relative=Local-Cay.Centre;
        Vertices.Add(FVector(Relative,Z)*100.);
        UV.Add(Relative*.25);
        const double Dx=Ground(Local+FVector2D(.5,0.))-Ground(Local-FVector2D(.5,0.));
        const double Dy=Ground(Local+FVector2D(0.,.5))-Ground(Local-FVector2D(0.,.5));
        const FVector N=FVector(-Dx,-Dy,1.).GetSafeNormal();
        Normals.Add(N);
        Colours.Add(FLinearColor(FMath::SmoothStep(.10,.49,1.-N.Z),FMath::SmoothStep(1.0,4.5,Z),0,1));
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
        Model(Cay.TowerMesh,FVector(Cay.Centre,Z.Y+.16),Cay.TowerSize,0.,true,0);
    }

    FRandomStream Plants(83291+Index*157);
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
        if (auto* Trees=Batch(Canopy[Kind],NAME_None,false,105000))
            Trees->AddInstance(FTransform(FRotator(0.,Plants.FRandRange(0.,360.),0.),FVector(P,Z-.15)*100.,FVector(Plants.FRandRange(.54,1.05))));
        if (I%3==0)
        {
            const FVector2D Rock=P+FVector2D(1.6,1.2);
            Model(TEXT("Coastal_Boulder"),FVector(Rock,Ground(Rock)-.3),{2.2,1.6,1.3},I*37.,false,38000);
        }
    }

    if (!Cay.HasPier()) return;
    const FVector2D Head=Cay.Pier(), Beach=Cay.Rim(-UE_HALF_PI);
    const FVector2D End=Beach+FVector2D(0.,9.);
    const double Deck=VisitorDeckM;
    const FName Timber(TEXT("Timber")), Tag(TEXT("ClimbablePierDeck"));
    Bar(Timber,FVector(Head,Deck-.13),FVector(Beach,Deck-.13),3.2,.26,true,Tag);
    Bar(Timber,FVector(Beach,Deck-.13),FVector(End,Ground(End)-.10),3.2,.26,true,Tag);
    Bar(Timber,FVector(Head-FVector2D(11.,0.),Deck-.13),FVector(Head+FVector2D(11.,0.),Deck-.13),
        2.*PierHalfWidth,.26,true,Tag);
    for (double Y : {0.,9.,18.})
        for (double X : {-1.28,1.28})
        {
            const FVector2D P=Head+FVector2D(X,Y);
            const double Bottom=Ground(P)-.5;
            Box(Timber,FVector(P,(Bottom+Deck)*.5),{.34,.34,Deck-Bottom},true);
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
        Bar(Timber,FVector(Head-FVector2D(10.,0.),Deck-.13),FVector(Head-FVector2D(54.,0.),Deck-.13),4.8,.26,true,Tag);
        for (double X : {16.,28.,40.,52.})
            for (double Y : {-1.8,1.8})
            {
                const FVector2D P=Head+FVector2D(-X,Y);
                const double Bottom=Ground(P)-.5;
                Box(Timber,FVector(P,(Bottom+Deck)*.5),{.43,.43,Deck-Bottom},true);
            }
    }
    AddPierLadder(FVector(Head+FVector2D(11.,0.),Deck),{-1.,0.});

    const TCHAR* Boats[]={TEXT("MarinaMotorboat"),TEXT("MarinaCruiser"),TEXT("Workboat"),TEXT("MarinaYacht")};
    const FVector Sizes[]={{6.01,2.35,1.79},{10.24,3.14,4.01},{5.4,1.94,1.40},{11.40,3.51,3.64}};
    const int32 Type=Index%4;
    const double Side=Index%2 ? 1. : -1.;
    const FVector2D Boat=Head+FVector2D(Side*(1.6+Sizes[Type].Y*.5+.6),10.);
    MoorBoat(Boats[Type],{Boat,Head+FVector2D(1.45*Side,6.),Head+FVector2D(1.45*Side,14.),{0.,-1.},
        Sizes[Type],-90.,Type==3 ? .78 : .39});


}
