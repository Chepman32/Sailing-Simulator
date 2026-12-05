#include "SailingHarbourFX.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "SailingMegaIsland.h"
#include "SailingPlume.h"
#include "SailingTrial.h"
#include "SailingWeather.h"

using namespace Sailing::Meridian;

namespace
{
FVector AboveGround(FVector2D P,double Height) { return FVector(P,SampleCoast(OriginM+P).GroundM+Height); }
}

UPointLightComponent* USailingHarbourFX::Lamp(FVector Position,FLinearColor Color,float Range)
{
    auto* Light=NewObject<UPointLightComponent>(GetOwner());
    Light->SetupAttachment(this);
    Light->SetRelativeLocation(Position*100.);
    Light->SetLightColor(Color);
    Light->SetAttenuationRadius(Range);
    Light->SetCastShadows(false);
    Light->SetIntensity(0.f);
    Light->RegisterComponent();
    return Light;
}

void USailingHarbourFX::Prepare()
{
    ExhaustVolume=NewObject<USailingPlume>(GetOwner(),TEXT("RoadExhaust"));
    ExhaustVolume->RegisterComponent();
    SetCollisionProfileName(TEXT("NoCollision"));
    SetCanEverAffectNavigation(false);
    SetCastShadow(false);
    SetVisibleInRayTracing(false);
    SetAffectDynamicIndirectLighting(false);
    SetAffectDistanceFieldLighting(false);
    bReceivesDecals=false;
    auto* Material=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/MegaIsland/Materials/M_HarbourParticles"));
    if (!ensure(Material)) return;
    Particles.SetNum(Capacity);
    DrawOrder.Reserve(Capacity);
    Vertices.Init(FVector::ZeroVector,Capacity*4);
    Colors.Init(FLinearColor::Transparent,Capacity*4);
    TArray<int32> Faces;
    Faces.Reserve(Capacity*6);
    UVs.Reserve(Capacity*4);
    for (int32 I=0; I<Capacity; ++I)
    {
        const int32 J=4*I;
        Faces.Append({J,J+1,J+2,J+1,J+3,J+2});
        UVs.Append({{0,1},{1,1},{0,0},{1,0}});
    }
    CreateMeshSection_LinearColor(0,Vertices,Faces,{},UVs,Colors,{},false,false);
    SetMaterial(0,Material);
    for (int32 I=0; I<2; ++I)
    {
        Stack[I]=AboveGround(Chimneys[I],I==0 ? 20.9 : 18.9);
        Fire[I]=AboveGround(Braziers[I],.94);
        Lights.Add(Lamp(Fire[I]+FVector(0,0,.30),{1.,.32,.062},1020.));
    }
    Weld=AboveGround(WeldingBench,1.24);
    Lights.Add(Lamp(Weld+FVector(0,0,.07),{.42,.68,1.},700.));
    SetVisibility(false);
}

void USailingHarbourFX::Emit(EKind Kind,FVector P,FVector V,float Life,float Width,float Height,float Alpha)
{
    for (int32 I=0; I<Limit; ++I)
    {
        const int32 Slot=Cursor;
        Cursor=(Cursor+1)%Limit;
        auto& M=Particles[Slot];
        if (M.Age<M.Lifetime) continue;
        M={Kind,P,V,0.f,Life,Width,Height,Alpha,Random.FRand()};
        return;
    }
}

