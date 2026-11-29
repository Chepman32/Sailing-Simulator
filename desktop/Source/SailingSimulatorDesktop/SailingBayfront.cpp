#include "SailingMegaIsland.h"
#include "SailingBodyCollision.h"
#include "SailingMooringComponent.h"

#include "Algo/Find.h"
#include "Algo/MinElement.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "SailingTrial.h"

using namespace Sailing::Meridian;

namespace
{
constexpr int32 RopeSegments=5;
double BayGrade(FVector2D P) { return SampleCoast(OriginM+P).GroundM; }

// This frontage lies entirely on the south-facing beach, away from the freight channel.
FVector2D BeachContour(double X,double Height)
{
    double Sea=-630., Land=-285.;
    for (int32 Pass=0; Pass<15; ++Pass)
    {
        const double Y=(Sea+Land)*.5;
        if (BayGrade({X,Y})<Height) Sea=Y;
        else Land=Y;
    }
    return {X,(Sea+Land)*.5};
}
}

void ASailingMegaIsland::AddStreetLight(FVector Position,FLinearColor Color,float RadiusCm)
{
    auto* Lamp=NewObject<UPointLightComponent>(this);
    Lamp->SetupAttachment(GetRootComponent());
    Lamp->SetMobility(EComponentMobility::Movable);
    Lamp->SetRelativeLocation(Position*100.);
    Lamp->SetIntensity(0.);
    Lamp->SetAttenuationRadius(RadiusCm);
    Lamp->SetLightColor(Color);
    Lamp->SetCastShadows(true);
    Lamp->SetSourceRadius(11.f);
    Lamp->SetShadowBias(.32f);
    Lamp->RegisterComponent();
    QuayLights.Add(Lamp);
}

void ASailingMegaIsland::BuildBoulevardFronts(TArray<FBox2D>& Lots)
{
    struct FArcade { FVector2D Center; double Street, Length; const TCHAR* Sign; FName Stone, Glass; };
    const FArcade Arcades[]={
        {{96,-160},1.,32.,TEXT("HOTEL   ARCADIA"),TEXT("sky_shell"),TEXT("sky_curtain_bronze")},
        {{98,-27},1.,29.,TEXT("EXCHANGE"),TEXT("sky_stone_plain"),TEXT("sky_curtain_silver")},
        {{150,-142},-1.,35.,TEXT("PALM COURT"),TEXT("sky_pearl"),TEXT("sky_curtain_green")},
        {{148,-48},-1.,24.,TEXT("MERIDIAN   GALLERY"),TEXT("sky_pearl"),TEXT("sky_curtain_aqua")}
    };
    for (const auto& Site : Arcades)
    {
        const FVector2D P=Site.Center;
        const double Z=BayGrade(P), D=Site.Street, L=Site.Length;
        Lots.Emplace(P-FVector2D(10,L*.5+2.),P+FVector2D(10,L*.5+2.));
        auto Part=[&](FName Material,double X,double Y,double H,FVector Size,bool bSolid=false) {
            Box(Material,FVector(P+FVector2D(D*X,Y),Z+H),Size,bSolid);
        };
        Part(TEXT("Paving"),0,0,-.16,{17.,L+.9,.62},true);
        Part(Site.Stone,-3.0,0,2.05,{8.7,L,4.1},true);
        for (int32 Shop=0; Shop<4; ++Shop)
        {
            const double Y=L*((Shop+.5)/4.-.5);
            Part(Site.Glass,1.40,Y,2.13,{.22,L*.217,3.28},true);
            Part(TEXT("sky_amber"),1.62,Y,3.79,{.14,L*.209,.12});
        }
        for (int32 Pier=0; Pier<7; ++Pier)
            Part(Site.Stone,5.3,-L*.48+Pier*L*.16,2.04,{.64,.55,4.05},true);
        Part(Site.Stone,-.55,0,4.25,{13.1,L+1.1,.43},true);
        Part(TEXT("sky_pearl"),5.95,0,4.59,{.30,L+1.1,.38});
        Part(TEXT("sky_amber"),6.11,0,4.42,{.055,L+.92,.095});
        for (double Side : {-1.,1.})
        {
            AddStreetLight(FVector(P+FVector2D(D*4.35,Side*L*.25),Z+3.73),FLinearColor(1.,.74,.49),1020.f);
            const FVector2D Planter=P+FVector2D(D*7.4,Side*(L*.5-2.4));
            Box(Site.Stone,FVector(Planter,Z+.45),{1.65,3.3,.66},true);
            Model(TEXT("Coastal_CoconutPalm"),FVector(Planter,Z+.77),{5.5,5.9,7.2},Side*57.,false,115000);
        }
        Sign(Site.Sign,FVector(P+FVector2D(D*6.14,0),Z+4.56),.34,D>0. ? 0. : 180.);
    }
}

