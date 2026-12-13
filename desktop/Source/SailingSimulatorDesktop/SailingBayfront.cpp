#include "SailingMegaIsland.h"
#include "SailingJetSki.h"
#include "SailingBodyCollision.h"
#include "SailingMooringComponent.h"

#include "Algo/Find.h"
#include "Algo/MinElement.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ProceduralMeshComponent.h"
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
            MountCeilingLamp(FVector(P+FVector2D(D*4.35,Side*L*.25),Z+4.03),1020.);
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
    constexpr double BoardwalkWidth=7., ApproachWidth=4.5;
    constexpr double PierWidth=4.2, HeadWidth=4.2, FingerWidth=2.4, FingerLength=9.3;
    constexpr int32 Sections=32;
    constexpr double DeckThickness=.29;
    FVector2D Shore[Sections+1], Across[Sections+1];
    for (int32 I=0; I<=Sections; ++I)
        Shore[I]=BeachContour(FirstX+I*Spacing,1.25);
    for (int32 I=0; I<=Sections; ++I)
    {
        const FVector2D Before=(Shore[I]-Shore[FMath::Max(0,I-1)]).GetSafeNormal();
        const FVector2D After=(Shore[FMath::Min(Sections,I+1)]-Shore[I]).GetSafeNormal();
        const FVector2D Bisector=(Before+After).GetSafeNormal();
        Across[I]=FVector2D(-Bisector.Y,Bisector.X)/FVector2D::DotProduct(Bisector,I==Sections ? Before : After);
    }
    TArray<FVector> DeckVertices, DeckNormals;
    TArray<FVector2D> DeckUV;
    TArray<int32> DeckTriangles;
    const auto DeckFace=[&](FVector A,FVector B,FVector C,FVector D)
    {
        const int32 Base=DeckVertices.Num();
        const FVector Normal=FVector::CrossProduct(C-A,B-A).GetSafeNormal();
        for (const FVector& P : {A,B,C,D})
        {
            DeckVertices.Add(P*100.);
            DeckNormals.Add(Normal);
            DeckUV.Add(FVector2D(P));
        }
        DeckTriangles.Append({Base,Base+1,Base+2,Base,Base+2,Base+3});
    };
    const FVector Down(0,0,-DeckThickness);
    FRandomStream Garden(65913);
    const auto& Promenade=Roads[5];

    for (int32 I=0; I<Sections; ++I)
    {
        const double X=FirstX+I*Spacing;
        const FVector2D A=Shore[I], B=Shore[I+1];
        const FVector2D Along=(B-A).GetSafeNormal(), Land(-Along.Y,Along.X);
        const double Yaw=FMath::RadiansToDegrees(FMath::Atan2(Along.Y,Along.X));
        // Mitered corners give the full width a continuous floor at each bend.
        const FVector2D AHalf=Across[I]*(BoardwalkWidth*.5), BHalf=Across[I+1]*(BoardwalkWidth*.5);
        const double Top=DeckZ+DeckThickness*.5;
        const FVector SeaA(A-AHalf,Top), LandA(A+AHalf,Top), SeaB(B-BHalf,Top), LandB(B+BHalf,Top);
        DeckFace(SeaA,LandA,LandB,SeaB);
        DeckFace(SeaA+Down,SeaB+Down,LandB+Down,LandA+Down);
        DeckFace(SeaA,SeaB,SeaB+Down,SeaA+Down);
        DeckFace(LandA,LandA+Down,LandB+Down,LandB);
        if (I==0) DeckFace(SeaA,SeaA+Down,LandA+Down,LandA);
        if (I==Sections-1) DeckFace(SeaB,LandB,LandB+Down,SeaB+Down);
        const double FasciaOffset=BoardwalkWidth*.5-.11;
        Bar(TEXT("White"),FVector(A-Across[I]*FasciaOffset,DeckZ-.16),FVector(B-Across[I+1]*FasciaOffset,DeckZ-.16),.28,.50);
        const double RailOffset=BoardwalkWidth*.5-.20;
        const FVector2D RailA=A-Across[I]*RailOffset, RailB=B-Across[I+1]*RailOffset;
        const bool bPier=I==7 || I==20;
        if (!bPier)
        {
            Bar(TEXT("Rail"),FVector(RailA,DeckZ+1.05),FVector(RailB,DeckZ+1.05),.10,.09,true);
            Bar(TEXT("Rail"),FVector(RailA,DeckZ+.55),FVector(RailB,DeckZ+.55),.065,.065);
        }
        for (double F : {0.,.5})
        {
            if (bPier && F==.5) continue;
            const FVector2D Post=FMath::Lerp(RailA,RailB,F);
            Box(TEXT("Timber"),FVector(Post,DeckZ+.39),{.18,.18,1.37},true,Yaw,75000);
        }
        if (I%2==0)
        {
            const FVector2D Palm=(A+B)*.5+Land*Garden.FRandRange(5.,8.);
            const double H=Garden.FRandRange(7.5,12.6);
            Model(TEXT("Coastal_CoconutPalm"),FVector(Palm,BayGrade(Palm)-.15),{H*.83,H*.88,H},Garden.FRandRange(0.,360.),false,230000);
            const FVector2D Lamp=A+Land*(BoardwalkWidth*.5-.32);
            Model(TEXT("StreetLamp"),FVector(Lamp,DeckZ+.14),{1.05,1.10,4.35},Yaw+90.,false,145000);
            AddStreetLight(FVector(Lamp,DeckZ+4.08),FLinearColor(1.,.69,.42),1320.f);
            if (I%4==0) Model(TEXT("Bench"),FVector((A+B)*.5+Land*(BoardwalkWidth*.5-.85),DeckZ+.14),{2.1,.65,.91},Yaw,false,30000);
        }
        if (I==0 || I==17 || I==30)
        {
            // The three approaches pass between the hotel plots, graded to the existing path.
            const FVector* Join=Algo::MinElementBy(MakeArrayView(Promenade.Points,Promenade.Count),
                [X](const FVector& P){return FMath::Abs(P.X-X);});
            const FVector2D End(Join->X,Join->Y);
            const FVector2D Start=A+Land*(BoardwalkWidth*.5-.4);
            FVector Previous(Start,DeckZ+.01);
            for (int32 Step=1; Step<=16; ++Step)
            {
                const FVector2D XY=FMath::Lerp(Start,End,Step/16.);
                const FVector Next(XY,BayGrade(XY)+.13);
                Bar(TEXT("Paving"),Previous,Next,ApproachWidth,.24,true);
                Previous=Next;
            }
        }
        if (!bPier) continue;
        const FVector2D Head=BeachContour(X+6.,-3.8);
        const FVector2D BeachEnd=(RailA+RailB)*.5;
        Bar(TEXT("Timber"),FVector(BeachEnd,DeckZ),FVector(Head+Land*(HeadWidth*.5-.2),VisitorDeckM-.155),PierWidth,.31,true);
        Bar(TEXT("Timber"),FVector(Head-Along*25.,VisitorDeckM-.155),FVector(Head+Along*25.,VisitorDeckM-.155),
            HeadWidth,.31,true,TEXT("ClimbablePierDeck"));
        for (int32 Berth=0; Berth<4; ++Berth)
        {
            const FVector2D Foot=Head+Along*(-20.+Berth*13.)-Land*(HeadWidth*.5);
            Bar(TEXT("Timber"),FVector(Foot,VisitorDeckM-.13),FVector(Foot-Land*FingerLength,VisitorDeckM-.13),
                FingerWidth,.26,true,TEXT("ClimbablePierDeck"));
            const FVector2D Edge=Foot+Along*(FingerWidth*.5-.28);
            const FVector2D NearCleat=Edge-Land*.85, FarCleat=Edge-Land*(FingerLength-1.3);
            const FVector2D Pile=Edge-Land*(FingerLength-.42);
            Box(TEXT("Timber"),FVector(Pile,VisitorDeckM-2.58),{.33,.35,5.9},true,Yaw);
            for (const FVector2D& Cleat : {NearCleat,FarCleat})
                Model(TEXT("Bollard"),FVector(Cleat,VisitorDeckM),{.29,.29,.49},Yaw,false,36000);
            Box(TEXT("LightWarm"),FVector(Pile,VisitorDeckM+.43),{.35,.34,.13},false,Yaw,190000);
            if (I==20 && Berth==2) continue;
            const bool bSail=(I==7 && Berth==1) || (I==20 && Berth==3);
            const bool bTender=!bSail && (I+Berth)%3==0;
            const double Length=bSail ? 11.75 : bTender ? 5.4+.45*Berth : 8.1+.75*Berth;
            const double Beam=Length*(bSail ? .49 : bTender ? .36 : .315);
            const FVector2D Position=Foot-Land*(Length*.57+.41)+Along*(Beam*.5+FingerWidth*.5+.455);
            MoorBoat(bSail ? TEXT("Coastal_Catamaran") : bTender ? TEXT("Workboat") : TEXT("Launch"),
                     {Position,NearCleat,FarCleat,-Land,{Length,Beam,Length*.24},Yaw+(Berth%2 ? 90. : -90.),bSail ? .70 : bTender ? .23 : .38,bSail});
        }
    }
    auto* Deck=NewObject<UProceduralMeshComponent>(this);
    Deck->SetupAttachment(GetRootComponent());
    Deck->SetMobility(EComponentMobility::Static);
    Deck->SetCollisionProfileName(TEXT("BlockAll"));
    Deck->SetCanEverAffectNavigation(false);
    Deck->CreateMeshSection_LinearColor(0,DeckVertices,DeckTriangles,DeckNormals,DeckUV,{},{},true);
    Deck->SetMaterial(0,Finish(TEXT("Timber")));
    Deck->RegisterComponent();
    // Side ties along the long visitor jetties leave the player berths,
    // the service launch and the marked entrance channel free.
    const struct FVisitorBoat
    {
        const TCHAR* Mesh;
        double JettyX, Side, Y, Yaw;
        FVector Size;
        double Draft, CleatHeight;
        bool bSailingYacht=false;
    } Visitors[]={
        {TEXT("MarinaCruiser"),WestVisitorPierX,-1.,-322.,90.,{10.24,3.14,4.01},.66,1.82},
        {TEXT("MarinaYacht"),WestVisitorPierX,1.,-351.,-90.,{11.40,3.51,3.64},.78,1.46},
        {TEXT("MarinaMotorboat"),EastVisitorPierX,-1.,-322.,90.,{6.01,2.35,1.79},.40,1.12},
        {TEXT("Coastal_Catamaran"),EastVisitorPierX,-1.,-346.,-90.,{11.45,5.61,2.75},.70,0.,true}
    };
    for (const auto& Visitor : Visitors)
    {
        const double EdgeX=Visitor.JettyX+Visitor.Side*VisitorPierWidthM*.5;
        const FVector2D NearCleat(EdgeX-Visitor.Side*.4,Visitor.Y+5.4), FarCleat=NearCleat-FVector2D(0.,10.);
        const FVector2D Center(EdgeX+Visitor.Side*(.6+Visitor.Size.Y*.5),Visitor.Y);
        MoorBoat(Visitor.Mesh,{Center,NearCleat,FarCleat,{0,-1},Visitor.Size,Visitor.Yaw,Visitor.Draft,
                              Visitor.bSailingYacht,Visitor.CleatHeight});
        for (const FVector2D& Cleat : {NearCleat,FarCleat})
            Model(TEXT("Bollard"),FVector(Cleat,VisitorDeckM),{.32,.32,.42},0.,false,42000);
    }
    BuildIslandBoatLines();
    BuildBayGardens();
}

