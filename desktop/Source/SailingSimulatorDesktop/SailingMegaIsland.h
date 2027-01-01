#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SailingCitySound.h"
#include "SailingIslandCoast.h"
#include "SailingArchipelago.h"
#include "SailingCrowdMotion.h"
#include "SailingCargo.h"
#include "SailingMegaIsland.generated.h"

namespace Sailing { class FShoreMap; }
namespace Sailing::Phone { struct FTask; struct FOffer; struct FState; enum class EDeal : uint8; }
class ASailingYachtPawn;
class ASailingJetSki;
class UAnimSequence;
class UBoxComponent;
class UCapsuleComponent;
class UGeometryCacheComponent;
class UHierarchicalInstancedStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPointLightComponent;
class USailingExplorer;
class USailingHarbourFX;
class USailingWallet;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
struct FStreamableHandle;

UCLASS()
class ASailingMegaIsland final : public AActor
{
    GENERATED_BODY()

public:
    ASailingMegaIsland();
    TConstArrayView<TObjectPtr<UStaticMeshComponent>> RouteBoats() const { return TradeBoats; }
    class USailingMeridianAudio* IslandAudio() const { return Audio; }
    void EndPlay(EEndPlayReason::Type Reason) override;
    void Build();
    void FinishVegetation(const Sailing::FShoreMap& ShoreMap);
    void Advance(ASailingYachtPawn& Yacht, float Seconds);
    void RegisterMotoryachts(ASailingYachtPawn& Yacht);
    FString HelmPrompt(const ASailingYachtPawn& Yacht) const;
    bool HelmAction(ASailingYachtPawn& Yacht, USailingWallet& Wallet, FString& Notice);
    FString ExplorerPrompt(const ASailingYachtPawn& Yacht) const;
    bool ExplorerAction(ASailingYachtPawn& Yacht, USailingWallet& Wallet, FString& Notice);
    bool AtService(FVector Position) const;
    bool UnderRoof(FVector WorldCm) const;
    FBox NearestRainShelter(FVector WorldCm) const;
    FMeridianSoundLevels SoundAt(FVector WorldCm) const;
    bool FreeArrival(FVector Position) const;
    TOptional<FVector2D> ChartedWreckM() const;
    bool ArrivalSceneryReady() const;
    int32 PendingDistricts(FVector2D CameraM, double LookAheadM=0.) const;
    void OnTravel(USailingWallet& Wallet);
    FString PortStatus() const;
    void InitFieldCollection(USailingWallet& Wallet) { LoadEconomy(Wallet); }
    bool IsArtifactSiteTaken(const FIntVector& Site) const;
    bool SaveFieldInventory(USailingWallet& Wallet);
    bool DigSand(const FVector& Eye,const FVector& Aim,class USailingSandSpray** Motion=nullptr);
    bool CollectFieldFind(USailingWallet& Wallet,Sailing::Cargo::EItem Item,const FIntVector* Site,int32& Credits);
    Sailing::Phone::FTask PhoneTask(int32 Index,const USailingWallet& Wallet) const;
    FString PhoneContact(int32 Index) const;
    FString PhoneReply(int32 Index, const USailingWallet& Wallet) const;
    const struct FSailingPortProgress& PhoneAccount() const;
    Sailing::Phone::FOffer PhoneOffer(Sailing::Phone::EDeal Deal) const;
    FString PhoneTransaction(const Sailing::Phone::FState& Order, ASailingYachtPawn& Yacht, USailingWallet& Wallet);
    void TrackSavingsGoal(FName Goal);
    bool AwardPractice(USailingWallet& Wallet,uint8 TrialId);
    bool Tuned(int32 Vehicle) const;
    FString PhoneHeading(int32 Page) const;
    TArray<FString> PhoneRows(int32 Page, const USailingWallet& Wallet, bool bIncludeSender=true) const;
    FString PhoneAction(int32 Page, int32 Index, USailingWallet& Wallet);
    FString ServiceName(EMeridianService Service) const;
    TArray<FString> ServiceActions(EMeridianService Service, const USailingWallet& Wallet) const;
    FString ServiceAction(EMeridianService Service, int32 Index, ASailingYachtPawn& Yacht, USailingWallet& Wallet);
    bool HasSonar() const;
    bool HasTraversalKit() const;
    TOptional<FVector2D> ContractLocation() const;
    TOptional<FVector2D> EventLocation() const;
    const TCHAR* EventName() const;
    TOptional<FVector2D> RaceLocation() const;
    TOptional<FVector> SurveyLocation(int32 Index) const;
    TOptional<FVector2D> ResearchLocation() const;
    FVector2D CarInput = FVector2D::ZeroVector;
    double VerticalInput=0;
    bool Driving() const { return bDriving; }
    bool Surveying() const { return SurveyCraft!=nullptr; }
    bool SubmergedCraft() const { return Surveying() && bSubsea; }
    void RecallSurvey(ASailingYachtPawn& Yacht);
    double RoadSpeedKph() const { return FMath::Abs(CarSpeed)*3.6; }
    void StopDriving();

private:
    friend class USailingVoyageState;
#if WITH_DEV_AUTOMATION_TESTS
    friend class FMeridianCharacterCollision;
    friend class FMeridianGlassLift;
    friend class FMeridianStreetLifeTest;
    friend class FSailingResidentSpeechTest;
    friend class FMeridianTrafficTest;
    friend class FPirateDiscoveryTest;
    friend class FSailingPhoneTest;
    friend class FSailingPhoneBankTest;
    friend class FSailingFieldWalk;
#endif
    friend class USailingMeridianAudio;
    friend class USailingFinds;
    UPROPERTY() TObjectPtr<class USailingMeridianAudio> Audio;
    using FBuilding = Sailing::Meridian::FBuilding;
    enum class EUse : uint8 { Door, Service, Lift };
    struct FPoint
    {
        FVector Location;
        FVector Destination;
        EUse Kind;
        EMeridianService Service=EMeridianService::Port;
        int32 Door=INDEX_NONE;
    };
    struct FDoor
    {
        TWeakObjectPtr<UStaticMeshComponent> Mesh;
        FVector CenterCm;
        float Open=0;
        bool bOpening=false;
        FName SoundType=TEXT("AutoGlass");
        bool bSoundOpening=false;
        TOptional<double> HingeYaw{};
    };
    struct FHouseFind
    {
        TWeakObjectPtr<UStaticMeshComponent> Shell;
        FVector FloorCm;
        FIntVector Key;
        Sailing::Cargo::EItem Item;
        float Yaw;
    };
    enum class EGlassLiftPanel : uint8 { Plinth, Roof, Cabin };
    struct FGlassLift
    {
        enum class EPhase : uint8 { Open, Closing, Travelling, Opening };
        using FDoors=TWeakObjectPtr<UStaticMeshComponent>[2];
        static constexpr double HalfLength=1.30, HalfWidth=1.56, DoorHeight=2.26;
        static constexpr double LandingDoorX=-1.365, CabinDoorX=-1.18, DoorWidth=.72;
        static constexpr double ClosedLeafY=.355, Slide=.71;
        static constexpr double BridgeLength=7.8, RoofLandingLength=3.05;
        FVector Stops[2]={FVector::ZeroVector,FVector::ZeroVector}; // Island space, in metres.
        FVector CallButtons[2]={FVector::ZeroVector,FVector::ZeroVector};
        FVector CabinButton=FVector::ZeroVector;
        TWeakObjectPtr<USceneComponent> Cabin;
        TWeakObjectPtr<UStaticMeshComponent> Floor;
        FDoors CabinDoors, LandingDoors[2];
        EPhase Phase=EPhase::Open;
        int32 Stop=0, Destination=0, PendingCall=INDEX_NONE;
        double DoorOpen=1., Speed=0.;
        bool bPassengerTrip=false;
    };
    FGlassLift GlassLift;
    struct FPath
    {
        struct FJunction { double Along, Arrival; int32 Other; };
        TArray<FVector> Points;
        TArray<double> Ends;
        TArray<FJunction> Junctions;
        double Length=0;
        double StartDistance=0.;
        double HalfWidth=1.2;
        bool bLoop=false;
        int32 Crossing=INDEX_NONE;
        void Build(const Sailing::Meridian::FRoad& Road, double Offset, bool bReverse=false);
        FVector At(double Distance, FVector& Direction) const;
        double DistanceAlong(double Phase) const;
        double CycleLength() const { return Length*(bLoop ? 1. : 2.); }
    };
    struct FWalker
    {
        int32 Path=0;
        double Phase=0, Speed=1, LaneOffset=0;
        FVector Position=FVector::ZeroVector;
        FVector Direction=FVector::ForwardVector;
        double TalkUntil=0;
        double SpeakingUntil=0.;
        bool bWaiting=false;
        Sailing::Meridian::EPerformance Job=Sailing::Meridian::EPerformance::Wait;
        Sailing::Meridian::EPerformance Action=Sailing::Meridian::EPerformance::Count;
        uint16 Repertoire[Sailing::Meridian::PerformanceCount]={};
        int32 Take=INDEX_NONE;
        double Started=0., NextPhrase=0., GreetingUntil=0.;
        int32 Appearance=0;
        double Pace=0.;
        double Offset=0., PassOffset=0., PassUntil=0.;
        double ChangeRouteAfter=0.;
        int32 Partner=INDEX_NONE, Gathering=INDEX_NONE;
        bool bFollower=false;
    };
    struct FGathering { int32 First, Count; double Timing; };
    struct FResident
    {
        USkeletalMeshComponent* Mesh=nullptr;
        UAnimSequence* Walk=nullptr;
        UAnimSequence* Idle=nullptr;
        int32 Agent=INDEX_NONE;
        int32 Role=0;
        double FootOffset=0.;
        UAnimSequence* Playing=nullptr;
        UCapsuleComponent* Body=nullptr;
        double FloorOffset=0.;
    };
    struct FCar
    {
        UStaticMeshComponent* Mesh;
        int32 Path;
        double Distance;
        double Speed;
        FVector Size;
        bool bLoose=false;
        double TypePace=1.;
        bool bPlayerEncounter=false;
        bool bYieldToPlayer=false;
        double PlayerBrake=0.;
    };
    struct FDistrictProps
    {
        FName Model;
        FIntPoint Cell;
        int32 DrawDistance;
        FBox2D Bounds{ForceInit};
        TArray<FTransform> Placements;
        TSharedPtr<FStreamableHandle> Load;
        TWeakObjectPtr<UHierarchicalInstancedStaticMeshComponent> Instances;
        double LastVisible=0;
        bool bMissing=false;
    };

