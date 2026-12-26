#include "SailingWeather.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

namespace
{
constexpr int32 ClothSections=30, SmokeSections=40;
constexpr double PassInterval = 120., PassDuration=25.;
constexpr double ClosestApproach = 12.;
constexpr double LoopBegin=8., LoopDuration=8.8, LoopRadius=43.;
constexpr double FlightStationM=50.;
constexpr double BannerLiftM=70.;
double FlightSpeed(bool Stunt) { return Stunt ? UE_TWO_PI*LoopRadius/LoopDuration : 39.; }
TArray<int32> StripIndices(int32 Sections)
{
    TArray<int32> Indices;
    for (int32 I=0; I<Sections; ++I)
    {
        const int32 A=2*I;
        Indices.Append({A,A+1,A+2,A+2,A+1,A+3});
    }
    return Indices;
}
}

void ASailingWeather::PrepareAircraft()
{
    auto Prepare=[&](int32 Sections, UProceduralMeshComponent& Mesh, TArray<FVector>& Positions,TArray<FVector2D>& UVs,
                     const TArray<FLinearColor>& Colors) {
        Positions.SetNumZeroed(2*(Sections+1));
        for (int32 I=0; I<=Sections; ++I)
        {
            UVs.Emplace(double(I)/Sections,0.);
            UVs.Emplace(double(I)/Sections,1.);
        }
        Mesh.CreateMeshSection_LinearColor(0,Positions,StripIndices(Sections),{},UVs,Colors,{},false);
    };
    Prepare(ClothSections,*TowBanner,BannerVertices,BannerUVs,{});
    BannerNormals.SetNumUninitialized(BannerVertices.Num());
    SmokeColors.Init(FLinearColor::White,2*(SmokeSections+1));
    Prepare(SmokeSections,*DisplaySmoke,SmokeVertices,SmokeUVs,SmokeColors);
    // The two tow lines meet at the tail and tension the leading batten.
    TArray<FVector> Cord;
    Cord.SetNumZeroed(8);
    TArray<FLinearColor> CordPaint;
    CordPaint.Init(FLinearColor(.24,.19,.12),8);
    TowBanner->CreateMeshSection_LinearColor(1,Cord,{0,1,2,2,1,3,4,5,6,6,5,7},{},{},CordPaint,{},false);
}

FVector ASailingWeather::FlightPosition(double Age, bool Stunt) const
{
    double Along=(Age-ClosestApproach)*FlightSpeed(Stunt);
    double Lift=0.;
    if (Stunt)
    {
        const double Elapsed=FMath::Clamp(Age-LoopBegin,0.,LoopDuration);
        const double Angle=UE_TWO_PI*Elapsed/LoopDuration;
        Along=(Age-LoopBegin-Elapsed)*FlightSpeed(true)+LoopRadius*FMath::Sin(Angle);
        Lift=LoopRadius*(1.-FMath::Cos(Angle));
    }
    const double Station=FMath::Clamp(Along/FlightStationM+16.,0.,32.);
    const int32 I=FMath::Min(31,FMath::FloorToInt(Station));
    FVector P=FlightOrigin+FlightAxis*Along;
    P.Z=FMath::Lerp(FlightHeights[I],FlightHeights[I+1],Station-I)+Lift+1.5*FMath::Sin(Age*.15);
    return P;
}

void ASailingWeather::UpdateBanner(double Age)
{
    const FVector Tow=FlightPosition(Age,false)-4.8*FlightAxis;
    const FVector Nose=Tow-32.*FlightAxis-FVector(0,0,5.);
    for (int32 I=0; I<=ClothSections; ++I)
    {
        const double U=double(I)/ClothSections;
        const double Flutter=U*(1.1*FMath::Sin(13.*U-4.3*Age)+.38*FMath::Sin(24.*U-6.8*Age));
        FVector Top=Nose-FlightAxis*(46.*U)+FlightAcross*Flutter;
        Top.Z+=.42*Flutter-.75*U;
        BannerVertices[2*I]=Top*100.;
        BannerVertices[2*I+1]=(Top-FVector(0,0,7.4)+FlightAcross*(.33*Flutter))*100.;
    }
    for (int32 I=0; I<=ClothSections; ++I)
    {
        const FVector Along=BannerVertices[2*FMath::Min(I+1,ClothSections)]-BannerVertices[2*FMath::Max(0,I-1)];
        const FVector Down=BannerVertices[2*I+1]-BannerVertices[2*I];
        BannerNormals[2*I]=BannerNormals[2*I+1]=FVector::CrossProduct(Along,Down).GetSafeNormal();
    }
    TowBanner->UpdateMeshSection_LinearColor(0,BannerVertices,BannerNormals,BannerUVs,{},{});
    TArray<FVector> Cord;
    for (int32 I=0; I<2; ++I)
    {
        FVector A=Tow*100., B=BannerVertices[I], Width(0,0,5.);
        Cord.Append({A-Width,A+Width,B-Width,B+Width});
    }
    TowBanner->UpdateMeshSection_LinearColor(1,Cord,{},{},{},{});
}