void USailingHarbourFX::Machinery(double Dt)
{
    for (int32 I=0; I<2; ++I)
    {
        if (FVector::DistSquared2D(Eye,Stack[I])>FMath::Square(1150.)) continue;
        StackDebt[I]+=Dt*(I==0 ? 5.6 : 4.0)*(.92+.26*FMath::Sin(Time*.90+I))*Quality;
        while (StackDebt[I]>=1.)
        {
            --StackDebt[I];
            const FVector Jitter(Random.FRandRange(-.35,.35),Random.FRandRange(-.35,.35),0.);
            const float W=Random.FRandRange(1.0f,1.45f);
            Emit(I==0 ? EKind::Smoke : EKind::Spray,Stack[I]+Jitter,Wind*.09+FVector(0,0,Random.FRandRange(3.5f,5.2f)),
                Random.FRandRange(6.5,9.8),W,W*1.1f,I==0 ? .62f : .46f);
        }
    }
    const double R=FVector::DistSquared(Eye,Weld);
    // A short bead, a pause to reposition the tool, then an irregular series of strikes.
    const double Phase=FMath::Fmod(Time,7.4);
    const bool bWork=R<FMath::Square(155.) && ((Phase>.35 && Phase<2.45) || (Phase>3.2 && Phase<4.1));
    const double Flicker=.62+.38*FMath::Sin(Time*82.)*FMath::Sin(Time*113.);
    ArcPower=bWork ? Flicker : 0.;
    Lights[2]->SetIntensity(bWork && R<FMath::Square(37.) ? 7600.*Flicker : 0.);
    if (!bWork) { WeldDebt=0; return; }
    WeldDebt+=Dt*29.*Flicker*Quality;
    while (WeldDebt>=1.)
    {
        --WeldDebt;
        const FVector P=Weld+FVector(.052*FMath::Sin(Time*1.7),0.,.018);
        const double Phi=Random.FRand()*2.*PI;
        const double Speed=Random.FRandRange(.6,3.6);
        Emit(EKind::Spark,P,{Speed*FMath::Cos(Phi),Speed*FMath::Sin(Phi),Random.FRandRange(.5,3.9)},
            Random.FRandRange(.25,.66),.016,.088,1.f);
        if (Random.FRand()<.32) Emit(EKind::Arc,P,{},.065,.23,.24,.83);
        if (Random.FRand()<.12) Emit(EKind::Smoke,P+FVector(0,0,.06),Wind*.04+FVector(0,0,.85),1.9,.09,.12,.39);
    }
}

void USailingHarbourFX::Fires(double Dt)
{
    for (int32 I=0; I<2; ++I)
    {
        const double R=FVector::DistSquared(Eye,Fire[I]);
        const float Fuel=1.f-.77f*Rain;
        const double Flicker=.85+.10*FMath::Sin(Time*13.+I)+.09*FMath::Sin(Time*21.3+I*8.);
        Lights[I]->SetIntensity(R<FMath::Square(38.) ? Fuel*Flicker*(860.+Night*500.) : 0.);
        if (R>FMath::Square(170.)) continue;
        if (Rain>.28f && Random.FRand()<1.-FMath::Exp(-Dt*Rain*4.*Quality))
            Emit(EKind::Spray,Fire[I]+FVector(0,0,.18),Wind*.06+FVector(0,0,1.65),.53,.13,.19,.38);
        FireDebt[I]+=Dt*24.*Quality*Fuel*Flicker;
        while (FireDebt[I]>=1.)
        {
            --FireDebt[I];
            const FVector P=Fire[I]+FVector(Random.FRandRange(-.26,.26),Random.FRandRange(-.21,.21),.13);
            const float Size=Random.FRandRange(.19,.34);
            Emit(EKind::Flame,P,Wind*.045+FVector(0,0,Random.FRandRange(.49,.94)),Random.FRandRange(.36,.74),
                Size,Size*Random.FRandRange(1.46,2.02)*Fuel,.82);
            if (Random.FRand()<.15) Emit(EKind::Spark,P,Wind*.05+FVector(0,0,Random.FRandRange(2.,3.8)),
                Random.FRandRange(.36,.82),.014,.039,.76);
            if (Random.FRand()<.20) Emit(EKind::Smoke,P+FVector(0,0,.27),Wind*.05+FVector(0,0,.93),2.6,.17,.21,.34);
        }
    }
}

