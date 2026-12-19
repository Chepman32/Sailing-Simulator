#include "SailingMegaIsland.h"
#include "SailingBodyCollision.h"
#include "SailingMeridianAudio.h"

#include "Algo/Find.h"
#include "Components/BoxComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ProceduralMeshComponent.h"
#include "SailingHarbourFX.h"
#include "SailingMooringComponent.h"
#include "UObject/ConstructorHelpers.h"

using namespace Sailing::Meridian;

namespace
{
constexpr double TowerLookoutM=139.;
constexpr double TowerLookoutArrivalY=-8.05;

double Grade(FVector2D Local) { return SampleCoast(OriginM+Local).GroundM; }

FTransform MeshPlacement(const FBox& Bounds,const FTransform& Target)
{
    const FVector Scale=Target.GetScale3D()*100./Bounds.GetSize().ComponentMax(FVector(1.));
    const FVector Bottom(Bounds.GetCenter().X,Bounds.GetCenter().Y,Bounds.Min.Z);
    return FTransform(Target.GetRotation(),Target.GetLocation()-Target.GetRotation().RotateVector(Bottom*Scale),Scale);
}

}

ASailingMegaIsland::ASailingMegaIsland()
{
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("MeridianRoot")));
    GetRootComponent()->SetMobility(EComponentMobility::Static);
    PrimaryActorTick.bCanEverTick=false;
    Audio=CreateDefaultSubobject<USailingMeridianAudio>(TEXT("MeridianAudio"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Pane(TEXT("/Game/Coastal/Materials/M_CoastalPane"));
    ClearPane=Pane.Object;
}

UStaticMesh* ASailingMegaIsland::Asset(FName Name)
{
    if (const auto* Found=Meshes.Find(Name)) return Found->Get();
    const FString NameString=Name.ToString();
    const FString AssetPath=Name==TEXT("Cube") ? TEXT("/Engine/BasicShapes/Cube.Cube") :
        Name==TEXT("Cylinder") ? TEXT("/Engine/BasicShapes/Cylinder.Cylinder") :
        NameString.StartsWith(TEXT("Coastal_")) ? FString::Printf(TEXT("/Game/Coastal/Meshes/SM_%s"),*NameString.Mid(8)) :
        FString::Printf(TEXT("/Game/MegaIsland/%s/SM_%s"),NameString.StartsWith(TEXT("Terrain_")) ? TEXT("Terrain") : TEXT("Meshes"),*NameString);
    auto* Mesh=LoadObject<UStaticMesh>(nullptr,*AssetPath);
    Meshes.Add(Name,Mesh);
    return Mesh;
}

UMaterialInterface* ASailingMegaIsland::Finish(FName Name)
{
    if (Name.IsNone()) return nullptr;
    if (const auto* Existing=Finishes.Find(Name)) return Existing->Get();
    const bool bInterior=Name==TEXT("LitInterior");
    const FString Key=bInterior ? TEXT("LightWarm") : Name.ToString();
    auto* Material=LoadObject<UMaterialInterface>(nullptr,*FString::Printf(TEXT("/Game/MegaIsland/Materials/M_%s"),*Key));
    const bool bLamp=Key.StartsWith(TEXT("Light"));
    if (Material && (bLamp || Name==TEXT("Asphalt") || Name==TEXT("Paving") ||
                     Name==TEXT("Roadway") || Name==TEXT("Sidewalk")))
    {
        auto* Dynamic=UMaterialInstanceDynamic::Create(Material,this);
        if (bInterior) Dynamic->SetScalarParameterValue(TEXT("Intensity"),3.8f);
        else (bLamp ? LightSurfaces : WetSurfaces).Add(Dynamic);
        Material=Dynamic;
    }
    Finishes.Add(Name,Material);
    return Material;
}

UHierarchicalInstancedStaticMeshComponent* ASailingMegaIsland::Batch(FName Name, FName Material, bool bSolid, int32 DrawDistance,
    bool bExplorerObstacle,FName Tag)
{
    // Include the limit in the batch key so ordinary islands retain their own draw range.
    if (IslandDrawLimitCm && (!DrawDistance || DrawDistance>IslandDrawLimitCm))
        DrawDistance=IslandDrawLimitCm;
    const FName Key(*FString::Printf(TEXT("%s_%s_%d_%d_%s"),*Name.ToString(),*Material.ToString(),
        bSolid ? 2 : int32(bExplorerObstacle),DrawDistance,*Tag.ToString()));
    if (const auto* Existing=Batches.Find(Key)) return Existing->Get();
    UStaticMesh* Mesh=Asset(Name);
    if (!Mesh) return nullptr;
    auto* Instances=NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
    Instances->SetupAttachment(GetRootComponent());
    Instances->SetMobility(EComponentMobility::Static);
    Instances->bAutoRebuildTreeOnInstanceChanges=false;
    Instances->SetStaticMesh(Mesh);
    if (!Tag.IsNone()) Instances->ComponentTags.Add(Tag);
    const FString AssetName=Name.ToString();
    if (AssetName.StartsWith(TEXT("Sky_")) || AssetName.StartsWith(TEXT("Bay_")) ||
        Name==TEXT("Apartment") || Name==TEXT("TownHall") || Name==TEXT("Warehouse") ||
        Material==TEXT("Window") || Material.ToString().StartsWith(TEXT("sky_"))) SkylineShells.Add(Instances);
    if (auto* Surface=Finish(Material))
    {
        Instances->SetMaterial(0,Surface);
        // The shared cube supplies geometry only. Simple pile and deck contacts
        // must use the finish of this batch, as complex foot traces already do.
        if (bSolid)
            if (auto* Physical=Surface->GetPhysicalMaterial(); Physical && Physical->SurfaceType!=SurfaceType_Default)
                Instances->SetPhysMaterialOverride(Physical);
    }
    if (Name==TEXT("StreetLamp"))
        if (const int32 Lens=Mesh->GetMaterialIndex(TEXT("streetlamp_1")); Lens!=INDEX_NONE)
            Instances->SetMaterial(Lens,Finish(TEXT("LightWarm")));
    if (bExplorerObstacle && !bSolid) Sailing::SetExplorerObstacle(*Instances);
    else Instances->SetCollisionProfileName(bSolid ? TEXT("BlockAll") : TEXT("NoCollision"));
    Instances->SetCanEverAffectNavigation(false);
    if (Material.ToString().StartsWith(TEXT("Light"))) Instances->SetCastShadow(false);
    if (DrawDistance>0)
    {
        Instances->SetCullDistances(DrawDistance*8/10,DrawDistance);
    }
    Instances->RegisterComponent();
    Batches.Add(Key,Instances);
    return Instances;
}

void ASailingMegaIsland::Box(FName Material, FVector Center, FVector Size, bool bSolid, double Yaw, int32 DrawDistance)
{
    if (auto* B=Batch(TEXT("Cube"),Material,bSolid,DrawDistance))
        B->AddInstance(FTransform(FRotator(0,Yaw,0),Center*100.,Size));
}

void ASailingMegaIsland::Bar(FName Material, FVector A, FVector B, double Width, double Height, bool bSolid,FName Tag)
{
    if (auto* Mesh=Batch(TEXT("Cube"),Material,bSolid,0,false,Tag))
        Mesh->AddInstance(FTransform((B-A).Rotation(),(A+B)*50.,{FVector::Dist(A,B),Width,Height}));
    if (!bSolid || Tag!=TEXT("ClimbablePierDeck")) return;
    // A trough can put both pontoons below the slab. Give hulls a
    // continuous side contact without closing the passage for swimmers.
    auto* Fender=NewObject<UBoxComponent>(this);
    Fender->ComponentTags.Add(TEXT("PierFender"));
    Fender->SetupAttachment(GetRootComponent());
    Fender->SetMobility(EComponentMobility::Static);
    Fender->SetRelativeLocationAndRotation((A+B)*50.-FVector(0,0,100.),(B-A).Rotation());
    Fender->InitBoxExtent(FVector(FVector::Dist(A,B)*50.,Width*50.,250.));
    Fender->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Fender->SetCollisionObjectType(ECC_WorldStatic);
    Fender->SetCollisionResponseToAllChannels(ECR_Ignore);
    Fender->SetCollisionResponseToChannel(ECC_PhysicsBody,ECR_Block);
    Fender->SetGenerateOverlapEvents(false);
    Fender->SetCanEverAffectNavigation(false);
    Fender->RegisterComponent();
}

void ASailingMegaIsland::Model(FName Name, FVector Position, FVector Size, double Yaw, bool bSolid, int32 DrawDistance)
{
    const FTransform Target(FRotator(0,Yaw,0),Position*100.,Size);
    if (!bSolid && DrawDistance>0 && DrawDistance<=60000 && !Name.ToString().StartsWith(TEXT("Coastal_")))
    {
        const FIntPoint Cell(FMath::FloorToInt(Position.X/160.),FMath::FloorToInt(Position.Y/160.));
        auto* Group=DistrictProps.FindByPredicate([&](const FDistrictProps& G)
            { return G.Model==Name && G.Cell==Cell && G.DrawDistance==DrawDistance; });
        if (!Group)
        {
            Group=&DistrictProps.AddDefaulted_GetRef();
            Group->Model=Name;
            Group->Cell=Cell;
            Group->DrawDistance=DrawDistance;
        }
        Group->Bounds+=FVector2D(Position);
        Group->Placements.Add(Target);
        if (auto* Props=Group->Instances.Get())
        {
            Props->AddInstance(MeshPlacement(Props->GetStaticMesh()->GetBoundingBox(),Target));
            Props->BuildTreeIfOutdated(true,false);
        }
        return;
    }
    if (auto* B=Batch(Name,NAME_None,bSolid,DrawDistance,true))
        B->AddInstance(MeshPlacement(B->GetStaticMesh()->GetBoundingBox(),Target));
}

void ASailingMegaIsland::StreamDistricts()
{
    if (CityTime<NextStreamingUpdate) return;
    NextStreamingUpdate=CityTime+.15;
    int32 InFlight=0;
    FDistrictProps* ToLoad=nullptr;
    FDistrictProps* ToShow=nullptr;
    double NearestLoad=MAX_dbl, NearestShow=MAX_dbl;
    for (auto& Group : DistrictProps)
    {
        const double D=Group.Bounds.ComputeSquaredDistanceToPoint(LastWorldFocus);
        const double Radius=Group.DrawDistance*.01+25.;
        if (D<FMath::Square(Radius*1.3)) Group.LastVisible=CityTime;
        else if (Group.Load && CityTime-Group.LastVisible>=20.)
        {
            if (auto* Component=Group.Instances.Get()) Component->DestroyComponent();
            Group.Instances.Reset();
            Group.Load.Reset();
        }
        if (Group.Load && !Group.Load->HasLoadCompleted()) { ++InFlight; continue; }
        if (Group.bMissing || Group.Instances.IsValid() || D>FMath::Square(Radius)) continue;
        if (Group.Load)
        {
            if (D<NearestShow) { ToShow=&Group; NearestShow=D; }
        }
        else if (D<NearestLoad) { ToLoad=&Group; NearestLoad=D; }
    }
    if (ToLoad && InFlight<2)
    {
        const FString Name=ToLoad->Model.ToString();
        const FSoftObjectPath Package(FString::Printf(TEXT("/Game/MegaIsland/Meshes/SM_%s.SM_%s"),*Name,*Name));
        ToLoad->Load=UAssetManager::GetStreamableManager().RequestAsyncLoad(Package);
        ToLoad->bMissing=!ToLoad->Load;
        NextStreamingUpdate=CityTime;
    }
    if (!ToShow) return;
    NextStreamingUpdate=CityTime;
    UStaticMesh* Mesh=ToShow->Load->GetLoadedAsset<UStaticMesh>();
    if (!Mesh)
    {
        UE_LOG(LogTemp,Error,TEXT("Meridian district asset could not be loaded: %s"),*ToShow->Model.ToString());
        ToShow->bMissing=true;
        return;
    }
    auto* Props=NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
    Props->SetupAttachment(GetRootComponent());
    Props->SetMobility(EComponentMobility::Static);
    Props->bAutoRebuildTreeOnInstanceChanges=false;
    Props->SetStaticMesh(Mesh);
    if (ToShow->Model==TEXT("StreetLamp"))
        if (const int32 Lens=Mesh->GetMaterialIndex(TEXT("streetlamp_1")); Lens!=INDEX_NONE)
            Props->SetMaterial(Lens,Finish(TEXT("LightWarm")));
    Sailing::SetExplorerObstacle(*Props);
    Props->SetCanEverAffectNavigation(false);
    Props->SetCastShadow(true);
    Props->SetCullDistances(ToShow->DrawDistance*8/10,ToShow->DrawDistance);
    const FBox Bounds=Mesh->GetBoundingBox();
    for (const auto& Target : ToShow->Placements) Props->AddInstance(MeshPlacement(Bounds,Target));
    Props->RegisterComponent();
    Props->BuildTreeIfOutdated(false,true);
    ToShow->Instances=Props;
}

bool ASailingMegaIsland::ArrivalSceneryReady() const
{
    return CityTime>0. && PendingDistricts(LastWorldFocus,25.)==0;
}

int32 ASailingMegaIsland::PendingDistricts(FVector2D CameraM,double LookAheadM) const
{
    int32 Pending=0;
    for (const auto& Group : DistrictProps)
    {
        if (Group.bMissing || Group.Bounds.ComputeSquaredDistanceToPoint(CameraM)>
            FMath::Square(Group.DrawDistance*.01+LookAheadM)) continue;
        const auto* Props=Group.Instances.Get();
        if (!Props || !Props->IsRegistered() || !Props->IsTreeFullyBuilt()) ++Pending;
    }
    return Pending;
}

UStaticMeshComponent* ASailingMegaIsland::MovingMesh(FName Name, FName Material, bool bSolid)
{
    UStaticMesh* Base=Asset(Name);
    if (!Base) return nullptr;
    auto* Mesh=NewObject<UStaticMeshComponent>(this);
    Mesh->SetupAttachment(GetRootComponent());
    Mesh->SetMobility(EComponentMobility::Movable);
    Mesh->SetStaticMesh(Base);
    if (auto* Surface=Finish(Material)) Mesh->SetMaterial(0,Surface);
    Mesh->SetCollisionProfileName(bSolid ? TEXT("BlockAllDynamic") : TEXT("NoCollision"));
    Mesh->SetCanEverAffectNavigation(false);
    Mesh->RegisterComponent();
    return Mesh;
}

void ASailingMegaIsland::Sign(const FString& Label, FVector Position, float Size, double Yaw)
{
    auto* Text=NewObject<UTextRenderComponent>(this);
    Text->SetupAttachment(GetRootComponent());
    Text->SetMobility(EComponentMobility::Static);
    Text->SetText(FText::FromString(Label));
    Text->SetHorizontalAlignment(EHTA_Center);
    Text->SetWorldSize(Size*100.);
    Text->SetTextRenderColor(FColor(249,225,178));
    Text->SetRelativeLocationAndRotation(Position*100.,FRotator(0,Yaw,0));
    Text->SetCullDistance(14000.);
    Text->RegisterComponent();
}

void ASailingMegaIsland::Build()
{
    const auto Cays=Sailing::Islands::Cays();
    for (int32 I=0; I<Cays.Num(); ++I) BuildIsland(Cays[I],I);
    // Decorative sediment only. The existing rocks and pier still own
    // gameplay collision, while two shared batches cover all surveyed cays.
    TInlineComponentArray<UProceduralMeshComponent*> ShoreTerrain(this);
    auto* Shingle=Batch(TEXT("Coastal_Boulder"),NAME_None,false,5100,false,TEXT("CoastalShingle"));
    auto* Cobbles=Batch(TEXT("Coastal_CoastRocks"),NAME_None,false,8100,false,TEXT("CoastalCobbles"));
    auto* Shelves=Batch(TEXT("Coastal_CoastRocks"),NAME_None,false,10700,false,TEXT("ExposedRockShelves"));
    auto* TideGrit=Batch(TEXT("Coastal_Boulder"),NAME_None,false,1900,false,TEXT("TideGrit"));
    for (auto* Fine : {Shingle,TideGrit})
        if (Fine)
        {
            Fine->SetAffectDistanceFieldLighting(false);
            Fine->SetVisibleInRayTracing(false);
        }
    for (int32 I=0; Shingle && I<Cays.Num(); ++I)
    {
        const auto& Cay=Cays[I];
        const auto* Found=ShoreTerrain.FindByPredicate([&](const UProceduralMeshComponent* Mesh)
        {
            return Mesh->ComponentHasTag(TEXT("IslandTerrain")) &&
                FVector2D(Mesh->GetRelativeLocation()).Equals(Cay.Centre*100.,1.);
        });
        if (!Found) continue;
        const FVector2D Beach=Cay.Rim(-UE_HALF_PI);
        FCollisionQueryParams Query;
        Query.bTraceComplex=true;
        const auto Place=[&](FVector2D Spot, double Span, bool bCobble, FRandomStream& Rock,
                              const FVector2D* BedrockAxis=nullptr,UHierarchicalInstancedStaticMeshComponent* OverrideBatch=nullptr)
        {
            const FVector Probe=GetActorLocation()+FVector(Spot,0.)*100.;
            FHitResult Hit;
            if (!(*Found)->LineTraceComponent(Hit,Probe+FVector(0,0,410),Probe-FVector(0,0,110),Query) ||
                Hit.ImpactNormal.Z<.74) return;
            const FVector Contact=(Hit.ImpactPoint-GetActorLocation())*.01;
            if (Contact.Z < (BedrockAxis ? -.35 : -.42) || Contact.Z > (BedrockAxis ? .42 : 1.65)) return;
            const double Height=BedrockAxis ? Span*Rock.FRandRange(.13,.21)
                : Span*Rock.FRandRange(bCobble ? .35 : .23,bCobble ? .57 : .49);
            const FVector Size(Span,Span*(BedrockAxis ? Rock.FRandRange(.31,.59) : Rock.FRandRange(.59,1.24)),Height);
            const double Heading=BedrockAxis ? FMath::Atan2(BedrockAxis->Y,BedrockAxis->X)+Rock.FRandRange(-.21,.21)
                : Rock.FRandRange(0.,UE_TWO_PI);
            FVector SeatNormal=Hit.ImpactNormal;
            double SeatDepth=BedrockAxis ? .74 : .57;
            if (BedrockAxis)
            {
                // A long coastal shelf must be seated at both ends, not just
                // balanced on its centre hit above an unseen terrain step.
                const FVector Run(FMath::Cos(Heading),FMath::Sin(Heading),0.);
                FHitResult Ends[2];
                for (int32 End=0;End<2;++End)
                {
                    const FVector P=Hit.ImpactPoint+Run*(Span*38.*(End ? 1. : -1.));
                    if (!(*Found)->LineTraceComponent(Ends[End],P+FVector(0,0,85),P-FVector(0,0,85),Query) ||
                        FVector::DotProduct(Ends[End].ImpactNormal,Hit.ImpactNormal)<.83) return;
                }
                const double MidZ=.5*(Ends[0].ImpactPoint.Z+Ends[1].ImpactPoint.Z);
                if (FMath::Abs(MidZ-Hit.ImpactPoint.Z)>Height*55.) return;
                SeatNormal=(Hit.ImpactNormal*2.+Ends[0].ImpactNormal+Ends[1].ImpactNormal).GetSafeNormal();
                SeatDepth+=FMath::Clamp((Hit.ImpactPoint.Z-MidZ)/(Height*100.),0.,.25);
            }
            const FQuat Ground=FQuat::FindBetweenNormals(FVector::UpVector,SeatNormal);
            const FQuat Turn(FVector::UpVector,Heading);
            const FTransform Pose(Ground*Turn,(Contact-SeatNormal*Height*SeatDepth)*100.,Size);
            auto* Instances=OverrideBatch ? OverrideBatch
                : BedrockAxis && Shelves ? Shelves : bCobble && Cobbles ? Cobbles : Shingle;
            Instances->AddInstance(MeshPlacement(Instances->GetStaticMesh()->GetBoundingBox(),Pose));
        };
        // Banded but interrupted pebble fields: a few promontories carry
        // cobbles while the open arcs between them retain unbroken sand.
        const int32 Sectors=Cay.Radii.GetMin()>50. ? 19 : 14;
        for (int32 Sector=0; Sector<Sectors; ++Sector)
        {
            FRandomStream Field(HashCombineFast(uint32(I)+71023u,uint32(Sector)+203u));
            const double Angle=(Sector+Field.FRandRange(.14,.86))*UE_TWO_PI/Sectors;
            const double Exposure=.56+.25*FMath::Cos(3.*Angle+Cay.Phase)
                +.16*FMath::Sin(5.*Angle-Cay.Phase);
            if (Field.FRand()>Exposure) continue;
            const FVector2D Axis(FMath::Cos(Angle),FMath::Sin(Angle));
            const FVector2D Tangent(-Axis.Y,Axis.X);
            const FVector2D Rim=Cay.Rim(Angle,Field.FRandRange(-4.3,.8));
            const double Spread=Field.FRandRange(3.2,6.8);
            // The higher-energy headlands expose slabs in coherent bands.
            // Confine the large silhouettes to the intertidal zone rather
            // than adding invisible obstacles to the dry walking route.
            if (Exposure>.71 && Shelves)
            {
                FRandomStream Bedrock(HashCombineFast(uint32(I)+83017u,uint32(Sector)+917u));
                constexpr double RimStep=.008;
                const double ShelfInset=Bedrock.FRandRange(-1.25,1.10);
                const FVector2D RimDerivative=(Cay.Rim(Angle+RimStep,ShelfInset)
                    -Cay.Rim(Angle-RimStep,ShelfInset))/(2.*RimStep);
                const double MetresPerRadian=FMath::Max(1.,RimDerivative.Size());
                const int32 Rows=Bedrock.RandRange(2,4);
                for (int32 J=0;J<Rows;++J)
                {
                    const double Along=(J-.5*(Rows-1))*1.65+Bedrock.FRandRange(-.30,.30);
                    const double A=Angle+Along/MetresPerRadian;
                    const double Inset=ShelfInset+Bedrock.FRandRange(-.55,.70);
                    const FVector2D Spot=Cay.Rim(A,Inset);
                    // Follow the irregular rim itself, not the tangent to an
                    // imaginary circular island, including when a band turns.
                    const FVector2D LocalTangent=(Cay.Rim(A+RimStep,Inset)
                        -Cay.Rim(A-RimStep,Inset)).GetSafeNormal();
                    if (LocalTangent.IsNearlyZero()) continue;
                    if (Cay.HasPier() && FMath::Abs(Spot.X-Beach.X)<8. && FMath::Abs(Spot.Y-Beach.Y)<24.) continue;
                    Place(Spot,Bedrock.FRandRange(1.10,2.38),true,Bedrock,&LocalTangent);
                }
            }
            for (int32 J=0; J<12; ++J)
            {
                const FVector2D Spot=Rim+Tangent*Field.FRandRange(-Spread,Spread)
                    +Axis*Field.FRandRange(-1.6,1.5);
                if (Cay.HasPier() && FMath::Abs(Spot.X-Beach.X)<5.9 &&
                    FMath::Abs(Spot.Y-Beach.Y)<22.) continue;
                const bool bCobble=J<3 && Exposure>.48;
                const double Span=bCobble ? Field.FRandRange(.43,.88)
                    : .065+.315*FMath::Pow(Field.FRand(),2.15);
                Place(Spot,Span,bCobble,Field);
            }
        }
        // Interrupted upper tide deposits, roughly parallel to the actual
        // shoreline. Leave clear arcs of sand between the sorted deposits.
        // This is embedded aggregate, not a row of unreachable collectible props.
        const int32 TidePatches=TideGrit ? (Cay.Radii.GetMin()>50. ? 13 : 9) : 0;
        for (int32 Patch=0;Patch<TidePatches;++Patch)
        {
            FRandomStream Tide(HashCombineFast(uint32(I)+47731u,uint32(Patch)+163u));
            const double Angle=(Patch+Tide.FRandRange(.20,.80))*UE_TWO_PI/TidePatches;
            const double Retention=.51+.26*FMath::Cos(2.*Angle+Cay.Phase)
                -.17*FMath::Cos(5.*Angle-Cay.Phase);
            if (Tide.FRand()>Retention) continue;
            const double Span=Tide.FRandRange(2.1,5.9);
            const double Recess=Tide.FRandRange(-4.9,-1.7);
            const double AngularSpan=Span/Cay.Radii.GetMin();
            const int32 Grains=Tide.RandRange(7,12);
            for (int32 J=0;J<Grains;++J)
            {
                const double U=Tide.FRandRange(-1.,1.);
                // The old swash line has irregular shoulders rather than a
                // fixed distance to the water across each island.
                const double Shore=Recess+.45*FMath::Sin(U*3.1+Angle*2.7)+Tide.FRandRange(-.32,.32);
                const FVector2D Spot=Cay.Rim(Angle+U*AngularSpan,Shore);
                if (Cay.HasPier() && FMath::Abs(Spot.X-Beach.X)<8. && FMath::Abs(Spot.Y-Beach.Y)<24.) continue;
                const double Grain=.035+.155*FMath::Pow(Tide.FRand(),2.1)*(1.-.44*FMath::Abs(U));
                Place(Spot,Grain,false,Tide,nullptr,TideGrit);
            }
        }
        // Sparse shingle at the two flanks of the finished landing. Leave
        // the central ramp clear at full player width.
        if (Cay.HasPier())
            for (int32 Side : {-1,1})
                for (int32 Patch=0; Patch<5; ++Patch)
                {
                    FRandomStream Gravel(73123+I*439+Side*97+Patch*13);
                    const FVector2D Centre=Beach+FVector2D(Side*(4.4+Patch*2.7),Gravel.FRandRange(-1.6,4.4));
                    for (int32 J=0; J<11; ++J)
                    {
                        const double Angle=Gravel.FRandRange(0.,UE_TWO_PI);
                        const double Radius=FMath::Sqrt(Gravel.FRand())*Gravel.FRandRange(.9,2.1);
                        const FVector2D Spot=Centre+FVector2D(FMath::Cos(Angle),FMath::Sin(Angle)*.68)*Radius;
                        Place(Spot,.048+.32*FMath::Pow(Gravel.FRand(),2.6),false,Gravel);
                    }
                }
    }
    UE_LOG(LogTemp,Verbose,TEXT("Coastal sediment: %d shingle, %d cobble instances"),
        Shingle ? Shingle->GetInstanceCount() : 0,Cobbles ? Cobbles->GetInstanceCount() : 0);
    BuildIslandBoatLines();
    SpaceOriginalPalms();
    PopulateOriginalIslands();
    BuildLife();
    for (const auto& Entry : Batches) Entry.Value->BuildTreeIfOutdated(false,true);
}

bool ASailingMegaIsland::UnderRoof(FVector WorldCm) const
{
    const FVector P=(WorldCm-GetActorLocation())*.01;
    return InteriorVolumes.ContainsByPredicate([&](const FBox& RoomBounds){ return RoomBounds.IsInside(P); });
}

FBox ASailingMegaIsland::NearestRainShelter(FVector WorldCm) const
{
    const FVector Local=(WorldCm-GetActorLocation())*.01;
    double Nearest=44.*44.;
    const FBox* Closest=nullptr;
    for (const FBox& Bounds : InteriorVolumes)
    {
        const double Distance=Bounds.ComputeSquaredDistanceToPoint(Local);
        if (Distance<Nearest) { Closest=&Bounds; Nearest=Distance; }
    }
    return Closest ? FBox(At(Closest->Min),At(Closest->Max)) : FBox(ForceInit);
}

void ASailingMegaIsland::BuildWorksites()
{
    auto Cylinder=[&](FName Surface,FVector Center,double Diameter,double Height,bool bSolid=false) {
        if (auto* Mesh=Batch(TEXT("Cylinder"),Surface,bSolid,0))
            Mesh->AddInstance(FTransform(FQuat::Identity,Center*100.,FVector(Diameter,Diameter,Height)));
    };
    for (int32 I=0; I<UE_ARRAY_COUNT(Chimneys); ++I)
    {
        const FVector Foot(Chimneys[I],Grade(Chimneys[I]));
        const double Tip=I==0 ? 20.9 : 18.9;
        Cylinder(TEXT("Brick"),Foot+FVector(0,0,7.0),2.2,14.,true);
        Cylinder(TEXT("Rail"),Foot+FVector(0,0,(Tip+13.)*.5),1.32,Tip-13.);
        for (double Band=13.4; Band<Tip-.1; Band+=1.65)
            Cylinder(TEXT("Concrete"),Foot+FVector(0,0,Band),1.42,.12);
        Cylinder(TEXT("Rail"),Foot+FVector(0,0,Tip-.04),1.52,.10);
    }
    for (const FVector2D P : Braziers)
    {
        const FVector Base(P,Grade(P));
        Cylinder(TEXT("Rail"),Base+FVector(0,0,.09),.83,.18,true);
        Cylinder(TEXT("Rail"),Base+FVector(0,0,.36),.31,.50);
        Cylinder(TEXT("Brick"),Base+FVector(0,0,.64),.85,.17);
        Cylinder(TEXT("Rail"),Base+FVector(0,0,.78),1.11,.19);
        Cylinder(TEXT("BrazierCoals"),Base+FVector(0,0,.88),.90,.06);
        if (auto* Logs=Batch(TEXT("Cylinder"),TEXT("BrazierCoals"),false,18000))
            for (int32 J=0; J<4; ++J)
            {
                const FVector Center=Base+FVector(.085*J-.14,.065*(J%2),.934+.020*J);
                const FVector Axis=FRotator(8.-J*4.,22.+J*57.,0).Vector();
                Logs->AddInstance(FTransform(FQuat::FindBetweenNormals(FVector::UpVector,Axis),Center*100.,FVector(.14,.14,.68)));
            }
    }
    const FVector Bench(WeldingBench,Grade(WeldingBench));
    for (double X : {-1.03,1.03})
        for (double Y : {-.44,.44})
            Box(TEXT("Rail"),Bench+FVector(X,Y,.52),{.12,.12,1.04},true);
    Box(TEXT("Rail"),Bench+FVector(0,0,1.07),{2.4,1.10,.12},true);
    Box(TEXT("Blue"),Bench+FVector(.13,.075,1.17),{1.05,.36,.08});
    Box(TEXT("Rail"),Bench+FVector(.13,.21,1.27),{1.05,.06,.18});
    // A three-link welding arm carries the live torch over the clamped seam.
    Cylinder(TEXT("Rail"),Bench+FVector(.82,.28,1.21),.37,.21);
    const FVector Shoulder=Bench+FVector(.82,.28,1.35), Elbow=Bench+FVector(.83,.24,1.98);
    const FVector Wrist=Bench+FVector(.03,.08,1.60);
    Bar(TEXT("Yellow"),Shoulder,Elbow,.16,.18);
    Bar(TEXT("Yellow"),Elbow,Wrist,.13,.14);
    Bar(TEXT("Rail"),Wrist,Bench+FVector(0,0,1.24),.057,.057);
    Cylinder(TEXT("Rail"),Elbow,.22,.16);
}

void ASailingMegaIsland::Terrain()
{
    for (const TCHAR* Name : TerrainTiles)
    {
        UStaticMesh* Tile=Asset(Name);
        if (!Tile) continue;
        auto* Component=NewObject<UStaticMeshComponent>(this);
        Component->SetupAttachment(GetRootComponent());
        Component->SetStaticMesh(Tile);
        Component->ComponentTags.Add(TEXT("MeridianEarth"));
        Component->SetMobility(EComponentMobility::Static);
        Component->SetCollisionProfileName(TEXT("BlockAll"));
        Component->SetCanEverAffectNavigation(false);
        Component->RegisterComponent();
    }
}

void ASailingMegaIsland::ExtendWaterfront(int32 Stage)
{
    if (Stage<=BuiltProjectStage) return;
    const FVector2D Site=Sailing::Islands::FirstStop(EMeridianService::Market).Rim(-.8,-18.);
    const double Z=Grade(Site)+.20;
    const FVector Base(Site,Z);
    if (BuiltProjectStage<1)
    {
        Box(TEXT("Concrete"),Base-FVector(0,0,.27),{20.,13.,.54},true);
        const FVector2D Entry=Site+FVector2D(0.,15.);
        const FVector Head(Site+FVector2D(0.,6.5),Z), Kerb(Entry,Grade(Entry)+.05);
        Bar(TEXT("Paving"),Kerb,Head,3.0,.14,true);
        for (double Side : {-1.,1.})
        {
            Model(TEXT("Bench"),Base+FVector(Side*7.4,3.8,.03),{2.0,.66,.91},180.,false,18000);
            Box(TEXT("Timber"),Base+FVector(Side*7.4,3.8,.22),{1.97,.62,.44},true);
            Model(TEXT("Bollard"),Base+FVector(Side*2.,5.9,.02),{.37,.37,.87},0.,false,18000);
        }
        // Tide gauge and sampling winch at the seaward edge of the research terrace.
        Box(TEXT("Rail"),Base+FVector(-8.,-4.4,1.7),{.16,.16,3.4},true);
        for (int32 Mark=0; Mark<12; ++Mark)
            Box(Mark%2==0 ? TEXT("White") : TEXT("Yellow"),Base+FVector(-8.,-4.30,.50+Mark*.21),{.21,.05,.11});
        Model(TEXT("Desk"),Base+FVector(6.5,-4.,.04),{2.9,1.12,1.05},180.,false,18000);
    }
    if (Stage>=2 && BuiltProjectStage<2)
    {
        for (double X : {-8.3,0.,8.3})
            for (double Y : {-5.4,4.7})
                Box(TEXT("White"),Base+FVector(X,Y,2.2),{.36,.36,4.4},true);
        Box(TEXT("Timber"),Base+FVector(0,-.3,4.44),{18.6,11.4,.32},true);
        Box(TEXT("Blue"),Base+FVector(0,-.3,4.65),{19.,11.8,.16},true);
        for (double X : {-5.,5.})
            MountCeilingLamp(Base+FVector(X,0.,4.28),1050.);
        InteriorVolumes.Emplace(Base+FVector(-9.1,-5.9,-.1),Base+FVector(9.1,5.2,4.27));
        Model(TEXT("Shelves"),Base+FVector(7.9,-2.35,.02),{.83,3.55,2.19},90.,false,17000);
        Box(TEXT("Marble"),Base+FVector(-6.4,-3.75,.53),{2.4,1.54,1.06},true);
        Model(TEXT("Coastal_Boulder"),Base+FVector(-6.4,-3.75,1.06),{.94,.74,.56},24.,false,16000);
    }
    if (Stage>=3 && BuiltProjectStage<3)
    {
        // The new marine gallery's centrepiece is a suspended cetacean skeleton.
        const FVector Exhibit=Base+FVector(0.,.2,2.75);
        Box(TEXT("Marble"),Base+FVector(0.,.2,.15),{12.5,3.8,.3},true);
        for (int32 I=0; I<22; ++I)
        {
            const double T=I/21., X=(T-.5)*10.6, H=.20*FMath::Sin(T*PI);
            Box(TEXT("Stucco"),Exhibit+FVector(X,0,H),{.43,.36-.15*T,.30-.11*T});
            if (I<2 || I>13 || I%2!=0) continue;
            const double Span=.74+.67*FMath::Sin((T+.04)*PI*1.55);
            for (double Side : {-1.,1.})
            {
                const FVector Root=Exhibit+FVector(X,0,H);
                const FVector Bend=Root+FVector(.20,Side*Span,-.46);
                const FVector Tip=Root+FVector(.34,Side*Span*.61,-1.33);
                Bar(TEXT("Stucco"),Root,Bend,.10,.13);
                Bar(TEXT("Stucco"),Bend,Tip,.085,.105);
            }
        }
        for (double Side : {-1.,1.})
            Bar(TEXT("Stucco"),Exhibit+FVector(-4.8,Side*.60,-.21),Exhibit+FVector(-6.44,Side*.13,-.39),.23,.19);
        for (double X : {-3.5,3.5})
            Bar(TEXT("Rail"),Exhibit+FVector(X,0,.23),Base+FVector(X,.2,4.28),.033,.033);
    }
    BuiltProjectStage=Stage;
    for (const auto& Entry : Batches) Entry.Value->BuildTreeIfOutdated(false,true);
}

void ASailingMegaIsland::Waterfront()
{
    const FVector Pier(FVector2D(450.4,-202.)-OriginM,2.63);
    Bar(TEXT("Timber"),Pier-FVector(12.3,0,0),Pier+FVector(12.3,0,0),4.2,.30,true,TEXT("ClimbablePierDeck"));
    for (double X : {-11.,-3.,6.})
        for (double Side : {-1.,1.})
            Box(TEXT("Timber"),Pier+FVector(X,Side*1.77,-3.4),{.47,.47,6.6},true);
    AddPierLadder(Pier+FVector(-12.3,0.,.15),{1,0});
    Box(TEXT("Concrete"),{-258,QuayV+3.,-2.1},{248,6.,8.9},true);
    Box(TEXT("Concrete"),{-258,QuayV+12.,1.97},{248,12.,.76},true);
    Box(TEXT("Concrete"),{0,-386,-3.1},{205,12,12.6},true);
    Box(TEXT("Asphalt"),{0,-353,2.92},{205,58,.16},true);
    for (const auto& Part : Breakwaters)
    {
        Bar(TEXT("Concrete"),FVector(Part.Start,-1.15),FVector(Part.End,-1.15),Part.Width,7.25,true);
        Bar(TEXT("Concrete"),FVector(Part.Start,2.55),FVector(Part.End,2.55),Part.Width*.60,.48,true);
        const FVector2D Axis=(Part.End-Part.Start).GetSafeNormal();
        const FVector2D Cross(-Axis.Y,Axis.X);
        const double Length=FVector2D::Distance(Part.Start,Part.End);
        const int32 Sections=FMath::CeilToInt(Length/7.4);
        const double YawDeg=FVector(Axis,0.).Rotation().Yaw;
        for (int32 Section=0; Section<Sections; ++Section)
        {
            const FVector2D P=FMath::Lerp(Part.Start,Part.End,(Section+.5)/Sections);
            const double Bed=FMath::Min3(Grade(P),Grade(P+Cross*3.7),Grade(P-Cross*3.7));
            const double Fill=-4.64-Bed;
            if (Fill<.17) continue;
            Box(TEXT("Concrete"),FVector(P,Bed+.5*Fill-.4),{Length/Sections+.05,7.38,Fill+.8},true,YawDeg);
            for (double Side : {-1.,1.})
            {
                const FVector2D Stone=P+Cross*(Side*(3.5+.35*FMath::Sin(Section*2.4)));
                Model(TEXT("Coastal_Boulder"),FVector(Stone,Bed-.35),
                    {6.1,5.2,FMath::Min(Fill+.85,5.6)},YawDeg+Section*29.+Side*21.,false,58000);
            }
        }
        const double Yaw=(Part.End-Part.Start).GetSafeNormal().X;
        for (int32 I=1; I<17; ++I)
        {
            const FVector2D Point=FMath::Lerp(Part.Start,Part.End,double(I)/17.);
            const FVector2D Side(-Axis.Y,Axis.X);
            for (double S : {-1.,1.})
                Model(TEXT("Coastal_Boulder"),FVector(Point+Side*S*2.7,-2.5),{4.3,4.2,4.1},I*27+Yaw*90,false,56000);
        }
    }
    const FVector Lighthouse(-310,-509,2.7);
    Model(TEXT("Lighthouse"),Lighthouse,{10.5,10.5,23.8},-12,false,0);
    Box(TEXT("LightWarm"),Lighthouse+FVector(0,0,21.4),{1.4,1.4,1.1});
    for (const auto& Part : Breakwaters)
    {
        const FVector Gate(Part.End.X < -258 ? Part.End : Part.Start,3.0);
        Box(TEXT("Rail"),Gate+FVector(0,0,.88),{.27,.27,2.25});
        Box(Gate.X<-258 ? TEXT("LightRed") : TEXT("LightGreen"),Gate+FVector(0,0,2.1),{.64,.64,.44});
    }
    for (int32 I=0; I<5; ++I)
    {
        Model(TEXT("Coastal_OceanBuoy"),FVector(ChannelBuoy(I,-1.),-.75),{1.7,1.7,4.6},0,false,74000);
        Model(TEXT("Coastal_GreenBuoy"),FVector(ChannelBuoy(I,1.),-.75),{1.7,1.7,4.6},0,false,74000);
        for (double Side : {-1.,1.})
            Sailing::AddBuoyCollision(*GetRootComponent(),FVector(ChannelBuoy(I,Side),0.)*100.,85.);
    }
    for (int32 I=0; I<UE_ARRAY_COUNT(BerthU); ++I)
    {
        const double U=BerthU[I];
        auto* Float=MovingMesh(TEXT("Cube"),TEXT("Timber"),true);
        auto* Ramp=MovingMesh(TEXT("Cube"),TEXT("Timber"),true);
        Pontoons.Add(Float);
        PontoonRamps.Add(Ramp);
        if (Float)
        {
            Float->ComponentTags.Add(TEXT("ClimbablePierDeck"));
            Float->SetRelativeLocation(FVector(U,QuayV-FloatSetbackM,PontoonDeckM-.20)*100.);
            Float->SetRelativeScale3D({19,PontoonWidthM,.40});
        }
        for (double Along : {QuayLadderLeftM,QuayLadderRightM})
            AddPierLadder({U+Along,QuayV,QuayZ},{0,1});
        for (double End : {-9.,9.})
        {
            Box(TEXT("Rail"),{U+End,QuayV-PontoonOuterSetbackM+.35,-2.8},{.36,.36,7.7},true);
            Model(TEXT("Bollard"),{U+End,QuayV+.60,QuayZ},{.28,.28,.71},0,false,28000);
        }
        Box(TEXT("Blue"),{U,QuayV+.3,QuayZ+.66},{3.2,.24,.8});
        Sign(FString::Printf(TEXT("M%02d"),I+1),{U,QuayV+.14,QuayZ+.80},.42);
        AddStreetLight({U,QuayV+.65,QuayZ+2.8},FLinearColor(1.,.63,.32),1150.);
        Box(TEXT("LightWarm"),{U,QuayV+.7,QuayZ+2.45},{.25,.25,.16});
        Box(TEXT("Rail"),{U,QuayV+.7,QuayZ+1.2},{.11,.11,2.4});
    }
    for (double U : {WestVisitorPierX,EastVisitorPierX})
    {
        Bar(TEXT("Timber"),{U,-360.,VisitorDeckM-.16},{U,-302.,VisitorDeckM-.16},VisitorPierWidthM,.32,true,TEXT("ClimbablePierDeck"));
        for (double Y : {-356.,-336.,-316.})
            Box(TEXT("Concrete"),{U,Y,(VisitorDeckM-6.8)*.5},{1,.95,VisitorDeckM+6.8},true);
        Bar(TEXT("Timber"),{U,-302.6,VisitorDeckM-.09},{U,QuayV+2,2.29},4.8,.19,true);
    }
    for (double X : {-86.,-20.,36.,85.}) AddPierLadder({X,-392.,3.20},{0,1});
    // Small shopfronts between the port office and the two waterfront towers.
    for (const FVector Lot : {FVector(-357,-265,3),FVector(-239,-264,4),FVector(-215,-265,2),FVector(-150,-264,3)})
    {
        const int32 Floors=int32(Lot.Z);
        const FVector2D P(Lot);
        Building({TEXT("residential"),P,{16.,13.},Floors*3.2,Floors},Floors+1);
        const FVector Front(P.X,P.Y-7.2,Grade({P.X,P.Y-7.2})+.08);
        Bar(Floors==4 ? TEXT("Olive") : TEXT("Coral"),Front+FVector(-7.,-.95,2.64),
            Front+FVector(7.,-.95,2.64),2.1,.17);
        Model(TEXT("CafeTable"),Front+FVector(-5.,-2.7,0.),{2.15,1.65,1.18},9.,false,26000);
        Model(TEXT("Stall"),Front+FVector(4.3,-2.9,0.),{3.35,2.5,2.6},180.,false,32000);
    }
    for (double X : {-52.,57.}) Model(TEXT("Crane"),{X,-383,3.15},{37,41,39},-90,false,0);
    for (int32 I=0; I<24; ++I)
    {
        const FVector P((I%8)*12-44,-369+(I/8)*8,3.0);
        Model(TEXT("Container"),P,{6.18,2.5,2.65},0,false,46000);
        if (I%3!=0) Model(TEXT("Container"),P+FVector(0,0,2.65),{6.18,2.5,2.65},0,false,46000);
        Box(TEXT("Rail"),P+FVector(0,0,1.28),{6.1,2.37,2.56},true);
    }
    for (double X : {-76.,1.,78.})
    {
        const double Z=Grade({X,-294});
        Model(TEXT("Warehouse"),{X,-294,Z},{31,22,13},0,true,56000);
        Box(TEXT("Brick"),{X,-294,Z+4.},{28,19,8},true);
    }
}

void ASailingMegaIsland::Districts()
{
    for (int32 I=0; I<UE_ARRAY_COUNT(Buildings); ++I) Building(Buildings[I],I);

    FRandomStream Layout(48291);
    TArray<FBox2D> Lots;
    Lots.Emplace(FVector2D(221.,-276.),FVector2D(247.,-242.));
    for (const auto& B : Buildings) Lots.Emplace(B.Center-B.Size*.5-FVector2D(3),B.Center+B.Size*.5+FVector2D(3));
    for (const auto& Plaza : Plazas) Lots.Emplace(Plaza.Center-Plaza.Size*.5,Plaza.Center+Plaza.Size*.5);
    BuildBoulevardFronts(Lots);
    const auto NearRoad=[](FVector2D Center, double Margin) {
        const FVector P(Center,0);
        for (const auto& R : Roads)
            for (int32 I=1; I<R.Count; ++I)
            {
                const FVector A(FVector2D(R.Points[I-1]),0), B(FVector2D(R.Points[I]),0);
                if (FVector::DistSquared(P,FMath::ClosestPointOnSegment(P,A,B)) < FMath::Square(Margin+R.Width*.5+(R.bWalk ? 0. : 2.4))) return true;
            }
        return false;
    };
    // Deal parcels across the whole city. Filling the westernmost columns
    // first left bare lawns between the eastern boulevard and the waterfront.
    TArray<FVector2D> Parcels;
    for (double X=-585; X<=605; X+=43.)
        for (double Y=-199; Y<=177; Y+=49.)
            Parcels.Emplace(X+Layout.FRandRange(-6.,6.),Y+Layout.FRandRange(-7.,7.));
    for (int32 I=Parcels.Num()-1; I>0; --I) Parcels.Swap(I,Layout.RandRange(0,I));
    int32 Added=0;
    for (const FVector2D& P : Parcels)
    {
        const FVector2D Size(Layout.FRandRange(14.,26.),Layout.FRandRange(13.,25.));
        const FBox2D Lot(P-Size*.5-FVector2D(3),P+Size*.5+FVector2D(3));
        if (Grade(P)<3.5 || NearRoad(P,Size.Size()*.5+1.5) ||
            Lots.ContainsByPredicate([&](const FBox2D& Other) { return Other.Intersect(Lot); })) continue;
        const int32 Floors=Layout.RandRange(3,7);
        Building({TEXT("residential"),P,Size,Floors*3.12,Floors},Added+UE_ARRAY_COUNT(Buildings));
        Lots.Add(Lot);
        if (++Added>=55) break;
    }
    for (int32 I=0; I<8; ++I)
    {
        const FVector Center(-198+I%4*13.,-135+I/4*17.,9.05);
        Model(TEXT("Stall"),Center,{4.5,3.5,3.0},I<4 ? 180 : 0,false,18000);
        Box(TEXT("Timber"),Center+FVector(0,0,.50),{3.9,1.8,1.1},true);
    }
    LawnExclusions=Lots;
    Sign(TEXT("FISH MARKET"),{-178,-149,11.15},.72);
    for (int32 I=0; I<4; ++I)
        Model(TEXT("Scooter"),{-199.+I*1.35,-146.,9.03},{1.88,.70,1.12},16.,false,24000);
    Sign(TEXT("CIVIC SQUARE"),{212,47,14.4},.62);
    Sign(TEXT("RIDGE TERRACE"),{25,551,77.8},.65);
    Box(TEXT("Marble"),{209,66,12.47},{14,5,.94},true);
    Box(TEXT("Blue"),{209,66,13.16},{13.60,4.6,.37});
    const FVector Mast(414,438,Grade({414,438}));
    Box(TEXT("Rail"),Mast+FVector(0,0,8),{.85,.85,16});
    Box(TEXT("LightRed"),Mast+FVector(0,0,16.3),{1.05,1.05,.48});
    Bar(TEXT("Rail"),Mast+FVector(-3,0,12),Mast+FVector(3,0,12),.28,.26);
    for (const auto& Road : Roads)
    {
        double Next=4.;
        for (int32 I=1; I<Road.Count; ++I)
        {
            Next-=FVector::Dist2D(Road.Points[I],Road.Points[I-1]);
            if (Next>0) continue;
            Next=Road.bWalk ? 29. : 32.;
            FVector P=Road.Points[I];
            const FVector D=(P-Road.Points[I-1]).GetSafeNormal2D();
            P+=FVector::CrossProduct(FVector::UpVector,D)*(Road.Width*.5+(Road.bWalk ? .45 : 1.97));
            Model(TEXT("StreetLamp"),P+FVector(0,0,.15),{.93,1.15,4.95},D.Rotation().Yaw,false,24000);
            if (I%3==0 && P.Z>3.) Model(TEXT("Bench"),P+D*3.,{2.0,.68,.91},D.Rotation().Yaw,false,14000);
        }
    }
    // A palm-lined boulevard and waterfront read from the approach as well as the street.
    for (int32 I=0; I<20; ++I)
        for (double Side : {-1.,1.})
        {
            const double Y=-218.+I*20.;
            const auto& Street=Roads[1];
            const FVector* P=Algo::FindByPredicate(MakeArrayView(Street.Points,Street.Count),[&](const FVector& Node) { return Node.Y>=Y; });
            if (!P || FMath::Min(FMath::Abs(Y+95.),FMath::Abs(Y-29.))<13.) continue;
            const FVector2D Spot(P->X+Side*11.,Y);
            const double Z=Grade(Spot);
            const double H=8.2+Layout.FRandRange(0.,3.);
            Box(TEXT("Concrete"),FVector(Spot,Z+.22),{2.5,2.5,.48},true,0,23000);
            Model(TEXT("Coastal_CoconutPalm"),FVector(Spot,Z+.32),{H*.90,H*.88,H},I*47.+Side*26.,false,95000);
        }
    for (int32 I=0; I<1320; ++I)
    {
        const FVector2D P(Layout.FRandRange(-767,773),Layout.FRandRange(-452,628));
        const double Z=Grade(P);
        if (Z<1.9 || NearRoad(P,3.+(Z>45)) || Lots.ContainsByPredicate([&](const auto& Lot){ return Lot.ExpandBy(3).IsInside(P); })) continue;
        if (P.Y< -248 && P.X<135 && P.X>-430) continue;
        const bool bPalm=Z<39 ? I%4!=0 : I%7==0;
        const double H=bPalm ? Layout.FRandRange(6.,11.) : Layout.FRandRange(7.2,16.7);
        Model(bPalm ? TEXT("Coastal_CoconutPalm") : TEXT("Coastal_IslandTree02"),FVector(P,Z-.21),
              {H*(bPalm ? .87 : 1.17),H*(bPalm ? .85 : 1.12),H},Layout.FRandRange(0,360),false,
              Z>35. || I%3==0 ? 260000 : 105000);
        if (!bPalm && P.Y>190. && Z>32. && I%3==0)
        {
            FRandomStream Grove(72011+I);
            for (int32 J=0; J<3; ++J)
            {
                const FVector2D Q=P+FVector2D(Grove.FRandRange(-11.,11.),Grove.FRandRange(-9.,9.));
                const double Base=Grade(Q);
                if (FMath::Abs(Base-Z)>8.5 || NearRoad(Q,4.5)) continue;
                const double Crown=H*Grove.FRandRange(.54,.90);
                Model(TEXT("Coastal_IslandTree02"),FVector(Q,Base-.22),{Crown*1.24,Crown*1.15,Crown},Grove.FRandRange(0.,360.),false,260000);
            }
        }
    }
    for (int32 I=0; I<8; ++I)
    {
        const FVector2D P(601.+I*10.,-241.-I*2.25);
        const double Z=Grade(P);
        if (Z>.3) Model(TEXT("Umbrella"),FVector(P,Z),{3.3,3.3,2.75},I*22,false,19000);
    }
    ProjectSign=MovingMesh(TEXT("Cube"),TEXT("Blue"),false);
    if (ProjectSign)
    {
        ProjectSign->SetRelativeLocation(FVector(233,-253,8.2)*100.);
        ProjectSign->SetRelativeScale3D({6,.3,2.7});
        ProjectSign->SetVisibility(false);
        ProjectText=NewObject<UTextRenderComponent>(this);
        ProjectText->SetupAttachment(ProjectSign);
        ProjectText->SetAbsolute(false,true,true);
        ProjectText->SetWorldRotation(FRotator(0,-90,0));
        ProjectText->SetRelativeLocation({0,-51,0});
        ProjectText->SetHorizontalAlignment(EHTA_Center);
        ProjectText->SetWorldSize(57);
        ProjectText->SetText(FText::FromString(TEXT("MERIDIAN RESEARCH")));
        ProjectText->SetVisibility(false);
        ProjectText->RegisterComponent();
    }
}

void ASailingMegaIsland::Building(const FBuilding& Site, int32 Index)
{
    const FStringView Id(Site.Id);
    const double W=Site.Size.X, D=Site.Size.Y, H=Site.Height;
    const FVector2D P=Site.Center;
    const double GradeM=Grade(P);
    const double Z=FMath::Max(1.05,GradeM+.03);
    const FVector Foot(P,Z);
    const bool bSky=Site.SkylineMesh != nullptr;
    const bool bBlock=bSky || Id==TEXT("residential") || Id==TEXT("town-hall");
    if (bBlock)
    {
        double Low=Z-.42;
        for (double X : {-.5,.5})
            for (double Y : {-.5,.5}) Low=FMath::Min(Low,Grade(P+FVector2D(W*X,D*Y))-.32);
        Box(TEXT("Concrete"),FVector(P,(Z+Low)*.5),{W-.04,D-.04,Z-Low},true);
    }
    const FName Cladding=(Index%4==0 ? TEXT("Coral") : Index%4==1 ? TEXT("Stucco") : Index%4==2 ? TEXT("Blue") : TEXT("Concrete"));
    if (Id==TEXT("meridian-tower")) { Room(Site,EMeridianService::Tower,Z); return; }
    if (Id==TEXT("harbor-office")) { Room(Site,EMeridianService::Port,Z); return; }
    if (Id==TEXT("quay-lounge")) { Room(Site,EMeridianService::Lounge,Z); return; }
    if (Id==TEXT("boat-yard")) { Room(Site,EMeridianService::Yard,Z); return; }
    if (Id==TEXT("island-garage")) { Room(Site,EMeridianService::Garage,Z); return; }
    if (Id==TEXT("passage-gallery")) { Room(Site,EMeridianService::Gallery,Z); return; }
    if (Id==TEXT("town-hall"))
    {
        Model(TEXT("TownHall"),Foot,{W,D,H},0,false,67000);
        Box(TEXT("White"),Foot+FVector(0,3,4.75),{W*.78,D*.70,9.5},true);
        for (int32 I=0; I<8; ++I) Box(TEXT("White"),Foot+FVector(-16+I*4.6,-D*.50,2.1),{.64,.64,4.2},true);
        Sign(TEXT("MERIDIAN CITY HALL"),Foot+FVector(0,-D*.51,5.9),.8);
        return;
    }
    if (Id==TEXT("hotel-sails"))
    {
        const double LobbyWidth=21., LobbyDepth=17.;
        Room({TEXT("hotel-sails"),P,{LobbyWidth,LobbyDepth},6.0,1},EMeridianService::Tower,Z);
        for (double Side : {-1.,1.})
            for (int32 Band=0; Band<6; ++Band)
            {
                const double Angle=Side*(10+Band*3.7);
                const FVector Wing(P.X+Side*(24+Band*.7),P.Y+Band*1.2,Z+Band*3.58);
                Box(TEXT("Window"),Wing+FVector(0,0,1.77),{25-Band*2.0,D*.82-Band*2.3,3.54},true,Angle);
                Box(TEXT("White"),Wing+FVector(0,0,3.53),{27-Band*2.,D*.93-Band*2.3,.42},false,Angle);
            }
        Box(TEXT("Concrete"),Foot+FVector(0,0,14.60),{20,17,16.2},true);
        Box(TEXT("Paving"),Foot+FVector(0,0,22.95),{26,20,.34},true);
        for (double Side : {-1.,1.})
        {
            Box(TEXT("White"),Foot+FVector(0,Side*9.87,23.55),{26,.27,1.02},true);
            Box(TEXT("White"),Foot+FVector(Side*12.86,0,23.55),{.27,20,1.02},true);
        }
        Model(TEXT("CafeTable"),Foot+FVector(6,4,23.13),{2.0,1.7,1.25},0,false,26000);
        return;
    }
    if (bSky)
    {
        const bool bObservation = Id==TEXT("tower-spire");
        const double Podium = bObservation ? 6.05 : 0.;
        // Keep the authored silhouette, crown and facade at sailing distance.
        Model(Site.SkylineMesh,Foot+FVector(0,0,Podium),{W,D,H-Podium},0,true,0);
        if (Id==TEXT("tower-quay") || Id==TEXT("bay-copper-quay"))
        {
            const FVector Shop=Foot-FVector(0.,D*.5+.18,0.);
            const FName Trim=Id==TEXT("tower-quay") ? TEXT("sky_pearl") : TEXT("sky_gold_trim");
            for (int32 Bay=0;Bay<5;++Bay)
            {
                const double X=(Bay-2)*6.2;
                Box(TEXT("sky_lobby_glass"),Shop+FVector(X,0.,1.75),{5.92,.26,3.48},true);
                Box(Trim,Shop+FVector(X+3.,-.15,1.80),{.14,.26,3.60});
            }
            Box(Trim,Shop+FVector(0.,-1.55,3.62),{32.,3.25,.30},true);
            Box(TEXT("sky_amber"),Shop+FVector(0.,-3.15,3.54),{32.05,.10,.10});
            Sign(Id==TEXT("tower-quay") ? TEXT("QUAY  ARCADE") : TEXT("COPPER  QUAY"),Shop+FVector(0.,-3.22,3.97),.45);
            for (double X : {-13.,13.})
            {
                Model(TEXT("CafeTable"),Shop+FVector(X,-2.6,.08),{2.1,1.6,1.1},X,false,28000);
                Box(TEXT("Paving"),Shop+FVector(X,-4.35,.26),{1.45,1.4,.52},true);
                Model(TEXT("Coastal_CoconutPalm"),Shop+FVector(X,-4.35,.49),{4.1,4.6,6.45},X*17.,false,180000);
            }
        }
        if (bObservation)
        {
            for (double Side : {-1.,1.})
                for (double End : {-1.,1.})
                    Bar(TEXT("Concrete"),Foot+FVector(Side*15.8,End*13.8,.12),
                        Foot+FVector(Side*19.1,End*15.8,Podium),.64,.82);
            Box(TEXT("sky_roof"),Foot+FVector(0,0,TowerLookoutM-.15),{16.,18.,.30},true);
            for (double Side : {-1.,1.})
            {
                Box(TEXT("sky_lobby_glass"),Foot+FVector(0,Side*8.95,TowerLookoutM+.57),{16.,.12,1.14},true);
                Box(TEXT("sky_lobby_glass"),Foot+FVector(Side*7.95,0,TowerLookoutM+.57),{.12,18.,1.14},true);
            }
        }
        return;
    }
    if (Index%3!=0)
    {
        Model(TEXT("Apartment"),Foot,{W,D,H},Index%2 ? 0 : 180,false,185000);
        Box(Cladding,Foot+FVector(0,0,H*.47),{W*.83,D*.84,H*.94},true);
        Box(TEXT("sky_roof"),Foot+FVector(0,0,H-.08),{W*.82,D*.82,.22},true);
    }
    else
    {
        Box(Cladding,Foot+FVector(0,0,H*.5),{W,D,H},true);
        Box(TEXT("sky_roof"),Foot+FVector(0,0,H+.10),{W+.65,D+.65,.30});
        const double FloorH=H/Site.Floors;
        for (int32 F=0; F<Site.Floors; ++F)
        {
            const double PaneZ=(F+.54)*FloorH;
            for (double Face : {-1.,1.})
            {
                Box(TEXT("Window"),Foot+FVector(0,Face*(D*.5+.04),PaneZ),{W*.84,.12,FloorH*.48});
                Box(TEXT("Window"),Foot+FVector(Face*(W*.5+.04),0,PaneZ),{D*.78,.12,FloorH*.48},false,90.);
                const double SillZ=PaneZ-FloorH*.24-.08;
                Box(TEXT("sky_pearl"),Foot+FVector(0,Face*(D*.5+.13),SillZ),{W*.86,.31,.16});
                Box(TEXT("sky_pearl"),Foot+FVector(Face*(W*.5+.13),0,SillZ),{D*.80,.31,.16},false,90.);
            }
        }
    }
}

void ASailingMegaIsland::MountCeilingLamp(FVector Ceiling, double RadiusCm)
{
    Box(TEXT("Rail"),Ceiling-FVector(0.,0.,.045),{.94,.52,.09});
    Box(TEXT("LitInterior"),Ceiling-FVector(0.,0.,.115),{.83,.41,.06});
    AddRoomLight(Ceiling-FVector(0.,0.,.22),RadiusCm);
}

void ASailingMegaIsland::AddRoomLight(FVector LocalM, double RadiusCm, int32 WallBeam)
{
    // The opal ceiling bulbs also light the ceiling and upper blinds. Only
    // the two apertures of the wall sconce have directional cutoffs.
    auto* Spot=WallBeam ? NewObject<USpotLightComponent>(this) : nullptr;
    UPointLightComponent* Light=Spot ? Spot : NewObject<UPointLightComponent>(this);
    Light->SetupAttachment(GetRootComponent());
    Light->SetMobility(EComponentMobility::Movable);
    Light->SetRelativeLocation(LocalM*100.);
    if (Spot)
    {
        Spot->SetRelativeRotation(FRotator(90.*WallBeam,0.,0.));
        Spot->SetInnerConeAngle(24.f);
        Spot->SetOuterConeAngle(53.f);
    }
    Light->SetIntensityUnits(ELightUnits::Candelas);
    Light->SetUseTemperature(true);
    Light->SetTemperature(Spot ? 2850.f : 3050.f);
    Light->SetAttenuationRadius(RadiusCm);
    Light->SetCastShadows(true);
    Light->SetSourceRadius(Spot ? 3.5f : 8.f);
    Light->SetIntensity(0.);
    Light->RegisterComponent();
    RoomLights.Add(Light);
}

void ASailingMegaIsland::Room(const FBuilding& Site, EMeridianService Service, double Z)
{
    const bool bHotel=FStringView(Site.Id)==TEXT("hotel-sails");
    const double W=Site.Size.X, D=Site.Size.Y, H=Site.Height;
    const FVector Center(Site.Center,Z);
    const auto BoxAt=[&](const TCHAR* Material, FVector Location, FVector Size, bool bSolid=true) {
        Box(Material,Center+Location,Size,bSolid);
    };
    InteriorVolumes.Emplace(Center+FVector(-W*.5+.16,-D*.5+.16,-.1),Center+FVector(W*.5-.16,D*.5-.16,H-.40));
    const TCHAR* Trim = Service==EMeridianService::Lounge ? TEXT("Brick") :
        Service==EMeridianService::Yard ? TEXT("Blue") : TEXT("Stucco");
    const TCHAR* Floor=Service==EMeridianService::Lounge ? TEXT("Timber") :
        Service==EMeridianService::Gallery || Service==EMeridianService::Tower ? TEXT("Marble") : TEXT("Concrete");
    BoxAt(Floor,{0,0,-.032},{W,D,.19});
    if (Service==EMeridianService::Lounge)
    {
        const FVector Stage(-W*.27,D*.23,.23);
        BoxAt(Floor,Stage,{4.6,4.,.46});
        LoungeStageCm=At(Center+Stage+FVector(0,0,.23));
    }
    BoxAt(Trim,{0,0,H-.22},{W+.82,D+.59,.38});
    BoxAt(TEXT("White"),{0,0,H-.46},{W-.15,D-.15,.14});
    // Both doors open through split walls. The rear opening is always usable.
    for (double Side : {-1.,1.})
    {
        const double Panel=(W-2.02)*.5;
        BoxAt(Trim,{Side*W*.5,0,H*.5},{.32,D,H});
        for (double Wall : {-1.,1.})
        {
            BoxAt(Trim,{Side*(Panel*.5+1.01),Wall*D*.5,H*.5},{Panel,.32,H});
            BoxAt(TEXT("Window"),{Side*(W*.272),Wall*(D*.5+.17),2.69},{W*.24,.08,2.35},false);
            BoxAt(TEXT("White"),{Side*(W*.272),Wall*(D*.5+.23),1.40},{W*.246,.34,.19},false);
        }
        BoxAt(Trim,{0,Side*D*.5,(H+2.95)*.5},{2.05,.33,H-2.95});
    }
    BoxAt(TEXT("White"),{0,-D*.5-.85,3.6},{FMath::Min(W,9.),2.68,.30});
    BoxAt(Floor,{0,-D*.5-1.06,-.075},{3.1,2.28,.26});
    BoxAt(TEXT("Rail"),{0,-D*.5-.19,4.12},{FMath::Min(W*.85,17.),.34,1.23},false);
    const TCHAR* Label=bHotel ? TEXT("SAILS HOTEL") :
        Service==EMeridianService::Port ? TEXT("HARBOUR OFFICE") :
        Service==EMeridianService::Yard ? TEXT("MERIDIAN BOATYARD") :
        Service==EMeridianService::Gallery ? TEXT("PASSAGE GALLERY") :
        Service==EMeridianService::Lounge ? TEXT("QUAY LOUNGE") :
        Service==EMeridianService::Garage ? TEXT("ISLAND GARAGE") : TEXT("MERIDIAN TOWER");
    Sign(Label,Center+FVector(0,-D*.5-.371,4.28),.64);
    if (auto* Door=MovingMesh(TEXT("Cube"),TEXT("Window"),true))
    {
        const FVector P=Center+FVector(0,-D*.5,1.49);
        Door->SetRelativeScale3D({1.92,.11,2.85});
        Door->SetRelativeLocation(P*100.);
        Doors.Add({Door,P*100.,0.f,false,Service==EMeridianService::Yard || Service==EMeridianService::Garage ? FName(TEXT("Hangar")) : Service==EMeridianService::Lounge ? FName(TEXT("Wood")) : FName(TEXT("AutoGlass"))});
        Points.Add({At(P),{},EUse::Door,Service,Doors.Num()-1});
    }

    const TCHAR* Desk=Service==EMeridianService::Lounge ? TEXT("Counter") : TEXT("Desk");
    if (!bHotel)
    {
        const FVector Counter(0,D*.18,.09);
        Model(Desk,Center+Counter,{3.35,.92,1.03},0,false,20000);
        BoxAt(TEXT("Timber"),Counter+FVector(0,0,.33),{3.20,.82,.65});
        BoxAt(TEXT("LightWarm"),Counter+FVector(0,-.26,1.36),{.43,.39,.08},false);
        Points.Add({At(Center+Counter+FVector(0,-.66,1.24)),{},EUse::Service,Service});
    }
    if (Service==EMeridianService::Port)
    {
        const FVector Board=Center+FVector(-W*.265,D*.5-.28,2.45);
        Box(TEXT("Timber"),Board,{4.3,.14,2.55});
        Box(TEXT("Blue"),Board+FVector(0,-.09,0),{4.05,.055,2.32});
        Sign(TEXT("CORAL PASS"),Board+FVector(0,-.135,.85),.28);
        for (int32 I=0; I<4; ++I)
        {
            const FVector Mark=Board+FVector(-1.4+.85*I,-.14,-.24+.22*FMath::Sin(I*1.9));
            Box(TEXT("Olive"),Mark,{.60-.07*I,.055,.26+.03*I},false,0.,14000);
            if (I) Bar(TEXT("White"),Mark+FVector(-.6,0.,.34),Mark+FVector(-.2,0,.1),.035,.023);
        }
    }
    for (double Y : {-D*.23,D*.23})
        MountCeilingLamp(Center+FVector(0.,Y,H-.53),FMath::Min(1550.,W*68.));
    for (double Side : {-1.,1.})
        for (double Y : {-D*.28,D*.30})
        {
            BoxAt(TEXT("LitInterior"),{Side*(W*.5-.4),Y,2.62},{.09,.48,.39},false);
            if (Service==EMeridianService::Gallery)
            {
                BoxAt(TEXT("Marble"),{Side*(W*.29),Y,.52},{2.55,1.4,1.04});
                Model(TEXT("Coastal_Boulder"),Center+FVector(Side*(W*.29),Y,1.05),{.82,.60,.53},17.,false,18000);
            }
            else if (Service==EMeridianService::Garage || Service==EMeridianService::Yard)
            {
                Model(TEXT("Shelves"),Center+FVector(Side*(W*.5-1.),Y,.06),{.84,4.9,2.4},90,false,18000);
                BoxAt(TEXT("Rail"),{Side*(W*.5-1.),Y,.85},{.72,4.5,1.7});
            }
            else
            {
                Model(TEXT("CafeTable"),Center+FVector(Side*(W*.30),Y,.08),{2.55,1.85,1.34},Side*90,false,18000);
                Model(TEXT("Chair"),Center+FVector(Side*(W*.30)-.9,Y+.95,.06),{.54,.58,.94},-90,false,18000);
            }
        }
    if (Service==EMeridianService::Garage)
    {
        Model(TEXT("Taxi"),Center+FVector(-W*.26,-D*.18,.06),{4.9,2.1,1.5},23,false,24000);
        BoxAt(TEXT("Rail"),{-W*.26,-D*.18,.38},{4.8,2.3,.76});
    }
    if (Service==EMeridianService::Port || Service==EMeridianService::Tower)
    {
        const FVector Lift=bHotel ? FVector(2.5,1.2,0.) : FVector(W*.31,D*.23,0.);
        const double Roof=bHotel ? 23.13 : Service==EMeridianService::Tower ? TowerLookoutM : 4.52;
        const FVector Deck=bHotel ? FVector(1.,0,Roof) : Service==EMeridianService::Tower ? FVector(0.,TowerLookoutArrivalY,Roof) : FVector(0,D*.22,Roof);
        if (Service==EMeridianService::Port)
        {
            BoxAt(Floor,{0,D*.245,Roof-.13},{W-.5,D*.50,.25});
            BoxAt(TEXT("Rail"),{0,0.20,Roof+.5},{W-.5,.12,1.04});
            BoxAt(TEXT("Stucco"),{0,D*.30,Roof+2.92},{W-.25,D*.42,.23});
            for (double Side : {-1.,1.})
                BoxAt(TEXT("White"),{Side*(W*.5-.37),D*.44,Roof+1.43},{.29,.29,2.86});
            MountCeilingLamp(Center+FVector(0.,D*.32,Roof+2.80),1020.);
            Model(TEXT("CafeTable"),Center+Deck+FVector(4.2,0.,.08),{2.3,2.1,1.30},0,false,15000);
        }
        BoxAt(TEXT("Rail"),Lift+FVector(0,.92,1.36),{2.12,.14,2.34});
        Sign(Service==EMeridianService::Port ? TEXT("UPPER OFFICE") : TEXT("OBSERVATION DECK"),Center+Lift+FVector(0,.83,2.73),.27);
        Points.Add({At(Center+Lift+FVector(0,0,1.22)),At(Center+Deck),EUse::Lift});
        Points.Add({At(Center+Deck+FVector(0,.90,1.31)),At(Center+Lift+FVector(0,-.75,.067)),EUse::Lift});
        BoxAt(TEXT("LightWarm"),Deck+FVector(0,1.25,.21),{.36,.31,.45},false);
    }
}