void ASailingWeather::UpdateSmoke(double Age,const FVector& Eye)
{
    for (int32 I=0; I<=SmokeSections; ++I)
    {
        const double U=double(I)/SmokeSections, Elapsed=FMath::Min(Age,7.5)*U;
        const double Birth=Age-Elapsed;
        const FVector Tangent=FlightPosition(Birth+.02,true)-FlightPosition(Birth-.02,true);
        FVector P=FlightPosition(Birth,true)-Tangent.GetSafeNormal()*3.8;
        P+=FlightAcross*(Elapsed*(.84+.51*FMath::Sin(.85*Birth)));
        P.Z+=Elapsed*(.48+.33*FMath::Sin(1.7*Birth));
        const FVector Width=FVector::CrossProduct(Tangent,Eye*.01-P).GetSafeNormal()*(.48+.34*Elapsed);
        SmokeVertices[2*I]=(P-Width)*100.;
        SmokeVertices[2*I+1]=(P+Width)*100.;
        SmokeColors[2*I].A=SmokeColors[2*I+1].A=.84f*(1-U*U)*FMath::SmoothStep(0.,.6,Birth);
    }
    DisplaySmoke->UpdateMeshSection_LinearColor(0,SmokeVertices,{},SmokeUVs,SmokeColors,{});
}