void USailingHarbourFX::WheelTrail(FVector WorldCm,FVector Heading,double Speed,bool bLoose,float Seconds)
{
    if (!bNear || Speed<1.2 || Seconds<=0) return;
    const FVector P=FVector(LocalXY(WorldCm),WorldCm.Z*.01);
    if (FVector::DistSquared(Eye,P)>FMath::Square(125.)) return;
    const bool bWet=Film>.32f;
    const double Rate=FMath::Min(19.,Speed*1.6)*(bWet ? Film : (bLoose ? 1. : .085)*(1.-Film));
    if (Random.FRand()>=1.-FMath::Exp(-Seconds*Rate*Quality)) return;
    const FVector Side=FVector::CrossProduct(FVector::UpVector,Heading.GetSafeNormal2D())*(Random.FRand()>.5 ? .82 : -.82);
    const FVector Tire=P-1.55*Heading+Side+FVector(0,0,.13);
    const double Width=bWet ? .16 : .29;
    Emit(bWet ? EKind::Spray : EKind::Dust,Tire,-Heading*Speed*.13+Side*.48+FVector(0,0,bWet ? .8 : .56),
        bWet ? .77 : 2.15,Width,Width*.78,bWet ? .58 : .55);
}

void USailingHarbourFX::RotorWash(FVector ContactCm,double ClearanceM,bool bWater,float Seconds)
{
    if (!bNear || ClearanceM<0. || ClearanceM>=7.) return;
    const double Power=1.-FMath::SmoothStep(.8,7.,ClearanceM);
    if (Random.FRand()>=1.-FMath::Exp(-Seconds*22.*Power*Quality)) return;
    const double Angle=Random.FRand()*2.*PI;
    const FVector Out(FMath::Cos(Angle),FMath::Sin(Angle),0.);
    const FVector Center(LocalXY(ContactCm),ContactCm.Z*.01+.05);
    const bool bMist=bWater || Film>.32;
    Emit(bMist ? EKind::Spray : EKind::Dust,Center+Out*(.5+.22*ClearanceM),Out*(1.8+Power*2.5)+FVector(0,0,.63),
        bMist ? .48 : 1.2,.19,.12,bMist ? .48 : .30);
}

void USailingHarbourFX::Exhaust(USceneComponent& Vehicle,FVector Tailpipe,FVector Heading,double Speed,float Seconds)
{
    if (!bNear || !ExhaustVolume || FVector::DistSquared(Tailpipe,At(Eye))>FMath::Square(4200.)) return;
    const double Rate=(4.5+FMath::Min(6.,Speed*.33))*Quality;
    if (Random.FRand()>=1.-FMath::Exp(-Seconds*Rate)) return;
    const FVector Drift=-Heading*28.+FVector(0.,0.,13.);
    ExhaustVolume->Emit(Tailpipe-Heading*25.,Drift,Random.FRandRange(6.f,9.f),.32f,
        .51f,FLinearColor(.27f,.29f,.31f),&Vehicle);
}

void USailingHarbourFX::Surf(const ASailingYachtPawn& Yacht)
{
    if (Time<NextSurf) return;
    NextSurf=Time+.16;
    for (int32 I=0; I<2; ++I)
    {
        const FVector2D Head=(I==0 ? Breakwaters[0].End : Breakwaters[1].Start)-FVector2D(0.,4.3);
        if (FVector2D::DistSquared(FVector2D(Eye),Head)>FMath::Square(750.)) continue;
        const double Water=Yacht.SurfaceHeightM(OriginM+Head);
        const double Rise=(Water-LastWave[I])/.16;
        LastWave[I]=Water;
        if (Water<.07 || Rise<.09 || Time-LastSplash[I]<1.55) continue;
        LastSplash[I]=Time;
        const double Energy=FMath::Clamp(.43+Water*.55+Rise*.40,.54,2.8);
        const int32 Count=FMath::RoundToInt(Quality*(4.+Energy*3.));
        for (int32 J=0; J<Count; ++J)
        {
            const FVector P(Head+FVector2D(Random.FRandRange(-2.0,2.0),Random.FRandRange(-.7,.7)),Water+.08);
            Emit(EKind::Spray,P,Wind*.12+FVector(Random.FRandRange(-1.6,1.6),-.65,Energy*Random.FRandRange(2.8,4.3)),
                Random.FRandRange(.64,1.65),.35+Energy*.24,.56+Energy*.23,.79);
        }
    }
}

