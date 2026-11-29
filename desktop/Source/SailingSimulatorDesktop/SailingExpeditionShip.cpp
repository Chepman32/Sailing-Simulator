#include "SailingJetSki.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "SailingTrial.h"

namespace
{
UMaterialInterface* MarineFinish(const TCHAR* Name)
{
    return LoadObject<UMaterialInterface>(nullptr,*FString::Printf(TEXT("/Game/MegaIsland/Materials/M_%s"),Name));
}

// Sections describe half breadth at the keel, waterline and sheer in metres.
struct FHullStation { double X, Keel, Beam, Rail, Height; };
constexpr FHullStation Sections[]={
    {-19.8,2.6,3.65,3.87,2.01},{-17.,3.12,4.05,4.24,2.12},{-11.,3.29,4.23,4.46,2.18},
    {-2.,3.30,4.32,4.50,2.18},{7.,2.95,4.04,4.43,2.24},{13.,1.98,3.37,3.93,2.53},
    {17.,.91,2.05,2.63,3.0},{19.6,.16,.54,1.05,3.48},{20.45,.04,.09,.14,3.66}
};

void CreateHull(AActor& Ship)
{
    auto* Skin=NewObject<UProceduralMeshComponent>(&Ship);
    Skin->SetupAttachment(Ship.GetRootComponent());
    Skin->SetMobility(EComponentMobility::Movable);
    Skin->SetCollisionProfileName(TEXT("BlockAllDynamic"));
    Skin->bUseComplexAsSimpleCollision=false;
    Skin->SetCanEverAffectNavigation(false);
    Skin->RegisterComponent();
    const TCHAR* Coatings[]={TEXT("Rail"),TEXT("Blue"),TEXT("White"),TEXT("Timber")};
    for (int32 Layer=0; Layer<4; ++Layer)
    {
        TArray<FVector> V,N;
        TArray<FVector2D> UV;
        TArray<int32> Indices;
        const auto Face=[&](FVector A,FVector B,FVector C,FVector D,FVector Outside)
        {
            FVector Normal=FVector::CrossProduct(B-A,C-A).GetSafeNormal();
            if (FVector::DotProduct(Normal,Outside)<0) { Swap(B,D); Normal=-Normal; }
            const int32 I=V.Num();
            V.Append({A*100.,B*100.,C*100.,D*100.});
            N.Append({Normal,Normal,Normal,Normal});
            UV.Append({{0,0},{FVector::Distance(A,B)*.5,0},{FVector::Distance(A,B)*.5,FVector::Distance(B,C)*.5},{0,FVector::Distance(D,A)*.5}});
            Indices.Append({I,I+2,I+1,I,I+3,I+2});
        };
        const auto Ring=[](const FHullStation& S,int32 K,double Side) {
            if (K==0) return FVector(S.X,S.Keel*Side,-1.66);
            if (K==1) return FVector(S.X,S.Beam*Side,.06);
            if (K==2) return FVector(S.X,(S.Rail-.025)*Side,S.Height-.20);
            return FVector(S.X,S.Rail*Side,S.Height);
        };
        for (int32 J=1; J<UE_ARRAY_COUNT(Sections); ++J)
        {
            const auto& A=Sections[J-1]; const auto& B=Sections[J];
            if (Layer==3)
                Face(Ring(A,3,-1),Ring(B,3,-1),Ring(B,3,1),Ring(A,3,1),FVector::UpVector);
            else for (double Side : {-1.,1.})
                Face(Ring(A,Layer,Side),Ring(B,Layer,Side),Ring(B,Layer+1,Side),Ring(A,Layer+1,Side),{0,Side,0});
        }
        if (Layer<3)
        {
            const auto& A=Sections[0];
            Face(Ring(A,Layer,-1.),Ring(A,Layer,1.),Ring(A,Layer+1,1.),Ring(A,Layer+1,-1.),{-1,0,0});
        }
        Skin->CreateMeshSection_LinearColor(Layer,V,Indices,N,UV,{}, {},false);
        Skin->SetMaterial(Layer,MarineFinish(Coatings[Layer]));
    }
    for (int32 I=1; I<UE_ARRAY_COUNT(Sections); ++I)
    {
        TArray<FVector> Convex;
        for (const auto* S : {&Sections[I-1],&Sections[I]})
            for (double Side : {-1.,1.})
            {
                Convex.Add(FVector(S->X,S->Keel*Side,-1.66)*100.);
                Convex.Add(FVector(S->X,S->Beam*Side,.06)*100.);
                Convex.Add(FVector(S->X,S->Rail*Side,S->Height)*100.);
            }
        Skin->AddCollisionConvexMesh(Convex);
    }
}
}