void ASailingMegaIsland::BuildBayfront()
{
    constexpr double DeckZ=1.8, Spacing=12., FirstX=156.;
    constexpr int32 Sections=32;
    FRandomStream Garden(65913);
    const auto& Promenade=Roads[5];
    BayLines=NewObject<UInstancedStaticMeshComponent>(this);
    BayLines->SetupAttachment(GetRootComponent());
    BayLines->SetMobility(EComponentMobility::Movable);
    BayLines->SetStaticMesh(Asset(TEXT("Cylinder")));
    BayLines->SetMaterial(0,Finish(TEXT("Timber")));
    BayLines->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    BayLines->SetCanEverAffectNavigation(false);
    BayLines->SetCullDistances(17500,22500);
    BayLines->RegisterComponent();
    for (int32 I=0; I<Sections; ++I)
    {
        const double X=FirstX+I*Spacing;
        const FVector2D A=BeachContour(X,1.25), B=BeachContour(X+Spacing,1.25);
        const FVector2D Along=(B-A).GetSafeNormal(), Land(-Along.Y,Along.X);
        const double Yaw=FMath::RadiansToDegrees(FMath::Atan2(Along.Y,Along.X));
        Bar(TEXT("Timber"),FVector(A,DeckZ),FVector(B,DeckZ),4.8,.29,true);
        Bar(TEXT("White"),FVector(A-Land*2.29,DeckZ-.16),FVector(B-Land*2.29,DeckZ-.16),.28,.50);
        const bool bPier=I==7 || I==20;
        if (!bPier)
        {
            Bar(TEXT("Rail"),FVector(A-Land*2.20,DeckZ+1.05),FVector(B-Land*2.20,DeckZ+1.05),.10,.09,true);
            Bar(TEXT("Rail"),FVector(A-Land*2.20,DeckZ+.55),FVector(B-Land*2.20,DeckZ+.55),.065,.065);
        }
        for (double F : {0.,.5})
        {
            const FVector2D Post=FMath::Lerp(A,B,F)-Land*2.2;
            Box(TEXT("Timber"),FVector(Post,DeckZ+.39),{.18,.18,1.37},true,Yaw,75000);
        }
        if (I%2==0)
        {
            const FVector2D Palm=(A+B)*.5+Land*Garden.FRandRange(5.,8.);
            const double H=Garden.FRandRange(7.5,12.6);
            Model(TEXT("Coastal_CoconutPalm"),FVector(Palm,BayGrade(Palm)-.15),{H*.83,H*.88,H},Garden.FRandRange(0.,360.),false,230000);
            const FVector2D Lamp=A+Land*2.08;
            Model(TEXT("StreetLamp"),FVector(Lamp,DeckZ+.14),{1.05,1.10,4.35},Yaw+90.,false,145000);
            Box(TEXT("LightWarm"),FVector(Lamp,DeckZ+4.34),{.52,.45,.17},false,Yaw,220000);
            AddStreetLight(FVector(Lamp,DeckZ+4.08),FLinearColor(1.,.69,.42),1320.f);
            if (I%4==0) Model(TEXT("Bench"),FVector((A+B)*.5+Land*1.55,DeckZ+.14),{2.1,.65,.91},Yaw,false,30000);
        }
        if (I==0 || I==17 || I==30)
        {
            // The three approaches pass between the hotel plots, graded to the existing path.
            const FVector* Join=Algo::MinElementBy(MakeArrayView(Promenade.Points,Promenade.Count),
                [X](const FVector& P){return FMath::Abs(P.X-X);});
            const FVector2D End(Join->X,Join->Y);
            FVector Previous(A+Land*2.,DeckZ+.01);
            for (int32 Step=1; Step<=16; ++Step)
            {
                const FVector2D XY=FMath::Lerp(A+Land*2.,End,Step/16.);
                const FVector Next(XY,BayGrade(XY)+.13);
                Bar(TEXT("Paving"),Previous,Next,3.15,.24,true);
                Previous=Next;
            }
        }
        if (!bPier) continue;
        const FVector2D Head=BeachContour(X+6.,-3.8);
        const FVector2D BeachEnd=(A+B)*.5-Land*2.2;
        Bar(TEXT("Timber"),FVector(BeachEnd,DeckZ),FVector(Head,VisitorDeckM-.155),2.45,.31,true);
        Bar(TEXT("Timber"),FVector(Head-Along*25.,VisitorDeckM-.155),FVector(Head+Along*25.,VisitorDeckM-.155),2.38,.31,true);
        for (double End : {-16.,21.})
            AddPierLadder(FVector(Head+Along*End-Land*1.19,VisitorDeckM),Land);
        for (int32 Berth=0; Berth<4; ++Berth)
        {
            const FVector2D Foot=Head+Along*(-20.+Berth*13.);
            Bar(TEXT("Timber"),FVector(Foot,VisitorDeckM-.13),FVector(Foot-Land*10.5,VisitorDeckM-.13),1.19,.26,true);
            Box(TEXT("Timber"),FVector(Foot-Land*9.8,VisitorDeckM-2.58),{.33,.35,5.9},true,Yaw);
            Model(TEXT("Bollard"),FVector(Foot-Land*6.6,VisitorDeckM),{.29,.29,.49},Yaw,false,36000);
            Box(TEXT("LightWarm"),FVector(Foot-Land*9.8,VisitorDeckM+.43),{.35,.34,.13},false,Yaw,190000);
            if (I==20 && Berth==2) continue;
            const bool bSail=(I==7 && Berth==1) || (I==20 && Berth==3);
            const bool bTender=!bSail && (I+Berth)%3==0;
            const double Length=bSail ? 11.75 : bTender ? 5.4+.45*Berth : 8.1+.75*Berth;
            const double Beam=Length*(bSail ? .49 : bTender ? .36 : .315);
            const FVector2D Position=Foot-Land*(Length*.57+1.6)+Along*(Beam*.5+1.05);
            MoorBoat(bSail ? TEXT("Coastal_Catamaran") : bTender ? TEXT("Workboat") : TEXT("Launch"),
                     {Position,Foot,-Land,{Length,Beam,Length*.24},Yaw+(Berth%2 ? 90. : -90.),bSail ? .70 : bTender ? .23 : .38,bSail});
        }
    }
    // Side ties along the long visitor jetties leave the player berths,
    // the service launch and the marked entrance channel free.
    const struct FVisitorBoat
    {
        const TCHAR* Mesh;
        double JettyX, Y, Yaw;
        FVector Size;
        double Draft, CleatHeight;
        bool bSailingYacht=false;
    } Visitors[]={
        {TEXT("MarinaCruiser"),-367.,-322.,90.,{10.24,3.14,4.01},.66,1.82},
        {TEXT("MarinaYacht"),-367.,-346.,-90.,{11.40,3.51,3.64},.78,1.46},
        {TEXT("MarinaMotorboat"),-146.,-322.,90.,{6.01,2.35,1.79},.40,1.12},
        {TEXT("Coastal_Catamaran"),-146.,-346.,-90.,{11.45,5.61,2.75},.70,0.,true}
    };
    for (const auto& Visitor : Visitors)
    {
        const FVector2D Cleat(Visitor.JettyX-1.85,Visitor.Y+5.4);
        const FVector2D Center(Visitor.JettyX-2.85-Visitor.Size.Y*.5,Visitor.Y);
        MoorBoat(Visitor.Mesh,{Center,Cleat,{0,-1},Visitor.Size,Visitor.Yaw,Visitor.Draft,
                              Visitor.bSailingYacht,Visitor.CleatHeight});
        Model(TEXT("Bollard"),FVector(Cleat,VisitorDeckM),{.32,.32,.42},0.,false,42000);
        Model(TEXT("Bollard"),FVector(Cleat-FVector2D(0,10.),VisitorDeckM),{.32,.32,.42},0.,false,42000);
    }
    BayLineSegments.Init(FTransform::Identity,BayBerths.Num()*2*RopeSegments);
    BayLines->AddInstances(BayLineSegments,false,false);
    BuildBayGardens();
}

