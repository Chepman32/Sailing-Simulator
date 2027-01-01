#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "SailingPortState.generated.h"

UENUM()
enum class EPortTrip : uint8 { Offered, Accepted, Departed, ObjectiveMet, Returned, Claimed };

USTRUCT()
struct FMeridianLine
{
    GENERATED_BODY()

    UPROPERTY() int32 Destination=INDEX_NONE;
    UPROPERTY() double Due=0.;
    UPROPERTY() int64 Settled=0;
};

USTRUCT()
struct FSailingPortProgress
{
    GENERATED_BODY()

    UPROPERTY() int32 Active=INDEX_NONE;
    UPROPERTY() int32 Offer=0;
    UPROPERTY() EPortTrip Trip=EPortTrip::Offered;
    UPROPERTY() bool bDepartingFromMarina=false;
    UPROPERTY() double DepartedAt=0.;
    UPROPERTY() int32 Influence=0;
    UPROPERTY() int32 Visited=0;
    UPROPERTY() int32 RareFinds=0;
    UPROPERTY() int32 Recovered=0;
    UPROPERTY() int32 PhoneOrders=0;
    UPROPERTY() uint32 FieldJournal=0;
    UPROPERTY() uint32 SampleBatch=0;
    UPROPERTY() FName SavingsGoal;
    UPROPERTY() int32 PaidSurveyPairs=0;
    // Keep the serialized name for existing profiles. Driftwood shares the site ledger.
    UPROPERTY() TArray<FIntVector> CollectedArtifactSites;
    UPROPERTY() bool bSurveyPhone=false;
    UPROPERTY() int64 Savings=0; // Old balances become spendable on load.
    UPROPERTY() TArray<int64> ContactTransfers;
    UPROPERTY() bool bExtendedTank=false;
    UPROPERTY() uint8 EngineKits=0; // sport, buggy, 4x4, harbour launch
    UPROPERTY() int32 ManualRoutes=0;
    UPROPERTY() int32 LicensedRoutes=0;
    UPROPERTY() int32 Runs=0;
    UPROPERTY() int32 GallerySets=0;
    UPROPERTY() int32 ProjectStage=0;
    UPROPERTY() bool bPortDiscovered=false;
    UPROPERTY() bool bWreckDiscovered=false;
    UPROPERTY() bool bSonar=false;
    UPROPERTY() bool bCaptain=false;
    UPROPERTY() bool bWorkboat=false;
    UPROPERTY() bool bCar=false;
    UPROPERTY() bool bBuggy=false;
    UPROPERTY() bool bOffroad=false;
    UPROPERTY() bool bDrone=false;
    UPROPERTY() bool bSubmersible=false;
    UPROPERTY() bool bTraversalKit=false;
    UPROPERTY() int32 SurveyChapter=0;
    UPROPERTY() int32 SurveyStage=0; // 0 available, 1 in the field, 2 ready to report
    UPROPERTY() double Clock=0.;
    UPROPERTY() double NextEvent=1050.;
    UPROPERTY() int32 EventIndex=0;
    UPROPERTY() int32 SprintGate=0;
    UPROPERTY() bool bSprintColours=false;
    UPROPERTY() int32 Route=INDEX_NONE;
    UPROPERTY() double NextRoutePayout=0.;
    UPROPERTY() double NextInvestmentPayout=0.;
    UPROPERTY() int64 RouteCycles=0;
    UPROPERTY() double RoadBest=0.;
    UPROPERTY() TArray<FMeridianLine> AdditionalLines;
    UPROPERTY() int32 ExtraCrews=0;
    UPROPERTY() int32 LastAuctionLot=0;
    UPROPERTY() int32 AuctionCollection=0;
    UPROPERTY() int32 AuctionStamps=0;
    UPROPERTY() TArray<uint8> AuctionHistory;
    UPROPERTY() int32 CompanyShares=0;
    UPROPERTY() bool bResort=false;
    UPROPERTY() bool bPenthouse=false;
    UPROPERTY() int32 ExpeditionTier=0;
    UPROPERTY() FVector2D ShipAtM=FVector2D(349.,860.6);
    UPROPERTY() double ShipHeading=0.;
    UPROPERTY() bool bCarAboard=false;
    UPROPERTY() bool bCarLanded=false;
    UPROPERTY() FVector CarLandingCm=FVector::ZeroVector;
    UPROPERTY() double LandedYaw=0.;
    UPROPERTY() uint8 LocalAwards=0;
    bool Valid() const;
    bool LineRunning(int32 Destination) const;
    bool Accept();
    bool Deliver();
    bool CanClaim() const;
};

// Only subdivisions that introduced new vertices are needed to reproduce
// the local mesh. Repeated strokes replace the settled heights in place.
USTRUCT()
struct FSailingBeachSave
{
    GENERATED_BODY()

    UPROPERTY() uint32 Layout=0;
    UPROPERTY() int32 VertexCount=0;
    UPROPERTY() TArray<FVector> Subdivisions; // local X, Y, radius in cm
    UPROPERTY() TArray<int32> Columns;
    UPROPERTY() TArray<double> OffsetsCm;
    // Sparse water columns on the world-aligned 8 cm beach grid.
    // X/Y are cell coordinates and Z is depth in millimetres.
    UPROPERTY() TArray<FIntVector> PoolMm;
};

UCLASS()
class USailingPortSave : public USaveGame
{
    GENERATED_BODY()

public:
    bool RestoreWallet(class USailingWallet& Wallet);
    UPROPERTY() int32 Schema=1;
    UPROPERTY() int64 Revision=0;
    UPROPERTY() int64 Balance=0;
    UPROPERTY() TArray<int32> Cargo;
    UPROPERTY() FSailingPortProgress State;
    UPROPERTY() TMap<FName,FSailingBeachSave> Beaches;
};
