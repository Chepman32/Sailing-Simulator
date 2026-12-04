#include "SailingMegaIsland.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

using namespace Sailing::Meridian;

namespace
{
constexpr double SidewalkWidth=2.4;
double Grade(FVector2D P) { return SampleCoast(OriginM+P).GroundM; }

struct FStreetSegment { FVector A,B; int32 Road; double HalfWidth; };
struct FJunction { double Edge=DBL_MAX, Height=0.; };

struct FStreetGrid
{
    static FIntPoint Cell(FVector P) { return {FMath::FloorToInt(P.X/24.),FMath::FloorToInt(P.Y/24.)}; }
    TMap<FIntPoint,TArray<FStreetSegment>> Segments;

    FStreetGrid()
    {
        for (int32 R=0; R<UE_ARRAY_COUNT(Roads); ++R)
        {
            const FRoad& Road=Roads[R];
            if (Road.bWalk) continue;
            for (int32 I=1; I<Road.Count; ++I)
            {
                const FStreetSegment Leg{Road.Points[I-1],Road.Points[I],R,Road.Width*.5};
                const FVector Reach(Leg.HalfWidth+4.5);
                const FIntPoint Low=Cell(Leg.A.ComponentMin(Leg.B)-Reach), High=Cell(Leg.A.ComponentMax(Leg.B)+Reach);
                for (int32 Y=Low.Y; Y<=High.Y; ++Y)
                    for (int32 X=Low.X; X<=High.X; ++X) Segments.FindOrAdd({X,Y}).Add(Leg);
            }
        }
    }

    FJunction Other(FVector P,int32 Road) const
    {
        FJunction Best;
        const auto* Local=Segments.Find(Cell(P));
        if (!Local) return Best;
        for (const auto& Leg : *Local)
        {
            if (Leg.Road==Road) continue;
            const FVector D=Leg.B-Leg.A;
            const double T=FMath::Clamp(FVector2D::DotProduct(FVector2D(P-Leg.A),FVector2D(D))/FMath::Max(.01,D.SizeSquared2D()),0.,1.);
            const FVector On=Leg.A+T*D;
            const double Edge=FVector::Dist2D(P,On)-Leg.HalfWidth;
            if (Edge<Best.Edge) Best={Edge,On.Z};
        }
        return Best;
    }
};

struct FRoadStrip
{
    TArray<FVector> Vertices;
    TArray<FVector2D> UV;
    TArray<FLinearColor> Paint;
    TArray<int32> Indices;

    void Vertex(FVector P,FVector2D Tex,FLinearColor Mark=FLinearColor::White)
    {
        Vertices.Add(P*100.);
        UV.Add(Tex);
        Paint.Add(Mark);
    }

    void Quad(int32 I,int32 Next,int32 Stride) { Indices.Append({I,Next,I+Stride,Next,Next+Stride,I+Stride}); }
};

struct FSection
{
    FVector P, Out;
    double Along;
};

TArray<FSection> Sections(const FRoad& Road)
{
    const auto Side=[&](int32 I) {
        const int32 Before=I>0 ? I-1 : Road.bLoop ? Road.Count-2 : I;
        const int32 After=I<Road.Count-1 ? I+1 : Road.bLoop ? 1 : I;
        return FVector::CrossProduct(FVector::UpVector,(Road.Points[After]-Road.Points[Before]).GetSafeNormal2D());
    };
    TArray<FSection> Rows{{Road.Points[0],Side(0),0.}};
    for (int32 I=1; I<Road.Count; ++I)
    {
        const FVector A=Road.Points[I-1],B=Road.Points[I];
        const FVector L=Side(I-1),R=Side(I);
        const double Length=FVector::Dist2D(A,B), Start=Rows.Last().Along;
        const int32 Steps=FMath::Max(1,FMath::CeilToInt(Length/1.45));
        for (int32 J=1; J<=Steps; ++J)
        {
            const double T=double(J)/Steps;
            Rows.Add({FMath::Lerp(A,B,T),FMath::Lerp(L,R,T).GetSafeNormal2D(),Start+T*Length});
        }
    }
    return Rows;
}

double CrossingRamp(FVector2D P,TConstArrayView<FStreetCrossing> Crossings)
{
    double Ramp=0.;
    for (const auto& Crossing : Crossings)
    {
        const FVector2D Delta=P-Crossing.Centre;
        const double Along=FMath::Abs(FVector2D::CrossProduct(Crossing.Across,Delta));
        const double Across=FMath::Abs(FVector2D::DotProduct(Crossing.Across,Delta));
        Ramp=FMath::Max(Ramp,(1.-FMath::SmoothStep(1.40,2.55,Along))*(1.-FMath::SmoothStep(8.0,9.55,Across)));
    }
    return Ramp;
}
}