void ASailingMegaIsland::MoorBoat(FName ModelName,const FBayBerth& Berth)
{
    UStaticMeshComponent* Boat=MovingMesh(ModelName,NAME_None,false);
    if (!Boat) return;
    Sailing::SetExplorerObstacle(*Boat);
    if (Berth.bSailingYacht)
    {
        // The authored cruising hull includes its bare mast, stays and lifelines.
        // Stow the mainsail in its sail cover along the boom when tied up.
        auto* Cover=NewObject<UStaticMeshComponent>(this);
        Cover->SetupAttachment(Boat);
        Cover->SetMobility(EComponentMobility::Movable);
        Cover->SetStaticMesh(Asset(TEXT("Cylinder")));
        Cover->SetMaterial(0,Finish(TEXT("Blue")));
        Cover->SetRelativeTransform(FTransform(FRotator(90.,0.,0.),{-114.,0.,330.},{.32,.38,5.72}));
        Cover->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Cover->SetCanEverAffectNavigation(false);
        Cover->RegisterComponent();
    }
    auto* Hull=NewObject<UBoxComponent>(this);
    Hull->SetupAttachment(GetRootComponent());
    Hull->SetMobility(EComponentMobility::Movable);
    Hull->SetBoxExtent(Berth.Size*FVector(39.,41.,19.));
    Hull->SetCollisionProfileName(TEXT("BlockAllDynamic"));
    Hull->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);
    Hull->SetCollisionResponseToChannel(ECC_Visibility,ECR_Ignore);
    Hull->SetGenerateOverlapEvents(false);
    Hull->SetCanEverAffectNavigation(false);
    Hull->RegisterComponent();
    BayBoats.Add(Boat);
    BayHulls.Add(Hull);
    BayBerths.Add(Berth);
}

