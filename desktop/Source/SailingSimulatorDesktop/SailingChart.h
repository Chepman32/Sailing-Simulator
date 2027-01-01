#pragma once

#include "CoreMinimal.h"

class AHUD;
class ASailingYachtPawn;
class ASailingDiveBuoy;
class UCanvas;
class UFont;
class UWorld;

enum class ESailingMission : uint8 { None, Delivery, Research, Cache, Order, Service };

struct FSailingChart
{
    void Open(UWorld& World, const ASailingYachtPawn& Yacht);
    void Track(const ASailingYachtPawn& Yacht);
    void Recenter(const ASailingYachtPawn& Yacht);
    void Fit(FVector2D PlotSize, const ASailingYachtPawn& Yacht);
    void Pan(FVector2D Pixels);
    void Zoom(double Wheel, FVector2D Offset);
    bool DeployBuoy(ASailingYachtPawn& Yacht, const FString& Name);
    ASailingDiveBuoy* NearbyBuoy(const ASailingYachtPawn& Yacht) const;
    void RecoverBuoy(ASailingDiveBuoy& Buoy);
    void SetWaypoint(FVector2D PositionM, const ASailingYachtPawn& Yacht);
    void SetMission(FVector2D PositionM,const FString& LocalizedTitle,const ASailingYachtPawn& Yacht,
                    ESailingMission Kind=ESailingMission::None,int32 Index=INDEX_NONE,TOptional<double> ElevationM={});
    ESailingMission MissionKind() const { return Mission; }
    int32 MissionIndex() const { return TargetIndex; }
    void ClearMission() { if (Mission!=ESailingMission::None) ClearWaypoint(); }
    void ClearWaypoint();
    FVector WaypointOffsetM(const ASailingYachtPawn& Yacht) const;
    FString WaypointDistance(const ASailingYachtPawn& Yacht) const;
    void RefreshArrival(const ASailingYachtPawn& Yacht) { if (Waypoint) RefreshArrivalAt(*Waypoint,Yacht); }
    const TOptional<FVector>& Arrival() const { return Landing; }
    void BreakTrack() { bBreakNext = true; }
    bool HasWaypoint() const { return Waypoint.IsSet(); }
    const TOptional<FVector2D>& WaypointPosition() const { return Waypoint; }
    const FString& WaypointLabel() const { return WaypointName; }
    FString WaypointCaption() const;
    FString ArrivalReadout() const;
    FString WaypointReadout(const ASailingYachtPawn& Yacht) const;
    FVector2D WorldAt(FVector2D Cursor, const FBox2D& Area) const;
    static FBox2D Plot(FVector2D Size);
    void Draw(AHUD& HUD, UCanvas& Canvas, UFont& Font, FVector2D Size, const ASailingYachtPawn& Yacht) const;
    void DrawPhoneMap(UCanvas& Canvas,FVector2D TopLeft,double Size,FVector2D Position,double Zoom,FVector2D Heading) const;
    static void DrawMeridianInset(UCanvas& Canvas,FVector2D TopLeft,double Size,FVector2D WorldM,
        FVector2D Heading);
    int32 IslandCount() const { return Land.Num(); }
    FVector2D Center = FVector2D::ZeroVector;
    double MetersPerPixel = 1.65;
    bool bFollowing = true;

private:
    friend class USailingVoyageState;
    void DrawLand(UCanvas& Canvas,TFunctionRef<FVector2D(FVector2D)> XY,FLinearColor LandInk,FLinearColor ShoalInk) const;
    struct FIsland { FString Name; FVector2D Center; TArray<FVector2D> Coast, Shoal; TArray<FIntVector> Faces; };
    struct FMark { FString Name; FVector2D Position; };
    bool bSurveyed = false;
    bool bWreckMarked = false;
    bool bArrivalOnFoot = false;
    void RefreshDiscoveries(const ASailingYachtPawn& Yacht);
    void RefreshMission(const ASailingYachtPawn& Yacht);
    void RefreshArrivalAt(FVector2D Pin, const ASailingYachtPawn& Yacht);
    TOptional<FVector2D> Waypoint, LastDelivery;
    int32 LastResearch=INDEX_NONE;
    TOptional<FVector> Landing;
    bool bBreakNext = false;
    FString WaypointName;
    ESailingMission Mission=ESailingMission::None;
    int32 TargetIndex=INDEX_NONE;
    TOptional<double> TargetElevationM;
    double NextTargetRefresh=0.;
    TArray<FIsland> Land;
    TArray<FMark> Marks;
    TArray<TWeakObjectPtr<ASailingDiveBuoy>> Buoys;
    struct FFix { FVector2D Point; bool bStart; };
    TArray<FFix> Trail;
};