void ASailingMegaIsland::BuildRoads()
{
    FRoadStrip Asphalt, Paving, Kerb, Trail;
    const FStreetGrid Grid;
    FStreetCrossing Crossings[UE_ARRAY_COUNT(BoulevardCrossings)];
    for (int32 I=0; I<UE_ARRAY_COUNT(Crossings); ++I) Crossings[I]=StreetCrossing(I);
    for (int32 R=0; R<UE_ARRAY_COUNT(Roads); ++R)
    {
        const FRoad& Road=Roads[R];
        const auto Rows=Sections(Road);
        const double W=Road.Width*.5;
        if (Road.bWalk)
        {
            for (int32 I=0; I<Rows.Num(); ++I)
            {
                const auto& Row=Rows[I];
                for (double X : {-W,W}) Trail.Vertex(Row.P+X*Row.Out+FVector(0,0,.08),{X,Row.Along});
                if (I) Trail.Quad(Trail.Vertices.Num()-4,Trail.Vertices.Num()-3,2);
            }
            continue;
        }
        const auto RoadPoint=[&](FVector P,double Height) {
            const FJunction Other=Grid.Other(P,R);
            const double Blend=1.-FMath::SmoothStep(-.70,.65,Other.Edge);
            P.Z=FMath::Max(FMath::Lerp(P.Z,Other.Height,.5*Blend)+Height,Grade(FVector2D(P))+.075)+R*.0015*Blend;
            return P;
        };
        for (int32 I=0; I<Rows.Num(); ++I)
        {
            const auto& Row=Rows[I];
            const auto Other=Grid.Other(Row.P,R);
            const float Paint=float(FMath::SmoothStep(.40,3.4,Other.Edge));
            for (double X : {-W,0.,W})
            {
                const double Crown=X==0. ? .091 : .060;
                Asphalt.Vertex(RoadPoint(Row.P+X*Row.Out,Crown),{X,Row.Along},FLinearColor(Road.Width/20.,Paint,0.,1.));
            }
            if (I)
            {
                const int32 Start=Asphalt.Vertices.Num()-6;
                Asphalt.Quad(Start,Start+1,3);
                Asphalt.Quad(Start+1,Start+2,3);
            }
        }
        for (double Sign : {-1.,1.})
        {
            for (int32 I=0; I<Rows.Num(); ++I)
            {
                const auto& Row=Rows[I];
                const FVector Inner=Row.P+Sign*W*Row.Out;
                const FVector Outer=Row.P+Sign*(W+SidewalkWidth)*Row.Out;
                const FVector Lip=Row.P+Sign*(W+.16)*Row.Out;
                const double Join=FMath::SmoothStep(.04,1.1,Grid.Other(Inner,R).Edge);
                const double Ramp=R==1 ? CrossingRamp(FVector2D(Inner),Crossings) : 0.;
                const double Lift=.138*Join*(1.-Ramp);
                const FVector Below=RoadPoint(Inner,.061);
                const FVector Inside=RoadPoint(Lip,.064+Lift);
                const FVector Outside=RoadPoint(Outer,.069+.132*Join*(1.-.42*Ramp));
                Kerb.Vertex(Sign<0 ? Inside : Below,{Row.Along,0.});
                Kerb.Vertex(Sign<0 ? Below : Inside,{Row.Along,.16});
                Paving.Vertex(Sign<0 ? Outside : Inside,{Row.Along,0.});
                Paving.Vertex(Sign<0 ? Inside : Outside,{Row.Along,SidewalkWidth});
                if (!I) continue;
                const FVector Mid=.5*(Row.P+Rows[I-1].P)+Sign*(W+1.15)*Row.Out;
                if (Grid.Other(Mid,R).Edge<-.10) continue;
                Kerb.Quad(Kerb.Vertices.Num()-4,Kerb.Vertices.Num()-3,2);
                Paving.Quad(Paving.Vertices.Num()-4,Paving.Vertices.Num()-3,2);
            }
        }
    }

    const auto Add=[&](const FRoadStrip& Strip, const TCHAR* Material, const TCHAR* Tag) {
        auto* Mesh=NewObject<UProceduralMeshComponent>(this);
        Mesh->SetupAttachment(GetRootComponent());
        Mesh->SetMobility(EComponentMobility::Static);
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));
        Mesh->ComponentTags.Add(Tag);
        Mesh->SetCanEverAffectNavigation(false);
        TArray<FVector> Normals;
        Normals.Init(FVector::ZeroVector,Strip.Vertices.Num());
        for (int32 I=0; I<Strip.Indices.Num(); I+=3)
        {
            const int32 A=Strip.Indices[I],B=Strip.Indices[I+1],C=Strip.Indices[I+2];
            const FVector Normal=FVector::CrossProduct(Strip.Vertices[C]-Strip.Vertices[A],Strip.Vertices[B]-Strip.Vertices[A]);
            Normals[A]+=Normal; Normals[B]+=Normal; Normals[C]+=Normal;
        }
        for (auto& Normal : Normals) Normal=Normal.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER,FVector::UpVector);
        Mesh->CreateMeshSection_LinearColor(0,Strip.Vertices,Strip.Indices,Normals,Strip.UV,Strip.Paint,{},true);
        Mesh->SetMaterial(0,Finish(Material));
        Mesh->RegisterComponent();
    };
    Add(Asphalt,TEXT("Roadway"),TEXT("MeridianRoadway"));
    Add(Paving,TEXT("Sidewalk"),TEXT("MeridianSidewalk"));
    Add(Kerb,TEXT("StreetKerb"),TEXT("MeridianKerb"));
    Add(Trail,TEXT("Sidewalk"),TEXT("MeridianWalkway"));

    FRoadStrip Gravel;
    constexpr int32 Across=48;
    for (int32 Row=0; Row<=12; ++Row)
        for (int32 Col=0; Col<Across; ++Col)
        {
            const FVector2D P(-95.+Col*4.,-351.+Row*4.);
            Gravel.Vertex(FVector(P,Grade(P)+.055),P/2.25);
            if (Row && Col)
            {
                const int32 I=Gravel.Vertices.Num()-1;
                Gravel.Indices.Append({I-Across-1,I-1,I-Across,I-Across,I-1,I});
            }
        }
    Add(Gravel,TEXT("Apron"),TEXT("MeridianEarth"));
    for (const auto& Plaza : Plazas)
        Box(TEXT("Paving"),FVector(Plaza.Center,Plaza.Height-.1),FVector(Plaza.Size,.20),true);
    auto* RoadPaint=Cast<UMaterialInstanceDynamic>(Finish(TEXT("Roadway")));
    for (int32 I=0; I<UE_ARRAY_COUNT(Crossings); ++I)
    {
        const auto& Cross=Crossings[I];
        const FVector2D World=OriginM+Cross.Centre;
        if (RoadPaint) RoadPaint->SetVectorParameterValue(FName(*FString::Printf(TEXT("Crossing%d"),I)),
            FLinearColor(World.X,World.Y,Cross.Across.X,Cross.Across.Y));
        const FVector2D Along(-Cross.Across.Y,Cross.Across.X);
        for (double Side : {-1.,1.})
        {
            const FVector2D P=Cross.Centre+Side*(9.1*Cross.Across-1.8*Along);
            const FVector Post(P,Grade(P)+.19);
            Box(TEXT("Rail"),Post+FVector(0,0,1.61),{.13,.13,3.4});
            Box(TEXT("Rail"),Post+FVector(0,0,3.15),{.42,.35,.8});
            for (bool bWalk : {false,true})
            {
                auto* Lens=MovingMesh(TEXT("Cube"),bWalk ? TEXT("LightGreen") : TEXT("LightRed"),false);
                if (Lens)
                {
                    Lens->SetRelativeLocation((Post+FVector(-Side*.22,-Side*.11,bWalk ? 3.0 : 3.33))*100.);
                    Lens->SetRelativeScale3D({.105,.28,.21});
                }
                CrossingSignals.Add(Lens);
            }
        }
    }

    const FVector West(333,-282,Grade({333,-282})+.08), East(389,-236,Grade({389,-236})+.08);
    const double DeckHeight=Grade({364.,-258.})+2.98;
    const FVector Deck[]={West,{348,-258,DeckHeight},{381,-258,DeckHeight},East};
    for (int32 I=1; I<UE_ARRAY_COUNT(Deck); ++I)
    {
        const FVector A=Deck[I-1],B=Deck[I];
        const FVector Out=FVector::CrossProduct(FVector::UpVector,(B-A).GetSafeNormal2D());
        Bar(TEXT("Concrete"),A,B,3.85,.32,true);
        for (double Side : {-1.,1.})
        {
            const FVector Edge=Side*1.87*Out;
            Bar(TEXT("Rail"),A+Edge+FVector(0,0,1.14),B+Edge+FVector(0,0,1.14),.08,.09,true);
            Bar(TEXT("Rail"),A+Edge+FVector(0,0,.65),B+Edge+FVector(0,0,.65),.045,.055);
            const int32 Posts=FMath::CeilToInt(FVector::Dist(A,B)/2.6);
            for (int32 J=0; J<=Posts; ++J)
            {
                const FVector Base=FMath::Lerp(A,B,double(J)/Posts)+Edge;
                Box(TEXT("Rail"),Base+FVector(0,0,.61),{.082,.082,1.05},true);
            }
        }
    }
    for (const FVector& Support : {Deck[1],Deck[2],FMath::Lerp(Deck[0],Deck[1],.56),FMath::Lerp(Deck[2],Deck[3],.57)})
    {
        const double Bottom=Grade(FVector2D(Support))-.21;
        const double Height=FMath::Max(.24,Support.Z-Bottom-.08);
        Box(TEXT("Concrete"),FVector(Support.X,Support.Y,Bottom+.5*Height),{1.3,2.65,Height},true);
        Box(TEXT("Concrete"),Support-FVector(0,0,.24),{1.69,3.36,.28},true);
    }
}