ASailingJetSki* ASailingJetSki::SpawnExpedition(ASailingYachtPawn& Yacht,FVector2D Position,double Heading)
{
    FActorSpawnParameters Spawn;
    Spawn.Owner=&Yacht;
    auto* Ship=Yacht.GetWorld()->SpawnActor<ASailingJetSki>(FVector(Position*100.,0.),FRotator(0,Heading,0),Spawn);
    if (!Ship) return nullptr;
    Ship->PositionM=Position;
    Ship->Motion.YawRad=FMath::DegreesToRadians(Heading);
    Ship->Berth=TEXT("Meridian expedition vessel");
    Ship->BuildExpeditionDeck(1);
    Ship->StepPose(Yacht,0.);
    Ship->ShowPose(1.);
    return Ship;
}

void ASailingJetSki::BuildExpeditionDeck(int32 Tier)
{
    if (Tier<=ExpeditionTier) return;
    UStaticMesh* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
    UStaticMesh* Cylinder=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    TMap<FString,UInstancedStaticMeshComponent*> Parts;
    const auto Part=[&](const TCHAR* Finish,FVector P,FVector Size,bool Solid=false,FRotator R=FRotator::ZeroRotator,bool Round=false)
    {
        const FString Key=FString::Printf(TEXT("%s-%d-%d"),Finish,int32(Solid),int32(Round));
        auto*& Batch=Parts.FindOrAdd(Key);
        if (!Batch)
        {
            Batch=NewObject<UInstancedStaticMeshComponent>(this);
            Batch->SetupAttachment(Body);
            Batch->SetMobility(EComponentMobility::Movable);
            Batch->SetStaticMesh(Round ? Cylinder : Cube);
            Batch->SetMaterial(0,MarineFinish(Finish));
            Batch->SetCollisionProfileName(Solid ? TEXT("BlockAllDynamic") : TEXT("NoCollision"));
            Batch->SetCanEverAffectNavigation(false);
            Batch->SetCastShadow(Solid);
            Batch->RegisterComponent();
        }
        Batch->AddInstance(FTransform(R,P*100.,Size));
    };
    if (!ExpeditionTier)
    {
        CreateHull(*this);
        // The bridge stands ahead of the working deck. Open side companionways and
        // steps lead to the real helm, leaving the crane's sweep over the stern clear.
        Part(TEXT("White"),{3.8,0,2.88},{10.1,5.70,1.40},true);
        Part(TEXT("Timber"),{3.45,0,3.59},{10.85,6.28,.14},true);
        Part(TEXT("Window"),{7.24,0,4.56},{.16,5.2,1.63},true,FRotator(10,0,0));
        for (double S : {-1.,1.})
        {
            Part(TEXT("Window"),{4.7,S*2.77,4.65},{5.18,.13,1.62},true);
            for (double X : {2.1,4.8,7.18}) Part(TEXT("White"),{X,S*2.77,4.60},{.12,.18,1.93},true);
            for (int32 I=0; I<8; ++I)
                Part(TEXT("Timber"),{-4.56+.40*I,S*1.82,2.19+.09*I},{.43,1.19,.17+.18*I},true);
            for (int32 I=0; I<11; ++I)
                Part(TEXT("White"),{-18.2+I*2.8,S*4.15,2.76},{.055,.055,1.11});
            Part(TEXT("Rail"),{-4.15,S*4.15,3.31},{28.2,.065,.065});
            for (int32 I=0; I<12; ++I)
                Part(TEXT("Rail"),{-14.4+I*1.9,S*(I<10 ? 4.34 : 4.15),1.38},{.58,.09,.44},false,FRotator(0,0,90),true);
            Part(S>0 ? TEXT("LightGreen") : TEXT("LightRed"),{7.4,S*3.0,5.52},{.31,.22,.19});
        }
        Part(TEXT("White"),{4.55,0,5.64},{7.05,6.24,.23},true);
        Part(TEXT("Rail"),{5.0,0,3.98},{1.05,1.82,.62},true);
        Part(TEXT("LightGreen"),{4.47,0,4.19},{.09,1.26,.28});
        Part(TEXT("White"),{3.25,0,6.61},{.16,.18,1.9});
        Part(TEXT("White"),{3.25,0,7.53},{.99,.98,.54},false,{},true);
        Part(TEXT("Rail"),{-8.25,2.65,3.91},{.59,.59,3.48},true,{},true);
        const auto Arm=[&](const TCHAR* Surface) {
            auto* Beam=NewObject<UStaticMeshComponent>(this);
            Beam->SetupAttachment(Body);
            Beam->SetMobility(EComponentMobility::Movable);
            Beam->SetStaticMesh(Cube);
            Beam->SetMaterial(0,MarineFinish(Surface));
            Beam->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Beam->RegisterComponent();
            return Beam;
        };
        Boom=Arm(TEXT("Yellow"));
        Cable=Arm(TEXT("Rail"));
        AimDavit(GetActorTransform().TransformPositionNoScale({-1080.,0.,365.}));
    }
    if (Tier>=2)
    {
        // The flight deck is over the forward hangar and does not obstruct the vehicle davit aft.
        Part(TEXT("White"),{11.2,0,3.69},{6.4,6.24,2.48},true);
        Part(TEXT("Rail"),{11.14,0,5.01},{8.6,8.2,.22},true);
        for (int32 Step=0; Step<17; ++Step)
            Part(TEXT("Timber"),{5.8+.33*Step,-3.57,2.24+.085*Step},{.37,.84,.14+.17*Step},true);
        for (int32 I=0; I<24; ++I)
        {
            const double Angle=I*UE_TWO_PI/24.;
            Part(TEXT("Yellow"),{11.14+3.39*FMath::Cos(Angle),3.39*FMath::Sin(Angle),5.138},{.90,.13,.025},
                 false,FRotator(0,FMath::RadiansToDegrees(Angle)+90.,0));
            if (I%3==0) Part(TEXT("LightGreen"),{11.14+3.85*FMath::Cos(Angle),3.85*FMath::Sin(Angle),5.16},{.16,.16,.08});
        }
        for (double S : {-1.,1.}) Part(TEXT("White"),{11.14,S,5.14},{2.75,.22,.03});
        Part(TEXT("White"),{11.14,0,5.14},{.25,2.12,.03});
        for (double S : {-1.,1.})
        {
            Part(TEXT("White"),{.15,S*2.3,5.68},{1.91,1.6,.32});
            Part(TEXT("Timber"),{-.12,S*2.3,5.94},{1.28,1.26,.23});
        }
    }
    ExpeditionTier=Tier;
}

void ASailingJetSki::AimDavit(FVector HookCm)
{
    if (!Boom || !Cable) return;
    const FVector Hook=GetActorTransform().InverseTransformPositionNoScale(HookCm)*.01;
    const FVector Pivot(-8.25,2.65,5.62);
    const FVector Block(Hook.X,Hook.Y,FMath::Max(Hook.Z+.80,6.82));
    const auto Span=[](UStaticMeshComponent& Mesh,FVector A,FVector B,double Width) {
        Mesh.SetRelativeTransform(FTransform((B-A).Rotation(),(A+B)*50.,{FVector::Dist(A,B),Width,Width}));
    };
    Span(*Boom,Pivot,Block,.23);
    Span(*Cable,Block,Hook,.039);
}