void USailingHarbourFX::RainHits(const ASailingYachtPawn& Yacht,double Dt)
{
    if (Rain<.045 || Eye.Z<1.1 || Eye.Z>190.) return;
    RainDebt+=Dt*Rain*Quality*68.;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(HarbourRain),true,&Yacht);
    while (RainDebt>=1.)
    {
        --RainDebt;
        const FVector Start=At(Eye)+FVector(Random.FRandRange(-1120,1120),Random.FRandRange(-1120,1120),690.);
        FHitResult Surface;
        if (!GetWorld()->LineTraceSingleByChannel(Surface,Start,Start-FVector(0,0,2200.),ECC_Visibility,Query) ||
            Surface.ImpactNormal.Z<.85 || Surface.ImpactPoint.Z<110. ||
            Yacht.Meridian()->UnderRoof(Surface.ImpactPoint+FVector(0,0,10.))) continue;
        const FVector Point(LocalXY(Surface.ImpactPoint),Surface.ImpactPoint.Z*.01+.018);
        const float R=Random.FRandRange(.08,.18);
        Emit(EKind::RainRing,Point,{},Random.FRandRange(.24,.46),R,R,.72);
        if (Random.FRand()<.20) Emit(EKind::Spray,Point+FVector(0,0,.04),{0,0,.54},.19,.024,.07,.48);
    }
}

void USailingHarbourFX::Draw(const FRotator& View,float Dt)
{
    DrawOrder.Reset();
    for (int32 I=0; I<Limit; ++I)
    {
        auto& M=Particles[I];
        if (M.Age>=M.Lifetime) continue;
        M.Age+=Dt;
        if (M.Age>=M.Lifetime) continue;
        const bool bStack=M.Lifetime>5;
        const float T=M.Age/M.Lifetime;
        if (M.Kind==EKind::Smoke || M.Kind==EKind::Dust || (M.Kind==EKind::Spray && bStack))
        {
            const float Drift=bStack ? .69f : M.Kind==EKind::Dust ? .24f : .19f;
            const FVector Flow=Wind*Drift+FVector(.23*FMath::Cos(M.Seed*19.+M.Age*2.),
                .37*FMath::Sin(M.Seed*32.+M.Age*1.7),bStack ? 1.8-.74*T : .34);
            M.Velocity+=(Flow-M.Velocity)*(1.-FMath::Exp(-Dt*(bStack ? .54 : 1.35)));
        }
        else if (M.Kind==EKind::Spark || M.Kind==EKind::Spray)
        {
            M.Velocity+=FVector(0,0,M.Kind==EKind::Spark ? -8.8 : -5.8)*Dt;
            M.Velocity+=FVector(Wind.X*.22-M.Velocity.X,Wind.Y*.22-M.Velocity.Y,0)*(.56*Dt);
        }
        M.Position+=M.Velocity*Dt;
        DrawOrder.Add(I);
    }
    const bool bVisible=!DrawOrder.IsEmpty();
    SetVisibility(bVisible);
    if (!bVisible) return;
    DrawOrder.Sort([&](int32 A,int32 B){return FVector::DistSquared(Particles[A].Position,Eye)>FVector::DistSquared(Particles[B].Position,Eye);});
    const FRotationMatrix Basis(View);
    const FVector Right=Basis.GetUnitAxis(EAxis::Y), Up=Basis.GetUnitAxis(EAxis::Z), Forward=Basis.GetUnitAxis(EAxis::X);
    for (int32 I=0; I<Capacity; ++I)
    {
        const int32 V=4*I;
        if (!DrawOrder.IsValidIndex(I))
        {
            for (int32 J=0; J<4; ++J) Vertices[V+J]=Eye*100.;
            continue;
        }
        const auto& M=Particles[DrawOrder[I]];
        const float T=M.Age/M.Lifetime;
        const float Growth=M.Kind<=EKind::Spray ? .64f+2.55f*T : M.Kind==EKind::Flame ? 1.13f-.39f*T : 1.f;
        FVector X=Right, Y=Up;
        if (M.Kind==EKind::RainRing) { X=FVector::ForwardVector; Y=FVector::RightVector; }
        else if (M.Kind==EKind::Spark)
        {
            const FVector Projected=M.Velocity-Forward*FVector::DotProduct(M.Velocity,Forward);
            if (Projected.SizeSquared()>.002) { Y=Projected.GetSafeNormal(); X=FVector::CrossProduct(Y,Forward).GetSafeNormal(); }
        }
        else if (M.Kind<=EKind::Spray)
        {
            const double Angle=M.Seed*4.2+T*(M.Seed-.5);
            X=Right*FMath::Cos(Angle)+Up*FMath::Sin(Angle);
            Y=Up*FMath::Cos(Angle)-Right*FMath::Sin(Angle);
        }
        X*=M.Radius*Growth; Y*=M.Height*Growth;
        Vertices[V]=(M.Position-X-Y)*100.; Vertices[V+1]=(M.Position+X-Y)*100.;
        Vertices[V+2]=(M.Position-X+Y)*100.; Vertices[V+3]=(M.Position+X+Y)*100.;
        const float Alpha=M.Alpha*FMath::SmoothStep(0.f,.075f,T)*(1.-FMath::SmoothStep(.50f,1.f,T));
        const FLinearColor Color(float(M.Kind)/6.f,M.Seed,T,Alpha);
        for (int32 J=0; J<4; ++J) Colors[V+J]=Color;
    }
    UpdateMeshSection_LinearColor(0,Vertices,{},UVs,Colors,{},false);
}

