#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "SailingArchipelago.h"
#include "SailingIslandCoast.h"
#include "SailingPhysics.h"
#include "SailingSpray.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingWaterContacts, "Sailing.Sea.WaterContacts",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSailingWaterContacts::RunTest(const FString&)
{
    constexpr double Epsilon=.00001;
    // Sample ahead of the first divergent far-field crest. The shoulder should
    // lift the water just outside the chine even with the waterjet throttled off.
    Sailing::FTrafficTrail Ski;
    Ski.LengthM=3.15f;
    Ski.BeamM=1.16f;
    Ski.Record({0.,0.},{1.,0.},12.f,0.f,0.f);
    const FVector2D Flank(2.,.68);
    const auto Lift=Ski.At(Flank,0.f);
    TestTrue(TEXT("A coasting ski sheds a ridge beyond its beam"), Lift.HeightM>.07);
    TestEqual(TEXT("The opposing bow shoulder has the same height"), Lift.HeightM,
        Ski.At({Flank.X,-Flank.Y},0.f).HeightM,1.e-7);
    TestTrue(TEXT("The ridge draws water from a neighbouring trough"), Ski.At({2.,1.12},0.f).HeightM<-.015);
    for (const FVector2D Axis : {FVector2D(1.,0.), FVector2D(0.,1.)})
        TestEqual(TEXT("Near-field slopes match the actual water displacement"),
            FVector2D::DotProduct(Lift.Gradient,Axis),
            (Ski.At(Flank+Epsilon*Axis,0.f).HeightM-Ski.At(Flank-Epsilon*Axis,0.f).HeightM)/(2*Epsilon),1.e-6);
    Ski.bTwinHull=true;
    TestEqual(TEXT("The catamaran's own pair of shoulders is not doubled"), Ski.At(Flank,0.f).HeightM,0.);
    Ski.bTwinHull=false;
    auto Riding=Ski;
    Ski.Record({6.,0.},{1.,0.},12.f,0.f,.5f,0.f);
    Riding.Record({6.,0.},{1.,0.},12.f,0.f,.5f);
    const FVector2D AirborneBow=Flank+FVector2D(6.,0.);
    TestEqual(TEXT("Airborne hulls stop generating a bow ridge"),Ski.At(AirborneBow,.5f).HeightM,0.);
    const FVector2D OldWave(2.4,1.30);
    TestTrue(TEXT("A wave already in the water survives take-off"),
        FMath::Abs(Ski.At(OldWave,.5f).HeightM)>.01);
    TestEqual(TEXT("Changes in contact affect only newly emitted waves"),
        Ski.At(OldWave,.5f).HeightM,Riding.At(OldWave,.5f).HeightM,1.e-6);

    Sailing::FWaterImpacts Steps;
    Steps.Emit({0,0},0.f,.034f);
    const auto Trail=Steps.At({1.06,0},1.);
    TestTrue(TEXT("A shorter ripple follows the main wading ring"), Trail.HeightM>.002);
    TestTrue(TEXT("The first crest outruns the trailing ring"), Steps.At({1.59,0},1.).HeightM>.01);
    TestEqual(TEXT("The changing ripple height agrees with its water velocity"), Trail.SurfaceRiseMps,
        (Steps.At({1.06,0},1.+Epsilon).HeightM-Steps.At({1.06,0},1.-Epsilon).HeightM)/(2*Epsilon),1.e-6);
    TestEqual(TEXT("A footfall dies out sooner than a large splash"), Steps.At({7.9,0},5.).HeightM,0.);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCrossingWake, "Sailing.Sea.CrossingWake",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSailingCrossingWake::RunTest(const FString&)
{
    Sailing::FTrafficWater Traffic;
    auto& Ski=Traffic.Trails[3];
    Ski.LengthM=3.15f;
    Ski.BeamM=1.16f;
    Ski.Record({0.,0.},{1.,0.},12.f,0.f,0.f);
    const FVector2D Stem(2.,.82);
    const Sailing::FSeaFrame Calm{0.f,0.f};
    const auto NearBow=Sailing::SampleBowSea(Stem,Calm,false,Traffic);
    const auto FarBow=Sailing::SampleBowSea(Stem+FVector2D(0.,3.86),Calm,false,Traffic);
    const double Closing=NearBow.SurfaceRiseMps+4.*NearBow.Gradient.X;
    TestTrue(TEXT("A passing shoulder reaches the near pontoon first"),
        NearBow.HeightM>.10 && FarBow.HeightM==0. && Closing>.48);
    TestTrue(TEXT("Only the loaded stem sheds the stronger sheet"),
        Sailing::BowSheet(4.,Closing,.20-NearBow.HeightM)>Sailing::BowSheet(4.,0.,.20));
    TestEqual(TEXT("Following the crest at its own speed cancels the encounter"),
        NearBow.SurfaceRiseMps+12.*NearBow.Gradient.X,0.,1.e-6);

    auto& Own=Traffic.Trails[2];
    Own.LengthM=11.2f;
    Own.BeamM=4.65f;
    Own.bTwinHull=true;
    Own.Record(Stem+FVector2D(5.,-1.),{1.,0.},5.f,0.f,0.f);
    TestTrue(TEXT("The yacht wake remains visible to other users of the water surface"),
        FMath::Abs(Traffic.At(Stem,0.f).HeightM-NearBow.HeightM)>.01);
    const auto Incident=Sailing::SampleBowSea(Stem,Calm,false,Traffic);
    TestTrue(TEXT("The yacht cannot trigger spray from its own pressure wave"),
        Incident.HeightM==NearBow.HeightM && Incident.Gradient==NearBow.Gradient &&
        Incident.SurfaceRiseMps==NearBow.SurfaceRiseMps);

    const FVector2D Pier=Sailing::Meridian::OriginM+Sailing::Islands::FirstStop(EMeridianService::Port).Pier();
    const Sailing::FSeaFrame Storm{8.f,Sailing::HurricaneSeaScale};
    Ski.Record(Pier-Stem,{1.,0.},12.f,0.f,Storm.TimeS);
    const double Wake=Ski.At(Pier,Storm.TimeS).HeightM;
    const auto Sheltered=Sailing::SampleBowSea(Pier,Storm,true,Traffic);
    TestTrue(TEXT("The incident wake reaches the sheltered sample"),Wake>.10);
    TestEqual(TEXT("The pier limits the combined swell and wake exactly once"),
        Sheltered.HeightM,Sailing::SeaHeight(Pier,Storm,true,Wake),1.e-6);
    TestTrue(TEXT("Bow contact stays below the pier deck"),FMath::Abs(Sheltered.HeightM)<.28);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingWakeTurn, "Sailing.Sea.WakeTurn",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSailingWakeTurn::RunTest(const FString&)
{
    Sailing::FTrafficTrail Turn;
    Turn.LengthM=2.4f;
    Turn.BeamM=1.f;
    auto Straight=Turn;
    for (int32 I=0; I<=525; ++I)
    {
        const double T=I/60.;
        Straight.Record({20.*T,0.},{1.,0.},20.f,1.f,T);
        if (I<=94)
        {
            // A 20 m/s ski turns through a quarter circle at one radian per second.
            const double X=FMath::Cos(T), Y=FMath::Sin(T);
            Turn.Record({20.*X,20.*Y},{-Y,X},20.f,1.f,T);
        }
    }
    TestEqual(TEXT("Straight travel retains the full 7.5 s sampled history"),
        Straight.Mark[0].B-Straight.Mark[Sailing::FTrafficTrail::Samples-1].B,7.5f,.001f);
    double Worst=0.;
    int32 Last=0;
    for (int32 I=1; I<Sailing::FTrafficTrail::Samples && Turn.Axis[I].A>0.f; ++I)
    {
        const auto A=Turn.Mark[I-1], B=Turn.Mark[I];
        const FVector2D Mid=.5*FVector2D(A.R+B.R,A.G+B.G);
        Worst=FMath::Max(Worst,20.-Mid.Size());
        Last=I;
    }
    TestTrue(TEXT("The first crest survives the entire turn"),Last>1 && Turn.Mark[Last].B==0.f);
    TestTrue(TEXT("The gravity-wave path stays within half a beam of the foamy arc"),Worst<.5);
    return true;
}
#endif