void ASailingWeather::UpdateAircraft(float Time, const FVector& Eye)
{
    const int32 Pass=FMath::FloorToInt(Time/PassInterval);
    const double Age=Time-Pass*PassInterval;
    const bool Stunt=Pass%3==1, Banner=!Stunt;
    if (Pass!=FlightNumber || FVector::DistSquared2D(Eye*.01,FlightOrigin)>FMath::Square(600.))
    {
        FlightNumber=Pass;
        auto* Player=GetWorld()->GetFirstPlayerController();
        FlightAcross=Player->PlayerCameraManager->GetCameraRotation().Vector().GetSafeNormal2D();
        if (FlightAcross.IsNearlyZero()) FlightAcross=FVector::ForwardVector;
        FlightAxis=FVector::CrossProduct(FVector::UpVector,FlightAcross)*(Pass%2 ? -1. : 1.);
        FlightOrigin=Eye*.01+FlightAcross*(Stunt ? 150. : 126.);
        FCollisionQueryParams Query(SCENE_QUERY_STAT(SailingFlightClearance),false,this);
        for (int32 I=0; I<UE_ARRAY_COUNT(FlightHeights); ++I)
        {
            const FVector P=(FlightOrigin+FlightAxis*((I-16)*FlightStationM))*100.;
            FlightHeights[I]=FMath::Max(30.,Eye.Z*.01+24.);
            FHitResult Ground;
            if (GetWorld()->SweepSingleByChannel(Ground,FVector(P.X,P.Y,140000),FVector(P.X,P.Y,0),FQuat::Identity,
                ECC_WorldStatic,FCollisionShape::MakeSphere(3000.),Query))
                FlightHeights[I]=FMath::Max(FlightHeights[I],Ground.ImpactPoint.Z*.01+(Banner ? 34. : 20.));
            if (Banner) FlightHeights[I]+=BannerLiftM;
        }
        // Climb for a nearby roof, then descend again once the course is clear.
        for (int32 I=1;I<UE_ARRAY_COUNT(FlightHeights);++I) FlightHeights[I]=FMath::Max(FlightHeights[I],FlightHeights[I-1]-15.);
        for (int32 I=UE_ARRAY_COUNT(FlightHeights)-2;I>=0;--I) FlightHeights[I]=FMath::Max(FlightHeights[I],FlightHeights[I+1]-15.);
        if (Stunt)
            for (int32 I=0; I<UE_ARRAY_COUNT(StuntStations); ++I) StuntStations[I]=FlightPosition(.5*I,true);
    }
    const bool Visible=Age<PassDuration;
    Floatplane->SetVisibility(Visible && !Stunt);
    StuntPlane->SetVisibility(Visible && Stunt);
    TowBanner->SetVisibility(Visible && Banner);
    DisplaySmoke->SetVisibility(Visible && Stunt);
    PortWingLight->SetVisibility(Visible && NightWeight()>.12f);
    StarboardWingLight->SetVisibility(Visible && NightWeight()>.12f);
    if (Visible)
    {
        auto* Plane=Stunt ? StuntPlane.Get() : Floatplane.Get();
        const FVector P=FlightPosition(Age,Stunt);
        const FVector Direction=FlightPosition(Age+.02,Stunt)-FlightPosition(Age-.02,Stunt);
        const FVector Wing=FVector::CrossProduct(FVector::UpVector,FlightAxis);
        const FQuat Track=FRotationMatrix::MakeFromXY(Direction,Wing).ToQuat();
        const double Bank=Stunt ? 360.*FMath::SmoothStep(17.,20.,Age) : 4.*FMath::Sin(Age*.20);
        const FQuat Pose=Track*FQuat(FVector::ForwardVector,FMath::DegreesToRadians(Bank));
        Plane->SetWorldLocationAndRotation(P*100.,Pose);
        if (Plane->GetStaticMesh() && PortWingLight->IsVisible())
        {
            const FVector Tip=Pose.RotateVector(FVector::RightVector)*Plane->GetStaticMesh()->GetBounds().BoxExtent.Y*.97;
            PortWingLight->SetWorldLocation(P*100.-Tip);
            StarboardWingLight->SetWorldLocation(P*100.+Tip);
        }
        // Project the listener onto the flight path. Account for the climbing turn
        // as well as movement along the course since the plane appeared.
        const FVector ListenerM = Eye * .01;
        const double AbeamAge = ClosestApproach + FVector::DotProduct(ListenerM - FlightOrigin, FlightAxis) / FlightSpeed(Stunt);
        double ClosestAge=AbeamAge;
        if (Stunt)
        {
            // The flight path doubles back in the loop. Project onto each segment.
            double Best=MAX_dbl;
            for (int32 I=1; I<UE_ARRAY_COUNT(StuntStations); ++I)
            {
                const FVector A=StuntStations[I-1], AB=StuntStations[I]-A;
                const double U=FMath::Clamp(FVector::DotProduct(ListenerM-A,AB)/FMath::Max(.01,AB.SizeSquared()),0.,1.);
                const double D=FVector::DistSquared(ListenerM,A+U*AB);
                if (D<Best) { Best=D;ClosestAge=(I-1+U)*.5; }
            }
        }
        LowAircraft = FAircraftSound{P * 100., Pass, float(Age - ClosestAge),
            float(FVector::Dist(ListenerM, FlightPosition(ClosestAge, Stunt)))};
        if (Banner) UpdateBanner(Age);
        if (Stunt) UpdateSmoke(Age,Eye);
    }
    else LowAircraft.Reset();
    // Fixed world routes. The offshore crossing is already in progress when
    // the yacht leaves Skipper Cay and stays clear of the higher-angle pass.
    auto Cruise=[this,Time](UStaticMeshComponent& Plane, FName Track, FName Route,
                            FVector Midpoint, FVector Course, double InitialM)
    {
        constexpr double Speed=172., Length=38000.;
        const double Run=FMath::Fmod(Time*Speed+InitialM,Length);
        const FVector Jet=Midpoint+Course*(Run-Length*.5);
        Plane.SetWorldLocationAndRotation(Jet*100.,Course.Rotation());
        if (DistantSky)
        {
            DistantSky->SetVectorParameterValue(Track,FLinearColor(Jet.X,Jet.Y,Jet.Z,Run/Speed));
            DistantSky->SetVectorParameterValue(Route,FLinearColor(Course.X*Speed,Course.Y*Speed,Length/Speed));
        }
    };
    Cruise(*Airliner,TEXT("JetTrack"),TEXT("JetRoute"),{80.,-1250.,2700.},{.932327,.361615,0.},18400.);
    Cruise(*CrossingAirliner,TEXT("CrossingTrack"),TEXT("CrossingRoute"),{17200.,-3100.,3200.},{-.28,-.96,0.},9000.);
}
