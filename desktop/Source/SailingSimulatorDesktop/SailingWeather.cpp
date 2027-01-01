#include "SailingWeather.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ProceduralMeshComponent.h"
#include "RHI.h"
#include "SailingExplorer.h"
#include "SailingGroundCover.h"
#include "SailingJetSki.h"
#include "SailingMegaIsland.h"
#include "SailingTrial.h"
#include "SailingWake.h"
#include "SailingWeatherQuads.h"
#include "UnrealClient.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr int32 RainCount = 4096;
constexpr int32 LavaBombCount=30;
constexpr double EruptionInterval=15.*60.;
constexpr double EruptionDuration=38.;

// A fast turn can fold a ballistic sheet through itself. Draw its mass
// as overlapping soft droplets instead of bridging across those folds.
// Expand from the back so each input and its two earlier neighbours are
// still intact when read. Mesh storage is allocated once in BeginPlay.
void ScatterSheet(int32 Start,const FVector& Eye,const FVector& Right,
                  TArray<FVector>& Points,TArray<FVector2D>& UVs,TArray<FLinearColor>& Colors)
{
    using FSheet=Sailing::FSpraySheet;
    for (int32 I=FSheet::Vertices-1; I>=0; --I)
    {
        const int32 At=Start+I, V=Start+I*4;
        const double Across=UVs[At].Y;
        FLinearColor Color=Colors[At];
        // The narrow root is already covered by the aerated surface film.
        // Fade into the spray as it breaks free to avoid a string of bright
        // beads against the hull at low speed.
        const float Mass=Color.A*FMath::SmoothStep(.0,.30,Across)*(1.-FMath::SmoothStep(.60,1.,Across))
            *FMath::SmoothStep(.01f,.19f,Color.B);
        if (Mass<.01f || I<FSheet::Rows)
        {
            for (int32 J=0; J<4; ++J) Points[V+J]=Eye;
            continue;
        }
        FVector Center=Points[At];
        const FVector View=(Center-Eye).GetSafeNormal();
        const auto Project=[&](FVector Delta) { return Delta-View*FVector::DotProduct(Delta,View); };
        const FVector Spread=Project(Center-Points[At-1]);
        const FVector Along=Project(Center-Points[At-FSheet::Rows]);
        const FVector Up=Spread.GetSafeNormal(UE_SMALL_NUMBER,FVector::CrossProduct(Right,View));
        const FVector Side=FVector::CrossProduct(View,Up).GetSafeNormal(UE_SMALL_NUMBER,Right);
        // The birth coordinate follows the water even as it changes slots.
        // Break up the sampling lattice without frame-random flicker.
        const double Phase=UVs[At].X*13.72+Across*41.7;
        const float Seed=.5+.5*FMath::Sin(Phase*2.35);
        // A sample seen along its path must not collapse into an upright
        // streak. Give the atomized fringe a wider, thinner envelope as it
        // spreads. Reduce density as the projected area increases.
        const double H=FMath::Clamp(Spread.Size()*.83,6.,19.);
        const double Span=FMath::Abs(FVector::DotProduct(Along,Side));
        const double Diffusion=Color.B*(.6+.4*Across);
        const double W=FMath::Clamp(.80*Span+7.+12.*Diffusion,.87*H,32.);
        Center+=Up*(.40*H*FMath::Cos(Phase))+Side*(.50*W*FMath::Sin(Phase));
        const FVector X=Side*W, Y=Up*H;
        Points[V]=Center-X-Y;
        Points[V+1]=Center+X-Y;
        Points[V+2]=Center-X+Y;
        Points[V+3]=Center+X+Y;
        Color.G=Seed;
        Color.A=Mass*(.44f+.32f*Seed)*FMath::Clamp((Span+6.)/W,.38,1.)/(1.+1.25*Diffusion);
        for (int32 J=0; J<4; ++J) Colors[V+J]=Color;
    }
}
#define CORAL_CAY(Name,CX,CY,RX,RY,Rise,Ridge,Phase)
#define CORAL_VOLCANO(X,Y,Radius,Rim) const FVector2D VolcanoCenterCm(X*100.,Y*100.);
#include "CoralPassLayout.inl"
#undef CORAL_VOLCANO
#undef CORAL_CAY

struct FWeather
{
    const TCHAR* Name;
    float Altitude;
    float Azimuth;
    float SunLux;
    float MoonLux;
    float SkyIntensity;
    float Fog;
    float Scattering;
    float CloudCoverage;
    float CloudDensity;
    float SeaScale;
    float Rain;
};

constexpr FWeather Conditions[] = {
    { TEXT("Trade winds"), 36, -23, 86000, 0, 1.08f, 0.0028f, 1.0f, -0.48f, 0.0f, 1.0f, 0 },
    { TEXT("Golden hour"), 6, -7, 65000, 0, 1.04f, 0.0022f, 1.24f, -0.15f, 0.009f, 1.05f, 0 },
    { TEXT("Squall"), 19, -28, 3800, 0, 0.60f, 0.0135f, 2.4f, 0.13f, 0.030f, 2.43f, 1 },
    { TEXT("Moonlight"), -13, 25, 0, .65f, 0.38f, 0.0031f, 1.8f, -0.28f, 0.010f, 0.70f, 0 },
    { TEXT("Twilight"), -4.6f, 27, 15500, .38f, .88f, .0025f, 1.35f, -.31f, .006f, .82f, 0 },
};

struct FClimate
{
    const TCHAR* Name;
    float Sun, Sky, Fog, Cloud, Coverage, Waves, Rain, StormSky;
};
// For a horizontal ray at sea level UE's height integral reduces to ln(2),
// then exp2 attenuates the contrast. 10 * ln(20) / ln(2)^2 gives the
// nominal 5% contrast range in metres before the renderer's opacity cap.
constexpr float RainExtinction(float VisibilityM)
{
    return 62.351f / VisibilityM;
}
constexpr FClimate Climates[] = {
    {TEXT("Clear"),    1.f,   1.f,  0,      0,     0,   1.f,  0,    0},
    {TEXT("Cloudy"),   .83f,  .98f, .0007f, .009f, .25f,1.14f,0,    .08f},
    {TEXT("Overcast"), .24f,  .98f, .0030f, .017f, .43f,1.38f,0,    .44f},
    {TEXT("Rain"),     .21f,  .79f, RainExtinction(4200.f), .022f, .51f,1.61f,.42f, .55f},
    {TEXT("Downpour"), .083f, .66f, RainExtinction(1400.f), .027f, .57f,1.94f,.83f, .78f},
    {TEXT("Storm"),    3800.f/86000.f,.60f/1.08f,RainExtinction(780.f),.030f,.61f,Sailing::StormSeaScale,1.f,1.f},
    {TEXT("Hurricane"),.028f, .49f, RainExtinction(330.f), .037f, .76f,Sailing::HurricaneSeaScale,1.f,1.f},
    {TEXT("Calm"),     1.f,   1.f,  0,      0,     0,   .16f, 0,    0},
};
}