void ASailingMegaIsland::BuildLawns()
{
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianLawn),true);
    const FVector2D Verge(129.,-175.5);
    const double VergeZ=Grade(Verge);
    FHitResult Ready;
    if (!GetWorld()->LineTraceSingleByChannel(Ready,At(Verge,VergeZ+1.5),At(Verge,VergeZ-1.5),ECC_Visibility,Query)) return;
    auto* Grass=Batch(TEXT("LawnBlades"),NAME_None,false,3900);
    if (!Grass) return;
    Grass->SetVisibleInRayTracing(false);
    Grass->SetAffectDistanceFieldLighting(false);
    Grass->SetAffectDynamicIndirectLighting(false);
    Grass->SetWorldPositionOffsetDisableDistance(1600);
    FRandomStream Seeds(897125);
    auto Plant=[&](FVector2D P) {
        if (P.X< -613. || P.X>630. || P.Y< -447. || P.Y>237.) return;
        const double Z=Grade(P);
        if (Z<3.3 || Z>39. || LawnExclusions.ContainsByPredicate([&](const FBox2D& Lot){ return Lot.ExpandBy(.85).IsInside(P); })) return;
        FHitResult Foot;
        if (!GetWorld()->LineTraceSingleByChannel(Foot,At(P,Z+1.5),At(P,Z-1.2),ECC_Visibility,Query) ||
            !Foot.GetComponent() || !Foot.GetComponent()->ComponentHasTag(TEXT("MeridianEarth")) ||
            Cast<UProceduralMeshComponent>(Foot.GetComponent()) || Foot.ImpactNormal.Z<.83) return;
        const FVector Axis=FRotator(0,Seeds.FRandRange(0.,360.),0).Vector();
        Grass->AddInstance(FTransform(FRotationMatrix::MakeFromZX(Foot.ImpactNormal,Axis).ToQuat(),
            Foot.ImpactPoint-GetActorLocation()-FVector(0,0,.6),
            FVector(Seeds.FRandRange(.64,1.34),Seeds.FRandRange(.66,1.37),Seeds.FRandRange(.66,1.06))));
    };
    for (const auto& Road : Roads)
        for (int32 I=1; I<Road.Count; ++I)
        {
            const FVector A=Road.Points[I-1],B=Road.Points[I];
            const FVector2D Side(FVector::CrossProduct(FVector::UpVector,(B-A).GetSafeNormal2D()));
            for (double Offset : {-1.,1.})
                for (int32 Patch=0; Patch<3; ++Patch)
                {
                    const double Reach=Road.Width*.5+(Road.bWalk ? 0. : SidewalkWidth)+Seeds.FRandRange(.85,4.9);
                    Plant(FVector2D(FMath::Lerp(A,B,Seeds.FRandRange(.03,.97)))+Offset*Side*Reach);
                }
        }
    const FBox2D Greens[]={{{-236,-175},{-204,-101}},{{161,44},{186,85}},
        {{237,57},{256,86}},{{86,94},{107,144}},{{259,-286},{271,-248}},{{-102,-215},{-66,-178}}};
    for (const FBox2D& Lawn : Greens)
        for (double Y=Lawn.Min.Y; Y<Lawn.Max.Y; Y+=1.55)
            for (double X=Lawn.Min.X; X<Lawn.Max.X; X+=1.55)
                if (Seeds.FRand()>.12f) Plant({X+Seeds.FRandRange(-.54,.54),Y+Seeds.FRandRange(-.54,.54)});
    Grass->BuildTreeIfOutdated(false,true);
    LawnExclusions.Reset();
}
