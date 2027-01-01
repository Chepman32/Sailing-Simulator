#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "SailingFoamField.h"
#include "SailingSpray.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingPoweredWash,"Sailing.Sea.PoweredWash",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSailingPoweredWash::RunTest(const FString& Parameters)
{
    Sailing::FJetSkiMotion Drive;
    Drive.VelocityMps={13.,0.};
    Drive.YawRate=.9;
    const FVector2D BowSource=Sailing::SpraySourceM(Drive,{0.,0.},{1.,0.},.05);
    const FVector2D SternSource=Sailing::SpraySourceM(Drive,{0.,0.},{-1.,0.},.05);
    TestTrue(TEXT("Swept sources follow the bow and stern through a turn"),
        BowSource.Y<0. && SternSource.Y>0. &&
        ((BowSource+SternSource)*.5).Equals({-.65,0.},1.e-6));
    FRandomStream Random(3711);
    const auto Lift=[&](float Load,bool bJet)
    {
        Random.Reset();
        Sailing::FSprayPuff Sheet;
        Sheet.LaunchFromCraft(FVector::ZeroVector,FVector::RightVector,FVector::ForwardVector,
            FVector(13.,0.,0.),FVector::ZeroVector,0.f,Load,.5f,bJet,Random);
        return Sheet.VelocityMps.Z;
    };
    TestTrue(TEXT("The planing sheet stays below the re-entry fan and the jet runs low"),
        Lift(.76f,false)<Lift(1.f,false) && Lift(1.f,true)<Lift(1.f,false));
    const FVector2f Turn=Sailing::ChineSpray(Drive);
    TestTrue(TEXT("The outer chine carries the stronger fan in a starboard turn"),Turn.X>2.f*Turn.Y && Turn.Y>0.f);
    Drive.BowWet={1.,0.};
    const FVector2f Sheets=Sailing::ChineSpray(Drive);
    TestTrue(TEXT("The dry side sheds no water"),Sheets.X>.9f && Sheets.Y==0.f);
    Drive.YawRate=0.;
    Drive.VelocityMps=FVector2D::ZeroVector;
    TestTrue(TEXT("A stationary hull sheds spray only on re-entry"),Sailing::ChineSpray(Drive).X==0.f);
    Drive.BowEntryMps=3.8;
    TestTrue(TEXT("Plunging into a wave throws spray at low surge"),Sailing::ChineSpray(Drive).X>.6f);

    Sailing::FFoamField Field;
    Sailing::FFoamPose Pose{{0.,0.},{1.,0.},13.f,13.f,1.f,true,Sheets.X,Sheets.Y,{1.f,1.f},1.f};
    TArray<FColor> Pixels;
    const auto At=[&](double X,double Y)
    {
        return Pixels[Sailing::FFoamField::Texel(FMath::FloorToInt(X/Sailing::FFoamField::CellM),
                                                 FMath::FloorToInt(Y/Sailing::FFoamField::CellM))];
    };
    Field.Record(Pose,0.f);
    Field.Rasterize(Pixels);
    TestTrue(TEXT("Foam starts at the wet chine, transom and nozzle"),At(.72,-.46).G>130 &&
        At(.72,.46).G==0 && At(-1.15,0).R>130 && At(-1.15,0).B>120);
    Pose.PropImmersion={0.f,0.f};
    Pose.HullWet=Pose.PortSheet=Pose.Rudder=0.f;
    Pose.CenterM.X=13.;
    Field.Record(Pose,1.f);
    Field.Rasterize(Pixels);
    TestTrue(TEXT("Clearing the surface stops new hull and nozzle foam"),At(11.85,0).R==0 && At(11.85,0).B==0);
    TestTrue(TEXT("The old jet keeps its deflection after straightening"),At(-5.,2.).B>80 && At(-5.,-2.).B==0);

    Pose.WaterlineM={10.3,3.2};
    Pose.PropImmersion={1.f,1.f};
    TestTrue(TEXT("Switching hull dimensions resets the old track"),Field.Record(Pose,1.1f));
    Field.Rasterize(Pixels);
    TestTrue(TEXT("The outlet moves to the larger vessel's stern"),At(13.-4.94,0).B>130 &&
        At(11.85,0).B==0 && At(-5.,2.).B==0);
    Pose.Thrust=Pose.PortMps=Pose.StarboardMps=0.f;
    for (int32 I=1; I<=10; ++I)
    {
        Field.Record(Pose,1.1f+I);
        if (I==1)
        {
            Field.Rasterize(Pixels);
            TestTrue(TEXT("Wash persists after leaving the helm"),
                Pixels.ContainsByPredicate([](const FColor& Pixel){return Pixel.B>80;}));
        }
    }
    Field.Rasterize(Pixels);
    TestFalse(TEXT("No ghost wash remains after dismount and drainage"),
        Pixels.ContainsByPredicate([](const FColor& Pixel){return Pixel.B!=0;}));

    Sailing::FFoamField Planing;
    Sailing::FFoamPose Run{{0.,0.},{1.,0.},18.f,18.f,1.f,true,.76f,.76f};
    for (int32 I=0; I<=120; ++I)
    {
        Run.CenterM.X=18.*I/60.;
        Planing.Record(Run,I/60.f);
    }
    Planing.Rasterize(Pixels);
    TestTrue(TEXT("Stern bubbles spread into the space between the jet and both chines"),
        At(34.,-1.2).R==0 && At(34.,1.2).R==0 &&
        At(17.,-1.2).R>50 && At(17.,1.2).R>50 && At(17.,0.).R<At(34.,0.).R);
    int32 Port=0,Starboard=0;
    for (int32 X=9; X<=26; ++X)
    {
        const int32 Imbalance=int32(At(X,1.2).R)-int32(At(X,-1.2).R);
        if (Imbalance>16) ++Starboard;
        if (Imbalance<-16) ++Port;
    }
    TestTrue(TEXT("Turbulent shoulders alternate even under steady power"),Port>0 && Starboard>0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingSprayReturn,"Sailing.Sea.SprayReturn",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSailingSprayReturn::RunTest(const FString& Parameters)
{
    Sailing::FSprayDrop Drop;
    Drop.RadiusM=.013f;
    Drop.Strength=1.f;
    TestTrue(TEXT("A fall crosses the moving surface between frames"),
        Drop.ContactAge(.3f,.12f)<0.f && FMath::IsNearlyEqual(Drop.ContactAge(.4f,-.04f),.375f,.0001f));
    TestTrue(TEXT("A glancing return traps less air than a steep fall"),
        Drop.Aeration(.2f)==0.f && Drop.Aeration(4.f)>.5f);
    Sailing::FFoamField Field;
    const Sailing::FFoamPose Still{{0.,0.},{1.,0.},0.f,0.f,0.f};
    TArray<FColor> Pixels;
    Field.Record(Still,0.f);
    for (int32 I=0; I<2; ++I)
        Field.ReturnSpray({.225,.225},{4.,0.},{1.,0.},.5f,0.f);
    Field.Rasterize(Pixels);
    const auto Center=Pixels[Sailing::FFoamField::Texel(0,0)];
    TestTrue(TEXT("Neighbouring hits add aeration without inventing thrust or saturating"),
        Center.A>160 && Center.A<210 && !Center.R && !Center.G && !Center.B);
    Field.Record(Still,.5f);
    Field.Rasterize(Pixels);
    TestTrue(TEXT("Drift and landing momentum carry the detached bubbles"),
        Pixels[Sailing::FFoamField::Texel(2,0)].A>85 && Pixels[Sailing::FFoamField::Texel(-2,0)].A==0);
    Field.Record(Still,1.4f);
    Field.Rasterize(Pixels);
    TestFalse(TEXT("The last returning bubbles drain"),
        Pixels.ContainsByPredicate([](const FColor& Pixel){return Pixel.A!=0;}));

    // The local atlas wraps. A footfall one or more periods away must
    // appear by the observer, with no copy beside the unattended vessel.
    const FVector2D Wade(12.*Sailing::FFoamField::Metres+.225,.225);
    Field.ReturnSpray({.225,.225},{0.,0.},{0.,0.},.8f,1.4f);
    TestTrue(TEXT("Leaving the yacht resets the visible history"),Field.Record(Still,1.45f,Wade));
    TestFalse(TEXT("The distant field has no local foam to sample"),Field.Rasterize(Pixels));
    TestEqual(TEXT("Yacht foam does not wrap onto a distant beach"),int32(Pixels[0].A),0);
    Field.ReturnSpray(Wade,{0.,0.},{0.,0.},.6f,1.45f);
    TestFalse(TEXT("A stride retains the interpolation history"),
        Field.Record(Still,1.55f,Wade+FVector2D(1.,0.)));
    TestTrue(TEXT("Spray alone needs a local map"),Field.Rasterize(Pixels));
    TestTrue(TEXT("Detached shore bubbles stay in world space"),Pixels[0].A>110 && Pixels[2].A==0);
    TestTrue(TEXT("Returning to the helm replaces the shore map"),Field.Record(Still,1.6f));
    Field.Rasterize(Pixels);
    TestTrue(TEXT("Returning to the helm restores the original foam"),Pixels[0].A>150);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingWakeTextures,"Sailing.Sea.WakeTextures",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSailingWakeTextures::RunTest(const FString&)
{
    // Compare the shader's two sampled values with the previous two-copy
    // reset across discontinuities, fading and a long stretch of clear water.
    Sailing::FFoamMapPair Maps;
    float Old[2]{}, Current[2]{};
    int32 Uploads=0, OldUploads=0;
    struct FSample { float Density; bool bReset; };
    const FSample Sequence[]={{.8f,true},{.6f,false},{.7f,true},{.3f,true},
        {0.f,false},{0.f,false},{0.f,false},{0.f,true},{.5f,false},{0.f,true},{.9f,true}};
    for (const auto& Sample : Sequence)
    {
        const bool bUpload=Maps.Publish(Sample.Density>0.f,Sample.bReset);
        const int32 Slot=Maps.Latest;
        if (bUpload) { Current[Slot]=Sample.Density; ++Uploads; }
        Old[Slot]=Sample.Density;
        ++OldUploads;
        if (Sample.bReset) { Old[1-Slot]=Sample.Density; ++OldUploads; }
        for (float Fraction : {0.f,.25f,.5f,.75f,1.f})
        {
            const auto View=Maps.View(FVector2D(8.,4.),Fraction);
            const float Expected=FMath::Lerp(Old[0],Old[1],Slot ? Fraction : 1.f-Fraction);
            const float Actual=View.B==0.f ? 0.f : FMath::Lerp(Current[0],Current[1],View.A);
            TestTrue(TEXT("A skipped upload preserves the sampled wake"),FMath::IsNearlyEqual(Expected,Actual));
            TestEqual(TEXT("Bypass only an empty local wake"),View.B==0.f,Expected==0.f);
        }
    }
    TestEqual(TEXT("Each reset publishes at most once and empty slots stay clear"),Uploads,8);
    TestEqual(TEXT("Two-copy reference uploads"),OldUploads,17);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingWakeRegions,"Sailing.Sea.WakeRegions",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSailingWakeRegions::RunTest(const FString&)
{
    using namespace Sailing;
    constexpr int32 N=FFoamField::Size;
    FFoamField Field;
    FFoamMapPair Pair;
    FFoamPose Pose{{0.,0.},{1.,0.},18.f,18.f,1.f,true,.76f,.76f};
    TArray<FColor> Reference, Maps[2];
    for (auto& Map : Maps) Map.SetNumZeroed(N*N);
    int32 Copied=0,Full=0,MaxRegions=0;
    // Cross both seams, jump to another island, move the observer off the
    // trail and return. Compare all channels, including erased texels.
    for (int32 I=0; I<144; ++I)
    {
        Pose.CenterM=FVector2D((I-12)*.75,1.2*FMath::Sin(.14*I));
        if (I>=70) Pose.CenterM+=FVector2D(-928.,604.);
        const float Now=I/24.f;
        TOptional<FVector2D> Eye;
        if (I>=92 && I<108) Eye=FVector2D(450.,-890.);
        const bool Reset=Field.Record(Pose,Now,Eye);
        if (I%13==0) Field.ReturnSpray(Pose.CenterM,{.45,-.3},{.2,.12},.6f,Now);
        FIntRect Occupied;
        const bool HasFoam=Field.Rasterize(Reference,&Occupied);
        const bool Update=Pair.Publish(HasFoam,Reset);
        auto& Dst=Maps[Pair.Latest];
        if (Update)
        {
            TArray<FIntRect,TInlineAllocator<4>> Regions;
            Pair.UpdateRegions(Occupied,Regions);
            Full+=N*N;
            MaxRegions=FMath::Max(MaxRegions,Regions.Num());
            for (const auto& R : Regions)
            {
                if (!TestTrue(TEXT("Valid update rectangle"),R.Min.X>=0 && R.Min.Y>=0 &&
                    R.Max.X<=N && R.Max.Y<=N && R.Width()>0 && R.Height()>0)) return false;
                Copied+=R.Area();
                for (int32 Y=R.Min.Y; Y<R.Max.Y; ++Y)
                {
                    const int32 Offset=Y*N+R.Min.X;
                    FMemory::Memcpy(Dst.GetData()+Offset,Reference.GetData()+Offset,R.Width()*sizeof(FColor));
                }
            }
        }
        if (!TestTrue(TEXT("Partial update matches full raster"),Dst==Reference)) return false;
    }
    AddInfo(FString::Printf(TEXT("Wake updates: %d of %d texels"),Copied,Full));
    TestEqual(TEXT("Both texture seams crossed together"),MaxRegions,4);
    TestTrue(TEXT("Sparse uploads on the planing route"),Copied<Full/2);
    return true;
}
#endif