void USailingHarbourFX::Advance(const ASailingYachtPawn& Yacht,const ASailingWeather& Weather,float Seconds)
{
    if (ExhaustVolume) ExhaustVolume->Advance(FMath::Min(Seconds,.15f));
    auto* Controller=GetWorld()->GetFirstPlayerController();
    if (Particles.IsEmpty() || !Controller || !Controller->PlayerCameraManager) return;
    const FVector WorldEye=Controller->PlayerCameraManager->GetCameraLocation();
    Eye=FVector(LocalXY(WorldEye),WorldEye.Z*.01);
    const bool bInRange=FVector2D(Eye).SizeSquared()<FMath::Square(1540.) && Eye.Z>-.1;
    if (!bInRange)
    {
        if (bNear)
        {
            for (auto& Particle : Particles) Particle.Lifetime=0;
            for (const auto& Light : Lights) Light->SetIntensity(0.f);
            DrawOrder.Reset();
            SetVisibility(false);
        }
        bNear=false;
        return;
    }
    bNear=true;
    const double Dt=FMath::Clamp(double(Seconds),0.,.1);
    Time+=Dt;
    Rain=Weather.Rainfall();
    Film=Weather.Wetness();
    Night=Weather.NightWeight();
    Quality=Weather.QualityLevel()>=2 ? 1.f : Weather.QualityLevel()==1 ? .68f : .43f;
    const int32 NewLimit=FMath::RoundToInt(Capacity*Quality);
    for (int32 I=NewLimit; I<Limit; ++I) Particles[I].Lifetime=0;
    Limit=NewLimit;
    Cursor%=Limit;
    const auto Sea=Yacht.SeaFrame();
    Wind=Sailing::TrueWind(Sea.TimeS,Sea.Scale);
    Machinery(Dt);
    Fires(Dt);
    Surf(Yacht);
    RainHits(Yacht,Dt);
    Draw(Controller->PlayerCameraManager->GetCameraRotation(),Dt);
}