void ASailingMegaIsland::BuildBayGardens()
{
    struct FGarden { FVector2D Center; double Width,Depth,Yaw; FName Stone; int32 Rooms; };
    const FGarden Courts[]={
        {{207,-455},54.,22.,-6.,TEXT("sky_pearl"),3}, {{293,-444},49.,26.,8.,TEXT("sky_shell"),2},
        {{411,-412},61.,23.,18.,TEXT("sky_pearl"),4}, {{483,-370},41.,19.,30.,TEXT("sky_shell"),2}
    };
    FRandomStream Plants(8389);
    for (const auto& Court : Courts)
    {
        const FRotator Facing(0,Court.Yaw,0);
        const double Z=BayGrade(Court.Center)+.22;
        const auto Point=[&](double X,double Y,double H){
            return FVector(Court.Center,Z)+Facing.RotateVector({X,Y,H});
        };
        const auto Part=[&](FName Mat,double X,double Y,double H,FVector Size,bool bSolid=false){
            Box(Mat,Point(X,Y,H),Size,bSolid,Court.Yaw);
        };
        const double W=Court.Width, D=Court.Depth;
        Part(Court.Stone,0,0,-.33,{W,D,.76},true);
        const double Length=W*.53, Width=D*.37, PoolX=-W*.12;
        Part(TEXT("sky_basin"),PoolX,-D*.16,.095,{Length,Width,.08});
        for (double Side : {-1.,1.})
        {
            Part(TEXT("sky_pearl"),PoolX+Side*(Length+.25)*.5,-D*.16,.18,{.28,Width+.52,.22},true);
            Part(TEXT("sky_pearl"),PoolX,-D*.16+Side*(Width+.25)*.5,.18,{Length,.28,.22},true);
        }
        for (int32 R=0; R<Court.Rooms; ++R)
        {
            const double X=(R-(Court.Rooms-1)*.5)*(W-.8)/Court.Rooms;
            const double Y=D*.36, Span=W/Court.Rooms-1.9;
            Part(Court.Stone,X,Y,1.68,{Span,3.4,3.28},true);
            Part(TEXT("sky_curtain_bronze"),X,Y-1.73,1.62,{Span-.7,.12,2.62});
            Part(TEXT("Timber"),X,Y-.95,3.44,{Span+1.1,6.9,.36},true);
            Part(TEXT("sky_amber"),X,Y-4.38,3.47,{Span+1.05,.12,.12});
            for (double Side : {-1.,1.}) Part(Court.Stone,X+Side*(Span*.46),Y-3.8,1.73,{.36,.36,3.37},true);
            Model(TEXT("CafeTable"),Point(X,Y-2.8,.08),{2.2,1.65,1.10},Court.Yaw,false,40000);
        }
        for (int32 I=0; I<3; ++I)
        {
            const double X=W*(.21+I*.095);
            Model(TEXT("Umbrella"),Point(X,-.16*D,.07),{3.75,3.65,2.9},Court.Yaw+I*35.,false,105000);
            for (double Side : {-1.,1.})
                Model(TEXT("Chair"),Point(X+Side*.8,-.16*D-1.22,.07),{.63,.66,.91},Court.Yaw+Side*16.,false,28000);
        }
        for (double Side : {-1.,1.})
        {
            const FVector Palm=Point(Side*W*.46,D*.1,.47);
            Part(Court.Stone,Side*W*.46,D*.1,.25,{2.6,3.7,.54},true);
            const double H=Plants.FRandRange(9.,12.5);
            Model(TEXT("Coastal_CoconutPalm"),Palm,{H*.87,H*.92,H},Plants.FRandRange(0.,360.),false,235000);
            AddStreetLight(Point(Side*W*.27,D*.27,3.10),FLinearColor(1.,.73,.47),1100.f);
        }
    }
    // Plant in groups of different canopy heights. Preserve the hotel
    // plots, pool decks and the three paved approaches from the promenade.
    for (int32 I=0; I<85; ++I)
    {
        const double X=Plants.FRandRange(155.,536.);
        const FVector2D Seed=BeachContour(X,2.)+FVector2D(0,Plants.FRandRange(9.,112.));
        for (int32 J=0; J<3; ++J)
        {
            const FVector2D P=Seed+FVector2D(Plants.FRandRange(-7.,7.),Plants.FRandRange(-5.,5.));
            if (FMath::Min3(FMath::Abs(P.X-156.),FMath::Abs(P.X-360.),FMath::Abs(P.X-516.))<7.) continue;
            if (Algo::FindByPredicate(Courts,[&](const FGarden& C){
                const FVector L=FRotator(0,C.Yaw,0).UnrotateVector(FVector(P-C.Center,0));
                return FMath::Abs(L.X)<C.Width*.5+3. && FMath::Abs(L.Y)<C.Depth*.5+3.;
            })) continue;
            if (Algo::FindByPredicate(Buildings,[&](const FBuilding& B){
                return FMath::Abs(P.X-B.Center.X)<B.Size.X*.5+3. && FMath::Abs(P.Y-B.Center.Y)<B.Size.Y*.5+3.;
            })) continue;
            const auto& Path=Roads[5];
            if (Algo::FindByPredicate(MakeArrayView(Path.Points,Path.Count),[&](const FVector& V){
                return FVector2D::DistSquared(P,FVector2D(V))<FMath::Square(Path.Width*.5+5.);
            })) continue;
            const bool Palm=(I+J)%3!=0;
            const double H=Palm ? Plants.FRandRange(6.,12.6) : Plants.FRandRange(4.5,10.8);
            Model(Palm ? TEXT("Coastal_CoconutPalm") : TEXT("Coastal_IslandTree02"),FVector(P,BayGrade(P)-.18),
                  {H*(Palm ? .85 : 1.18),H*(Palm ? .85 : 1.13),H},Plants.FRandRange(0.,360.),false,210000);
        }
    }
}