    UStaticMesh* Asset(FName Name);
    UMaterialInterface* Finish(FName Name);
    UHierarchicalInstancedStaticMeshComponent* Batch(FName Name, FName Material, bool bSolid, int32 DrawDistance,
        bool bExplorerObstacle=false, FName Tag=NAME_None);
    void Model(FName Name, FVector Position, FVector Size, double Yaw=0, bool bSolid=false, int32 DrawDistance=40000);
    void Box(FName FinishName, FVector CenterM, FVector SizeM, bool bSolid=false, double Yaw=0, int32 DrawDistance=0);
    void Bar(FName FinishName, FVector StartM, FVector EndM, double Width, double Height, bool bSolid=false, FName Tag=NAME_None);
    UStaticMeshComponent* MovingMesh(FName Name, FName FinishName, bool bSolid);
    void Sign(const FString& Text, FVector Local, float Size, double Yaw=-90.);
    void MountCeilingLamp(FVector Ceiling, double RadiusCm);
    void AddRoomLight(FVector LocalM, double RadiusCm, int32 WallBeam=0);
    int32 IslandDrawLimitCm=0;
    void BuildIsland(const Sailing::Islands::FCay& Cay, int32 Index);
    void PlantIsland(const Sailing::Islands::FCay& Cay, int32 Index, TConstArrayView<FVector> Trail,
        TFunctionRef<bool(FVector2D)> ClearHouseApproach);
    void BuildGlassLift(const Sailing::Islands::FCay& Cay,double PlinthZ);
    void AdvanceGlassLift(USailingExplorer& Explorer,float Dt);
    void PositionGlassLiftDoors();
    bool InsideGlassLift(const USailingExplorer& Explorer) const;
    bool GlassLiftThresholdOccupied(const USailingExplorer& Explorer) const;
    TOptional<EGlassLiftPanel> AimedGlassLiftPanel(const USailingExplorer& Explorer) const;
    FString GlassLiftPrompt(EGlassLiftPanel Panel) const;
    void UseGlassLift(EGlassLiftPanel Panel,const USailingExplorer& Explorer,FString& Notice);
    void PopulateBeach(const TArray<FVector>& Trail,int32 Count);
    void PopulateOriginalIslands();
    void SpaceOriginalPalms();
    void BuildIslandBoatLines();
    void Terrain();
    void BuildRoads();
    void BuildLawns();
    void Waterfront();
    void AddPierLadder(FVector EdgeM,FVector2D Inland);
    USceneComponent* NearbyPierLadder(const USailingExplorer& Explorer) const;
    UPROPERTY() TArray<TObjectPtr<class UProceduralMeshComponent>> PierLadders;
    void BuildBayfront();
    void BuildBayGardens();
    void BuildBoulevardFronts(TArray<FBox2D>& Lots);
    void AddStreetLight(FVector Position,FLinearColor Color,float RadiusCm);
    void UpdateBayBoats(const ASailingYachtPawn& Yacht);
    void BuildWorksites();
    void ExtendWaterfront(int32 Stage);
    void Districts();
    void Building(const FBuilding& Building, int32 Index);
    void Room(const FBuilding& Building, EMeridianService Service, double BaseM);
    void BuildLife();
    void BuildFauna();
    void AdvanceFauna(const ASailingYachtPawn& Yacht,float Dt);
    void ConnectFootpaths(int32 Count);
    void StreamPerformances();
    void AnimateResident(FResident& Resident,FWalker& Agent,double TravelSpeed);
    void MovePedestrian(int32 Index,double Dt,const TOptional<FVector>& PlayerFeet,bool bNear);
    void StreamDistricts();
    void AdvanceLife(ASailingYachtPawn& Yacht, float Seconds);
    void AdvanceCar(ASailingYachtPawn& Yacht, float Seconds);
    static FTransform VehiclePose(UStaticMeshComponent& Mesh,FVector BaseCm,FVector SizeM,FRotator Heading);
    FString LaunchSurvey(ASailingYachtPawn& Yacht,bool bSubmersible);
    void AdvanceSurvey(ASailingYachtPawn& Yacht,float Seconds);
    void FitSurveyStations(ASailingYachtPawn& Yacht);
    bool CanSurveyHere() const;
    TOptional<bool> DeckSurveyStation(const USailingExplorer& Explorer) const;
    void AdvanceTradeBoat(const ASailingYachtPawn& Yacht,int32 Slot,double Cycle,bool bOnRoute);
    void AdvanceFleet(ASailingYachtPawn& Yacht,float Seconds);
    bool ExpeditionAtQuay() const;
    FString EmbarkExpedition(ASailingYachtPawn& Yacht);
    FString CranePrompt(const ASailingYachtPawn& Yacht) const;
    bool UseCrane(ASailingYachtPawn& Yacht,USailingWallet& Wallet,FString& Notice);
    bool NearLandedCar(const USailingExplorer& Explorer) const;
    void BuildInvestments();
    FString EnterPenthouse(ASailingYachtPawn& Yacht);
    bool NearFlightDeck(const USailingExplorer& Explorer) const;
    TOptional<int32> NearbyPoint(const USailingExplorer& Explorer) const;
    int32 NearbyResident(const USailingExplorer& Explorer) const;
    void LoadEconomy(USailingWallet& Wallet);
    bool SaveEconomy(const USailingWallet& Wallet);
    void AdvanceEconomy(ASailingYachtPawn& Yacht, float Seconds);
    void UpdateProjects();