void ASailingMegaIsland::BuildIslandBoatLines()
{
    BayLines=NewObject<UInstancedStaticMeshComponent>(this);
    BayLines->SetupAttachment(GetRootComponent());
    BayLines->SetMobility(EComponentMobility::Movable);
    BayLines->SetStaticMesh(Asset(TEXT("Cylinder")));
    BayLines->SetMaterial(0,Finish(TEXT("Timber")));
    BayLines->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    BayLines->SetCanEverAffectNavigation(false);
    BayLines->SetCullDistances(17500,22500);
    BayLines->RegisterComponent();
    BayLineSegments.Init(FTransform::Identity,BayBerths.Num()*2*RopeSegments);
    BayLines->AddInstances(BayLineSegments,false,false);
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

void ASailingMegaIsland::RegisterMotoryachts(ASailingYachtPawn& Yacht)
{
    BayMotoryachts.SetNum(BayBoats.Num());
    for (int32 I=0;I<BayBoats.Num();++I)
    {
        auto* Boat=BayBoats[I].Get();
        UStaticMesh* Mesh=Boat ? Boat->GetStaticMesh().Get() : nullptr;
        if (!Mesh) continue;
        const FName Name=Mesh->GetFName();
        if (Name!=TEXT("SM_MarinaYacht") && Name!=TEXT("SM_MarinaMotorboat") && Name!=TEXT("SM_Workboat")) continue;
        const auto& Berth=BayBerths[I];
        if (auto* Craft=Yacht.RegisterMotoryacht(Mesh,OriginM+Berth.Position,Berth.Yaw,Berth.Size,Berth.Draft))
        {
            BayMotoryachts[I]=Craft;
            BayBoats[I]=nullptr;
            Boat->DestroyComponent();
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
        auto* Craft=BayMotoryachts.IsValidIndex(I) ? BayMotoryachts[I].Get() : nullptr;
        if (!Boat && !IsValid(Craft)) continue;
        const auto& Berth=BayBerths[I];
        if (Craft && Craft->HasLeftBerth())
        {
            BayHulls[I]->SetWorldLocationAndRotation(Craft->GetActorLocation()+FVector(0,0,(Berth.Size.Z*.19-Berth.Draft)*100.),
                Craft->GetActorRotation());
            if (bLines)
                for (int32 Segment=0;Segment<2*RopeSegments;++Segment)
                    BayLineSegments[I*2*RopeSegments+Segment]=FTransform(FQuat::Identity,FVector::ZeroVector,FVector::ZeroVector);
            continue;
        }
        const FVector2D P=OriginM+Berth.Position;
        const double Phase=.32*CityTime+I*1.57;
        const FRotator Heading(0.,Berth.Yaw+.9*FMath::Sin(Phase),0.);
        const FVector2D Bow(Heading.Vector());
        const FVector2D Beam(-Bow.Y,Bow.X);
        const double H=Yacht.SurfaceHeightM(P);
        const double Pitch=FMath::RadiansToDegrees(FMath::Atan2(Yacht.SurfaceHeightM(P+Bow*3.)-H,3.));
        const double Roll=FMath::RadiansToDegrees(FMath::Atan2(Yacht.SurfaceHeightM(P+Beam)-H,1.));
        const FRotator Attitude(Pitch,Heading.Yaw,-Roll);
        if (Boat)
        {
            if (Berth.bSailingYacht)
                Boat->SetWorldTransform(FTransform(Attitude,FVector(P,H)*100.,FVector(Berth.Size.X/11.2)));
            else
                Boat->SetWorldTransform(VehiclePose(*Boat,FVector(P,H-Berth.Draft)*100.,Berth.Size,Attitude));
        }
        BayHulls[I]->SetWorldLocationAndRotation(FVector(P,H-Berth.Draft+Berth.Size.Z*.19)*100.,Attitude);
        if (!bLines) continue;
        for (int32 Line=0; Line<2; ++Line)
        {
            const bool bBow=Line==0;
            const FVector Anchor(bBow ? Berth.NearCleat : Berth.FarCleat,VisitorDeckM+.11);
            const double TowardFinger=FVector2D::DotProduct(Berth.NearCleat-Berth.Position,Beam)>0. ? 1. : -1.;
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
