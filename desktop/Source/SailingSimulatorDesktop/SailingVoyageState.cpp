#include "SailingVoyageState.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "GameFramework/SpringArmComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/Parse.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "SailingBodyCollision.h"
#include "SailingDiveBuoy.h"
#include "SailingExplorer.h"
#include "SailingFinds.h"
#include "SailingHullComponent.h"
#include "SailingJetSki.h"
#include "SailingMegaIsland.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#include "SailingWallet.h"
#include "SailingWeather.h"

namespace
{
constexpr int32 CurrentWorldVersion=1;
constexpr int32 ExpeditionId=-2, LaunchId=-1;
constexpr int32 MaximumBytes=32*1024*1024;

ASailingYachtPawn* Vessel(UWorld* World)
{
    auto* Player=World ? World->GetFirstPlayerController() : nullptr;
    return Player ? Cast<ASailingYachtPawn>(Player->GetPawn()) : nullptr;
}

FString Location(const ASailingYachtPawn& Yacht)
{
    if (!Yacht.HasCoralCoast()) return TEXT("Sea Trial");
    const FVector2D Focus=FVector2D(Yacht.WorldFocus())*.01;
    FString Result=TEXT("Coral Pass");
    double Best=500.;
    const auto Consider=[&](const TCHAR* Name,double Distance)
    {
        if (Distance<Best) { Result=Name; Best=Distance; }
    };
    for (const auto& Cay : Sailing::Islands::Cays())
        Consider(Cay.Name,Cay.Distance(Focus-Sailing::Meridian::OriginM));
#define CORAL_CAY(Name,CX,CY,RX,RY,Rise,Ridge,Phase) \
    Consider(TEXT(#Name),((Focus-FVector2D(CX,CY))/FVector2D(RX,RY)).Size()*RY-RY);
#define CORAL_VOLCANO(X,Y,Radius,Rim) Consider(TEXT("Volcano"),FVector2D::Distance(Focus,FVector2D(X,Y))-Radius);
#include "CoralPassLayout.inl"
#undef CORAL_VOLCANO
#undef CORAL_CAY
    if (Result.EndsWith(TEXT("Cay")) && !Result.EndsWith(TEXT(" Cay"))) Result.InsertAt(Result.Len()-3,TEXT(" "));
    if (Result==TEXT("CloudHead")) Result=TEXT("Cloud Head");
    return Result;
}

// The enclosing USaveGame stores the engine header. Decode only this known payload
// type, and check its integrity before Unreal can read any variable-length property.
bool Encode(USailingVoyageState* Save,TArray<uint8>& Data)
{
    Data.Reset();
    FMemoryWriter Writer(Data,true);
    FObjectAndNameAsStringProxyArchive Archive(Writer,false);
    Save->Serialize(Archive);
    if (Archive.IsError() || Data.Num()>MaximumBytes-int32(sizeof(uint32))) return false;
    uint32 Checksum=FCrc::MemCrc32(Data.GetData(),Data.Num());
    Writer << Checksum;
    return !Writer.IsError();
}

USailingVoyageState* Decode(const TArray<uint8>& Data)
{
    if (Data.Num()<=int32(sizeof(uint32)) || Data.Num()>MaximumBytes) return nullptr;
    const int32 Size=Data.Num()-sizeof(uint32);
    uint32 Checksum;
    FMemory::Memcpy(&Checksum,Data.GetData()+Size,sizeof(Checksum));
    if (Checksum!=FCrc::MemCrc32(Data.GetData(),Size)) return nullptr;
    FMemoryReader Reader(Data,true);
    Reader.SetLimitSize(Size);
    Reader.ArMaxSerializeSize=Size;
    FObjectAndNameAsStringProxyArchive Archive(Reader,false);
    auto* Save=NewObject<USailingVoyageState>();
    Save->Serialize(Archive);
    return !Archive.IsError() && Reader.Tell()==Size && Save->Valid() ? Save : nullptr;
}

bool InRange(double V,double Min,double Max) { return V>=Min && V<=Max; }
bool FinitePoint(const FVector& V) { return !V.ContainsNaN() && V.GetAbsMax()<=1.e9; }
}

bool Sailing::CanSaveVoyage(UWorld* World)
{
    const auto* Yacht=Vessel(World);
    return Yacht && USailingVoyageState::Safe(*Yacht);
}

bool Sailing::ConsumeVoyageEvent(UWorld* World)
{
    auto* Yacht=Vessel(World);
    return Yacht && USailingVoyageState::Consume(*Yacht);
}

bool Sailing::CaptureVoyage(UWorld* World,TArray<uint8>& OutPayload,FString& OutLocation)
{
    auto* Yacht=Vessel(World);
    if (!Yacht) return false;
    auto* Save=NewObject<USailingVoyageState>();
    if (!Save->Capture(*Yacht,nullptr)) return false;
    OutLocation=Location(*Yacht);
    return Encode(Save,OutPayload);
}

bool Sailing::CaptureLegacyVoyage(TArray<uint8>& OutPayload)
{
    if (FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile"))) return false;
    // Read-only upgrade. Neither the menu scene nor the wallet should inherit a
    // legacy balance until the player explicitly chooses that voyage.
    USailingPortSave* Latest=nullptr;
    for (const TCHAR* Slot : {TEXT("Meridian-0"),TEXT("Meridian-1")})
    {
        TArray<uint8> Bytes;
        if (!UGameplayStatics::LoadDataFromSlot(Bytes,Slot,0) || Bytes.Num()<64 || Bytes.Num()>MaximumBytes ||
            FMemory::Memcmp(Bytes.GetData(),"GVAS",4)!=0) continue;
        // Old Meridian saves have no checksum. Read only the known ledger class
        // and reject incomplete archives instead of accepting partially loaded defaults.
        auto Reader=UGameplayStatics::StripSaveGameHeader(Bytes);
        if (Reader.IsError() || Reader.AtEnd()) continue;
        Reader.ArMaxSerializeSize=Bytes.Num();
        FObjectAndNameAsStringProxyArchive Archive(Reader,false);
        auto* Port=NewObject<USailingPortSave>();
        Port->Serialize(Archive);
        if (!Archive.IsError() && Reader.Tell()==Bytes.Num() &&
            (Port->Schema==1 || Port->Schema==2) && Port->Revision>0 && Port->Revision<MAX_int64 &&
            Port->State.Valid() && USailingWallet::ValidSnapshot(Port->Balance,Port->Cargo) &&
            (!Latest || Latest->Revision<Port->Revision)) Latest=Port;
    }
    if (!Latest) return false;
    auto* Save=NewObject<USailingVoyageState>();
    Save->ImportLedger(*Latest);
    return Save->Valid() && Encode(Save,OutPayload);
}

void USailingVoyageState::ImportLedger(const USailingPortSave& Legacy)
{
    WorldVersion=CurrentWorldVersion;
    bCoralPass=bLedgerOnly=true;
    Schema=Legacy.Schema;
    Revision=Legacy.Revision;
    State=Legacy.State;
    Beaches=Legacy.Beaches;
    Balance=Legacy.Balance;
    Cargo=Legacy.Cargo;
    Turnover.Init(0,int32(ESailingFlow::Count));
}

bool Sailing::ValidateVoyage(const TArray<uint8>& Payload) { return Decode(Payload)!=nullptr; }

bool Sailing::RestoreVoyage(UWorld* World,const TArray<uint8>& Payload)
{
    auto* Yacht=Vessel(World);
    auto* Save=Decode(Payload);
    return Yacht && Save && Save->Apply(*Yacht);
}

bool USailingVoyageState::Safe(const ASailingYachtPawn& Yacht)
{
    const auto Point=Yacht.GetActorLocation();
    if (!Yacht.HasActorBegunPlay() || !FinitePoint(Point) || Yacht.Explorer().Incapacitated() ||
        Yacht.GetActorUpVector().Z<.5 || Yacht.bRefloatRequested.load() || !Yacht.Hull->IsSimulatingPhysics()) return false;
    // A flooded deck or a grounded pontoon must never replace a recoverable voyage.
    const FVector2D Center=FVector2D(Point)*.01;
    if (Point.Z*.01<Yacht.SurfaceHeightM(Center)-2.5) return false;
    if (const auto* Coast=Yacht.ShoreGeometry(); Coast && !Yacht.Helm.Mooring.Active() &&
        Coast->AtHull(Center,FVector2D(Yacht.GetActorForwardVector().GetSafeNormal2D())).ClearanceM<-.30) return false;
    return !Yacht.HasCoralCoast() || Yacht.Meridian()!=nullptr;
}

bool USailingVoyageState::Consume(ASailingYachtPawn& Yacht)
{
    auto* City=Yacht.Meridian();
    if (!Yacht.bVoyageEvent && !(City && City->bVoyageEvent)) return false;
    if (!Safe(Yacht) || Yacht.MooringInProgress()) return false;
    Yacht.bVoyageEvent=false;
    if (City) City->bVoyageEvent=false;
    return true;
}

bool USailingVoyageState::Valid() const
{
    if (WorldVersion!=CurrentWorldVersion || (Schema!=1 && Schema!=2) || Revision<=0 || Revision==MAX_int64 ||
        !State.Valid() || !USailingWallet::ValidSnapshot(Balance,Cargo) || Turnover.Num()!=int32(ESailingFlow::Count) ||
        Turnover.ContainsByPredicate([](int64 Total){ return Total<0; })) return false;
    if (bLedgerOnly) return bCoralPass;
    if (!FinitePoint(Position) || Heading.ContainsNaN() || !Heading.IsNormalized() || Heading.GetUpVector().Z<.5 ||
        !FinitePoint(LinearVelocity) || !FinitePoint(AngularVelocity) || !InRange(Rudder,-1.,1.) ||
        !InRange(Throttle,-1.,1.) || !InRange(SheetEase,0.,1.) || !InRange(BoomAngle,-180.,180.) ||
        !InRange(SailSpan,0.,1.) || FMath::Abs(LeewardSide)!=1. || AnchorM.ContainsNaN() ||
        (Berth!=INDEX_NONE && !Sailing::Islands::Cays().IsValidIndex(Berth)) || MooringCenterM.ContainsNaN() ||
        MooringBow.ContainsNaN() || !InRange(MooringStrength,0.,1.) || !FinitePoint(BerthLandingCm) ||
        View>uint8(EYachtView::Drone) || !FMath::IsFinite(ViewPitch) || !FMath::IsFinite(ViewYaw) ||
        !InRange(ViewDistance,1.,100000.)) return false;
    const auto InvalidWeight=[](float Weight){ return !InRange(Weight,0.,1.001); };
    if (!InRange(SeaScale,.01,6.) || !InRange(SeaTime,-1.,1.e9) || !InRange(Wetness,0.,1.01) ||
        !InRange(Rainfall,0.,1.01) || LightWeights.Num()!=5 || WeatherWeights.Num()!=8 ||
        !LightWeights.IsValidIndex(Condition) || !WeatherWeights.IsValidIndex(Climate) ||
        LightWeights.ContainsByPredicate(InvalidWeight) || WeatherWeights.ContainsByPredicate(InvalidWeight) ||
        !InRange(LightingDelay,0.,91.) || !InRange(WeatherDelay,0.,66.) || AutoStep<0 || AutoStep>100000000) return false;
    if (Mode>=uint8(ESkipperMode::Incapacitated) || !FinitePoint(Feet) || !FinitePoint(Eye) ||
        !FinitePoint(Velocity) || Look.ContainsNaN() || !FMath::IsFinite(Yaw) || !FMath::IsFinite(Pitch) ||
        !InRange(Fov,1.,170.) || !InRange(EyeHeight,0.,500.) || !InRange(Depth,0.,10000.) || !InRange(Air,0.,1.) ||
        !(Health>0.f && Health<=1.f) || !FMath::IsFinite(SinceInjury) || !FMath::IsFinite(RationTime)) return false;
    if ((DockingAt!=INDEX_NONE && !Sailing::Islands::Cays().IsValidIndex(DockingAt)) ||
        DockTarget.ContainsNaN() || !FMath::IsFinite(DockBearing) || !FinitePoint(LeapEye) || LeapLook.ContainsNaN() ||
        !FMath::IsFinite(LeapTime) || !FinitePoint(GangwayDeck) || !FinitePoint(GangwayPier) ||
        !FMath::IsFinite(GangwaySeconds)) return false;
    if (Mode==uint8(ESkipperMode::RoadCar) && (!bCoralPass || !InRange(CarModel,-1,2) ||
        !InRange(CarLimit,1.,100.) || !InRange(CarSpeed,-100.,100.) || !FinitePoint(CarPosition) ||
        !FMath::IsFinite(CarYaw) || !InRange(RoadCheckpoint,-1,6) || !FMath::IsFinite(RoadStarted))) return false;
    if (Mode==uint8(ESkipperMode::SurveyCraft) && (!bCoralPass || !FinitePoint(SurveyBase) ||
        !FinitePoint(SurveyPosition) || !FinitePoint(SurveyVelocity) || !FMath::IsFinite(SurveyHeading) ||
        OperatorView.ContainsNaN() || (OperatorMode!=uint8(ESkipperMode::Deck) && OperatorMode!=uint8(ESkipperMode::Shore)))) return false;
    if (Mission>uint8(ESailingMission::Service) || Waypoint.ContainsNaN() || !InRange(MissionIndex,-1,1024) ||
        Practice>uint8(Sailing::Missions::ETrial::None) || !FMath::IsFinite(PracticeMeters)) return false;
    for (const auto& M : Markers)
        if (!FinitePoint(M.Position)) return false;
    int32 Riders=0;
    for (const auto& Craft : Fleet)
    {
        if (Craft.PositionM.ContainsNaN() || Craft.VelocityMps.ContainsNaN() || !FMath::IsFinite(Craft.YawRad) ||
            !FMath::IsFinite(Craft.YawRate) || !FMath::IsFinite(Craft.BankDegrees) || !FMath::IsFinite(Craft.Jet) ||
            Craft.Index<ExpeditionId) return false;
        if (Craft.bRidden) ++Riders;
    }
    return Riders==(Mode==uint8(ESkipperMode::JetSki) ? 1 : 0);
}

void USailingVoyageState::CaptureSky(const ASailingWeather& Weather)
{
    const double Now=Weather.GetWorld()->GetTimeSeconds();
    Condition=Weather.Condition;
    Climate=Weather.Climate;
    bAutoTime=Weather.bAutoTime;
    bAutoWeather=Weather.bAutoWeather;
    AutoStep=Weather.AutoStep;
    LightingDelay=FMath::Max(0.,Weather.NextLighting-Now);
    WeatherDelay=FMath::Max(0.,Weather.NextWeather-Now);
    Wetness=Weather.SurfaceWetness;
    Rainfall=Weather.RainRate;
    LightWeights.Append(Weather.Strengths,UE_ARRAY_COUNT(Weather.Strengths));
    WeatherWeights.Append(Weather.ClimateMix,UE_ARRAY_COUNT(Weather.ClimateMix));
}

void USailingVoyageState::ApplySky(ASailingWeather& Weather) const
{
    const double Now=Weather.GetWorld()->GetTimeSeconds();
    Weather.Condition=Condition;
    Weather.Climate=Climate;
    Weather.bAutoTime=bAutoTime;
    Weather.bAutoWeather=bAutoWeather;
    Weather.AutoStep=AutoStep;
    Weather.NextLighting=Now+LightingDelay;
    Weather.NextWeather=Now+WeatherDelay;
    Weather.SurfaceWetness=Wetness;
    Weather.RainRate=Rainfall;
    Weather.SeaScale=SeaScale;
    for (int32 I=0; I<UE_ARRAY_COUNT(Weather.Strengths); ++I) Weather.Strengths[I]=LightWeights[I];
    for (int32 I=0; I<UE_ARRAY_COUNT(Weather.ClimateMix); ++I) Weather.ClimateMix[I]=WeatherWeights[I];
    Weather.bAtmosphereDirty=true;
}

void USailingVoyageState::CaptureChart(const ASailingPlayerController& Player)
{
    const auto& Chart=Player.Chart;
    bWaypoint=Chart.Waypoint.IsSet();
    if (bWaypoint)
    {
        Waypoint=*Chart.Waypoint;
        TargetName=Chart.WaypointName;
        Mission=uint8(Chart.Mission);
        MissionIndex=Chart.TargetIndex;
    }
    for (const auto& Ref : Chart.Buoys)
        if (const auto* Buoy=Ref.Get())
        {
            auto& Marker=Markers.AddDefaulted_GetRef();
            Marker.Position=Buoy->GetActorLocation();
            Marker.Name=Buoy->SiteName;
        }
    const auto& Trial=Player.Handset.Practice;
    Practice=uint8(Trial.Active);
    PracticeMeters=Trial.Meters;
    bSubmerged=Trial.bSubmerged;
}

void USailingVoyageState::ApplyChart(ASailingPlayerController& Player,ASailingYachtPawn& Yacht) const
{
    auto& Chart=Player.Chart;
    if (bWaypoint) Chart.SetMission(Waypoint,TargetName,Yacht,ESailingMission(Mission),MissionIndex);
    FActorSpawnParameters Spawn;
    Spawn.Owner=&Yacht;
    for (const auto& Marker : Markers)
        if (auto* Buoy=Yacht.GetWorld()->SpawnActor<ASailingDiveBuoy>(Marker.Position,FRotator::ZeroRotator,Spawn))
        {
            Buoy->SiteName=Marker.Name;
            Chart.Buoys.Add(Buoy);
        }
    auto& Trial=Player.Handset.Practice;
    Trial.Begin(Sailing::Missions::ETrial(Practice));
    Trial.Meters=PracticeMeters;
    Trial.bSubmerged=bSubmerged;
}

void USailingVoyageState::CaptureSkipper(const ASailingYachtPawn& Yacht)
{
    const auto& E=Yacht.Explorer();
    Mode=uint8(E.Mode());
    Feet=E.Feet;
    Eye=E.GetComponentLocation();
    Look=E.GetComponentRotation();
    Velocity=E.Velocity;
    Yaw=E.Yaw;
    Pitch=E.Pitch;
    Fov=E.FieldOfView;
    EyeHeight=E.EyeHeightCm;
    Depth=E.Depth;
    Air=E.Air;
    Health=E.Health;
    SinceInjury=E.SinceInjury;
    RationTime=E.RationTime;
    bTorch=E.TorchOn();
    bGrounded=E.bGrounded;
    bCrouched=E.bCrouched;
    bFloating=E.bFloating;
    bSurfaceSwim=E.bSurfaceSwim;
    LeapTime=E.LeapTime;
    LeapEye=E.LeapEyeLocal;
    LeapLook=E.LeapLook;
    bFreeLook=E.bLeapFreeLook;
    GangwayDeck=E.GangwayDeck;
    GangwayPier=E.GangwayPier;
    GangwaySeconds=E.GangwaySeconds;
    bAshore=E.bGangwayAshore;
    const auto* City=Yacht.Meridian();
    if (City && City->Driving())
    {
        CarModel=City->DrivenModel;
        CarPosition=City->CarPosition;
        CarYaw=City->CarYaw;
        CarSpeed=City->CarSpeed;
        CarLimit=City->CarMaxSpeed;
        RoadCheckpoint=City->RoadCheckpoint;
        RoadStarted=City->RoadStarted;
    }
    if (City && City->Surveying())
    {
        OperatorMode=uint8(E.SurveyOperatorMode);
        OperatorView=E.SurveyOperatorView;
        bSubsea=City->bSubsea;
        SurveyBase=City->SurveyBase;
        SurveyPosition=City->SurveyPosition;
        SurveyVelocity=City->SurveyVelocity;
        SurveyHeading=City->SurveyHeading;
    }
}

void USailingVoyageState::ApplySkipper(ASailingYachtPawn& Yacht) const
{
    auto& E=Yacht.Explorer();
    E.Health=Health;
    E.SinceInjury=SinceInjury;
    E.RationTime=RationTime;
    if (Mode==uint8(ESkipperMode::Helm)) return;
    E.PrepareFooting();
    E.SetActive(true);
    E.State=ESkipperMode(Mode);
    E.Feet=Feet;
    E.Velocity=Velocity;
    E.Yaw=Yaw;
    E.Pitch=Pitch;
    E.EyeHeightCm=EyeHeight;
    E.Depth=Depth;
    E.Air=Air;
    E.bGrounded=bGrounded;
    E.bCrouched=bCrouched;
    E.bFloating=bFloating;
    E.bSurfaceSwim=bSurfaceSwim;
    E.LeapTime=LeapTime;
    E.LeapEyeLocal=LeapEye;
    E.LeapLook=LeapLook;
    E.bLeapFreeLook=bFreeLook;
    E.GangwayDeck=GangwayDeck;
    E.GangwayPier=GangwayPier;
    E.GangwaySeconds=GangwaySeconds;
    E.bGangwayAshore=bAshore;
    E.SetFieldOfView(Fov);
    E.SetWorldLocationAndRotation(Eye,Look);
    if (bTorch && !E.TorchOn()) E.ToggleTorch();
    // A mantle holds transient references to individual floor triangles. If
    // interrupted, resume in free movement at the same eye position.
    if (E.Climbing())
    {
        E.State=ESkipperMode::Swim;
        E.bFloating=true;
    }
    auto* City=Yacht.Meridian();
    if (E.State==ESkipperMode::RoadCar && City)
    {
        const FName Model=CarModel==2 ? TEXT("Offroad") : CarModel==1 ? TEXT("Buggy") : CarModel==0 ? TEXT("Car") : TEXT("Taxi");
        auto& Car=CarModel==2 ? City->OffroadCar : City->GarageCar;
        if (!Car) Car=City->MovingMesh(Model,NAME_None,false);
        if (!Car) { E.BoardAtHelm(Yacht); return; }
        Sailing::SetExplorerObstacle(*Car);
        City->PlayerCar=Car;
        City->DrivenModel=CarModel;
        City->CarPosition=CarPosition;
        City->CarYaw=CarYaw;
        City->CarSpeed=CarSpeed;
        City->CarMaxSpeed=CarLimit;
        City->CarSlope=CarModel==2 ? .55 : CarModel==1 ? .62 : .76;
        if (CarModel==1) City->PlayerCarSize={3.25,1.96,1.66};
        if (CarModel==2) City->PlayerCarSize={4.58,1.99,2.01};
        City->RoadCheckpoint=RoadCheckpoint;
        City->RoadStarted=RoadStarted;
        City->bDriving=true;
        Car->SetWorldTransform(City->VehiclePose(*Car,CarPosition,City->PlayerCarSize,FRotator(0,CarYaw,0)));
        E.RoadHeading=CarYaw;
    }
    if (E.State==ESkipperMode::SurveyCraft && City)
    {
        E.SurveyOperatorMode=ESkipperMode(OperatorMode);
        E.SurveyOperatorView=OperatorView;
        City->SurveyCraft=City->MovingMesh(bSubsea ? TEXT("Submersible") : TEXT("SurveyDrone"),NAME_None,false);
        if (!City->SurveyCraft) { E.ReturnFromSurvey(Yacht); return; }
        City->bSubsea=bSubsea;
        City->SurveyBase=SurveyBase;
        City->SurveyPosition=SurveyPosition;
        City->SurveyVelocity=SurveyVelocity;
        City->SurveyHeading=SurveyHeading;
        City->AdvanceSurvey(Yacht,0.f);
    }
    if (E.State==ESkipperMode::JetSki && !E.Ride.IsValid()) E.BoardAtHelm(Yacht);
}

bool USailingVoyageState::Capture(ASailingYachtPawn& Yacht,const USailingPortSave* Legacy)
{
    if (!Safe(Yacht)) return false;
    auto* Wallet=Yacht.GetGameInstance()->GetSubsystem<USailingWallet>();
    auto* Player=Yacht.GetController<ASailingPlayerController>();
    if (!Wallet || !Player) return false;
    WorldVersion=CurrentWorldVersion;
    bCoralPass=Yacht.HasCoralCoast();
    auto* City=Yacht.Meridian();
    if (City && !Legacy) City->LoadEconomy(*Wallet);
    const auto* Port=Legacy ? Legacy : City ? City->Economy.Get() : nullptr;
    Schema=Port ? Port->Schema : 2;
    Revision=Port ? FMath::Max<int64>(1,Port->Revision) : 1;
    if (Port)
    {
        State=Port->State;
        Beaches=Port->Beaches;
        if (!Legacy && !Beaches.IsEmpty() && Yacht.SurfaceForSampling.IsValid())
            Yacht.SurfaceForSampling->SaveBeachWater(*this);
    }
    Balance=Legacy ? Legacy->Balance : Wallet->Balance();
    if (Legacy) Cargo=Legacy->Cargo;
    else Wallet->ReadSnapshot(Cargo);
    for (int32 I=0; I<int32(ESailingFlow::Count); ++I)
        Turnover.Add(Legacy ? 0 : Wallet->Total(ESailingFlow(I)));
    Taken=Yacht.Finds().Taken;

    Position=Yacht.GetActorLocation();
    Heading=Yacht.GetActorQuat();
    LinearVelocity=Yacht.Hull->GetPhysicsLinearVelocity();
    AngularVelocity=Yacht.Hull->GetPhysicsAngularVelocityInRadians();
    const auto& Helm=Yacht.Helm;
    Rudder=Helm.Rudder;
    Throttle=Helm.Throttle;
    SheetEase=Helm.SheetEase;
    bEngineOn=Helm.bEngineOn;
    bAutoTrim=Helm.bAutoTrim;
    BoomAngle=Yacht.BoomAngle;
    SailSpan=Yacht.SailSpan;
    LeewardSide=Yacht.LeewardSide;
    AnchorM=Helm.AnchorM;
    Berth=Helm.Mooring.Berth;
    MooringCenterM=Helm.Mooring.CenterM;
    MooringBow=Helm.Mooring.Bow;
    MooringStrength=Helm.Mooring.Strength;
    bReleasing=Helm.Mooring.bReleasing;
    BerthLandingCm=Yacht.BerthLandingCm;
    if (Yacht.MooringInProgress() && !Yacht.MooringInterrupted() && !Helm.Mooring.Active())
    {
        DockingAt=Yacht.ApproachingBerth;
        DockTarget=Yacht.BerthTarget.PositionM;
        DockBearing=Yacht.BerthTarget.HeadingRad;
    }
    View=uint8(Yacht.View);
    ViewYaw=Yacht.ViewYaw;
    ViewPitch=Yacht.ViewPitch;
    ViewDistance=Yacht.ViewDistanceCm;
    const auto Sea=Yacht.SeaFrame();
    SeaTime=Sea.TimeS;
    SeaScale=Sea.Scale;
    if (TActorIterator<ASailingWeather> It(Yacht.GetWorld()); It) CaptureSky(**It);
    else
    {
        LightWeights.Init(0.f,5);
        WeatherWeights.Init(0.f,8);
        LightWeights[0]=WeatherWeights[0]=1.f;
    }
    CaptureSkipper(Yacht);
    CaptureChart(*Player);
    for (int32 I=0; I<Yacht.JetSkiFleet.Num(); ++I)
    {
        const auto* Boat=Yacht.JetSkiFleet[I].Get();
        if (!IsValid(Boat)) continue;
        auto& Craft=Fleet.AddDefaulted_GetRef();
        Craft.Index=Boat->IsExpedition() ? ExpeditionId : Boat->IsHarbourLaunch() ? LaunchId : I;
        Craft.PositionM=Boat->PositionM;
        Craft.VelocityMps=Boat->Motion.VelocityMps;
        Craft.YawRad=Boat->Motion.YawRad;
        Craft.YawRate=Boat->Motion.YawRate;
        Craft.BankDegrees=Boat->Motion.BankDegrees;
        Craft.Jet=Boat->Motion.Jet;
        Craft.bLeftBerth=Boat->bLeftBerth;
        Craft.bRidden=Yacht.Explorer().MountedJetSki()==Boat;
    }
    return Valid();
}

void USailingVoyageState::ApplyCraft(ASailingYachtPawn& Yacht) const
{
    auto* City=Yacht.Meridian();
    if (!City) return;
    if (State.bWorkboat && !City->HarbourLaunch)
        City->HarbourLaunch=Yacht.RegisterHarbourLaunch(City->Asset(TEXT("Launch")),Sailing::Meridian::OriginM+
            Sailing::Islands::FirstStop(EMeridianService::Yard).Pier()+FVector2D(-3.5,9.));
    City->AdvanceFleet(Yacht,0.f);
    for (const auto& Craft : Fleet)
    {
        auto* Boat=Craft.Index==ExpeditionId ? City->Expedition.Get() : Craft.Index==LaunchId ? City->HarbourLaunch.Get() :
            Yacht.JetSkiFleet.IsValidIndex(Craft.Index) ? Yacht.JetSkiFleet[Craft.Index].Get() : nullptr;
        if (!IsValid(Boat)) continue;
        Boat->PositionM=Craft.PositionM;
        Boat->Motion.VelocityMps=Craft.VelocityMps;
        Boat->Motion.YawRad=Craft.YawRad;
        Boat->Motion.YawRate=Craft.YawRate;
        Boat->Motion.BankDegrees=Craft.BankDegrees;
        Boat->Motion.Jet=Craft.Jet;
        Boat->bLeftBerth=Craft.bLeftBerth;
        Boat->StepPose(Yacht,0.);
        Boat->ShowPose(1.);
        if (Boat==City->Expedition) City->PreviousShipPose=Boat->GetActorTransform();
        if (Craft.bRidden) Yacht.Explorer().MountJetSki(*Boat);
    }
}

bool USailingVoyageState::Apply(ASailingYachtPawn& Yacht)
{
    auto* Wallet=Yacht.GetGameInstance()->GetSubsystem<USailingWallet>();
    auto* Player=Yacht.GetController<ASailingPlayerController>();
    auto* City=Yacht.Meridian();
    if (!Wallet || !Player || bCoralPass!=Yacht.HasCoralCoast() || (bCoralPass && !City)) return false;
    // A Meridian ledger predates ship poses. Supply the actual starting pose
    // only after the user elects to board, preserving the original save files.
    if (bLedgerOnly)
    {
        auto* Voyage=NewObject<USailingVoyageState>();
        return Voyage->Capture(Yacht,this) && Voyage->Apply(Yacht);
    }
    if (!Yacht.SetActorLocationAndRotation(Position,Heading,false,nullptr,ETeleportType::TeleportPhysics)) return false;
    if (!RestoreWallet(*Wallet)) return false;
    auto Funds=Wallet->Checkpoint();
    for (int32 I=0; I<Turnover.Num(); ++I) Funds.Totals[I]=Turnover[I];
    Wallet->RestoreBalance(Funds);
    if (City)
    {
        City->Economy=this;
        City->bEconomyLoaded=false;
        City->LoadEconomy(*Wallet);
        City->bVoyageEvent=false;
    }
    auto& Finds=Yacht.Finds();
    Finds.Taken=MoveTemp(Taken);
    Finds.LastCell.Reset();
    Finds.LastTile.Reset();
    for (auto& Site : Finds.Sites) Site={};
    for (auto& Prop : Finds.Props) if (Prop) Prop->SetVisibility(false);

    Yacht.Hull->SetPhysicsLinearVelocity(LinearVelocity);
    Yacht.Hull->SetPhysicsAngularVelocityInRadians(AngularVelocity);
    Yacht.Hull->WakeRigidBody();
    if (Mode!=uint8(ESkipperMode::Helm)) Yacht.PrepareToLeaveHelm();
    auto& Helm=Yacht.Helm;
    Helm.Rudder=Rudder;
    Helm.Throttle=Throttle;
    Helm.SheetEase=SheetEase;
    Helm.bEngineOn=bEngineOn;
    Helm.bAutoTrim=bAutoTrim;
    Helm.AnchorM=AnchorM;
    Helm.Mooring={Berth,MooringCenterM,MooringBow,MooringStrength,bReleasing};
    Yacht.BerthLandingCm=BerthLandingCm;
    if (DockingAt!=INDEX_NONE)
    {
        // Replan against newly spawned traffic rather than trusting an old route.
        Yacht.ApproachingBerth=DockingAt;
        Yacht.BerthTarget={DockTarget,DockBearing};
        Yacht.MooringDrive.Weight=1.;
        Yacht.Berthing=ASailingYachtPawn::EBerthing::Braking;
    }
    Yacht.BoomAngle=BoomAngle;
    Yacht.SailSpan=SailSpan;
    Yacht.LeewardSide=LeewardSide;
    Yacht.View=EYachtView(View);
    Yacht.ViewPitch=ViewPitch;
    Yacht.ViewYaw=ViewYaw;
    Yacht.ViewDistanceCm=ViewDistance;
    Yacht.ChaseArm->TargetArmLength=ViewDistance;
    Yacht.SetSeaScale(SeaScale);
    Yacht.WaterFrame.store({SeaTime,SeaScale});
    if (TActorIterator<ASailingWeather> It(Yacht.GetWorld()); It) ApplySky(**It);
    ApplyCraft(Yacht);
    ApplySkipper(Yacht);
    Yacht.UpdateExplorerView();
    if (!Yacht.Explorer().Away()) Yacht.UpdateView(0.f);
    ApplyChart(*Player,Yacht);
    Yacht.bVoyageEvent=false;
    {
        FScopeLock Lock(&Yacht.HelmMutex);
        Yacht.ResumeSeaTime=SeaTime;
        Yacht.PhysicsHelm=Helm;
        Yacht.PhysicsMooringDrive=Yacht.MooringDrive;
        Yacht.bResetPhysicsTravel.store(true);
        Yacht.bRefloatRequested.store(false);
    }
    return true;
}