    UPROPERTY() TMap<FName,TObjectPtr<UStaticMesh>> Meshes;
    UPROPERTY() TMap<FName,TObjectPtr<UMaterialInterface>> Finishes;
    UPROPERTY() TObjectPtr<UMaterialInterface> ClearPane;
    UPROPERTY() TMap<FName,TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> Batches;
    UPROPERTY() TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> SkylineShells;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> LightSurfaces;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> WetSurfaces;
    UPROPERTY() TObjectPtr<USailingHarbourFX> HarbourFX;
    UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> QuayLights;
    UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> RoomLights;
    UPROPERTY() TObjectPtr<UGeometryCacheComponent> LoungePerformer;
    FVector LoungeStageCm=FVector::ZeroVector;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> CrossingSignals;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Pontoons;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> PontoonRamps;
    struct FBayBerth
    {
        FVector2D Position, NearCleat, FarCleat, Seaward;
        FVector Size; // Hull length, beam and topsides height in metres, excluding the mast.
        double Yaw, Draft;
        bool bSailingYacht=false;
        double CleatHeight=0.; // Measured from the fitted mesh's bottom.
    };
    void MoorBoat(FName ModelName,const FBayBerth& Berth);
    TArray<FBayBerth> BayBerths;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> BayBoats;
    UPROPERTY() TArray<TObjectPtr<ASailingJetSki>> BayMotoryachts;
    UPROPERTY() TArray<TObjectPtr<UBoxComponent>> BayHulls;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> BayLines;
    TArray<FTransform> BayLineSegments;
    double NextBayBoatUpdate=-1.;
    UPROPERTY() TArray<TObjectPtr<UAnimSequence>> Animations;
    UPROPERTY() TArray<TObjectPtr<UAnimSequence>> Performances;
    TSharedPtr<struct FStreamableHandle> MotionLoad;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> PlayerCar;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> GarageCar;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> OffroadCar;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> SurveyCraft;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> SurveyStations[2];
    UPROPERTY() TObjectPtr<UStaticMeshComponent> FloatingCargo;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> SprintBuoy;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> SprintLight;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> RacingPennant;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> TradeBoats[4];
    UPROPERTY() TObjectPtr<ASailingJetSki> HarbourLaunch;
    UPROPERTY() TObjectPtr<ASailingJetSki> Expedition;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> SurveyCaches;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> ProjectSign;
    UPROPERTY() TObjectPtr<UTextRenderComponent> ProjectText;
    UPROPERTY() TObjectPtr<class USailingPortSave> Economy;
    TWeakObjectPtr<class ASailingCastaway> Castaway;
    double NextWreckLook=0.;
    TArray<FDoor> Doors;
    TArray<FHouseFind> HouseFinds;
    TArray<FBox> InteriorVolumes;
    TArray<FPoint> Points;
    TArray<FPath> Paths;
    TArray<FWalker> Walkers;
    TArray<FGathering> Gatherings;
    TArray<FResident> Residents;
    struct FBeagle
    {
        USkeletalMeshComponent* Mesh=nullptr;
        UCapsuleComponent* Body=nullptr;
        FVector2D Centre;
        double Phase=0.;
        double FootOffset=0.;
    };
    TArray<FBeagle> Beagles;
    UPROPERTY() TObjectPtr<UAnimSequence> BeagleWalk;
    UPROPERTY() TObjectPtr<UAnimSequence> BeagleRun;
    UPROPERTY() TObjectPtr<UAnimSequence> BeagleIdle;
    TArray<FCar> Cars;
    TArray<FDistrictProps> DistrictProps;
    TArray<FBox2D> LawnExclusions;
    TArray<TOptional<FVector>> SurveyPoints;
    bool bEconomyLoaded=false;
    bool bVoyageSlots=false;
    bool bVoyageEvent=false;
    bool bLifeBuilt=false;
    bool bDriving=false;
    bool bSubsea=false;
    FVector SurveyBase=FVector::ZeroVector, SurveyPosition=FVector::ZeroVector, SurveyVelocity=FVector::ZeroVector;
    double SurveyHeading=0;
    FVector PlayerCarSize=FVector(4.47,1.94,1.33);
    int32 DrivenModel=INDEX_NONE;
    double CarMaxSpeed=14.5*.7, CarSlope=.76;
    FVector CarPosition = FVector::ZeroVector;
    double CarYaw=0, CarSpeed=0, CityTime=0, NextLifeUpdate=0, NextLightUpdate=0, SaveElapsed=0;
    double NextStreamingUpdate=0;
    int32 RoadCheckpoint=INDEX_NONE;
    int32 BuiltProjectStage=0;
    int32 BuiltShares=0;
    bool bResortBuilt=false, bPenthouseBuilt=false, bCarRestored=false;
    bool bLiftingCar=false, bLiftToShip=false;
    double LiftSeconds=0;
    FVector LiftStart=FVector::ZeroVector, LiftEnd=FVector::ZeroVector;
    FTransform PreviousShipPose=FTransform::Identity;
    double RoadStarted=0;
    FVector2D LastWorldFocus = FVector2D::ZeroVector;
    float LastLightLevel=-1;
    float LastFilm=-1, LastRain=-1;
    TWeakObjectPtr<class ASailingWeather> Weather;
};
