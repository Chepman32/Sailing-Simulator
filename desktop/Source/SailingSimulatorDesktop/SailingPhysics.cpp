#include "SailingPhysics.h"
#include "SailingIslandCoast.h"

#include "Containers/StaticArray.h"
#include "Math/Float16Color.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include <cmath>

namespace Sailing
{
namespace
{
constexpr double Gravity = 9.81;
constexpr double WaterDensity = 1025.0;
constexpr double AirDensity = 1.225;
constexpr double SailAreaM2 = 80.0;
constexpr double StationsX[] = {-4.0, -1.4, 1.4, 4.0};
constexpr double StationsY[] = {-1.9, 1.9};
constexpr double WaterplanePerStationM2 = 1.75;
constexpr int32 StationCount = UE_ARRAY_COUNT(StationsX) * UE_ARRAY_COUNT(StationsY);
constexpr double StaticDraftM = MassKg / (WaterDensity * WaterplanePerStationM2 * StationCount);

using Real = double;
using UInt = uint32;
struct Real4 { Real x, y, z, w; };
using std::abs;
using std::atan2;
using std::cos;
using std::exp;
using std::floor;
using std::log;
using std::sin;
using std::sqrt;
Real min(Real a, Real b) { return FMath::Min(a,b); }
Real max(Real a, Real b) { return FMath::Max(a,b); }
Real saturate(Real x) { return FMath::Clamp(x,0.,1.); }
Real smoothstep(Real a, Real b, Real x) { return FMath::SmoothStep(a,b,x); }
#include "SailingWaterMath.inl"

Real4 SurveyedCoast(SailingWaterMath& Water, FVector2D P, const Meridian::FCoastSample& City)
{
    const Real4 Existing=Water.Coast(P.X,P.Y);
    return City.Coverage>0 && (City.DistanceM<0 || City.DistanceM<Existing.x) && Existing.x>=0
        ? Real4{City.DistanceM,City.CoastSlope.X,City.CoastSlope.Y,Meridian::CoastRow} : Existing;
}

struct FWave
{
    double WavelengthM;
    double AmplitudeM;
    double DirectionDegrees;
    double PhaseRad;
    double GaleGrowth;
    bool bStorm = false;
};

// Cross-seas include both travelling swell and locally generated wind waves.
constexpr FWave Waves[] = {
    { 108.0, 0.161, 155.0, 0.7, 1.0 }, { 63.0, 0.112, 202.0, 1.4, .74 },
    { 33.5, 0.117, 139.0, 3.3, .38 }, { 24.4, 0.084, 104.0, 4.1, .29 },
    // Close frequencies in each swell band form traveling sets separated by quieter water.
    { 90.5, 0.089, 162.0, 2.35, .78 }, { 72.0, 0.062, 194.0, 5.45, .72 },
    // Dispersive pairs on either side of the wind build short-crested trains on the crossing swell.
    { 7.20, 0.067, -121.0, 5.6, .05 }, { 4.90, 0.063, -77.0, 1.9, 0 },
    { 3.72, 0.049, -61.0, .37, 0 }, { 3.04, 0.046, -120.0, 2.7, 0 },
    { 2.48, 0.034, -129.0, 5.97, 0 }, { 2.08, 0.033, -88.0, 0.9, 0 },
    { 1.75, 0.026, -110.0, 2.75, 0 }, { 1.46, 0.020, -69.0, 4.85, 0 },
    // Nearby frequencies form groups; the shorter, oblique wind seas break across their faces.
    { 224.0, 2.30, -95.0, 1.15, 0, true }, { 128.0, 1.92, -78.0, 4.65, 0, true },
    { 172.0, 1.38, -109.0, 2.57, 0, true }, { 78.0, .99, -87.0, .36, 0, true },
    { 48.0, 1.13, -111.0, 5.21, 0, true }, { 31.0, .73, -76.0, 3.69, 0, true },
    { 21.0, .48, -98.0, 1.78, 0, true }, { 13.5, .30, -120.0, 5.57, 0, true },
};
static_assert(UE_ARRAY_COUNT(Waves) == SeaWaveCount);

struct FWaveMode
{
    FVector2D Direction;
    double K;
    double Omega;
    double DraftAttenuation;
};

const auto WaveModes = []
{
    TStaticArray<FWaveMode, UE_ARRAY_COUNT(Waves)> Modes;
    for (int32 Index = 0; Index < Modes.Num(); ++Index)
    {
        const FWave& Wave = Waves[Index];
        const double Angle = FMath::DegreesToRadians(Wave.DirectionDegrees);
        const double K = 2.0 * UE_DOUBLE_PI / Wave.WavelengthM;
        Modes[Index] = { { FMath::Cos(Angle), FMath::Sin(Angle) }, K,
            FMath::Sqrt(Gravity * K), FMath::Exp(-K * StaticDraftM) };
    }
    return Modes;
}();

// Integrate the finite-depth dispersion relation along the same shelf profiles
// that build the island meshes. Both Chaos and the Metal material read these samples.
struct FShelf { double Reach; bool bVolcanic; bool bMeridian = false; };
constexpr FShelf Shelves[] = {
#define CORAL_CAY(name,cx,cy,rx,ry,h,ridge,phase) {rx < ry ? rx : ry, false},
#define CORAL_VOLCANO(cx,cy,r,h) {r, true},
#include "CoralPassLayout.inl"
#undef CORAL_CAY
#undef CORAL_VOLCANO
    {120., false, true},
};
static_assert(Meridian::CoastRow+1 == UE_ARRAY_COUNT(Shelves));

FLinearColor ShoalingAt(const FShelf& Shelf, double D)
{
    const double Offshore=FMath::Max(0.,D);
    const double R=FMath::Min(1.,Offshore/(.86*Shelf.Reach));
    // Match coastal_layout.shelf_depth: the sandy foreshore joins the reef
    // smoothly, allowing the bore to spend its energy over several metres.
    const double Width=FMath::Clamp(.11*Shelf.Reach,2.,12.);
    const double Reef=.1+23.*FMath::Pow(R,1.55)+4.8*FMath::Sqrt(R);
    const double Beach=Offshore/12. + (25.-Offshore/12.)*FMath::SmoothStep(18.,122.,Offshore);
    const double Bed=Shelf.bMeridian ? Beach : Shelf.bVolcanic ? .6+93.*Offshore/Shelf.Reach
        : FMath::Lerp(.1+.075*Offshore,Reef,FMath::SmoothStep(.2*Width,Width,Offshore));
    const double H=FMath::Max(.46,Bed);
    const double Omega=SailingWaterMath().BreakerFrequency(), K0=Omega*Omega/Gravity;
    double Low=K0, High=2.;
    for (int32 I=0; I<35; ++I)
    {
        const double K=(Low+High)*.5;
        if (K*std::tanh(K*H)<K0) Low=K;
        else High=K;
    }
    const double K=(Low+High)*.5, KH=K*H;
    const double Cg=.5*Omega/K*(1+2*KH/std::sinh(2*KH));
    return FLinearColor(0,FMath::Sqrt((.5*Omega/K0)/Cg),H,K);
}

FVector RightOf(const FVector& Forward)
{
    return FVector::CrossProduct(FVector::UpVector, Forward);
}
}

TConstArrayView<FLinearColor> SurfProfileTexels()
{
    static const TArray<FLinearColor> Table=[] {
        TArray<FLinearColor> Out;
        Out.SetNumZeroed(2*UE_ARRAY_COUNT(Shelves)*SurfProfileWidth);
        for (int32 Row=0; Row<int32(UE_ARRAY_COUNT(Shelves)); ++Row)
        {
            FLinearColor* P=Out.GetData()+2*Row*SurfProfileWidth;
            FLinearColor* Slope=P+SurfProfileWidth;
            for (int32 I=0; I<SurfProfileWidth; ++I)
            {
                const double D=-8.+.5*I;
                P[I]=ShoalingAt(Shelves[Row],D);
                if (I) P[I].R=P[I-1].R+(P[I-1].A+4*ShoalingAt(Shelves[Row],D-.25).A+P[I].A)/12.;
            }
            const float AtShore=P[16].R;
            for (int32 I=0; I<SurfProfileWidth; ++I)
            {
                const int32 L=FMath::Max(0,I-1), R=FMath::Min(SurfProfileWidth-1,I+1);
                const float Span=.5f*(R-L);
                Slope[I]=FLinearColor(P[I].A,(P[R].G-P[L].G)/Span,(P[R].B-P[L].B)/Span,0);
                P[I].R-=AtShore;
            }
        }
        return Out;
    }();
    return Table;
}

TConstArrayView<FFloat16Color> RockSurfTexels()
{
    static const auto Atlas=[] {
        TArray<FFloat16Color> Texels;
        Texels.SetNum(RockTileCount*RockTileWidth*RockTileWidth);
        TArray<uint8> File;
        const FString Path=FPaths::ProjectContentDir()/TEXT("Coastal/Surf/RockFlow.bin");
        const int32 Bytes=Texels.Num()*sizeof(FFloat16Color);
        if (FFileHelper::LoadFileToArray(File,*Path) && File.Num()==Bytes)
            FMemory::Memcpy(Texels.GetData(),File.GetData(),Bytes);
        else
        {
            UE_LOG(LogTemp,Error,TEXT("Missing or incomplete rock surf survey: %s"),*Path);
            FMemory::Memzero(Texels.GetData(),Bytes);
        }
        return Texels;
    }();
    return Atlas;
}

TConstArrayView<uint8> RockWashTexels()
{
    static const auto Atlas=[] {
        TArray<uint8> Bytes;
        const FString Path=FPaths::ProjectContentDir()/TEXT("Coastal/Surf/RockWash.rgba");
        constexpr int32 Expected=4*RockTileWidth*RockTileWidth*RockTileCount*RockWashFrames;
        if (!FFileHelper::LoadFileToArray(Bytes,*Path) || Bytes.Num()!=Expected)
        {
            UE_LOG(LogTemp,Error,TEXT("Incomplete rock wash cycle: %s"),*Path);
            Bytes.Reset();
        }
        return Bytes;
    }();
    return Atlas;
}

struct FRockWash
{
    double Height=0, Rise=0;
    FVector2D Slope=FVector2D::ZeroVector, Current=FVector2D::ZeroVector;
};

static FRockWash SampleWash(Real4 Grid, double Phase)
{
    FRockWash Wash;
    if (Grid.z==0) return Wash;
    const auto Texels=RockWashTexels();
    if (Texels.IsEmpty()) return Wash;
    constexpr int32 Stride=RockTileWidth*RockTileCount;
    const int32 X=int32(Grid.x), Y=int32(Grid.y), Tile=Y/RockTileWidth;
    const int32 PhaseIndex=FMath::FloorToInt(Phase);
    const double U=Grid.x-X,V=Grid.y-Y,T=Phase-PhaseIndex;
    // Rows are laid out tile by tile horizontally, phase by phase vertically.
    double Heights[2];
    for (int32 J=0; J<2; ++J)
    {
        const int32 Row=((PhaseIndex+J)&(RockWashFrames-1))*RockTileWidth + Y%RockTileWidth;
        const uint8* Texel=Texels.GetData()+4*(Row*Stride+Tile*RockTileWidth+X);
        const auto Channel=[&](int32 C) {
            return FMath::Lerp(FMath::Lerp(double(Texel[C]),double(Texel[4+C]),U),
                               FMath::Lerp(double(Texel[4*Stride+C]),double(Texel[4*Stride+4+C]),U),V)-128.;
        };
        const double Weight=J ? T : 1-T;
        Heights[J]=Channel(0)/128.;
        Wash.Height+=Weight*Heights[J];
        Wash.Slope+=Weight*Grid.z/128.*FVector2D(FMath::Lerp(double(Texel[4]-Texel[0]),double(Texel[4*Stride+4]-Texel[4*Stride]),V),
            FMath::Lerp(double(Texel[4*Stride]-Texel[0]),double(Texel[4*Stride+4]-Texel[4]),U));
        Wash.Current+=Weight/48.*FVector2D(Channel(1),Channel(2));
    }
    SailingWaterMath Water;
    Wash.Rise=(Heights[1]-Heights[0])*RockWashFrames*Water.BreakerFrequency()/(4*PI);
    return Wash;
}

static Real4 ShoreArrival(SailingWaterMath& Water, FVector2D P, double Row, Real4& Flow, FVector2D& ContactSlope)
{
    Real4 Peel=Water.Peel(P.X,P.Y,Row);
    const Real4 Grid=Water.RockTile(P.X,P.Y,Row);
    if (Grid.z==0) return Peel;
    const int32 X=int32(Grid.x), Y=int32(Grid.y);
    const double U=Grid.x-X, V=Grid.y-Y;
    const auto* Corner=RockSurfTexels().GetData()+Y*RockTileWidth+X;
    const auto A=Corner[0].GetFloats(), B=Corner[1].GetFloats();
    const auto C=Corner[RockTileWidth].GetFloats(), D=Corner[RockTileWidth+1].GetFloats();
    const auto Blend=[U,V](double A0,double B0,double C0,double D0) {
        return FMath::Lerp(FMath::Lerp(A0,B0,U),FMath::Lerp(C0,D0,U),V);
    };
    Flow={Blend(A.R,B.R,C.R,D.R),Blend(A.G,B.G,C.G,D.G),Blend(A.B,B.B,C.B,D.B),Blend(A.A,B.A,C.A,D.A)};
    Peel.x+=Flow.x;
    Peel.y+=Grid.z*FMath::Lerp(B.R-A.R,D.R-C.R,V);
    Peel.z+=Grid.z*FMath::Lerp(C.R-A.R,D.R-B.R,U);
    ContactSlope=Grid.z*FVector2D(FMath::Lerp(B.A-A.A,D.A-C.A,V),FMath::Lerp(C.A-A.A,D.A-B.A,U));
    return Peel;
}

bool FindShoreLip(FVector2D ProbeM, FSeaFrame Frame, FShoreLip& Out)
{
    SailingWaterMath Water;
    // Follow the phase gradient to the nearby crest instead of emitting into
    // random troughs. Reject dry land, deep water and non-breaking waves.
    for (int32 Step=0; Step<2; ++Step)
    {
        const auto City=Meridian::SampleCoast(ProbeM);
        const Real4 Coast=SurveyedCoast(Water,ProbeM,City);
        if (Coast.x<.65 || Coast.x>22.) return false;
        Real4 Flow{};
        FVector2D ContactSlope=FVector2D::ZeroVector;
        const Real4 Peel=ShoreArrival(Water,ProbeM,Coast.w,Flow,ContactSlope);
        if (Flow.w>=1.) return false;
        const double Index=Water.ProfileIndex(Coast.x);
        const int32 I=int32(Index), Row=int32(Coast.w);
        const FLinearColor* P=SurfProfileTexels().GetData()+2*Row*SurfProfileWidth+I;
        const double Fraction=Index-I;
        const double Frequency=Water.BreakerFrequency();
        const double T=Frame.TimeS+Peel.x;
        const Real4 Travel=Water.Curve(P[0].R,P[1].R,P[SurfProfileWidth].R,P[SurfProfileWidth+1].R,Fraction);
        const double Phase=FMath::UnwindRadians(Travel.x+Frequency*T+Coast.w);
        const FVector2D Gradient=Travel.y*FVector2D(Coast.y,Coast.z)+Frequency*FVector2D(Peel.y,Peel.z);
        if (Step==0)
        {
            const FVector2D Shift=Gradient*(Phase/FMath::Max(.001,Gradient.SizeSquared()));
            if (Shift.SizeSquared()>36.) return false;
            ProbeM-=Shift;
            continue;
        }
        if (FMath::Abs(Phase)>.28) return false;
        const auto Coeff=[](const FLinearColor& V){return Real4(V.R,V.G,V.B,V.A);};
        const Real4 Surf=Water.Roller(Coast.x,T,Frame.Scale,Coast.w,Coeff(P[0]),Coeff(P[1]),
            Coeff(P[SurfProfileWidth]),Coeff(P[SurfProfileWidth+1]),Fraction);
        if (Surf.w<.22) return false;
        const double WaveNumber=Gradient.Size();
        if (WaveNumber<.08) return false;
        Out={FVector(ProbeM,SeaHeight(ProbeM,Frame,true)),-Gradient/WaveNumber,float(Surf.w*City.Transmission),float(Frequency/WaveNumber)};
        return true;
    }
    return false;
}

double SeaWaveAmplitude(int32 Index, double Scale)
{
    const FWave& Wave = Waves[Index];
    const double Factor = Wave.bStorm ? FMath::SmoothStep(1.6, double(HurricaneSeaScale), Scale)
        * (1. + .22*FMath::SmoothStep(double(StormSeaScale), double(HurricaneSeaScale), Scale))
        : Scale <= 1.0 ? Scale : 1.0 + (Scale - 1.0) * Wave.GaleGrowth;
    return Wave.AmplitudeM * Factor;
}

// A physics substep samples the hull stations, propellers, floats and spray at
// the same time. Keep only the coefficients shared by those probes. The coast,
// phase in space and contact forces are still evaluated at the actual point.
struct FSeaCoefficients
{
    struct FTerm { double Amplitude, Steepness, Rate, Elapsed; };
    FTerm Terms[SeaWaveCount]{};
    int32 Count=0;
    double Time=0., Scale=0.;
};

static const FSeaCoefficients& SeaCoefficients(double TimeS, double Scale)
{
    // Chaos and presentation advance independently, sometimes in reverse
    // order during a replay. Never share a mutable buffer between them.
    static thread_local FSeaCoefficients Cached;
    const bool Rebuild=Cached.Count==0 || Cached.Scale!=Scale;
    if (Rebuild)
    {
        Cached.Scale=Scale;
        Cached.Count=SeaWaveCount;
        for (int32 I=0; I<SeaWaveCount; ++I)
        {
            const double A=SeaWaveAmplitude(I,Scale);
            Cached.Terms[I]={A,WaveModes[I].K*A,WaveModes[I].Omega*A,0.};
        }
        while (Cached.Count>0 && Cached.Terms[Cached.Count-1].Amplitude==0.) --Cached.Count;
    }
    if (Rebuild || Cached.Time!=TimeS)
    {
        Cached.Time=TimeS;
        for (int32 I=0; I<Cached.Count; ++I)
            Cached.Terms[I].Elapsed=WaveModes[I].Omega*TimeS;
    }
    return Cached;
}

template<bool Motion,bool Hull = false>
static FSeaSample EvaluateSea(FVector2D XYm, double TimeS, double DepthM, double Scale, bool bCoralPass,
                              FVector2D TravelMps = FVector2D::ZeroVector, double DisturbanceM=0., double TrafficRiseMps=0.,
                              FVector2D TrafficSlope=FVector2D::ZeroVector)
{
    FSeaSample Result, Storm;
    Meridian::FCoastSample City;
    SailingWaterMath Water;
    Real4 Coast{};
    if (bCoralPass)
    {
        City=Meridian::SampleCoast(XYm);
        Coast=SurveyedCoast(Water,XYm,City);
        if (Coast.x<=-8.) return {};
    }
    const auto& Spectrum=SeaCoefficients(TimeS,Scale);
    double DepthHeight = 0., StormDepthHeight = 0.;
    FVector2D DepthSlope = FVector2D::ZeroVector, StormDepthSlope = FVector2D::ZeroVector;
    for (int32 Index = 0; Index < Spectrum.Count; ++Index)
    {
        const auto& Term=Spectrum.Terms[Index];
        const double Amplitude = Term.Amplitude;
        if (Amplitude == 0.0) continue;
        const FWaveMode& Mode = WaveModes[Index];
        FSeaSample& Band = Waves[Index].bStorm ? Storm : Result;
        const double Phase = Mode.K * FVector2D::DotProduct(Mode.Direction, XYm)
            - Term.Elapsed + Waves[Index].PhaseRad;
        double Sin, Cos;
        FMath::SinCos(&Sin, &Cos, Phase);
        // Deep-water second-order Stokes elevation: the bound harmonic has
        // amplitude k*a*a/2 and follows the phase of its parent wave.
        const double Steepness = Term.Steepness;
        const double Height = Amplitude * (Cos + Steepness * (Cos * Cos - 0.5));
        Band.HeightM += Height;
        if constexpr (!Motion) continue;
        Band.Compression += Steepness*Cos;
        const double CrestSlope = Sin * (1.0 + 2.0 * Steepness * Cos);
        const FVector2D Slope = -Mode.Direction * (Steepness * CrestSlope);
        Band.Gradient += Slope;
        Band.SurfaceRiseMps += Term.Rate * CrestSlope;

        const double Attenuation = DepthM==StaticDraftM ? Mode.DraftAttenuation :
            DepthM > 0.0 ? FMath::Exp(-Mode.K * DepthM) : 1.0;
        (Waves[Index].bStorm ? StormDepthHeight : DepthHeight) += Height * Attenuation;
        (Waves[Index].bStorm ? StormDepthSlope : DepthSlope) += Slope * Attenuation;
        const double Speed = Term.Rate * Attenuation;
        Band.VelocityMps += FVector(Mode.Direction.X * Cos, Mode.Direction.Y * Cos, CrestSlope) * Speed;
        if constexpr (Hull)
        {
            if (Waves[Index].WavelengthM >= 14.)
            {
                const double Encounter = Mode.Omega - Mode.K*FVector2D::DotProduct(Mode.Direction,TravelMps);
                const double Curvature = Cos + 2.*Steepness*(Cos*Cos-Sin*Sin);
                Band.SwellRiseMps += Amplitude*Encounter*CrestSlope;
                Band.SwellAccelerationMps2 -= Amplitude*Encounter*Encounter*Curvature;
            }
        }
    }
    if (bCoralPass)
    {
        const Real4 Transmission = Scale>1.6 ? Water.StormTransfer(XYm.X,XYm.Y,Coast,Scale) : Real4{1.,0.,0.,0.};
        const double StormSwell = Transmission.x;
        if constexpr (Motion)
        {
            const FVector2D TransmissionSlope(Transmission.y,Transmission.z);
            Storm.Gradient = StormSwell*Storm.Gradient + TransmissionSlope*Storm.HeightM;
            StormDepthSlope = StormDepthSlope*StormSwell + TransmissionSlope*StormDepthHeight;
            Storm.SurfaceRiseMps *= StormSwell;
            Storm.VelocityMps *= StormSwell;
            Storm.Compression *= StormSwell;
            if constexpr (Hull)
            {
                Storm.SwellRiseMps = Storm.SwellRiseMps*StormSwell + Storm.HeightM
                    * FVector2D::DotProduct(TravelMps,TransmissionSlope);
                Storm.SwellAccelerationMps2 *= StormSwell;
            }
        }
        Storm.HeightM *= StormSwell;
        if (Coast.x < 38.0)
        {
            Real4 Flow{};
            FVector2D ContactSlope=FVector2D::ZeroVector;
            const Real4 Peel = ShoreArrival(Water,XYm,Coast.w,Flow,ContactSlope);
            const double Sample=Water.ProfileIndex(Coast.x);
            const int32 I=int32(Sample), Row=int32(Coast.w);
            const FLinearColor* P=SurfProfileTexels().GetData()+2*Row*SurfProfileWidth+I;
            const auto Coeff=[](const FLinearColor& V){return Real4(V.R,V.G,V.B,V.A);};
            Real4 Surf = Water.Roller(Coast.x,TimeS+Peel.x,Scale,Coast.w,Coeff(P[0]),Coeff(P[1]),
                Coeff(P[SurfProfileWidth]),Coeff(P[SurfProfileWidth+1]),Sample-I);
            double BoreContactSlope=0.;
            if (Flow.w>.035)
            {
                const Real4 Travel=Water.Curve(P[0].R,P[1].R,P[SurfProfileWidth].R,P[SurfProfileWidth+1].R,Sample-I);
                const Real4 Bore=Water.RockBore(Flow.w,TimeS+Peel.x+Travel.x/Water.BreakerFrequency(),Scale,Coast.w);
                const Real4 Gate=Water.BoreWindow(Coast.x);
                Surf.x+=Gate.x*Bore.x;
                Surf.y+=Gate.x*Bore.z*Travel.y/Water.BreakerFrequency()+Gate.y*Bore.x;
                Surf.z+=Gate.x*Bore.z;
                BoreContactSlope=Gate.x*Bore.y;
            }
            const auto Wash=SampleWash(Water.RockTile(XYm.X,XYm.Y,Coast.w),TimeS*Water.BreakerFrequency()*RockWashFrames/(4*PI));
            const Real4 WashGate=Water.BoreWindow(Coast.x);
            const double WashScale=.84*std::sqrt(FMath::Min(Scale,2.5)), Gain=WashGate.x*WashScale;
            const FVector2D WashSlope=Gain*Wash.Slope + WashScale*WashGate.y*Wash.Height*FVector2D(Coast.y,Coast.z);
            const double Swell = Water.Swell(Coast.x);
            if constexpr (Motion)
            {
                const FVector2D Normal(Coast.y, Coast.z);
                Result.Compression *= Swell;
                if constexpr (Hull)
                {
                    Result.SwellRiseMps = Result.SwellRiseMps*Swell + Surf.z +
                        (Surf.y + Result.HeightM*Water.SwellSlope(Coast.x))*FVector2D::DotProduct(TravelMps,Normal)
                        + Gain*Wash.Rise + FVector2D::DotProduct(TravelMps,FVector2D(Peel.y,Peel.z)*Surf.z+ContactSlope*BoreContactSlope+WashSlope);
                    Result.SwellAccelerationMps2 *= Swell;
                }
                Result.Gradient = Swell*Result.Gradient + Normal*(Surf.y + Result.HeightM*Water.SwellSlope(Coast.x))
                    + FVector2D(Peel.y, Peel.z)*Surf.z+ContactSlope*BoreContactSlope+WashSlope;
                const double K=FMath::Lerp(P[0].A,P[1].A,Sample-I), H=FMath::Lerp(P[0].B,P[1].B,Sample-I);
                const double KH=K*H, AboveBed=K*FMath::Clamp(H-DepthM,0.,H);
                const double Denom=std::sinh(KH);
                const double VerticalTransfer = std::sinh(AboveBed)/Denom;
                DepthSlope = DepthSlope*Swell + Normal*(DepthHeight*Water.SwellSlope(Coast.x))
                    + (Normal*Surf.y + FVector2D(Peel.y,Peel.z)*Surf.z+ContactSlope*BoreContactSlope+WashSlope)*VerticalTransfer;
                Result.SurfaceRiseMps = Result.SurfaceRiseMps*Swell + Surf.z + Gain*Wash.Rise;
                Result.VelocityMps = Result.VelocityMps*Swell +
                    FVector(-(Normal.GetSafeNormal()+FVector2D(Flow.y,Flow.z))*(Surf.x*Water.BreakerFrequency()*std::cosh(AboveBed)/Denom),
                            Surf.z*VerticalTransfer) + FVector(Gain*Wash.Current,(Gain*Wash.Rise)*VerticalTransfer);
            }
            Result.HeightM = Result.HeightM*Swell + Surf.x + Gain*Wash.Height;
        }
    }
    Result.HeightM += Storm.HeightM+DisturbanceM;
    const Real4 Transfer=City.Transmission==1. ? Real4{Result.HeightM,1.,Result.HeightM,0.} :
        Water.PierTransfer(Result.HeightM,City.Transmission);
    if constexpr (Motion)
    {
        Result.Gradient += Storm.Gradient;
        Result.Compression += Storm.Compression;
        Result.VelocityMps += Storm.VelocityMps;
        Result.SurfaceRiseMps += Storm.SurfaceRiseMps;
        DepthSlope+=StormDepthSlope;
        if constexpr (Hull)
        {
            Result.SwellRiseMps += Storm.SwellRiseMps+TrafficRiseMps;
            Result.SwellAccelerationMps2 += Storm.SwellAccelerationMps2;
        }
        else
        {
            // A bow samples the fixed-point rise and slope independently.
            // Shelter acts on both before the moving stem encounters the crest.
            Result.Gradient+=TrafficSlope;
            DepthSlope+=TrafficSlope;
            Result.SurfaceRiseMps+=TrafficRiseMps;
            Result.VelocityMps.Z+=TrafficRiseMps;
        }
        if (City.Transmission < 1.)
        {
            Result.Gradient=Result.Gradient*Transfer.y+City.TransmissionSlope*Transfer.z;
            DepthSlope=DepthSlope*Transfer.y+City.TransmissionSlope*Transfer.z;
            Result.VelocityMps.X*=City.Transmission;
            Result.VelocityMps.Y*=City.Transmission;
            Result.VelocityMps.Z*=Transfer.y;
            Result.SurfaceRiseMps*=Transfer.y;
            Result.Compression*=City.Transmission;
            if constexpr (Hull)
            {
                Result.SwellAccelerationMps2=Transfer.y*Result.SwellAccelerationMps2+
                    Transfer.w*FMath::Square(Result.SwellRiseMps);
                Result.SwellRiseMps=Result.SwellRiseMps*Transfer.y+
                    Transfer.z*FVector2D::DotProduct(TravelMps,City.TransmissionSlope);
            }
        }
        // A particle also moves up the face as it travels horizontally.
        // Evaluate w = eta_t + u*eta_x + v*eta_y after applying shelter.
        Result.VelocityMps.Z+=FVector2D::DotProduct(FVector2D(Result.VelocityMps),DepthSlope);
    }
    Result.HeightM=Transfer.x;
    return Result;
}

FSeaSample SampleSea(FVector2D XYm, double TimeS, double DepthM, double Scale, bool bCoralPass)
{
    return EvaluateSea<true>(XYm, TimeS, DepthM, Scale, bCoralPass);
}

FSeaSample SampleBowSea(FVector2D XYm, FSeaFrame Frame, bool bCoralPass, const FTrafficWater& Traffic)
{
    const FSeaSample Wave=Traffic.At(XYm,Frame.TimeS,true);
    return EvaluateSea<true>(XYm,Frame.TimeS,0.,Frame.Scale,bCoralPass,FVector2D::ZeroVector,
        Wave.HeightM,Wave.SurfaceRiseMps,Wave.Gradient);
}

double SeaHeight(FVector2D XYm, FSeaFrame Frame, bool bCoralPass, double DisturbanceM)
{
    return EvaluateSea<false>(XYm, Frame.TimeS, 0, Frame.Scale, bCoralPass, FVector2D::ZeroVector, DisturbanceM).HeightM;
}

FVector FWaterplaneMotion::Fit(FVector2D ForeM, FVector2D AftM, FVector2D SpanM)
{
    // At each station X is port, Y is starboard. Common-mode heave and pitch
    // must not roll the hull, even with a steep crest under the bow alone.
    const FVector2D Sides = .5*(ForeM+AftM);
    return {.5*(Sides.X+Sides.Y),
        FMath::RadiansToDegrees(FMath::Atan2(.5*(ForeM.X+ForeM.Y-AftM.X-AftM.Y),SpanM.X)),
        FMath::RadiansToDegrees(FMath::Atan2(Sides.X-Sides.Y,SpanM.Y))};
}

void FWaterplaneMotion::Advance(FVector Target, FVector Rates, double Dt, double Wet)
{
    if (Dt<=0.)
    {
        Pose=Target;
        Velocity=FVector::ZeroVector;
        return;
    }
    // Exact critically damped response while afloat. When the hull clears
    // a crest it keeps its angular momentum and only gravity acts in heave.
    for (int32 Axis=0; Axis<3; ++Axis)
    {
        const double Rate=Rates[Axis], Decay=FMath::Exp(-Rate*Dt);
        const double Offset=Pose[Axis]-Target[Axis], Slope=Velocity[Axis]+Rate*Offset;
        const double AirAcceleration=Axis==0 ? -Gravity : 0.;
        const double FreePose=Pose[Axis]+(Velocity[Axis]+.5*AirAcceleration*Dt)*Dt;
        const double FreeSpeed=Velocity[Axis]+AirAcceleration*Dt;
        Pose[Axis]=FMath::Lerp(FreePose,Target[Axis]+(Offset+Slope*Dt)*Decay,Wet);
        Velocity[Axis]=FMath::Lerp(FreeSpeed,(Velocity[Axis]-Rate*Slope*Dt)*Decay,Wet);
        // The kinematic rider and boarding sweep require an upright hull.
        // Leave six degrees beyond the supported trim/bank for a jump,
        // then arrest outward rotation on prolonged flight over a storm trough.
        const double Limit=Axis==1 ? 24. : 38.;
        if (Axis>0 && FMath::Abs(Pose[Axis])>Limit)
        {
            Pose[Axis]=FMath::Clamp(Pose[Axis],-Limit,Limit);
            if (Pose[Axis]*Velocity[Axis]>0.) Velocity[Axis]=0.;
        }
    }
}

FBoatWake FBoatWake::FromMotion(FVector2D CenterM, FVector2D Bow, FVector2D VelocityMps, double YawRadPerSec)
{
    const double Surge = FVector2D::DotProduct(VelocityMps, Bow);
    const FVector2D Travel = Surge >= 0 ? Bow : -Bow;
    const double Speed = FMath::Abs(Surge);
    const double Differential = 1.93*YawRadPerSec;
    const double PortPower = FMath::Square(Speed+Differential), StarboardPower = FMath::Square(Speed-Differential);
    const double Bias = (StarboardPower-PortPower)/FMath::Max(.01,StarboardPower+PortPower);
    return { CenterM-Travel*4.7, Travel, Speed, FMath::Clamp(Bias,-.7,.7) };
}

double FBoatWake::HeightAt(FVector2D XYm) const
{
    const FVector2D Delta = XYm - SternM;
    return SailingWaterMath().HullWave(-FVector2D::DotProduct(Delta, Forward),
        Forward.X*Delta.Y - Forward.Y*Delta.X, SpeedMps, HullBias).x;
}

void FWakeHistory::Record(const FBoatWake& Wake, float TimeS)
{
    if (bHasPosition && (PreviousStern-Wake.SternM).SizeSquared() > 25*25)
    {
        for (FLinearColor& Mark : Marks) Mark = FLinearColor::Transparent;
        NextTime = TimeS;
        ++Revision;
    }
    PreviousStern = Wake.SternM;
    bHasPosition = true;
    if (TimeS < NextTime || Wake.SpeedMps <= .55) return;
    Marks[Next] = FLinearColor(Wake.SternM.X, Wake.SternM.Y, TimeS, Wake.SpeedMps);
    Directions[Next] = FVector2f(Wake.Forward);
    HullBias[Next] = Wake.HullBias;
    Next = (Next+1)%Count;
    NextTime = TimeS + 1.5f;
    ++Revision;
}

FSeaSample FWakeHistory::At(FVector2D XYm, double TimeS) const
{
    FSeaSample Result;
    for (int32 I = 0; I < Count; ++I)
    {
        const FLinearColor& Mark = Marks[I];
        const double Age = TimeS-Mark.B;
        if (Mark.A <= .55f || Age <= 0 || Age >= 12) continue;
        const FVector2D Forward(Directions[I]), Beam(-Forward.Y,Forward.X);
        const FVector2D Delta = XYm-FVector2D(Mark.R,Mark.G);
        const Real4 Packet = SailingWaterMath().ShedWake(FVector2D::DotProduct(Delta,Forward),
            FVector2D::DotProduct(Delta,Beam),Age,Mark.A,HullBias[I]);
        Result.HeightM += Packet.x;
        Result.Gradient += Forward*Packet.y + Beam*Packet.z;
        Result.SurfaceRiseMps += Packet.w;
        Result.VelocityMps.Z += Packet.w;
    }
    return Result;
}

void FTrafficTrail::Record(FVector2D Stern, FVector2D Direction, float Speed, float Power, float Now, float Contact)
{
    if (LastUpdate >= 0 && (Now < LastUpdate || Now-LastUpdate>2.f ||
        FVector2D::DistSquared(Stern,{Mark[0].R,Mark[0].G})>FMath::Square(FMath::Max(35.f,LengthM))))
    {
        for (int32 I=0; I<Samples; ++I) Mark[I]=Axis[I]=FLinearColor::Transparent;
        LastSample=-1;
    }
    const float Interval=FMath::Clamp(.52f*LengthM/FMath::Max(2.f,Speed),1.25f,13.5f);
    // Keep speed for propagation even when the hull is clear of the water.
    // Sample take-off and landing before the usual distance interval elapses.
    const float Wet=1.f+FMath::Clamp(Contact,0.f,1.f);
    const bool bCanSample=Now-LastSample>=.18f;
    const bool bLiftOrLand=bCanSample && FMath::Abs(Wet-Axis[1].A)>.58f;
    bool bTurning=false;
    if (bCanSample && LengthM<65.f && Speed>.65f && Contact>0.f && Axis[1].A>0.f)
    {
        // A 1.25 s chord cuts metres off a planing turn. For a circular arc
        // the midpoint error is approximately chord * change in heading / 8.
        // Keep the full history on straight runs and bound tight turns to 20°.
        const FVector2D Previous(Axis[1].R,Axis[1].G);
        const FVector2D Chord=Stern-FVector2D(Mark[1].R,Mark[1].G);
        const double Error=FMath::Abs(FVector2D::CrossProduct(Chord,Direction-Previous))*.125;
        bTurning=FVector2D::DotProduct(Direction,Previous)<.94 || Error>FMath::Max(.25,.2*BeamM);
    }
    if (Axis[1].A<=0 || Now-LastSample>=Interval || bLiftOrLand || bTurning)
    {
        for (int32 I=Samples-1; I>=2; --I) { Mark[I]=Mark[I-1]; Axis[I]=Axis[I-1]; }
        Mark[1]={float(Stern.X),float(Stern.Y),Now,Speed};
        Axis[1]={float(Direction.X),float(Direction.Y),Power,Wet};
        LastSample=Now;
    }
    Mark[0]={float(Stern.X),float(Stern.Y),Now,Speed};
    Axis[0]={float(Direction.X),float(Direction.Y),Power,Wet};
    LastUpdate=Now;
    Bounds=FBox2D(ForceInit);
    for (int32 I=0; I<Samples; ++I)
    {
        const auto& M=Mark[I];
        if (M.A<.65f && Axis[I].B<=.02f) continue;
        const FVector2D Dir(Axis[I].R,Axis[I].G), P(M.R,M.G);
        const double Age=FMath::Max(0.f,Now-M.B);
        const FVector2D Group=P+Dir*(.40*M.A*Age);
        if (LengthM>=65.f)
        {
            // The longest trails follow the merchant lanes. Bound their wake
            // along its heading, with room for the bend between two samples.
            const double Span=.42*LengthM+1.3*M.A, Bow=.92*LengthM;
            const double Forward=Bow+FMath::Min(Span,.60*M.A*Age);
            const double HalfWidth=.375*(Bow+Span+.60*M.A*Age+.30*BeamM+.018*LengthM);
            const FVector2D AbsDir(FMath::Abs(Dir.X),FMath::Abs(Dir.Y));
            const FVector2D Extent=AbsDir*(.5*(Forward+Span))
                +FVector2D(AbsDir.Y,AbsDir.X)*HalfWidth+FVector2D(.12*LengthM+4.);
            const FVector2D Center=Group+Dir*(.5*(Forward-Span));
            Bounds+=Center-Extent;
            Bounds+=Center+Extent;
            const FVector2D Wash(.22*BeamM+FMath::Sqrt(Age)*(.20+.045*BeamM)+2.);
            Bounds+=P-Wash;
            Bounds+=P+Wash;
            continue;
        }
        const double Reach=BeamM+LengthM*.55+.5*M.A*(Age+Interval);
        Bounds+=Group-FVector2D(Reach,Reach);
        Bounds+=Group+FVector2D(Reach,Reach);
        Bounds+=P-Dir*FMath::Max(7.f,BeamM);
        const FVector2D BowGroup=Group+Dir*(.92*LengthM);
        Bounds+=BowGroup-FVector2D(BeamM,BeamM);
        Bounds+=BowGroup+FVector2D(BeamM,BeamM);
    }
}

FSeaSample FTrafficTrail::At(FVector2D P, float Now) const
{
    FSeaSample Out;
    if (!Bounds.bIsValid || !Bounds.IsInsideOrOn(P)) return Out;
    // The Kelvin field belongs to the nearest advected segment. Share
    // endpoints between chords and solve the wave only for the winner.
    const auto Group=[&](int32 I)
    {
        const auto& M=Mark[I];
        return FVector2D(M.R,M.G)+FVector2D(Axis[I].R,Axis[I].G)*(.40*M.A*(Now-M.B));
    };
    FVector2D Start=Group(0);
    double Nearest=1.e30, Frac=0.;
    int32 I=INDEX_NONE;
    for (int32 J=1; J<Samples && Axis[J].A>0; ++J)
    {
        const FVector2D End=Group(J), Segment=End-Start, Offset=P-Start;
        const double U=FMath::Clamp(FVector2D::DotProduct(Offset,Segment)/FMath::Max(.001,Segment.SizeSquared()),0.,1.);
        const double Dist=(Offset-U*Segment).SizeSquared();
        if (Dist<Nearest)
        {
            Nearest=Dist;
            Frac=U;
            I=J;
        }
        Start=End;
    }
    if (I==INDEX_NONE) return Out;
    const auto& A=Mark[I-1];
    const auto& B=Mark[I];
    const FVector2D DA(Axis[I-1].R,Axis[I-1].G), DB(Axis[I].R,Axis[I].G);
    const FVector2D PA(A.R,A.G), PB(B.R,B.G);
    const FVector2D Dir=FMath::Lerp(DA,DB,Frac).GetSafeNormal();
    const FVector2D Across(-Dir.Y,Dir.X), Delta=P-FMath::Lerp(PA,PB,Frac);
    const double Age=Now-FMath::Lerp(A.B,B.B,Frac), U=FMath::Lerp(A.A,B.A,Frac);
    const double Along=FVector2D::DotProduct(Delta,Dir), Aft=U*Age-Along;
    const double Span=FMath::Max(2.,.42*LengthM+1.3*U);
    const double Wet=FMath::Lerp(Axis[I-1].A,Axis[I].A,Frac)-1.;
    const double Envelope=Wet*(1.-FMath::SmoothStep(.22*Span,Span,FMath::Max(.40*U*Age-Along,Along-.40*U*Age-.92*LengthM)));
    if (Envelope==0.) return Out;
    const Real4 Wave=SailingWaterMath().Kelvin(Aft,FVector2D::DotProduct(Delta,Across),U,LengthM,BeamM,0.,bTwinHull);
    Out.HeightM=Envelope*Wave.x;
    Out.Gradient=Envelope*(-Dir*Wave.y+Across*Wave.z);
    // The phase pattern advances along the recorded heading at emission
    // speed. Its envelope drifts more slowly.
    Out.SurfaceRiseMps=Envelope*U*Wave.y;
    Out.VelocityMps.Z=Out.SurfaceRiseMps;
    return Out;
}

FSeaSample FTrafficWater::At(FVector2D P,float Now,bool bExcludeYacht) const
{
    FSeaSample Total;
    for (const auto& Trail : Trails)
    {
        if (bExcludeYacht && Trail.bTwinHull) continue;
        const FSeaSample Wave=Trail.At(P,Now);
        Total.HeightM+=Wave.HeightM;
        Total.Gradient+=Wave.Gradient;
        Total.SurfaceRiseMps+=Wave.SurfaceRiseMps;
    }
    Total.VelocityMps.Z=Total.SurfaceRiseMps;
    return Total;
}

void FWaterImpacts::Emit(FVector2D CenterM, float TimeS, float HeightM)
{
    int32 Oldest = 0;
    for (int32 I = 0; I < Count; ++I)
    {
        if (Rings[I].A <= 0 || TimeS-Rings[I].B >= 6) { Oldest=I; break; }
        if (Rings[I].B < Rings[Oldest].B) Oldest=I;
    }
    Rings[Oldest] = FLinearColor(CenterM.X,CenterM.Y,TimeS,HeightM);
}

FSeaSample FWaterImpacts::At(FVector2D XYm, double TimeS, double DepthM) const
{
    FSeaSample Result;
    for (const FLinearColor& Ring : Rings)
    {
        const auto Wave = SailingWaterMath().Impact(XYm.X-Ring.R, XYm.Y-Ring.G, TimeS-Ring.B, Ring.A);
        Result.HeightM += Wave.x;
        Result.Gradient += FVector2D(Wave.y,Wave.z);
        Result.SurfaceRiseMps += Wave.w;
        Result.VelocityMps.Z += Wave.w;
    }
    for (const FLinearColor& Print : WhalePrints)
    {
        if (Print.A<=0 || TimeS-Print.B>=12.) continue;
        const auto Wave = SailingWaterMath().WhaleRing(XYm.X-Print.R, XYm.Y-Print.G, TimeS-Print.B, Print.A);
        Result.HeightM += Wave.x;
        Result.Gradient += FVector2D(Wave.y, Wave.z);
        Result.SurfaceRiseMps += Wave.w;
        Result.VelocityMps.Z += Wave.w;
    }
    if (DepthM>0) Result.VelocityMps.Z *= FMath::Exp(-1.4*DepthM);
    return Result;
}
FLinearColor SeaWaveParameter(int32 Index, FSeaFrame Frame)
{
    const FWaveMode& Mode = WaveModes[Index];
    return FLinearColor(Mode.Direction.X * Mode.K, Mode.Direction.Y * Mode.K, SeaWaveAmplitude(Index, Frame.Scale),
        FMath::Fmod(Waves[Index].PhaseRad - Mode.Omega * Frame.TimeS, 2.0 * UE_DOUBLE_PI));
}

double SignificantWaveHeight(double Scale)
{
    double Variance = 0;
    for (int32 Index = 0; Index < SeaWaveCount; ++Index)
    {
        const double Amplitude = SeaWaveAmplitude(Index, Scale);
        Variance += Amplitude * Amplitude * (.5 + FMath::Square(WaveModes[Index].K * Amplitude) / 8.);
    }
    return 4.0 * FMath::Sqrt(Variance);
}

FVector TrueWind(double TimeS, double SeaScale)
{
    const double TowardRad = FMath::DegreesToRadians(-93.0 + 4.0 * FMath::Sin(TimeS * 0.041));
    const double Speed = 8.5 * (1.0 + 0.12 * FMath::Sin(TimeS * 0.091) + 0.04 * FMath::Sin(TimeS * 0.37));
    const double Gale = FMath::SmoothStep(2.,double(HurricaneSeaScale),SeaScale);
    const double WindScale = SeaScale<=1. ? SeaScale : FMath::Sqrt(SeaScale)+1.95*Gale*Gale;
    return FVector(FMath::Cos(TowardRad), FMath::Sin(TowardRad), 0.0) * (Speed*WindScale);
}

float AdvanceSeaScale(float Current, float Target, float DeltaSeconds)
{
    // A passing rain band changes the light quickly. Limit the energy added to
    // the wave field so a weather change cannot grow a crest through the deck.
    const float Change = Target-Current;
    const float BuildRate = FMath::Lerp(.19f, .103f, FMath::SmoothStep(1.f, 2.f, Current));
    const float Rate = Change>0 ? FMath::Lerp(BuildRate,.075f,FMath::SmoothStep(3.7f,4.15f,Current)) : .10f;
    const float Dt = FMath::Max(0.f,DeltaSeconds);
    return Current + FMath::Clamp(Change*(1.f-FMath::Exp(-.35f*Dt)),-Rate*Dt,Rate*Dt);
}

FSail SolveSail(const FVector& Forward, const FVector& RelativeAir, const FHelm& Helm)
{
    FSail Result;
    const FVector Right = RightOf(Forward);
    const double AirForward = FVector::DotProduct(RelativeAir, Forward);
    const double AirRight = FVector::DotProduct(RelativeAir, Right);
    const double SpeedSquared = FMath::Square(AirForward) + FMath::Square(AirRight);
    if (SpeedSquared < 1e-6)
    {
        return Result;
    }

    Result.ApparentSpeedMps = FMath::Sqrt(SpeedSquared);
    Result.ApparentAngleRad = FMath::Atan2(-AirRight, -AirForward);
    const double AngleDeg = FMath::RadiansToDegrees(FMath::Abs(Result.ApparentAngleRad));
    // Ease the automatic sheet when backing under power so a filled sail
    // cannot cancel the propellers during a stern-first manoeuvre.
    const double ReverseEase = Helm.bEngineOn ? FMath::SmoothStep(0., .65, -Helm.Throttle) : 0.;
    const double SheetDeg = Helm.bAutoTrim ? FMath::Clamp(AngleDeg - 16.0 * (1.0 - ReverseEase), 7.0, 87.0)
        : FMath::Lerp(7.0, 87.0, FMath::Clamp(Helm.SheetEase, 0.0, 1.0));
    Result.SheetAngleRad = FMath::DegreesToRadians(SheetDeg);

    const double Alpha = FMath::DegreesToRadians(FMath::Clamp(AngleDeg - SheetDeg, 0.0, 90.0));
    constexpr double Stall = UE_DOUBLE_PI * 18.0 / 180.0;
    const double Attached = 1.22 * FMath::Sin(0.5 * UE_DOUBLE_PI * FMath::Min(Alpha / Stall, 1.0));
    const double Separation = FMath::SmoothStep(Stall, 0.62, Alpha);
    const double Fill = FMath::SmoothStep(28.0, 46.0, AngleDeg) * FMath::SmoothStep(0.0, 0.12, Alpha);
    const double Lift = Fill * FMath::Lerp(Attached, 1.12 * FMath::Sin(2.0 * Alpha), Separation);
    const double Drag = 0.025 + Fill * (0.08 * FMath::Square(Lift) + 1.10 * FMath::Square(FMath::Sin(Alpha)));

    const FVector DragDir = (Forward * AirForward + Right * AirRight) / Result.ApparentSpeedMps;
    const double Tack = AirRight >= 0.0 ? 1.0 : -1.0;
    const FVector LiftDir = (Forward * FMath::Abs(AirRight) - Right * (Tack * AirForward)) / Result.ApparentSpeedMps;
    // Spill increasing pressure from the rig above a fresh breeze. Drive and heel still
    // rise in gusts, but the full sail cannot lever a hull out of the water in a gale.
    constexpr double ReefPressureSpeedSq = 12.*12.;
    const double Excess = FMath::Max(0.,SpeedSquared - ReefPressureSpeedSq);
    const double WorkingSpeedSq = FMath::Min(SpeedSquared,ReefPressureSpeedSq) + Excess/(1.+Excess/80.);
    Result.WorkingAreaFraction = WorkingSpeedSq/SpeedSquared;
    Result.ForceN = 0.5 * AirDensity * WorkingSpeedSq * SailAreaM2 * (Lift * LiftDir + Drag * DragDir);
    return Result;
}

FLoads CalculateLoads(const FRigidState& State, const FHelm& Helm, double TimeS, double SeaScale,
                      bool bCoralPass, const FWaterImpacts* Impacts, const FWakeHistory* Wake, const FTrafficWater* Traffic,
                      double PassageScale)
{
    FLoads Loads;
    PassageScale=FMath::Max(.1,PassageScale);
    const double CruiseScale=HullSpeedScale*PassageScale;
    const auto Point = [&State](const FVector& LocalM) { return State.OriginM + State.Rotation.RotateVector(LocalM); };
    const auto VelocityAt = [&State](const FVector& WorldM)
    {
        return State.VelocityMps + FVector::CrossProduct(State.AngularVelocityRad, WorldM - State.CenterOfMassM);
    };
    const auto Apply = [&State, &Loads](const FVector& ForceN, const FVector& WorldM)
    {
        Loads.ForceN += ForceN;
        Loads.TorqueNm += FVector::CrossProduct(WorldM - State.CenterOfMassM, ForceN);
    };

    const FVector Forward = State.Rotation.GetForwardVector().GetSafeNormal2D(UE_SMALL_NUMBER,
        FVector::CrossProduct(State.Rotation.GetRightVector(),FVector::UpVector).GetSafeNormal2D());
    const FVector Right = RightOf(Forward);
    double Waterline = 0., Rise = 0., WaveAcceleration = 0., WetStations = 0.;
    double BowMoment = 0., BeamMoment = 0., BowSpanSq = 0., BeamSpanSq = 0.;
    double BowRiseMoment = 0., BeamRiseMoment = 0., BowAccelerationMoment = 0.;
    const double HeadSea = FMath::SmoothStep(3.,8.,FMath::Abs(FVector::DotProduct(State.VelocityMps,Forward)))
        * FMath::SmoothStep(1.6,3.8,SeaScale);
    double BowEntrySq = 0., EntryLiftN = 0.;
    double PropWet = 0., PropBalance = 0.;
    FVector EntryTorqueNm = FVector::ZeroVector;
    for (const double X : StationsX)
    {
        for (const double Y : StationsY)
        {
            const FVector Station = Point({ X, Y, -StaticDraftM });
            const FVector2D XY(Station);
            double DisturbanceM=0., TrafficRiseMps=0.;
            if (Impacts) DisturbanceM+=Impacts->At(XY,TimeS).HeightM;
            if (Wake) DisturbanceM+=Wake->At(XY,TimeS).HeightM;
            if (Traffic)
            {
                const FSeaSample Train=Traffic->At(XY,TimeS);
                DisturbanceM+=Train.HeightM;
                // A station riding with a crest sees no rise. A crossing
                // wake loads the near pontoon first. Limit short-wave slams
                // so a sharp local slope cannot lift the whole waterplane.
                const double Encounter=Train.SurfaceRiseMps+FVector2D::DotProduct(Train.Gradient,FVector2D(VelocityAt(Station)));
                TrafficRiseMps=FMath::Clamp(Encounter,-1.8,1.8);
            }
            const FSeaSample Sea=EvaluateSea<true,true>(XY,TimeS,StaticDraftM,SeaScale,bCoralPass,
                FVector2D(State.VelocityMps),DisturbanceM,TrafficRiseMps);
            const double Depth = Sea.HeightM-Station.Z;
            const double Wet = FMath::SmoothStep(0.,StaticDraftM*.55,Depth);
            WetStations += Wet;
            if (X==StationsX[0])
            {
                // Reuse the two aft samples. Each screw loses bite separately
                // as the disc breaks the surface in pitch or roll.
                const double ShaftDepth=Depth-(StaticDraftM-.55)*State.Rotation.GetUpVector().Z;
                const double Share=.5*FMath::SmoothStep(-.14,.25,ShaftDepth);
                Loads.PropImmersion[Y>0. ? 1 : 0] = float(2.*Share);
                PropWet+=Share;
                PropBalance+=Share*Y;
            }
            const double Entry = FMath::Clamp(Sea.SwellRiseMps-VelocityAt(Station).Z,0.,6.);
            if (X == StationsX[UE_ARRAY_COUNT(StationsX)-1])
                BowEntrySq += Wet*Entry*Entry;
            // Resolve a one-sided impact where it happens. Fade dynamic pressure
            // out at the loaded draft, where the heave damper takes over.
            const double Immersing = Wet*(1.-FMath::SmoothStep(.35*StaticDraftM,StaticDraftM,Depth));
            const double Pressure = .5*WaterDensity*FMath::Square(FMath::Max(0.,Entry-.8));
            const double Lift = Immersing*FMath::Min(Pressure*WaterplanePerStationM2,.30*MassKg*Gravity/StationCount);
            EntryLiftN += Lift;
            EntryTorqueNm += FVector::CrossProduct(Station-State.CenterOfMassM,FVector(0.,0.,Lift));
            Waterline += Sea.HeightM;
            WaveAcceleration += Sea.SwellAccelerationMps2;
            // Only the sustained rise of the supporting plane entrains both hulls.
            // Short ripples and the boat's own wash still contribute displacement.
            Rise += Sea.SwellRiseMps;
            BowMoment += X*Sea.HeightM;
            BeamMoment += Y*Sea.HeightM;
            BowRiseMoment += X*Sea.SwellRiseMps;
            BowAccelerationMoment += X*Sea.SwellAccelerationMps2;
            BeamRiseMoment += Y*Sea.SwellRiseMps;
            BowSpanSq += X*X;
            BeamSpanSq += Y*Y;
        }
    }

    // Fit one supporting waterplane to both hulls. Short crests at one bow cannot
    // kick the entire rigid body. The loaded draft still puts the model at its authored waterline.
    const double AbovePlane = State.OriginM.Z-Waterline/StationCount;
    // Keep the loaded hull coupled through the crest of a fast head sea.
    const double WaveCoupling = (1.-FMath::SmoothStep(StaticDraftM*.48,StaticDraftM*1.9,AbovePlane))
        * FMath::SmoothStep(1.6,3.8,SeaScale);
    // The fitted plane can stay close after the last pontoon leaves the water.
    // Fade its heave and righting loads with actual contact, not the air gap.
    const double SwellContact = FMath::Min(WaveCoupling,WetStations);
    const double Contact = FMath::Max(SwellContact,FMath::Min(1.,WetStations*.5));
    const double HeaveFrequency = 3.4 + (1.8+2.0*HeadSea)*WaveCoupling; // rad/s, including the water accelerated with the hulls
    // Long-wave pressure starts slowing the ascent before the crest passes underneath.
    const double Heave = FMath::Clamp(WaveAcceleration/StationCount,-Gravity*(1.+1.25*WaveCoupling),Gravity*(1.+.75*WaveCoupling))
        + HeaveFrequency*HeaveFrequency*(Waterline/StationCount-State.OriginM.Z)
        + 1.85*HeaveFrequency*(Rise/StationCount-State.VelocityMps.Z);
    // A calm surface cannot pull a departing hull down. In a steep sea the
    // added water mass follows the accelerating wave plane through the crest.
    const double ReactionN = Contact*MassKg*FMath::Max(-1.75*WaveCoupling*Gravity,Gravity+Heave)+EntryLiftN;
    const double LimitN = (2.15+1.1*WaveCoupling)*MassKg*Gravity;
    const double ImpactScale = ReactionN>LimitN ? LimitN/ReactionN : 1.;
    Loads.ForceN.Z += ReactionN*ImpactScale;
    Loads.TorqueNm += EntryTorqueNm*ImpactScale;
    const FVector CenterOfEffort = Point({ 0.25, 0.0, 4.4 });
    if (Helm.Mooring.Active())
    {
        Helm.Mooring.Apply(State,Loads);
    }
    else if (Helm.bHoveTo)
    {
        const FVector2D Offset = Helm.AnchorM - FVector2D(State.OriginM);
        const FVector2D Holding = (Offset * 780.0 - FVector2D(State.VelocityMps) * 6100.0).GetClampedToMaxSize(21000.0);
        Loads.ForceN += FVector(Holding, 0);
    }
    else
    {
        const FVector RelativeAir=TrueWind(TimeS,SeaScale)-VelocityAt(CenterOfEffort);
        const FSail Sail=SolveSail(Forward,RelativeAir,Helm);
        FVector Force=Sail.ForceN;
        if (!Helm.bEngineOn)
        {
            // Match longitudinal sail drive to the faster hull's resistance curve.
            // Heel, leeway, sheet angle and the apparent-wind instruments use real airflow.
            const double Headway=FVector::DotProduct(State.VelocityMps,Forward);
            const FVector PolarAir=RelativeAir+Forward*(Headway*(1.-1./PassageScale));
            const FSail Drive=SolveSail(Forward,PolarAir,Helm);
            Force+=Forward*FVector::DotProduct(Drive.ForceN-Force,Forward);
        }
        const double EffortHeight = 2.6 + 1.8*FMath::Sqrt(Sail.WorkingAreaFraction);
        Apply(Force,Point({.25,0.,EffortHeight}));
    }

    const FVector Keel = Point({ 0.0, 0.0, -0.78 });
    const FVector Slope = Forward*(BowMoment/BowSpanSq) + Right*(BeamMoment/BeamSpanSq);
    // Orbital motion decays below the local waterplane, including at the top of a high crest.
    const auto Immersion = [&](const FVector& At)
    {
        return FMath::Max(0.,Waterline/StationCount + FVector::DotProduct(Slope,At-State.OriginM) - At.Z);
    };
    const FSeaSample KeelSea = SampleSea({ Keel.X, Keel.Y }, TimeS, Immersion(Keel), SeaScale, bCoralPass);
    const double HullWet = FMath::SmoothStep(-0.12, 0.35, KeelSea.HeightM - Keel.Z);
    const FVector Flow = VelocityAt(Keel) - KeelSea.VelocityMps;
    const double U = FVector::DotProduct(Flow, Forward);
    const double V = FVector::DotProduct(Flow, Right);
    const double KeelLimit = 750.0 * (U * U + V * V);
    const double KeelLift = FMath::Clamp(-1550.0 * FMath::Abs(U) * V, -KeelLimit, KeelLimit);
    // Evaluate the resistance curve at the equivalent original cruising speed.
    // Use the same through-water scale for viscous drag and the hull-speed knee.
    const double ResistanceSpeed = U / CruiseScale;
    const double CruiseDrag = (65.0 + 165.0*FMath::Abs(ResistanceSpeed))*ResistanceSpeed;
    // Above the full-power cruising point the two displacement hulls make
    // steep bow waves. Each bow also loses headway as it meets a rising face.
    const double AboveCruise = FMath::Max(0.,FMath::Abs(U)/PassageScale-8.);
    const double WaveMaking = .95*WaterDensity*AboveCruise*AboveCruise;
    const double BowDrag = .5*WaterDensity*1.7*(BowEntrySq/UE_ARRAY_COUNT(StationsY))
        * FMath::SmoothStep(0.,4.,U);
    const double Surge = -CruiseDrag-FMath::Sign(U)*WaveMaking-BowDrag;
    const double Sway = KeelLift - (280.0 * V + 900.0 * V * FMath::Abs(V));
    Apply(HullWet * (Forward * Surge + Right * Sway), Keel);

    const double Throttle = FMath::Clamp(Helm.Throttle, -1.0, 1.0);
    // Near zero sternway the propellers can deliver their static pull even
    // against a filled sail. Thrust falls to the cruising value as inflow builds.
    const double AsternThrust = FMath::Lerp(4750., 2900., FMath::SmoothStep(0., 3., -U));
    const double Thrust = Helm.bEngineOn ? (Throttle >= 0.0 ? 5000.0 : AsternThrust) * Throttle : 0.0;
    if (PropWet>0.)
        Apply(PropWet * Forward * Thrust, Point({ -3.8, PropBalance/PropWet, -0.55 }));

    const FVector Rudder = Point({ -4.7, 0.0, -0.62 });
    const FSeaSample RudderSea = SampleSea({ Rudder.X, Rudder.Y }, TimeS, Immersion(Rudder), SeaScale, bCoralPass);
    const double RudderWet = FMath::SmoothStep(-0.08, 0.35, RudderSea.HeightM - Rudder.Z);
    const FVector SternFlow = VelocityAt(Rudder) - RudderSea.VelocityMps;
    const double PropWash = 0.35 * FMath::Sqrt(2.0 * PropWet * FMath::Max(0.0, Thrust) / (WaterDensity * 0.42));
    const double RawAxial = FVector::DotProduct(SternFlow, Forward) + PropWash;
    const double AxialSpeed = FMath::Abs(RawAxial);
    const double EffectiveAxial = FMath::Sign(RawAxial) * (FMath::Min(AxialSpeed, 3.8) + 0.25 * FMath::Max(0.0, AxialSpeed - 3.8));
    const double Delta = FMath::DegreesToRadians(MaxRudderDegrees) * FMath::Clamp(Helm.Rudder, -1.0, 1.0);
    const double SteeredFlow = FMath::Sin(Delta) * FMath::Cos(Delta) * EffectiveAxial;
    const double SideForceScale = -520.0 * FMath::Abs(EffectiveAxial);
    const double OpposingSide = SideForceScale * (SteeredFlow + 0.42 * FVector::DotProduct(SternFlow, Right));
    const double RudderDrag = -FMath::Sign(U) * FMath::Abs(OpposingSide * FMath::Sin(Delta)) * 0.65;
    Apply(RudderWet * (Right * OpposingSide + Forward * RudderDrag), Rudder);


    // A short, steep face runs under the boat before the full waterplane can heel to it.
    // Limit the slope the yacht takes up smoothly while leaving the swell's full height.
    // At speed the head sea arrives several times faster than its earth-fixed period.
    // Let the bows follow more of the fore-and-aft rise without increasing beam roll.
    const double MaxRideSlope = .43+.15*HeadSea*FMath::Abs(FVector::DotProduct(Slope.GetSafeNormal(),Forward));
    const double Response = FMath::InvSqrt(1.+Slope.SizeSquared()/(MaxRideSlope*MaxRideSlope));
    const FVector WaterNormal = FVector::UpVector - Slope*Response;
    const FVector TargetUp = WaterNormal.GetSafeNormal();
    // Damp rotation relative to the moving long-wave plane. A short chop crossing
    // one bow still has to raise the loaded hull through the restoring moment.
    const FVector SlopeRate = Forward*(BowRiseMoment/BowSpanSq) + Right*(BeamRiseMoment/BeamSpanSq);
    const FVector NormalRate = -Response*(SlopeRate-Slope*(FVector::DotProduct(Slope,SlopeRate)*
        FMath::Square(Response/MaxRideSlope)));
    const FVector WaterSpin = FVector::CrossProduct(WaterNormal,NormalRate)/WaterNormal.SizeSquared();
    const FVector Up = State.Rotation.GetUpVector();
    const FVector TowardLevel = FVector::CrossProduct(Up,TargetUp);
    const double SinTilt = TowardLevel.Size();
    const double Tilt = FMath::Atan2(SinTilt,FVector::DotProduct(Up,TargetUp));
    const FVector Axis = SinTilt > 1e-5 ? TowardLevel / SinTilt : Forward;
    const FVector TiltError = Axis * FMath::Min(Tilt,1.2);
    const auto RightingMoment = [&](const FVector& Direction,double LeverM,double Damping)
    {
        const double Rate = FVector::DotProduct(State.AngularVelocityRad-WaterSpin,Direction);
        return MassKg*Gravity*LeverM*FVector::DotProduct(TiltError,Direction) - Damping*FMath::Clamp(Rate,-2.,2.);
    };
    // A powered head sea crosses the eight-metre waterplane quickly. Its
    // differential vertical acceleration starts pitching the bows before
    // there is a large angle error for the righting moment to correct.
    const double PitchAccel = -(BowAccelerationMoment/BowSpanSq)*Response*Response*Response;
    const double PitchInertia = MassKg*11.;
    const double PitchMoment = RightingMoment(Right,8.+9.*HeadSea,320000.+100000.*HeadSea)
        + HeadSea*PitchInertia*FMath::Clamp(PitchAccel,-1.8,1.8);
    // Quadratic roll resistance of the two separated immersed hulls.
    const double RollRate = FMath::Clamp(FVector::DotProduct(State.AngularVelocityRad-WaterSpin,Forward),-2.,2.);
    const double RollDrag = .5*WaterDensity*WaterplanePerStationM2*StationCount*
        FMath::Pow(FMath::Abs(StationsY[0]),3.)*RollRate*FMath::Abs(RollRate);
    Loads.TorqueNm += Contact * (Forward*(RightingMoment(Forward,4.1,155000.)-RollDrag) + Right*PitchMoment);
    Loads.TorqueNm.Z -= HullWet*5600.*State.AngularVelocityRad.Z;
    if (!Helm.bHoveTo && !Helm.Mooring.Active())
    {
        // Close the loop on yaw in the world frame. A passing crest can lift
        // the rudder or reverse local flow without reversing the helm command.
        const FVector Heading = Forward.GetSafeNormal2D();
        const FVector Beam(-Heading.Y, Heading.X, 0.);
        const double GroundSurge = FVector::DotProduct(State.VelocityMps, Heading);
        const double SwaySpeed = FVector::DotProduct(State.VelocityMps, Beam);
        const double Drive = Helm.bEngineOn ? Throttle : 0.;
        // A selected gear gives direction at a crawl. Under sail the rudders
        // use the yacht's own headway, including when she makes sternway in a tack.
        const bool bPowered = FMath::Abs(Drive) > .02;
        const double Speed = FMath::Abs(GroundSurge);
        // Rebound off a fender is not a reverse command. Still honour an intentional
        // astern gear, and retain the normal sternway response under sail offshore.
        const double Direction = bPowered ? FMath::Sign(Drive) : (!Helm.bByPier && GroundSurge < 0. ? -1. : 1.);
        const double Steer = FMath::Clamp(Helm.Rudder, -1., 1.);
        const double Way = FMath::SmoothStep(.05, 1.1, Speed);
        const double Authority = FMath::Max(Way*HullWet, PropWet*FMath::SmoothStep(0., .08, FMath::Abs(Drive)));
        const double SailAuthority = HullWet * FMath::SmoothStep(.025, .52, Speed);
        const double SlowTurn = bPowered ? 1. : FMath::Lerp(.48, 1., FMath::SmoothStep(0., 1.4, Speed));
        // At passage speed a fixed yaw rate demands ever more lateral force.
        // Bound the turn by available grip. Keep close-quarters control at low speed.
        const double Running = FMath::SmoothStep(1., 6., Speed);
        const double TurnLimit = FMath::Min(FMath::Lerp(.44,.30,Running), 2.35/FMath::Max(1.,Speed));
        // Small inputs trim the course at speed, full lock remains available.
        const double FineSteer = Steer * (1.-.58*Running*(1.-FMath::Abs(Steer)));
        const double Command = Direction * FineSteer * SlowTurn * TurnLimit;
        const double YawRate = State.AngularVelocityRad.Z;
        const double YawTorque = FMath::Clamp((Command-YawRate)*320000., -148000., 148000.);
        const double SteeringAuthority = bPowered ? Authority*FMath::Max(PropWet,RudderWet)
            : FMath::Max(SailAuthority,Authority)*RudderWet;
        Loads.TorqueNm.Z = FMath::Lerp(Loads.TorqueNm.Z, YawTorque, SteeringAuthority);
        if (Authority > 0.)
        {
            const double ForceAcross = FVector::DotProduct(Loads.ForceN, Beam);
            // The keels load up as the hull actually turns, not on key-down.
            // Leave some leeway and apply the reaction below the centre of mass.
            const double Cornering = Running * FMath::Clamp(GroundSurge*YawRate,-2.35,2.35);
            const double Grip = MassKg * FMath::Clamp(.72*Cornering-1.55*SwaySpeed, -3.2, 3.2);
            Apply(Beam * ((Grip-ForceAcross)*Authority*.92), Keel);
        }
        if (Drive != 0. && PropWet>0.)
        {
            const double SpeedDemand = Drive * CruiseScale * (Drive > 0. ? 5.28 : 2.6);
            // Keep passage speeds, but limit spin-up to the available thrust
            // per loaded mass. Hull resistance also helps when changing gear.
            const double Error = SpeedDemand-GroundSurge;
            const double Brake = Error*GroundSurge<0. ? FMath::Min(1.2,FMath::Abs(Surge)/MassKg) : 0.;
            const double Limit = FMath::Abs(Thrust)/MassKg+Brake;
            // Turning expends power even while the engine governor holds speed.
            const double TurnDrag = .24*Running*FMath::Min(2.35,FMath::Abs(GroundSurge*YawRate))*FMath::Abs(Steer);
            // The governor replaces longitudinal forces in proportion to
            // screw immersion. Preserve the bow's entry loss in that share.
            const double EntryDrag=FMath::SmoothStep(3.,7.,GroundSurge)*FMath::Min(.8,BowDrag/MassKg);
            const double Accel = FMath::Clamp(Error*.8,-Limit,Limit) - FMath::Sign(GroundSurge)*TurnDrag - EntryDrag;
            const double ForceAlong = FVector::DotProduct(Loads.ForceN,Heading);
            Loads.ForceN += Heading*((MassKg*Accel-ForceAlong)*PropWet*FMath::SmoothStep(0.,.06,FMath::Abs(Drive)));
        }
    }
    return Loads;
}
}