ASailingWeather::ASailingWeather()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("WeatherRoot")));
    GroundCover=CreateDefaultSubobject<USailingGroundCover>(TEXT("Coastal ground cover"));
    const auto Effect = [this](FName Name)
    {
        UProceduralMeshComponent* Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(Name);
        Mesh->SetupAttachment(GetRootComponent());
        Mesh->SetAbsolute(true, true, true);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetCastShadow(false);
        Mesh->SetVisibleInRayTracing(false);
        Mesh->SetVisibility(false);
        return Mesh;
    };
    auto Aircraft = [this](FName Name, UStaticMesh* Model) {
        auto* Mesh=CreateDefaultSubobject<UStaticMeshComponent>(Name);
        Mesh->SetupAttachment(GetRootComponent());
        Mesh->SetStaticMesh(Model);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetCanEverAffectNavigation(false);
        return Mesh;
    };
    static ConstructorHelpers::FObjectFinder<UStaticMesh> BushModel(TEXT("/Game/Coastal/Meshes/SM_Floatplane.SM_Floatplane"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> JetModel(TEXT("/Game/Coastal/Meshes/SM_Airliner.SM_Airliner"));
    Floatplane=Aircraft(TEXT("Sightseeing floatplane"),BushModel.Object);
    Airliner=Aircraft(TEXT("Cruising airliner"),JetModel.Object);
    Airliner->SetCastShadow(false);
    CrossingAirliner=Aircraft(TEXT("Crossing airliner"),JetModel.Object);
    CrossingAirliner->SetCastShadow(false);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> StuntModel(TEXT("/Game/Coastal/Meshes/SM_StuntPlane.SM_StuntPlane"));
    StuntPlane=Aircraft(TEXT("Aerobatic plane"),StuntModel.Object);
    StuntPlane->SetVisibility(false);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Lens(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Red(TEXT("/Game/MegaIsland/Materials/M_LightRed"));
    LavaBombs=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Volcanic ejecta"));
    LavaBombs->SetupAttachment(GetRootComponent());
    LavaBombs->SetStaticMesh(Lens.Object);
    LavaBombs->SetMaterial(0,Red.Object);
    LavaBombs->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    LavaBombs->SetCastShadow(false);
    LavaBombs->SetVisibleInRayTracing(false);
    LavaBombs->SetVisibility(false);
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Green(TEXT("/Game/MegaIsland/Materials/M_LightGreen"));
    PortWingLight=Aircraft(TEXT("Port wingtip"),Lens.Object);
    StarboardWingLight=Aircraft(TEXT("Starboard wingtip"),Lens.Object);
    PortWingLight->SetMaterial(0,Red.Object);
    StarboardWingLight->SetMaterial(0,Green.Object);
    for (auto* Tip : {PortWingLight.Get(),StarboardWingLight.Get()})
    {
        Tip->SetRelativeScale3D({.19,.13,.11});
        Tip->SetVisibility(false);
        Tip->SetCastShadow(false);
    }
    TowBanner=Effect(TEXT("Tow banner"));
    DisplaySmoke=Effect(TEXT("Aerobatic smoke"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Cloth(TEXT("/Game/Coastal/Materials/M_FlightBanner.M_FlightBanner"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Smoke(TEXT("/Game/Coastal/Materials/M_DisplaySmoke.M_DisplaySmoke"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Cord(TEXT("/Game/Coastal/Materials/M_AircraftPaint.M_AircraftPaint"));
    TowBanner->SetMaterial(0,Cloth.Object);
    TowBanner->SetMaterial(1,Cord.Object);
    DisplaySmoke->SetMaterial(0,Smoke.Object);
    Rain = Effect(TEXT("Rain"));
    Aerosols = CreateDefaultSubobject<USailingWeatherQuads>(TEXT("AerosolQuads"));
    Aerosols->SetupAttachment(GetRootComponent());
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Motes(TEXT("/Game/Coastal/Materials/M_CoastalAir"));
    Aerosols->SetMaterial(0,Motes.Object);
    SprayQuads = CreateDefaultSubobject<USailingWeatherQuads>(TEXT("SprayQuads"));
    SprayQuads->SetupAttachment(GetRootComponent());
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> SprayMaterial(TEXT("/Game/Coastal/Materials/M_StormSpindrift.M_StormSpindrift"));
    SprayQuads->SetMaterial(0,SprayMaterial.Object);
    BreakerLips = Effect(TEXT("BreakerLips"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> LipMaterial(TEXT("/Game/Coastal/Materials/M_BreakerLip.M_BreakerLip"));
    BreakerLips->SetMaterial(0,LipMaterial.Object);
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> WaterVolume(
        TEXT("/Game/Coastal/Materials/M_UnderwaterOptics.M_UnderwaterOptics"), LOAD_Quiet | LOAD_NoWarn);
    UnderwaterMaterial = WaterVolume.Get();
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Denoise(TEXT("/Game/Coastal/Materials/M_CoastalDenoise"));
    SceneDenoise = Denoise.Object;
    Bolt = Effect(TEXT("Lightning"));
    StrikeLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("LightningBounce"));
    StrikeLight->SetupAttachment(GetRootComponent());
    StrikeLight->SetIntensityUnits(ELightUnits::Lumens);
    StrikeLight->SetIntensity(0);
    StrikeLight->SetAttenuationRadius(120000);
    StrikeLight->SetSourceRadius(600);
    StrikeLight->SetCastShadows(false);
    StrikeLight->SetVolumetricScatteringIntensity(2.25f);
    StrikeLight->SetLightColor(FLinearColor(0.61f, 0.76f, 1.0f));
}

void ASailingWeather::BeginPlay()
{
    Super::BeginPlay();
    PrepareAircraft();
    if (GetWorld()->GetMapName().EndsWith(TEXT("CoralPass")))
    {
        FHitResult Crater;
        const FCollisionQueryParams Query(SCENE_QUERY_STAT(VolcanoVent),true,this);
        if (GetWorld()->LineTraceSingleByChannel(Crater,FVector(VolcanoCenterCm,45000.),
            FVector(VolcanoCenterCm,10000.),ECC_Visibility,Query))
        {
            VolcanoVentCm=Crater.ImpactPoint+FVector(0,0,120.);
            if (auto* Embers=LavaBombs->CreateDynamicMaterialInstance(0))
                Embers->SetScalarParameterValue(TEXT("Intensity"),350.f);
        }
#if WITH_DEV_AUTOMATION_TESTS
        FParse::Value(FCommandLine::Get(),TEXT("SailingVolcanoTimeOffset="),VolcanoTimeOffset);
#endif
    }
    SeaActor = Cast<ASailingSea>(UGameplayStatics::GetActorOfClass(this, ASailingSea::StaticClass()));
    Wake = Cast<ASailingWake>(UGameplayStatics::GetActorOfClass(this,ASailingWake::StaticClass()));
    if (Fog)
    {
        HeightFog = Fog->FindComponentByClass<UExponentialHeightFogComponent>();
        if (HeightFog)
        {
            AirFogColor = HeightFog->FogInscatteringLuminance;
            AirSkyScatter = HeightFog->SkyAtmosphereAmbientContributionColorScale;
            bAirUsesVolume = HeightFog->bEnableVolumetricFog;
        }
    }
    if (Clouds)
    {
        UVolumetricCloudComponent* Cloud = Clouds->FindComponentByClass<UVolumetricCloudComponent>();
        // The broken undercast has longer unobstructed rays than a solid cloud slab.
        // Budget the direct view and its lower-frequency reflection separately.
        Cloud->SetViewSampleCountScale(.77f);
        Cloud->SetShadowViewSampleCountScale(.67f);
        Cloud->SetReflectionViewSampleCountScale(.42f);
        Cloud->SetShadowReflectionViewSampleCountScale(.38f);
        UMaterialInterface* Source = CloudMaterial ? CloudMaterial.Get() : Cloud->GetMaterial();
        if (Source)
        {
            CloudInstance = UMaterialInstanceDynamic::Create(Source, this);
            Cloud->SetMaterial(CloudInstance);
        }
    }
    if (SkyDome)
    {
        DistantSky = SkyDome->GetStaticMeshComponent()->CreateDynamicMaterialInstance(0);
    }
    BoltInstance = UMaterialInstanceDynamic::Create(LightningMaterial, this);
    Bolt->SetMaterial(0, BoltInstance);
    RainInstance = Rain->CreateDynamicMaterialInstance(0,RainMaterial);
    if (Optics && UnderwaterMaterial)
    {
#if WITH_EDITOR
        // On a cold shader cache the fallback draws the default checker over
        // the view. Finish this one post-process while the loading screen is up.
        if (FApp::CanEverRender()) UnderwaterMaterial->EnsureIsComplete();
#endif
        UnderwaterOptics = UMaterialInstanceDynamic::Create(UnderwaterMaterial, this);
    }
    // Only the resolved scene passes through the filter. Instruments and Slate
    // composite afterwards, at display resolution.
    if (Optics && SceneDenoise && !FParse::Param(FCommandLine::Get(), TEXT("SailingNoDenoise")))
        Optics->AddOrUpdateBlendable(SceneDenoise.Get(), 1.f);
    FString StartingWeather;
    if (FParse::Value(FCommandLine::Get(), TEXT("SailingWeather="), StartingWeather))
    {
        if (StartingWeather.Equals(TEXT("day"), ESearchCase::IgnoreCase)) SelectCondition(0);
        if (StartingWeather.Equals(TEXT("golden"), ESearchCase::IgnoreCase)) SelectCondition(1);
        if (StartingWeather.Equals(TEXT("squall"), ESearchCase::IgnoreCase)) SelectCondition(2);
        if (StartingWeather.Equals(TEXT("night"), ESearchCase::IgnoreCase)) SelectCondition(3);
        if (StartingWeather.Equals(TEXT("twilight"), ESearchCase::IgnoreCase)) SelectCondition(4);
        if (StartingWeather.Equals(TEXT("overcast-dusk"), ESearchCase::IgnoreCase))
        {
            SelectLighting(4);
            SelectWeather(2);
        }
        for (int32 I=0; I<UE_ARRAY_COUNT(Climates); ++I)
            if (StartingWeather.Equals(Climates[I].Name, ESearchCase::IgnoreCase))
                SelectWeather(I == 7 ? CalmChoice : I);
        for (int32 I = 0; I < UE_ARRAY_COUNT(Conditions); ++I) Strengths[I] = I == Condition ? 1.0f : 0.0f;
        for (int32 I = 0; I < UE_ARRAY_COUNT(Climates); ++I) ClimateMix[I] = I == Climate ? 1.f : 0.f;
        SurfaceWetness = Climates[Climate].Rain;
        SeaScale = Climate==0 ? Conditions[Condition].SeaScale : Climates[Climate].Waves;
    }
    FParse::Value(FCommandLine::Get(), TEXT("SailingCapture="), CapturePath);
    FRandomStream Drops(1249);
    FProcMeshSection DropsSection;
    const FVector2D Corners[] = {{0,1},{1,1},{0,0},{1,0}};
    for (int32 I = 0; I < RainCount; ++I)
    {
        const FVector Seed(Drops.FRandRange(-3600,3600), Drops.FRandRange(-3600,3600), Drops.FRandRange(0,5000));
        // The shader scales width and fade by radius. Keep fine, close streaks
        // in front of nearby walls instead of hiding most drops behind them.
        constexpr double RainRadiiCm[] = {720., 1450., 3600.};
        const FVector2D Flight(.72+.56*((I*13)%127)/126., RainRadiiCm[I%UE_ARRAY_COUNT(RainRadiiCm)]);
        for (const FVector2D Corner : Corners)
        {
            FProcMeshVertex& Vertex = DropsSection.ProcVertexBuffer.AddDefaulted_GetRef();
            Vertex.Position = Seed;
            Vertex.UV0 = Corner;
            Vertex.UV1 = Flight;
        }
        const uint32 V = I*4;
        DropsSection.ProcIndexBuffer.Append({V,V+1,V+2,V+1,V+3,V+2});
    }
    // The shader wraps drops about the eye and trails their tails upwind.
    DropsSection.SectionLocalBox = FBox(FVector(-3800),FVector(3800));
    Rain->SetProcMeshSection(0,DropsSection);

    // Airborne dust and pollen form a fixed volume. Only replace points that
    // pass the invisible outer fade, so turning the camera never moves them.
    FRandomStream Air(2273);
    for (int32 I=0; I<512; ++I)
    {
        AirSeeds.Emplace(Air.FRandRange(-800.f,800.f),Air.FRandRange(-800.f,800.f),
                         Air.FRandRange(-380.f,380.f),Air.FRand());
    }
    AirVertices.Init(FVector::ZeroVector,AirSeeds.Num()*4);
    AirColors.Init(FLinearColor::Transparent,AirVertices.Num());
    Aerosols->Initialize(AirSeeds.Num());

    constexpr int32 PuffCount = UE_ARRAY_COUNT(SprayPuffs)+UE_ARRAY_COUNT(SprayDrops);
    using FSheet=Sailing::FSpraySheet;
    constexpr int32 Total=4*(PuffCount+2*FSheet::Vertices);
    SprayVertices.Init(FVector::ZeroVector,Total);
    SprayColors.Init(FLinearColor::Transparent,Total);
    SprayUVs.SetNumUninitialized(Total);
    SprayQuads->Initialize(PuffCount,2*FSheet::Vertices);
    BreakingSheets.Initialize(*BreakerLips);
}

const TCHAR* ASailingWeather::ConditionName() const
{
    if (Climate==0) return Conditions[Condition].Name;
    return Climate==5 && Condition==0 ? TEXT("Squall") : ClimateName();
}

const TCHAR* ASailingWeather::WeatherName(int32 Index)
{
    return Index == AutoChoice ? TEXT("Auto") : Climates[Index == CalmChoice ? 7 : FMath::Clamp(Index,0,6)].Name;
}
const TCHAR* ASailingWeather::ClimateName() const { return Climates[Climate].Name; }

void ASailingWeather::SelectCondition(int32 Index)
{
    if (Index<0 || Index>=UE_ARRAY_COUNT(Conditions)) return;
    SelectLighting(Index==4 ? 4 : Index==3 ? 2 : Index==1 ? 1 : 0);
    SelectWeather(Index==2 ? 5 : 0);
}

void ASailingWeather::SelectLighting(int32 Choice)
{
    if (Choice<0 || Choice>4) return;
    bAutoTime = Choice==3;
    if (!bAutoTime) Condition = Choice==2 ? 3 : Choice;
    NextLighting = GetWorld()->GetTimeSeconds()+90;
    bAtmosphereDirty = true;
}

void ASailingWeather::SelectWeather(int32 Choice)
{
    if (Choice<0 || Choice>CalmChoice) return;
    bAutoWeather = Choice==AutoChoice;
    if (!bAutoWeather) Climate=Choice==CalmChoice ? 7 : Choice;
    NextWeather = GetWorld()->GetTimeSeconds()+65;
    bAtmosphereDirty = true;
}

void ASailingWeather::UpdateVolcano(double Time)
{
    const double Age=FMath::Fmod(Time,EruptionInterval);
    const bool bErupting=VolcanoVentCm.IsSet() && Time>=EruptionInterval && Age<EruptionDuration;
    if (LavaBombs->IsVisible()!=bErupting) LavaBombs->SetVisibility(bErupting);
    if (!bErupting) return;

    if (LavaBombs->GetInstanceCount()==0)
    {
        TArray<FTransform> Bombs;
        Bombs.Init(FTransform::Identity,LavaBombCount);
        LavaBombs->AddInstances(Bombs,false);
    }
    FRandomStream Burst(FMath::FloorToInt(Time/EruptionInterval)+917);
    for (int32 I=0;I<LavaBombCount;++I)
    {
        const double Launch=I*.54+Burst.FRandRange(0.,.4);
        const double Up=FMath::Lerp(43.,94.,Burst.GetFraction());
        const double Out=Burst.FRandRange(13.,42.);
        const double Angle=Burst.FRandRange(0.,UE_TWO_PI);
        const double Size=Burst.FRandRange(2.6,5.6);
        const double Flight=Age-Launch;
        const double Rise=(Up-4.905*Flight)*Flight;
        const bool bFlying=Flight>=0. && Rise>=0.;
        const FVector Offset(FMath::Cos(Angle)*Out*Flight,FMath::Sin(Angle)*Out*Flight,Rise);
        LavaBombs->UpdateInstanceTransform(I,FTransform(FQuat::Identity,*VolcanoVentCm+Offset*100.,
            FVector(bFlying ? Size : 0.)),true,I==LavaBombCount-1);
    }
}

void ASailingWeather::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    if (!Player || !Player->PlayerCameraManager) return;

    const float Time = GetWorld()->GetTimeSeconds();
    if (bAutoTime && Time>=NextLighting)
    {
        Condition = Condition==0 ? 1 : Condition==1 ? 4 : Condition==4 ? 3 : 0;
        NextLighting=Time+90;
        bAtmosphereDirty=true;
    }
    if (bAutoWeather && Time>=NextWeather)
    {
        constexpr int32 Sequence[] = {1,2,3,4,5,2,1,0};
        Climate=Sequence[AutoStep++%UE_ARRAY_COUNT(Sequence)];
        NextWeather=Time+65;
        bAtmosphereDirty=true;
    }
    const FVector Eye = Player->PlayerCameraManager->GetCameraLocation();
    GroundCover->Advance(Eye,GraphicsQuality,bFastShadows);
    ASailingYachtPawn* Yacht = Cast<ASailingYachtPawn>(Player->GetPawn());
    // The original cays and the new islands have different elevation data.
    // Sample actual dry ground under the camera, including the replay cameras.
    if (Time>=NextGroundCheck && OriginalCascades!=INDEX_NONE)
    {
        NextGroundCheck=Time+.18f;
        FHitResult Floor;
        // The old 1.65 m cutoff was above an entire standing camera on the
        // tidal flats. Keep the static-floor test, not the height of the eye.
        const double MinimumZ=bNearGround ? 4. : 12.;
        const FVector End(Eye.X,Eye.Y,FMath::Max(MinimumZ,Eye.Z-(bNearGround ? 3000. : 2500.)));
        const bool bDry=GraphicsQuality>0 && Eye.Z>End.Z &&
            GetWorld()->LineTraceSingleByChannel(Floor,Eye,End,ECC_Visibility,
                FCollisionQueryParams(SCENE_QUERY_STAT(SailingGroundShadow),true,Yacht)) &&
            Floor.GetComponent() && Floor.GetComponent()->Mobility==EComponentMobility::Static &&
            (!Yacht || Floor.ImpactPoint.Z>=165. ||
             Floor.ImpactPoint.Z>100.*Yacht->RenderedSurfaceHeightM(FVector2D(Eye)*.01)+(bNearGround ? 0. : 10.));
        if (bDry!=bNearGround)
        {
            bNearGround=bDry;
            UpdateSunShadows();
        }
    }
    UpdateAircraft(Time,Eye);
    UpdateVolcano(Time+VolcanoTimeOffset);
    const FRotator View = Player->PlayerCameraManager->GetCameraRotation();
    const FVector Forward = View.Vector().GetSafeNormal2D();
    const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
    const float BlendRate = 1.0f - FMath::Exp(-DeltaSeconds * 0.72f);
    const float LightBlend = bAutoTime ? 1.f-FMath::Exp(-DeltaSeconds*.14f) : BlendRate;
    if (bAtmosphereDirty)
    {
        for (int32 I = 0; I < UE_ARRAY_COUNT(Conditions); ++I)
        {
            const float Target = I == Condition ? 1.0f : 0.0f;
            Strengths[I] = FMath::Lerp(Strengths[I], Target, LightBlend);
            if (FMath::IsNearlyEqual(Strengths[I], Target, 0.0005f)) Strengths[I] = Target;
        }
        for (int32 I = 0; I < UE_ARRAY_COUNT(Climates); ++I)
        {
            const float Target = I==Climate ? 1.f : 0.f;
            ClimateMix[I]=FMath::Lerp(ClimateMix[I],Target,BlendRate);
            if (FMath::IsNearlyEqual(ClimateMix[I],Target,.0005f)) ClimateMix[I]=Target;
        }
    }
    const auto Value = [this](float FWeather::*Member)
    {
        float Total = 0;
        for (int32 I = 0; I < UE_ARRAY_COUNT(Conditions); ++I) Total += Strengths[I] * (Conditions[I].*Member);
        return Total;
    };

    const auto ClimateValue = [this](float FClimate::*Member)
    {
        float Sum=0;
        for (int32 I=0; I<UE_ARRAY_COUNT(Climates); ++I) Sum+=ClimateMix[I]*(Climates[I].*Member);
        return Sum;
    };
    const float RainStrength = ClimateValue(&FClimate::Rain);
    RainRate=RainStrength;
    const float StormSky = ClimateValue(&FClimate::StormSky);
    // Share one overcast transition between light, exposure and fog. Light
    // rainfall need not erase the disk; a solid cloud deck must soften it
    // even before the ground becomes wet.
    const float Overcast = FMath::SmoothStep(.11f,.86f,StormSky);
    const float TwilightBank=Strengths[4]*FMath::SmoothStep(.02f,.44f,StormSky);
    const float SunLux = Value(&FWeather::SunLux)*ClimateValue(&FClimate::Sun);
    const float MoonLux = Value(&FWeather::MoonLux)*ClimateValue(&FClimate::Sky);
    const bool bDetailed = GraphicsQuality >= 2;
    const bool bUltra = GraphicsQuality == 3;
    bool bForceStrike = bLightningRequested;
    bLightningRequested = false;
    const bool bCapture = !CapturePath.IsEmpty() && ++Frames > 120 && Time > 7.0f;
    const bool Thunderstorm = Climate==5 || Climate==6;
    bForceStrike |= bCapture && CaptureFrame == 0 && Thunderstorm;
    if (Thunderstorm && RainStrength > 0.46f && (Time >= NextStrike || (bForceStrike && Time - StrikeTime > 0.7f)))
    {
        StartStrike(Time, Eye, Forward, Right);
    }
    const float Age = Time - StrikeTime;
    const float FirstReturn = FMath::Exp(-Age * 24.0f);
    const float SecondReturn = Age > 0.15f ? 0.58f * FMath::Exp(-(Age - 0.15f) * 34.0f) : 0.0f;
    const float Flash = Age < 0.55f ? FirstReturn + SecondReturn : 0.0f;
    Bolt->SetVisibility(Flash > 0.015f);
    if (BoltInstance) BoltInstance->SetScalarParameterValue(TEXT("Flash"), Flash);
    StrikeLight->SetIntensity(Flash * 85000000.0f);
    if (CloudInstance && Flash != PreviousFlash)
    {
        CloudInstance->SetScalarParameterValue(TEXT("CloudFlash"), Flash);
    }

    if (bAtmosphereDirty)
    {
        if (Sun)
        {
            // Time of day sets the solar angle. A passing squall attenuates the
            // sun without lighting the cloud base as though it were sunset.
            const float SunElevation=Value(&FWeather::Altitude);
            Sun->SetActorRotation(FRotator(-SunElevation, Value(&FWeather::Azimuth)+180, 0));
            UDirectionalLightComponent* Light = Sun->FindComponentByClass<UDirectionalLightComponent>();
            // The sky can still scatter sunlight after the solar disc has
            // set, but the directional beam must not illuminate from below.
            const float DirectVisibility=FMath::SmoothStep(-.83f,.65f,SunElevation);
            Light->SetIntensity(SunLux*DirectVisibility);
            TowardsSun=-Sun->GetActorForwardVector();
            DirectBeam=FMath::SmoothStep(24000.f,65000.f,SunLux*DirectVisibility)*(1.f-Overcast);
            // Dense cloud spreads the remaining direct light over a broad patch of sky.
            const float Obscured = Overcast;
#if PLATFORM_MAC
            // The direct solar disc disappears under the storm bank. Fade
            // its projected shadow into the diffuse sky before retiring the atlas.
            const float SunShadow=1.f-FMath::SmoothStep(.78f,.97f,StormSky);
            Light->SetShadowAmount(SunShadow);
            Light->SetCastShadows(SunShadow>0.f);
            const bool bCloudShadow=SunShadow>.015f && bDetailed;
            if (bool(Light->bCastCloudShadows)!=bCloudShadow)
            {
                Light->bCastCloudShadows=bCloudShadow;
                Light->MarkRenderStateDirty();
            }
#endif
            Light->SetLightColor(FMath::Lerp(FLinearColor::White, FLinearColor(.83f,.90f,1.f), Obscured));
            Light->SetLightSourceAngle(FMath::Lerp(.53f,3.8f,Obscured));
            Light->SetLightSourceSoftAngle(.75f*Obscured);
            // The real-time sky capture supplies the broad reflection. Only the
            // visible fraction of the sun should still form a directional glint.
            // Keep the sun's compact core distinct from the bright sky around
            // it, which already reaches the water through the reflection pass.
            Light->SetSpecularScale(FMath::Lerp(bUltra ? 1.f : bDetailed ? .82f : .38f,.12f,Obscured));
            const float ShaftStrength = bDetailed ? 1.f : .9f;
            Light->SetVolumetricScatteringIntensity(ShaftStrength*Value(&FWeather::Scattering)*(1.f-.85f*Obscured));
            // The shadowed volume already scatters sunlight. Adding a screen
            // space radial blur washes out shaded objects against the sun.
            Light->SetEnableLightShaftOcclusion(false);
            Light->SetEnableLightShaftBloom(false);
        }
        if (Moon) Moon->GetLightComponent()->SetIntensity(MoonLux);
        // The editor draws a warning into the scene (and save thumbnails) when
        // both beams have equal priority during a time-of-day transition.
        // Match the renderer's brighter-light choice for water and fog.
        if (Sun && Moon)
        {
            auto* Solar = Sun->FindComponentByClass<UDirectionalLightComponent>();
            auto* Lunar = Moon->FindComponentByClass<UDirectionalLightComponent>();
            const bool bSunBrighter = FVector3f(Solar->GetColoredLightBrightness()).SizeSquared() >=
                FVector3f(Lunar->GetColoredLightBrightness()).SizeSquared();
            Solar->SetForwardShadingPriority(bSunBrighter ? 1 : 0);
            Lunar->SetForwardShadingPriority(bSunBrighter ? 0 : 1);
        }
        if (Optics)
        {
            const float Noon = Strengths[0] * FMath::SmoothStep(32000.f, 82500.f, SunLux);
            const float Daylight = 1.f - Strengths[3] - .45f*Strengths[4];
            auto& Settings = Optics->Settings;
            // Let broad patches of direct sun under a canopy influence the
            // meter while still rejecting the brightest glints on the sea.
            Settings.AutoExposureHighPercent = 88.f + 8.f*Noon;
            // The camera meters the loss of light already. Leave the warm
            // and cool separation to the emitters, not a second strong grade.
            // Start adapting as soon as the sky dims, before the disc softens.
            Settings.AutoExposureBias = .09f - 1.82f*Strengths[3] - .24f*Strengths[4] - .26f*Noon
                + (.36f*Noon+.13f*Strengths[1])*(1.f-Overcast)
                - .12f*Strengths[1] - (.20f+.26f*Daylight)*(.35f*StormSky+.65f*Overcast);
            Settings.bOverride_WhiteTemp = true;
            Settings.WhiteTemp = 6500.f - 135.f*Overcast*Daylight - 210.f*Strengths[1];
            Settings.bOverride_ColorSaturationMidtones = true;
            Settings.ColorSaturationMidtones = FVector4(1, 1, 1, 1.f-.045f*Overcast);
            Settings.bOverride_ColorSaturationShadows = true;
            Settings.ColorSaturationShadows = FVector4(1, 1, 1, .98f-.035f*Overcast);
            Settings.bOverride_ColorGainHighlights = true;
            Settings.ColorGainHighlights = FVector4(1, 1, 1, 1.f-.075f*Noon-.10f*Strengths[3]-.025f*Strengths[1]);
            Settings.bOverride_BloomIntensity = true;
            Settings.BloomIntensity = (bDetailed ? .14f : .085f) * (1.f-.16f*Noon) * (1.f-.50f*StormSky);
        }
        if (CloudInstance)
        {
            const float Density = Value(&FWeather::CloudDensity)+ClimateValue(&FClimate::Cloud);
            CloudInstance->SetScalarParameterValue(TEXT("Cloud_GlobalCoverage"), Value(&FWeather::CloudCoverage)+ClimateValue(&FClimate::Coverage));
            // At dusk the distant cloud deck already occludes the horizon.
            // Avoid counting its extinction again in the near cloud volume.
            CloudInstance->SetScalarParameterValue(TEXT("Cloud_GlobalDensity"),Density*(1.f-.72f*TwilightBank));
        }
        if (DistantSky)
        {
            DistantSky->SetVectorParameterValue(TEXT("TimeOfDayWeights"), FLinearColor(Strengths[0]*(1-StormSky),
                Strengths[1]*(1-StormSky)+.005f*(Strengths[4]-TwilightBank),
                (Strengths[0]+Strengths[1])*StormSky+.024f*TwilightBank,TwilightBank));
        }
    }
    if (Sky && (bAtmosphereDirty || Flash != PreviousFlash))
    {
        // Open the shaded side of the boat and the woods in clear daylight.
        // The overcast sky has its own diffuse response.
        const float SkyFill = 1.f + (.28f*Strengths[0]+.06f*Strengths[1])*(1.f-Overcast)
            + .12f*Overcast*(1.f-.68f*Strengths[3]);
        Sky->GetLightComponent()->SetIntensity(Value(&FWeather::SkyIntensity)*ClimateValue(&FClimate::Sky)*(SkyFill + Flash * 2.45f));
    }
    PreviousFlash = Flash;
    // Dive optics follow the active camera, including the fixed water replays.
    // Sample the displaced mesh at the final rendered eye. The movement
    // component can already be in a different state at the edge of a pier.
    const float Depth=Yacht && Eye.Z<350. ?
        Yacht->RenderedSurfaceHeightM(FVector2D(Eye)*.01)-Eye.Z*.01 : -1.f;
    const float Immersion=FMath::SmoothStep(0.f,.24f,Depth);
    if (Optics)
    {
        // Keep the main meter and grade continuous across the doorway. Only
        // a restrained local contrast adjustment follows the actual roof.
        const bool bSheltered=bDetailed && Immersion<.05f && Yacht && Yacht->Meridian() &&
            Yacht->Meridian()->UnderRoof(Eye);
        const float Daylight=FMath::Clamp(1.f-Strengths[3]-.45f*Strengths[4],0.f,1.f);
        const float DayContrast=bDetailed ? Daylight*(1.f-Immersion) : 0.f;
        const float HighlightTarget=1.f-DayContrast*(bSheltered ? .085f : .055f);
        const float ShadowTarget=1.f-DayContrast*(.065f*Overcast+(bSheltered ? .065f : 0.f));
        const float Adapt=1.f-FMath::Exp(-(bSheltered ? 2.4f : 3.8f)*FMath::Clamp(DeltaSeconds,0.f,.10f));
        auto& Tone=Optics->Settings;
        Tone.LocalExposureHighlightContrastScale=FMath::Lerp(Tone.LocalExposureHighlightContrastScale,HighlightTarget,Adapt);
        Tone.LocalExposureShadowContrastScale=FMath::Lerp(Tone.LocalExposureShadowContrastScale,ShadowTarget,Adapt);
    }
    if (UnderwaterOptics)
    {
        // Keep the pass warm across a crest. The shader decides which rays
        // enter water in the last few centimetres above the surface.
        const bool bAtWaterline=Depth>-.10f;
        if (bAtWaterline)
        {
            const float Light = .032f*SunLux + 2.5f*MoonLux + 1.5f;
            UnderwaterOptics->SetScalarParameterValue(TEXT("EyeDepth"),Depth);
            UnderwaterOptics->SetScalarParameterValue(TEXT("Turbidity"),StormSky);
            UnderwaterOptics->SetScalarParameterValue(TEXT("WaterLight"),Light);
            UnderwaterOptics->SetScalarParameterValue(TEXT("VolumeDetail"),bUltra ? 2.f : bDetailed ? 1.f : 0.f);
        }
        if (bUnderwaterOpticsActive != bAtWaterline)
        {
            bUnderwaterOpticsActive = bAtWaterline;
            Optics->AddOrUpdateBlendable(UnderwaterOptics, bUnderwaterOpticsActive ? 1.f : 0.f);
        }
    }
    if (bAtmosphereDirty || Immersion != PreviousImmersion)
    {
        if (HeightFog)
        {
            const float Light = .034f*SunLux + .075f*MoonLux + .015f;
            const FLinearColor WaterScatter = FLinearColor(.013f, .112f, .159f) * Light;
            // Humidity across the channel separates receding headlands even
            // above the low sea mist. Rain takes over as the weather closes.
            const float MarineHaze=(.0036f*Strengths[0]+.002f*Strengths[1])*(1.f-Overcast);
            HeightFog->SetFogDensity(FMath::Lerp(Value(&FWeather::Fog)+ClimateValue(&FClimate::Fog)+MarineHaze,
                UnderwaterOptics ? 0.f : .64f, Immersion));
            // Rain obscures distant land while light still reaches the nearby
            // windward faces. Keep the wet boundary layer low over the sea.
            const float RainBank = StormSky*(1-Immersion);
            // Delay the first few metres of air scattering. Keep the measured
            // extinction of the rain bank for the skyline and the horizon.
            const float ClearAirCm = (360.f + 480.f*RainStrength) * (1.f-Immersion);
            HeightFog->SetStartDistance(ClearAirCm);
            HeightFog->SetVolumetricFogStartDistance(bDetailed ? 80.f : ClearAirCm);
            HeightFog->SetVolumetricFogNearFadeInDistance(250.f+500.f*RainBank);
            HeightFog->SetFogHeightFalloff(.22f+.31f*RainBank);
            // A shallow layer of humid air catches the shadows of the palms at
            // dawn and dusk. Spend the fog slices on that coastal layer.
            FExponentialHeightFogData SeaMist;
            SeaMist.FogDensity = (bUltra ? .009f : bDetailed ? .0065f : 0.f)
                * (.26f*Strengths[0] + .51f*Strengths[1]) * (1.f-.85f*StormSky) * (1.f-Immersion);
            SeaMist.FogHeightFalloff = .68f;
            SeaMist.FogHeightOffset = 80.f;
            HeightFog->SetSecondFogData(SeaMist);
            HeightFog->SetVolumetricFogDistance(FMath::Lerp(bUltra ? 105000.f : 80000.f, 160000.f, StormSky));
            HeightFog->SetVolumetricFogScatteringDistribution(FMath::Lerp(.44f+.08f*Strengths[1], .24f, RainBank));
            HeightFog->SetVolumetricFogExtinctionScale(1.18f-.54f*RainBank);
            // SkyAtmosphere already supplies the large-scale veiling light.
            // Add a bounded near-rain tint instead of multiplying an emissive
            // fog colour by the directional light's lux and whitening the shore.
            const float SolarElevation=Value(&FWeather::Altitude);
            const float LowSky=FMath::SmoothStep(-5.5f,12.f,SolarElevation);
            const float RainTint=RainBank*LowSky*FMath::SmoothStep(0.f,12000.f,SunLux);
            const FLinearColor RainLight=FLinearColor(.055f,.065f,.078f)*RainTint;
            HeightFog->SetFogInscatteringColor(FMath::Lerp(AirFogColor+RainLight,
                UnderwaterOptics ? FLinearColor::Black : WaterScatter, Immersion));
            HeightFog->SetSkyAtmosphereAmbientContributionColorScale(AirSkyScatter * (1 - Immersion));
            HeightFog->SetVolumetricFog(bAirUsesVolume && Immersion < .75f);
        }
        if (Clouds && CloudInstance && CloudMaterial)
            Clouds->SetActorHiddenInGame(Immersion == 1 || Value(&FWeather::CloudDensity)+ClimateValue(&FClimate::Cloud) == 0.f);
        PreviousImmersion = Immersion;
    }
    bAtmosphereDirty = Strengths[Condition]<1.f || ClimateMix[Climate]<1.f;
    if (Yacht)
    {
        const float TargetScale = ClimateValue(&FClimate::Waves) + ClimateMix[0]*(Value(&FWeather::SeaScale)-1.f);
        SeaScale = Sailing::AdvanceSeaScale(SeaScale,TargetScale,DeltaSeconds);
        Yacht->SetSeaScale(SeaScale);
        Yacht->SetDeckLights(NightWeight()+StormSky*.15f);
        const float DryingTime = RainStrength > SurfaceWetness ? 4.f : 38.f;
        SurfaceWetness = FMath::Lerp(SurfaceWetness,RainStrength,1.f-FMath::Exp(-DeltaSeconds/DryingTime));
        const float Film = FMath::RoundToFloat(SurfaceWetness*100.f)*.01f;
        Yacht->SetSurfaceWetness(Film);
        if (SeaActor) SeaActor->SetPrecipitation(RainStrength,Film);
        UpdateSpindrift(*Yacht,1-Immersion,Eye,Forward,Right);
        const auto Frame = Yacht->SeaFrame();
        const FVector Wind = Sailing::TrueWind(Frame.TimeS, Frame.Scale);
        const float DryAir=bNearGround && bDetailed && Immersion==0.f ? (1.f-RainStrength)*FMath::SmoothStep(220.f,11000.f,SunLux) : 0.f;
        UpdateAirborne(DryAir,DeltaSeconds,Eye,View,Wind);
        if (CoastalWeather)
        {
            auto* Parameters = GetWorld()->GetParameterCollectionInstance(CoastalWeather);
            const float Daylight = 1.f - Strengths[3];
            Parameters->SetVectorParameterValue(TEXT("WindAndRain"),FLinearColor(Wind.X,Wind.Y,Film,Daylight));
            const auto& Explorer = Yacht->Explorer();
            const bool bWalking = Explorer.Mode() == ESkipperMode::Shore;
            const FVector FeetM = Explorer.ShoreFooting()*.01;
            // Supply both frames to the grass velocity pass. A disembark or
            // teleport starts a new contact instead of sweeping across land.
            FLinearColor Previous=GrassContact;
            if (bWalking)
            {
                const FVector Last(Previous.R,Previous.G,Previous.B);
                if (Previous.A==0.f || FVector::DistSquared(Last,FeetM)>4.)
                    Previous=FLinearColor(FeetM.X,FeetM.Y,FeetM.Z,0.f);
                const FLinearColor Target(FeetM.X,FeetM.Y,FeetM.Z,1.f);
                GrassContact=FMath::Lerp(Previous,Target,1.f-FMath::Exp(-18.f*DeltaSeconds));
            }
            else
            {
                GrassContact.A*=FMath::Exp(-6.f*DeltaSeconds);
                if (GrassContact.A<.001f) GrassContact=FLinearColor::Transparent;
            }
            Parameters->SetVectorParameterValue(TEXT("PreviousWalker"),Previous);
            Parameters->SetVectorParameterValue(TEXT("Walker"),GrassContact);
        }
        if (RainStrength>.02f && RainInstance && Yacht->Meridian())
        {
            const FBox Shelter=Yacht->Meridian()->NearestRainShelter(Eye);
            if (Shelter!=LastRainShelter)
            {
                const FVector Center=Shelter.IsValid ? Shelter.GetCenter() : FVector::ZeroVector;
                const FVector Half=Shelter.IsValid ? Shelter.GetExtent() : FVector(-1.);
                RainInstance->SetVectorParameterValue(TEXT("RainRoof"),FLinearColor(Center.X,Center.Y,Center.Z));
                RainInstance->SetVectorParameterValue(TEXT("RainRoofSize"),FLinearColor(Half.X,Half.Y,Half.Z));
                LastRainShelter=Shelter;
            }
        }
        UpdateRain(RainStrength*(1-Immersion),DeltaSeconds,Eye,Right,Wind);
    }

    if (bCapture && CaptureFrame == 0)
    {
        if (Yacht)
        {
            UE_LOG(LogTemp, Display, TEXT("Coral Pass capture: %s at %.2f kn, position %s"), ConditionName(),
                Yacht->GetVelocity().Size2D() * 0.01 * Sailing::KnotsPerMps, *Yacht->GetActorLocation().ToCompactString());
        }
        FScreenshotRequest::RequestScreenshot(CapturePath, false, false);
        CaptureFrame = Frames;
    }
    if (CaptureFrame > 0 && Frames > CaptureFrame + 6)
    {
        FGenericPlatformMisc::RequestExit(false);
    }
}

void ASailingWeather::UpdateSunShadows()
{
    if (!Sun) return;
    auto* Light = Sun->FindComponentByClass<UDirectionalLightComponent>();
    const bool bUltra = GraphicsQuality==3;
    const bool bGroundShadows = bNearGround && GraphicsQuality>0;
    const bool bGroundDetail = bGroundShadows && GraphicsQuality>=2;
    const int32 Cascades = bFastShadows ? 2 : bUltra ? 4 : OriginalCascades;
    const float Distance = bFastShadows ? 21000.f : bUltra ? 65000.f : OriginalCascadeDistance;
    Light->SetDynamicShadowCascades(bGroundDetail && !bFastShadows ? FMath::Max(Cascades,3) : Cascades);
    Light->SetDynamicShadowDistanceMovableLight(bGroundDetail && bUltra && !bFastShadows ? 42000.f : Distance);
    Light->SetCascadeDistributionExponent(bGroundDetail ? FMath::Max(OriginalDistribution,3.35f) : OriginalDistribution);
    Light->SetCascadeTransitionFraction(bGroundDetail ? .20f : OriginalTransition);
    Light->SetUseRayTracedDistanceFieldShadows(bUltra || bGroundDetail || bOriginalFieldShadows);
    Light->DistanceFieldShadowDistance=bUltra ? 210000.f : bGroundDetail ? 140000.f : OriginalFieldDistance;
    Light->SetShadowBias(bGroundShadows ? .29f : OriginalShadowBias);
    Light->SetShadowSlopeBias(bGroundShadows ? .47f : OriginalShadowSlopeBias);
    // Bias produces a tiny gap at supports and walls. Fill only that near
    // contact, not the whole canopy shadow or the water-facing silhouette.
    const float ContactCm = bGroundDetail && !bFastShadows ? (PLATFORM_MAC ? 19.f : 24.f) : 9.f;
    Light->ContactShadowLengthInWS=true;
    Light->ContactShadowLength=bGroundShadows ? ContactCm : 0.f;
    Light->ContactShadowCastingIntensity=bFastShadows ? .52f : PLATFORM_MAC ? .64f : .69f;
    Light->ContactShadowNonCastingIntensity=.12f;
    Light->MarkRenderStateDirty();
}

void ASailingWeather::SetGraphicsQuality(int32 Level, bool bTarget60, bool bHardwareTracing)
{
    GraphicsQuality = Level;
    bFastShadows = bTarget60;
    if (Level < 2)
        for (int32 I=0; I<ShorePuffCount; ++I) SprayPuffs[FirstShorePuff+I].Born=-10.f;
    const bool bDetailed = Level >= 2;
    const bool bUltra = Level == 3;
    if (Sun)
    {
        auto* Light = Sun->FindComponentByClass<UDirectionalLightComponent>();
        Light->SetCastVolumetricShadow(bDetailed);
        if (OriginalCascades == INDEX_NONE)
        {
            OriginalCascades = Light->DynamicShadowCascades;
            OriginalCascadeDistance = Light->DynamicShadowDistanceMovableLight;
            OriginalFieldDistance = Light->DistanceFieldShadowDistance;
            bOriginalFieldShadows = Light->bUseRayTracedDistanceFieldShadows;
            OriginalDistribution = Light->CascadeDistributionExponent;
            OriginalTransition = Light->CascadeTransitionFraction;
            OriginalShadowBias = Light->ShadowBias;
            OriginalShadowSlopeBias = Light->ShadowSlopeBias;
        }
        UpdateSunShadows();
        Light->SetOcclusionDepthRange(bUltra ? 62000.f : 42000.f);
        Light->SetOcclusionMaskDarkness(bUltra ? .24f : .42f);
        Light->SetBloomThreshold(1.7f);
        Light->CloudShadowStrength = bUltra ? .94f : bDetailed ? .87f : .78f;
        Light->CloudShadowOnSurfaceStrength = bDetailed ? .88f : .78f;
        Light->CloudShadowExtent = bDetailed ? 5.f : 10.f;
        Light->MarkRenderStateDirty();
    }
    if (Sky) Sky->GetLightComponent()->SetVolumetricScatteringIntensity(bUltra ? .56f : bDetailed ? .68f : 1.f);
    if (Optics)
    {
        auto& Settings = Optics->Settings;
        // Extended luminance range is enabled in DefaultEngine. Reject tiny sun
        // glints and the darkest occluders, keeping one adaptation for the frame.
        Settings.bOverride_AutoExposureMethod = true;
        Settings.AutoExposureMethod = AEM_Histogram;
        Settings.bOverride_AutoExposureLowPercent = Settings.bOverride_AutoExposureHighPercent = true;
        Settings.AutoExposureLowPercent = 16.f;
        Settings.AutoExposureHighPercent = 88.f;
        Settings.bOverride_AutoExposureMinBrightness = Settings.bOverride_AutoExposureMaxBrightness = true;
        Settings.AutoExposureMinBrightness = -6.4f;
        Settings.AutoExposureMaxBrightness = 16.f;
        // Include both moonlit timber and direct sun on white gelcoat in the
        // histogram. The meter can reject outliers before applying EV limits.
        Settings.bOverride_HistogramLogMin = Settings.bOverride_HistogramLogMax = true;
        Settings.HistogramLogMin = -10.f;
        Settings.HistogramLogMax = 16.f;
        Settings.bOverride_AutoExposureBias = true;
        Settings.bOverride_AutoExposureSpeedUp = Settings.bOverride_AutoExposureSpeedDown = true;
        Settings.AutoExposureSpeedUp = 2.55f;
        Settings.AutoExposureSpeedDown = 1.45f;
        // Keep the engine film curve and open the toe slightly under tree cover.
        Settings.bOverride_FilmToe = true;
        Settings.FilmToe = .49f;
        Settings.bOverride_VignetteIntensity = true;
        Settings.VignetteIntensity = .045f;
        Settings.bOverride_LensFlareIntensity = true;
        Settings.LensFlareIntensity = bDetailed ? .025f : 0.f;
        Settings.bOverride_LensFlareThreshold = true;
        Settings.LensFlareThreshold = 3.5f;
        Settings.bOverride_SceneFringeIntensity = true;
        Settings.SceneFringeIntensity = 0.f;
        Settings.bOverride_Sharpen = true;
        Settings.Sharpen = 0.f;
        Settings.bOverride_FilmGrainIntensity = true;
        Settings.FilmGrainIntensity = 0.f;
        Settings.bOverride_BloomThreshold = true;
        Settings.BloomThreshold = 1.65f;
        Settings.bOverride_MotionBlurAmount = true;
        Settings.MotionBlurAmount = 0.f;
        Settings.bOverride_MotionBlurMax = true;
        Settings.MotionBlurMax = 2.5f;
        Settings.bOverride_DepthOfFieldFstop = true;
        Settings.DepthOfFieldFstop = bUltra ? 2.2f : bDetailed ? 3.2f : 5.6f;
        Settings.bOverride_AmbientOcclusionIntensity = true;
        Settings.AmbientOcclusionIntensity = bDetailed ? .48f : Level == 1 ? .38f : 0.f;
        Settings.bOverride_LumenSceneViewDistance = bUltra;
        Settings.LumenSceneViewDistance = 150000.f;
        Settings.bOverride_LumenMaxTraceDistance = bUltra;
        Settings.LumenMaxTraceDistance = 150000.f;
        Settings.bOverride_LumenSceneDetail = bUltra;
        Settings.LumenSceneDetail = bTarget60 ? 1.f : 1.75f;
        Settings.bOverride_LumenSceneLightingQuality = true;
        Settings.LumenSceneLightingQuality = bUltra ? 1.10f : 1.f;
        Settings.bOverride_LumenFinalGatherQuality = true;
        Settings.LumenFinalGatherQuality = bUltra && !bTarget60 ? 1.5f : 1.f;
        Settings.bOverride_LumenReflectionQuality = true;
        Settings.LumenReflectionQuality = bUltra && !bTarget60 ? 2.f : 1.f;
        Settings.bOverride_LumenMaxRoughnessToTraceReflections = bDetailed;
        Settings.LumenMaxRoughnessToTraceReflections = bUltra && !bTarget60 ? .46f : .35f;
        Settings.bOverride_LumenFrontLayerTranslucencyReflections = true;
        Settings.LumenFrontLayerTranslucencyReflections = bDetailed && !bTarget60;
        // Inline-only hardware cannot evaluate the material at the ray hit.
        const bool bHitLighting=bHardwareTracing && GRHISupportsRayTracingShaders && GRHISupportsRayTracingDispatchIndirect;
        Settings.bOverride_LumenRayLightingMode = bHitLighting;
        Settings.LumenRayLightingMode = bHitLighting ? ELumenRayLightingModeOverride::HitLightingForReflections :
            ELumenRayLightingModeOverride::Default;
        Settings.bOverride_LumenMaxReflectionBounces = bHitLighting;
        Settings.LumenMaxReflectionBounces = bHitLighting ? 2 : 1;
        Settings.bOverride_LumenSceneLightingUpdateSpeed = bDetailed;
        Settings.LumenSceneLightingUpdateSpeed = bUltra && !bTarget60 ? 1.5f : 1.f;
        // Opaque window masks use the same live scene as the water and sky.
        // On the 60 Hz path use screen traces with the SkyLight fallback.
        Settings.bOverride_ReflectionMethod = true;
        Settings.ReflectionMethod = bDetailed && !bTarget60 ? EReflectionMethod::Lumen : EReflectionMethod::ScreenSpace;
        Settings.bOverride_ScreenSpaceReflectionIntensity = true;
        Settings.ScreenSpaceReflectionIntensity = 100.f;
        Settings.bOverride_ScreenSpaceReflectionQuality = bDetailed;
        Settings.ScreenSpaceReflectionQuality = bUltra ? 85.f : 68.f;
        // Start neutral. Tick blends local contrast with shelter and immersion.
        Settings.bOverride_LocalExposureHighlightContrastScale = true;
        Settings.LocalExposureHighlightContrastScale = 1.f;
        Settings.bOverride_LocalExposureShadowContrastScale = true;
        Settings.LocalExposureShadowContrastScale = 1.f;
    }
    bAtmosphereDirty = true;
}

void ASailingWeather::UpdateAirborne(float Amount,float Dt,const FVector& Eye,FRotator View,FVector Wind)
{
    AirDensity=FMath::Lerp(AirDensity,Amount,1.f-FMath::Exp(-Dt*3.5f));
    Aerosols->SetVisibility(AirDensity>.01f);
    if (AirDensity<=.01f) return;
    const double Time=GetWorld()->GetTimeSeconds();
    AirTravel+=FVector(Wind.X*3.6,Wind.Y*3.6,-6.)*Dt;
    const FRotationMatrix Frame(View);
    const FVector Side=Frame.GetUnitAxis(EAxis::Y), Up=Frame.GetUnitAxis(EAxis::Z);
    const auto Wrap=[](double V,double Period) { return V-Period*FMath::FloorToDouble(V/Period+.5); };
    for (int32 I=0; I<AirSeeds.Num(); ++I)
    {
        const FVector4& Seed=AirSeeds[I];
        const double T=I*2.39996+Time*(.73+.81*Seed.W);
        const FVector Curl(18.*FMath::Cos(T),14.*FMath::Sin(.83*T),12.*FMath::Sin(1.27*T));
        const FVector D=FVector(Seed.X,Seed.Y,Seed.Z)+AirTravel+Curl-Eye;
        const FVector P(Wrap(D.X,1600.),Wrap(D.Y,1600.),Wrap(D.Z,760.));
        const double Distance=P.Size();
        const float Fade=AirDensity*FMath::SmoothStep(45.,130.,Distance)*(1.-FMath::SmoothStep(490.,760.,Distance))*
            (1.-FMath::SmoothStep(250.,355.,FMath::Abs(P.Z)))*FMath::SmoothStep(42.,115.,P.Z+Eye.Z);
        const double Radius=.26+.62*Seed.W*Seed.W+.0013*Distance;
        const FVector Cross=Side*Radius, Height=Up*Radius;
        const int32 V=I*4;
        AirVertices[V]=P-Cross-Height;
        AirVertices[V+1]=P+Cross-Height;
        AirVertices[V+2]=P-Cross+Height;
        AirVertices[V+3]=P+Cross+Height;
        for (int32 J=0; J<4; ++J) AirColors[V+J].A=Fade*(.26+.71*Seed.W);
    }
    Aerosols->SetWorldLocation(Eye);
    Aerosols->Submit(AirVertices,AirColors);
}

void ASailingWeather::UpdateRain(float Strength, float DeltaSeconds, const FVector& Eye, const FVector& Right, const FVector& Wind)
{
    Rain->SetVisibility(Strength > 0.02f);
    if (Strength <= .02f || !RainInstance) return;
    const FVector Drift(Wind.X*32., Wind.Y*32., -980.);
    RainTravel += Drift*DeltaSeconds;
    Rain->SetWorldLocation(Eye);
    RainInstance->SetVectorParameterValue(TEXT("RainEye"),FLinearColor(Eye.X,Eye.Y,Eye.Z));
    RainInstance->SetVectorParameterValue(TEXT("RainTravel"),FLinearColor(RainTravel.X,RainTravel.Y,RainTravel.Z));
    RainInstance->SetVectorParameterValue(TEXT("RainDrift"),FLinearColor(Drift.X,Drift.Y,Drift.Z));
    RainInstance->SetVectorParameterValue(TEXT("RainRight"),FLinearColor(Right.X,Right.Y,Right.Z,Strength));
}

void ASailingWeather::WhaleSpray(FVector SourceM, FVector Course, Sailing::FSeaFrame Frame, bool bBlow, float Strength)
{
    auto* Puffs = SprayPuffs + CrestPuffCount + 2*BowPuffsPerSide;
    const FVector Wind = Sailing::TrueWind(Frame.TimeS, Frame.Scale);
    const FVector Beam = FVector::CrossProduct(FVector::UpVector,Course);
    for (int32 I=0; I<WhalePuffCount; ++I)
    {
        auto& P = Puffs[I];
        P = {};
        const float Phase = (I+SprayRandom.FRand())/WhalePuffCount;
        const FVector Radial = Course.RotateAngleAxis(360.*Phase,FVector::UpVector);
        P.OriginM = SourceM + (bBlow ? Radial*.14 : Beam*SprayRandom.FRandRange(-1.7f,1.7f));
        P.Born = Frame.TimeS + Phase*(bBlow ? .56f : .18f);
        P.Seed = SprayRandom.FRand();
        P.Sheet = bBlow ? .08f : SprayRandom.FRandRange(.45f,.85f);
        P.Suspension = bBlow ? .85f : .05f;
        P.StormThrow = 1.f;
        P.VelocityMps = Radial*(bBlow ? .9 : 2.8) + Course*(bBlow ? 1.4 : .6);
        P.VelocityMps.Z = bBlow ? 5.7+1.5*P.Seed : (2.3+2.5*P.Seed)*FMath::Sqrt(Strength);
        P.WindMps = Wind*(bBlow ? .38 : .14);
        P.Life = bBlow ? 2.3f+.65f*P.Seed : 1.1f+.4f*P.Seed;
        P.WidthM = bBlow ? .29+.17*Phase : .55+.45*P.Seed;
        P.HeightM = bBlow ? .64+.35*Phase : .42+.42*P.Seed;
        P.Strength = bBlow ? .95f : .45f+.43f*Strength;
    }
}

void ASailingWeather::BreachSpray(const ASailingYachtPawn& Yacht, FVector SourceM, FVector Course, bool bLanding, float Force)
{
    auto* Puffs = SprayPuffs + CrestPuffCount + 2*BowPuffsPerSide + WhalePuffCount;
    const auto Frame = Yacht.SeaFrame();
    const FVector Wind = Sailing::TrueWind(Frame.TimeS, Frame.Scale);
    const FVector Beam = FVector::CrossProduct(FVector::UpVector, Course);
    const float Energy = FMath::Lerp(.64f, 1.f, Force);
    const int32 Count = bLanding ? BreachPuffCount : 12;
    for (int32 I = 0; I < Count; ++I)
    {
        auto& P = Puffs[I];
        P = {};
        const bool bMist = bLanding && I%4 == 0;
        P.Seed = SprayRandom.FRand();
        const float Along = SprayRandom.FRandRange(-1.f, 1.f);
        const float Across = SprayRandom.FRandRange(-1.f, 1.f);
        const float Azimuth = 360.f*(I + SprayRandom.FRand())/Count;
        const FVector Out = Course.RotateAngleAxis(Azimuth, FVector::UpVector);
        P.OriginM = SourceM + Course*(Along*(bLanding ? 5.6 : 2.4)) + Beam*Across*(bLanding ? 1.4 : .7);
        P.OriginM.Z = Yacht.RenderedSurfaceHeightM(FVector2D(P.OriginM)) + .14;
        // The flank drives a wide sheet, followed by finer spray that drifts downwind.
        P.Born = Frame.TimeS + (bLanding ? .02f + .14f*Along*Along + (bMist ? .13f : 0.f) : .15f*P.Seed);
        P.VelocityMps = Out*((bLanding ? 3.6 : 2.1) + 3.4*P.Seed)*Energy + Course*(bLanding ? 1.6 : 2.3);
        P.VelocityMps.Z = bLanding ? (bMist ? 2.7 + 2.7*P.Seed : 5.3 + 5.1*P.Seed)*Energy : 2.7 + 2.6*P.Seed;
        P.WindMps = Wind*(bMist ? .34 : .12);
        P.Life = bLanding ? (bMist ? 2.1f + .75f*P.Seed : 1.28f + .50f*P.Seed) : .78f + .44f*P.Seed;
        P.Suspension = bMist ? .50f : .04f;
        P.Sheet = bMist ? .10f : .88f;
        P.StormThrow = 1.f;
        P.WidthM = bLanding ? (bMist ? .8 + .85*P.Seed : .58 + .72*P.Seed) : .49 + .48*P.Seed;
        P.HeightM = bLanding ? .68 + .76*P.Seed : .45 + .54*P.Seed;
        P.Strength = bLanding ? (bMist ? .48f : .92f)*Energy : .76f;
    }
}

void ASailingWeather::SkipperSplash(const ASailingYachtPawn& Yacht,FVector ContactCm,FVector VelocityCmS,float Force,bool bEntry)
{
    auto* Slots = SprayPuffs + UE_ARRAY_COUNT(SprayPuffs) - SkipperPuffCount;
    const auto Frame = Yacht.SeaFrame();
    const FVector Wind = Sailing::TrueWind(Frame.TimeS,Frame.Scale);
    const FVector Course = VelocityCmS.GetSafeNormal2D();
    const FVector Travel(VelocityCmS.X*.01,VelocityCmS.Y*.01,0);
    const int32 Count = bEntry ? 9+FMath::RoundToInt(12*Force) : 3+FMath::RoundToInt(3*Force);
    const float Size = bEntry ? .54f+.46f*Force : .28f+.21f*Force;
    for (int32 I=0; I<Count; ++I)
    {
        auto& Puff = Slots[NextSkipperPuff];
        NextSkipperPuff = (NextSkipperPuff+1)%SkipperPuffCount;
        Puff = {};
        Puff.Seed = SprayRandom.FRand();
        const bool bMist = bEntry && I%4==0;
        const float Angle = UE_TWO_PI*(I+Puff.Seed)/Count;
        const FVector Out(FMath::Cos(Angle),FMath::Sin(Angle),0);
        const float Along = bEntry ? .91f+.37f*FVector::DotProduct(Out,Course) : .9f;
        Puff.OriginM = ContactCm*.01 + Out*(Size*SprayRandom.FRandRange(.11,.31));
        Puff.OriginM.Z = Yacht.RenderedSurfaceHeightM(FVector2D(Puff.OriginM)) + .035;
        Puff.Born = Frame.TimeS + (bMist ? .065f : 0.f) + .045f*Puff.Seed;
        Puff.VelocityMps = Out*(.51f+2.65f*Size)*Along + Travel*(bEntry ? .28 : .13);
        Puff.VelocityMps.Z = Size*(bMist ? 1.2f+1.5f*Puff.Seed : 2.8f+2.6f*Puff.Seed);
        Puff.WindMps = Wind*(bMist ? .14 : .035);
        Puff.Life = Size*(bMist ? .76f+.42f*Puff.Seed : .47f+.31f*Puff.Seed);
        Puff.Sheet = bMist ? .13f : .84f;
        Puff.StormThrow = .96f;
        Puff.Suspension = bMist ? .42f : 0.f;
        Puff.WidthM = Size*(bMist ? .32f+.24f*Puff.Seed : .10f+.13f*Puff.Seed);
        Puff.HeightM = Size*(bMist ? .23f+.22f*Puff.Seed : .20f+.30f*Puff.Seed);
        Puff.Strength = (bMist ? .45f : .89f)*(.38f+.62f*Force);
        // The airborne fringe returns to the water even kilometres from the yacht.
        // Use the same drag, surface crossing and foam deposition as the chines.
        ShedDrops(Puff,bEntry ? 5 : 3);
    }
}

Sailing::FSprayPuff* ASailingWeather::AcquireBowPuff(int32 Side, float Now, bool bStrike)
{
    auto* Slots = SprayPuffs + CrestPuffCount + Side*BowPuffsPerSide;
    int32 Oldest = NextBowPuff[Side];
    for (int32 J=0; J<BowPuffsPerSide; ++J)
    {
        const int32 Index = (NextBowPuff[Side]+J)%BowPuffsPerSide;
        const float End = Slots[Index].Born+Slots[Index].Life;
        if (End<=Now)
        {
            NextBowPuff[Side] = (Index+1)%BowPuffsPerSide;
            return &Slots[Index];
        }
        if (End < Slots[Oldest].Born+Slots[Oldest].Life) Oldest = Index;
    }
    // Continuous wash can wait. A new impact takes the most nearly spent slot.
    return bStrike ? &Slots[Oldest] : nullptr;
}

void ASailingWeather::ShedDrops(const Sailing::FSprayPuff& Fan, int32 Count)
{
    if (GraphicsQuality<2 || Fan.Sheet<.5f) return;
    for (int32 I=0; I<Count; ++I)
    {
        SprayDrops[NextDrop].Launch(Fan,DropRandom);
        NextDrop=(NextDrop+1)%UE_ARRAY_COUNT(SprayDrops);
    }
}

void ASailingWeather::EmitShoreSpray(Sailing::FSeaFrame Frame, const FVector& EyeM, const FVector& Forward,
                                     const FVector& Right, const FVector& Wind)
{
    const bool Ultra = GraphicsQuality==3;
    if (GraphicsQuality<2 || Frame.TimeS<NextShoreSpray || EyeM.Z>55.) return;
    NextShoreSpray=Frame.TimeS+(Ultra ? .068f : .12f);
    for (int32 Probe=0; Probe<(Ultra ? 14 : 9); ++Probe)
    {
        const float Ahead=ShoreRandom.FRandRange(1.6f,Ultra ? 52.f : 36.f);
        const FVector2D XY(EyeM + Forward*Ahead + Right*ShoreRandom.FRandRange(-Ahead,Ahead));
        Sailing::FShoreLip Lip;
        if (!Sailing::FindShoreLip(XY,Frame,Lip)) continue;
        BreakingSheets.BreakAt(Lip,Frame,Ultra,ShoreRandom.FRand());
        const FVector2D Ridge(-Lip.Shoreward.Y,Lip.Shoreward.X);
        const int32 Count = Ultra ? 5 : 3;
        for (int32 J=0; J<Count; ++J)
        {
            auto& Puff=SprayPuffs[FirstShorePuff+NextShorePuff];
            if (Frame.TimeS<Puff.Born+Puff.Life) return;
            NextShorePuff=(NextShorePuff+1)%ShorePuffCount;
            const FVector2D Point=FVector2D(Lip.PositionM)+Ridge*((J-.5*(Count-1))*.41);
            const float Strength=Lip.Aeration*ShoreRandom.FRandRange(.70f,1.f);
            Puff.OriginM=FVector(Point,Sailing::SeaHeight(Point,Frame,true)+.025);
            Puff.VelocityMps=FVector(Lip.Shoreward*(.82*Lip.SpeedMps),.70+1.42*Strength);
            Puff.WindMps=Wind*.20;
            Puff.Sheet=ShoreRandom.FRandRange(.68f,.90f);
            Puff.WidthM=.15f+.21f*Strength;
            Puff.HeightM=.072f+.12f*Strength;
            Puff.Born=Frame.TimeS;
            Puff.Life=.23f+.28f*Strength;
            Puff.Strength=Strength*.54f;
            Puff.Seed=ShoreRandom.FRand();
            if (Ahead<18.f) ShedDrops(Puff,Ultra ? 6 : 3);
        }
        return;
    }
}

void ASailingWeather::EmitCraftSpray(const ASailingYachtPawn& Yacht,const ASailingJetSki& Ski,const FVector& Wind,float Now)
{
    const auto& Drive=Ski.Drive();
    const auto Sheets=Sailing::ChineSpray(Drive);
    const float Jet=FMath::Max(0.,Drive.Jet)*Drive.IntakeWet;
    const float Energy=FMath::Max3(Sheets.X,Sheets.Y,Jet);
    if (Energy<.09f) return;
    // At speed a frame can span most of a metre. Distribute emissions
    // over the travelled interval, including the fractional frame at the end.
    const float Period=FMath::Clamp(.74f/FMath::Max(1.f,float(Drive.SpeedMps())),.038f,.088f);
    const float Span=Period+FMath::Clamp(Now-NextCraftSpray,0.f,.04f);
    NextCraftSpray=Now+Period;
    const FVector2D Size=Ski.WaterlineSizeM();
    const FVector2D Center=FVector2D(Ski.GetActorLocation())*.01;
    const FVector2D Bow=Drive.Bow(), Beam(-Bow.Y,Bow.X);
    const FVector Boat(Drive.VelocityMps,0.);
    const auto Waterline=[&](FVector2D Local,float Age)
    {
        const FVector2D At=Sailing::SpraySourceM(Drive,Center,Local,Age);
        auto Frame=Yacht.SeaFrame();
        Frame.TimeS-=Age;
        return FVector(At,Yacht.RenderedSurfaceHeightM(At,Frame)+.025);
    };
    for (int32 Side=0; Side<2; ++Side)
    {
        if (Sheets[Side]<.09f) continue;
        const FVector2D Outboard=Beam*(Side ? 1. : -1.);
        const FVector2D Rail(.30*Size.X,(Side ? .46 : -.46)*Size.Y);
        const int32 Count=Sheets[Side]>.82f ? 3 : 2;
        for (int32 I=0; I<Count; ++I)
        {
            auto* Puff=AcquireBowPuff(Side,Now,false);
            if (!Puff) break;
            const float Age=Span*(I+SprayRandom.FRandRange(.08f,.92f))/Count;
            const float Fan=SprayRandom.FRand();
            Puff->LaunchFromCraft(Waterline(Rail,Age),FVector(Outboard,0.),FVector(Bow,0.),Boat,Wind,Now-Age,
                                  Sheets[Side],Fan,false,SprayRandom);
            ShedDrops(*Puff,3);
            // The continuous sheet carries the dense water. Leave only
            // diffuse, wind-borne mist in the camera-facing particles.
            Puff->Strength*=.29f;
            Puff->Sheet=.10f;
        }
    }
    if (Jet<.10f) return;
    const FVector Nozzle((Bow-Beam*(.48*Sailing::JetDeflection(Drive))).GetSafeNormal(),0.);
    for (int32 Side=0; Side<2; ++Side)
    {
        if (auto* Puff=AcquireBowPuff(Side,Now,false))
        {
            const float Age=.5f*Span*(Side+SprayRandom.FRand());
            const FVector Stern=Waterline({-.48*Size.X,0.},Age);
            Puff->LaunchFromCraft(Stern,FVector(Beam*(Side ? 1. : -1.),0.),Nozzle,Boat,Wind,Now-Age,
                                  Jet,SprayRandom.FRand(),true,SprayRandom);
            ShedDrops(*Puff,4);
            Puff->HeightM*=.58f;
            Puff->Strength*=.36f;
        }
    }
}

void ASailingWeather::UpdateSpindrift(const ASailingYachtPawn& Yacht,float Air,const FVector& Eye,const FVector& Forward,const FVector& Right)
{
    const auto Frame = Yacht.SeaFrame();
    if (Air < .01f)
    {
        SprayQuads->SetVisibility(false);
        BreakerLips->SetVisibility(false);
        return;
    }
    const float Now = Frame.TimeS;
    const float Gale = FMath::SmoothStep(2.f,Sailing::HurricaneSeaScale,Frame.Scale);
    const FVector Wind = Sailing::TrueWind(Now,Frame.Scale);
    if (Yacht.HasCoralCoast()) EmitShoreSpray(Frame,Eye*.01,Forward,Right,Wind);
    BreakingSheets.Update(*BreakerLips,Frame,GraphicsQuality,Air);
    const FVector2D Downwind(Wind.GetSafeNormal2D());
    if (Gale>.02f && Now>=NextSprayTime)
    {
        NextSprayTime = Now+.095f;
        // Each broken crest lifts a short curtain along the ridge. Independent
        // puffs at unrelated probe positions otherwise look like smoke spots.
        for (int32 Probe=0; Probe<11; ++Probe)
        {
            const double Ahead = SprayRandom.FRandRange(4,108);
            const FVector2D XY(Eye*.01 + Forward*Ahead + Right*(SprayRandom.FRandRange(-1,1)*(.84*Ahead+6.)));
            const auto Sea = Sailing::SampleSea(XY,Now,0,Frame.Scale,Yacht.HasCoralCoast());
            const double Breaking = Sea.Compression-.57*FVector2D::DotProduct(Sea.Gradient,Downwind);
            if (Breaking < .30) continue;
            const FVector2D Ridge = FVector2D(-Sea.Gradient.Y,Sea.Gradient.X).GetSafeNormal();
            const int32 Count = Breaking>.47 ? 4 : 2;
            for (int32 J=0; J<Count; ++J)
            {
                auto& Puff = SprayPuffs[NextCrestPuff];
                if (Now < Puff.Born+Puff.Life) break;
                NextCrestPuff = (NextCrestPuff+1)%CrestPuffCount;
                const FVector2D Point = XY + Ridge*(J-.5*(Count-1))*1.4;
                Puff.OriginM = FVector(Point,Sailing::SeaHeight(Point,Frame,Yacht.HasCoralCoast())+.12);
                Puff.VelocityMps = Wind*.10 + Sea.VelocityMps*.23;
                Puff.VelocityMps.Z = SprayRandom.FRandRange(1.15f,2.5f);
                Puff.WindMps = Wind*SprayRandom.FRandRange(.30f,.53f);
                Puff.Born = Now;
                Puff.Life = SprayRandom.FRandRange(.78f,1.48f);
                Puff.WidthM = SprayRandom.FRandRange(.68f,1.42f);
                Puff.HeightM = SprayRandom.FRandRange(.32f,.69f);
                Puff.Strength = Gale*FMath::SmoothStep(.23,.57,Breaking);
                Puff.Sheet = SprayRandom.FRandRange(.05f,.24f);
                Puff.Seed = SprayRandom.FRand();
            }
        }
    }

    auto* Ski=Yacht.Explorer().MountedJetSki();
    if (SheetCraft.Get()!=Ski)
    {
        for (auto& Sheet : ChineSheets) Sheet.Clear();
        SheetCraft=Ski;
        NextCraftSpray=Now;
    }
    if (Ski && Now>=NextCraftSpray) EmitCraftSpray(Yacht,*Ski,Wind,Now);
    const auto BowWater = Yacht.BowContacts();
    // At steady planing speed part of the displaced water rolls into
    // surface foam. A re-entry diverts the full load into the airborne sheet.
    const FVector2f ChineLoad=Ski ? Sailing::ChineSpray(Ski->Drive())*
        float(.78+.22*FMath::SmoothStep(.55,3.8,Ski->Drive().BowEntryMps)) : FVector2f::ZeroVector;
    const FVector2D Axis=Ski ? Ski->Drive().Bow() : FVector2D(Yacht.GetActorForwardVector()).GetSafeNormal();
    const FVector2D CraftVelocity=Ski ? Ski->Drive().VelocityMps : FVector2D(Yacht.GetVelocity())*.01;
    const FVector2D Size=Ski ? Ski->WaterlineSizeM() : FVector2D::ZeroVector;
    bool bHasSpray=false;
    for (int32 Side=0; Side<BowWater.Num(); ++Side)
    {
        const FBowContact& Contact = BowWater[Side];
        const FVector2D Out(-Axis.Y*(Side ? 1. : -1.),Axis.X*(Side ? 1. : -1.));
        const FVector2D Rail=Ski ? FVector2D(Ski->GetActorLocation())*.01+Axis*(.30*Size.X)+Out*(.46*Size.Y)
                                   : FVector2D(Contact.WaterlineM)-Axis*.19+Out*.36;
        const double Load=Ski ? ChineLoad[Side] : Contact.Sheet;
        auto& Sheet=ChineSheets[Side];
        if (FVector2D::DistSquared(Rail,FVector2D(Eye)*.01)<FMath::Square(60.))
        {
            const double Surface=Load>.025 ? Yacht.RenderedSurfaceHeightM(Rail) :
                (Ski ? Ski->GetActorLocation().Z*.01 : Contact.WaterlineM.Z);
            Sheet.Record({FVector(Rail,Surface+.014),FVector(Out,0.),FVector(CraftVelocity,0.),Wind,Now,0.,Load});
        }
        else Sheet.Clear();
        const int32 Start=SprayVertices.Num()-4*(2-Side)*Sailing::FSpraySheet::Vertices;
        bHasSpray|=Sheet.Write(Start,Now,Air,SprayVertices,SprayUVs,SprayColors);
        ScatterSheet(Start,Eye,Right,SprayVertices,SprayUVs,SprayColors);
        const bool bStrike = Contact.LastStrikeS>LastThrown[Side] && Now-Contact.LastStrikeS<.24f;
        if (!bStrike && (Contact.Sheet<.13f || Now<NextSheet[Side])) continue;
        LastThrown[Side]=Contact.LastStrikeS;
        NextSheet[Side]=Now+FMath::Lerp(.115f,.060f,Contact.Sheet);
        const FVector Origin = bStrike ? Contact.StrikeM : Contact.WaterlineM;
        if (FVector::DistSquared(Origin,Eye*.01)>100.*100.) continue;
        // Throw a fan out from the hull that actually entered the wave. The
        // outer droplets follow a ballistic arc while mist accelerates downwind.
        const FVector Beam = Yacht.GetActorRightVector().GetSafeNormal2D()*(Side ? 1. : -1.);
        const FVector Bow = Yacht.GetActorForwardVector().GetSafeNormal2D();
        const FVector BoatMps = Yacht.GetVelocity()*.01;
        const float Energy = bStrike ? FMath::SmoothStep(.48f,3.8f,Contact.StrikeMps) : .74f*Contact.Sheet;
        const int32 Count = bStrike ? 4+FMath::RoundToInt(13*Energy) : 2+FMath::RoundToInt(2*Energy);
        for (int32 J=0; J<Count; ++J)
        {
            auto* Puff = AcquireBowPuff(Side,Now,bStrike);
            if (!Puff) break;
            const float Fan = (J+SprayRandom.FRand())/Count;
            // The fast fringe leaves first. The stem keeps feeding the inner
            // sheet for part of a second as it travels through the wave.
            const float Delay=bStrike ? (.085f+.185f*Gale)*Energy*(1.f-Fan) : 0.f;
            const FVector Source=Origin+FVector(BoatMps.X,BoatMps.Y,0)*Delay;
            Puff->LaunchFromBow(Source,Beam,Bow,BoatMps,Wind,bStrike ? Contact.LastStrikeS+Delay : Now,
                                Energy,Gale,Fan,J%3==0,SprayRandom,bStrike);
            if (!bStrike)
                Puff->OriginM.Z=Yacht.RenderedSurfaceHeightM(FVector2D(Puff->OriginM))+.025;
            if (FVector::DistSquared(Origin,Eye*.01)<32.*32.)
                ShedDrops(*Puff,bStrike ? 12 : 4);
            if (!bStrike)
            {
                Puff->Strength*=.41f;
                Puff->Sheet=.18f;
            }
        }
    }

    for (int32 I=0; I<UE_ARRAY_COUNT(SprayPuffs); ++I)
    {
        const auto& Puff = SprayPuffs[I];
        const int32 V=4*I;
        const float Age=Now-Puff.Born;
        if (Age<0 || Age>=Puff.Life)
        {
            // Collapse spent quads to avoid submitting invisible cloud-sized fragments.
            for (int32 J=0; J<4; ++J) SprayVertices[V+J]=Eye;
            continue;
        }
        bHasSpray=true;
        const float Life=Age/Puff.Life;
        const float Alpha=Air*Puff.Opacity(Life);
        const FVector Center=Puff.PositionM(Age);
        const FVector Width=Right*(Puff.WidthM*(.68+(1.57+1.75*Puff.Suspension)*Life));
        const FVector Launch(Puff.VelocityMps.X,Puff.VelocityMps.Y,0.);
        const FVector Lift=FVector::UpVector*(Puff.HeightM*(.74+(1.12+.55*Puff.Suspension)*Life))
            + Puff.WindMps*(.04+(.07+.15*Puff.Suspension)*Life) + Launch*(.09*Puff.StormThrow*(1.-Life));
        const float Attached=Puff.Sheet>.5f ? FMath::Lerp(.68f,1.f,Puff.StormThrow)*
            (1.f-FMath::SmoothStep(.025f,.23f+.42f*Puff.StormThrow,Age)) : 0.f;
        const FVector Foot=FMath::Lerp(Center-Lift,Puff.OriginM,Attached);
        const FVector FootWidth=Width*(1.-.60*Attached);
        SprayVertices[V]=(Foot-FootWidth)*100.;
        SprayVertices[V+1]=(Foot+FootWidth)*100.;
        SprayVertices[V+2]=(Center-Width+Lift)*100.;
        SprayVertices[V+3]=(Center+Width+Lift)*100.;
        // Tags below the crest-mist range select the detached veil in the atlas.
        const float SheetTag=Puff.Sheet*(1.f-FMath::Min(1.f,1.6f*Puff.Suspension));
        const FLinearColor Color(SheetTag,Puff.Seed,Life,Alpha);
        for (int32 J=0; J<4; ++J) SprayColors[V+J]=Color;
    }
    // Reuse the same draw as the sheets. Each droplet sweeps a short segment
    // along its projected flight, losing brightness when smaller than a pixel.
    for (int32 I=0; I<UE_ARRAY_COUNT(SprayDrops); ++I)
    {
        auto& Drop=SprayDrops[I];
        const int32 V=4*(UE_ARRAY_COUNT(SprayPuffs)+I);
        const float Age=Now-Drop.Born;
        if (Age<0 || Age>2.f || Drop.Strength<=0)
        {
            for (int32 J=0; J<4; ++J) SprayVertices[V+J]=Eye;
            continue;
        }
        FVector Velocity;
        const FVector Center=Drop.Evaluate(Age,Velocity);
        if (Velocity.Z<0.)
        {
            // Include the moving shoulders, passing wakes and local impacts
            // in the crossing, using one analytic sample per falling drop.
            const float Gap=Center.Z-Yacht.SurfaceHeightM(FVector2D(Center));
            const float HitAge=Drop.ContactAge(Age,Gap);
            if (HitAge>=0)
            {
                if (auto* Field=Wake.Get())
                {
                    const FVector Hit=Drop.Evaluate(HitAge,Velocity);
                    Field->ReturnSpray(FVector2D(Hit),FVector2D(Velocity),.018*FVector2D(Wind),
                                       Drop.Aeration(-Velocity.Z),Drop.Born+HitAge);
                }
                Drop.Strength=0;
                for (int32 J=0; J<4; ++J) SprayVertices[V+J]=Eye;
                continue;
            }
        }
        bHasSpray=true;
        const FVector Sight=Center-Eye*.01;
        const FVector Across=FVector::CrossProduct(Sight,Velocity).GetSafeNormal(UE_SMALL_NUMBER,Right);
        const double Radius=FMath::Max(double(Drop.RadiusM),.0011*Sight.Size());
        const FVector Width=Across*Radius;
        const FVector Stretch=FVector::CrossProduct(Across,Sight.GetSafeNormal())*Radius+Velocity*.003;
        SprayVertices[V]=(Center-Width-Stretch)*100.;
        SprayVertices[V+1]=(Center+Width-Stretch)*100.;
        SprayVertices[V+2]=(Center-Width+Stretch)*100.;
        SprayVertices[V+3]=(Center+Width+Stretch)*100.;
        const float Alpha=Air*Drop.Strength*(Drop.RadiusM/Radius)*FMath::SmoothStep(0.f,.035f,Age);
        for (int32 J=0; J<4; ++J) SprayColors[V+J]=FLinearColor(1.f,0.f,0.f,Alpha);
    }
    SprayQuads->SetVisibility(bHasSpray);
    if (!bHasSpray) return;
    SprayQuads->Submit(SprayVertices,SprayColors);
}

void ASailingWeather::StartStrike(float Time, const FVector& Eye, const FVector& Forward, const FVector& Right)
{
    StrikeTime = Time;
    NextStrike = Time + Random.FRandRange(11, 19);
    const float Distance = Random.FRandRange(48000, 78000);
    const float SideOfView = Random.FRand() > 0.42f ? -1.0f : 1.0f;
    FVector Base = Eye + Forward * Distance + Right * (SideOfView * Distance * Random.FRandRange(0.26f, 0.41f));
    Base.Z = 20;
    StrikeLight->SetWorldLocation(Base + FVector(0, 0, 5300));
    if (CloudInstance)
    {
        const FVector CloudPoint = (Base + Forward * 120000.0) * 0.00001;
        CloudInstance->SetVectorParameterValue(TEXT("StrikeOriginKm"), FLinearColor(CloudPoint.X, CloudPoint.Y, 1.2f));
    }
    TArray<FVector> Path;
    constexpr int32 Segments = 26;
    Path.Add(Base);
    for (int32 I = 1; I <= Segments; ++I)
    {
        const float T = static_cast<float>(I) / Segments;
        FVector Step = Forward * Random.FRandRange(-1800, 1900) + Right * Random.FRandRange(-2250, 2350);
        Step.Z = 3100 + T * 280 + Random.FRandRange(-960, 720);
        Path.Add(Path.Last() + Step);
    }
    BoltVertices.Reset();
    BoltUVs.Reset();
    BoltColors.Reset();
    BoltIndices.Reset();
    AddBolt(Path, Eye, 168, 1.0f);
    for (const int32 Root : { 8, 12, 17, 20, 24 })
    {
        TArray<FVector> Branch = { Path[Root] };
        const float Side = Random.FRand() > 0.5f ? 1.0f : -1.0f;
        const int32 Steps = Random.RandRange(4, 9);
        for (int32 I = 1; I <= Steps; ++I)
        {
            FVector Step = Right * (Side * Random.FRandRange(420, 1900)) + Forward * Random.FRandRange(-900, 1350);
            Step.Z = -Random.FRandRange(860, 1850);
            Branch.Add(Branch.Last() + Step);
        }
        AddBolt(Branch, Eye, 77, 0.65f);
    }
    Bolt->CreateMeshSection_LinearColor(0, BoltVertices, BoltIndices, {}, BoltUVs, BoltColors, {}, false);
}

void ASailingWeather::AddBolt(const TArray<FVector>& Path, const FVector& Eye, float WidthCm, float Strength)
{
    const int32 First = BoltVertices.Num();
    for (int32 I = 0; I < Path.Num(); ++I)
    {
        const FVector Along = Path[FMath::Min(I + 1, Path.Num() - 1)] - Path[FMath::Max(I - 1, 0)];
        const FVector Across = FVector::CrossProduct(Along, Path[I] - Eye).GetSafeNormal();
        const double T = static_cast<double>(I) / (Path.Num() - 1);
        const double Width = WidthCm * FMath::Lerp(1.0, 0.18, T);
        BoltVertices.Append({ Path[I] - Across * Width, Path[I] + Across * Width });
        BoltUVs.Append({ {0, T}, {1, T} });
        BoltColors.Append({ FLinearColor(1, 1, 1, Strength), FLinearColor(1, 1, 1, Strength) });
        if (I > 0)
        {
            const int32 V = First + (I - 1) * 2;
            BoltIndices.Append({ V, V + 1, V + 2, V + 1, V + 3, V + 2 });
        }
    }
}