void ASailingMegaIsland::UpdateBayBoats(const ASailingYachtPawn& Yacht)
{
    if (BayBerths.IsEmpty() || CityTime<NextBayBoatUpdate) return;
    double DistanceSquared=DBL_MAX;
    for (const auto& Berth : BayBerths)
        DistanceSquared=FMath::Min(DistanceSquared,FVector2D::DistSquared(LastWorldFocus,Berth.Position));
    const bool bLines=DistanceSquared<FMath::Square(250.);
    NextBayBoatUpdate=CityTime+(bLines ? 0. : DistanceSquared<FMath::Square(900.) ? .09 : .32);
    if (BayLines->IsVisible()!=bLines) BayLines->SetVisibility(bLines);
    for (int32 I=0; I<BayBerths.Num(); ++I)
    {
        auto* Boat=BayBoats[I].Get();
        if (!Boat) continue;
        const auto& Berth=BayBerths[I];
        const FVector2D P=OriginM+Berth.Position;
        const double Phase=.32*CityTime+I*1.57;
        const FRotator Heading(0.,Berth.Yaw+.9*FMath::Sin(Phase),0.);
        const FVector2D Bow(Heading.Vector());
        const FVector2D Beam(-Bow.Y,Bow.X);
        const double H=Yacht.SurfaceHeightM(P);
        const double Pitch=FMath::RadiansToDegrees(FMath::Atan2(Yacht.SurfaceHeightM(P+Bow*3.)-H,3.));
        const double Roll=FMath::RadiansToDegrees(FMath::Atan2(Yacht.SurfaceHeightM(P+Beam)-H,1.));
        const FRotator Attitude(Pitch,Heading.Yaw,-Roll);
        if (Berth.bSailingYacht)
            Boat->SetWorldTransform(FTransform(Attitude,FVector(P,H)*100.,FVector(Berth.Size.X/11.2)));
        else
            Boat->SetWorldTransform(VehiclePose(*Boat,FVector(P,H-Berth.Draft)*100.,Berth.Size,Attitude));
        BayHulls[I]->SetWorldLocationAndRotation(FVector(P,H-Berth.Draft+Berth.Size.Z*.19)*100.,Attitude);
        if (!bLines) continue;
        for (int32 Line=0; Line<2; ++Line)
        {
            const bool bBow=Line==0;
            const FVector Anchor(Berth.Finger+Berth.Seaward*(bBow ? 1.3 : 9.7),VisitorDeckM+.11);
            const double TowardFinger=FVector2D::DotProduct(Berth.Finger-Berth.Position,Beam)>0. ? 1. : -1.;
            const double End=FVector2D::DotProduct(Bow,Berth.Seaward)>0. ? -1. : 1.;
            const double CleatZ=Berth.bSailingYacht ? Berth.Size.X*.118 :
                (Berth.CleatHeight>0. ? Berth.CleatHeight : Berth.Size.Z*.45)-Berth.Draft;
            const FVector Cleat=FVector(Berth.Position,H)+Attitude.RotateVector(
                FVector((bBow ? End : -End)*Berth.Size.X*.36,TowardFinger*Berth.Size.Y*.39,CleatZ));
            FVector A=Anchor;
            for (int32 S=0; S<RopeSegments; ++S)
            {
                const double T=double(S+1)/RopeSegments;
                const FVector B=FMath::Lerp(Anchor,Cleat,T)-FVector(0,0,.17*4.*T*(1.-T));
                BayLineSegments[(I*2+Line)*RopeSegments+S]=FTransform(
                    FQuat::FindBetweenNormals(FVector::UpVector,(B-A).GetSafeNormal()),(A+B)*50.,
                    {.031,.031,FVector::Distance(A,B)+.007});
                A=B;
            }
        }
    }
    if (bLines) BayLines->BatchUpdateInstancesTransforms(0,BayLineSegments,false,true,true);
}
