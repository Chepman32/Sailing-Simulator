#include "SailingShoreGuard.h"
#include "SailingIslandCoast.h"
#include "SailingArchipelago.h"
#include "SailingMegaIsland.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Materials/Material.h"

namespace Sailing
{
namespace
{
constexpr double KeelContourM = -2.0; // 0.8 m draft plus room for heel and wave troughs.
constexpr double LookAheadM = 24.0;
FVector2D Perpendicular(FVector2D V) { return {-V.Y,V.X}; }
bool CrossesRightwardRay(FVector2D Offset, FVector2D Segment)
{
    return (Offset.Y < 0) != (Offset.Y < Segment.Y) && Offset.X < Segment.X * (Offset.Y / Segment.Y);
}
FVector2D OffsetFromSegment(FVector2D Offset, FVector2D Segment, double InverseLengthSquared)
{
    const double T = FMath::Clamp(FVector2D::DotProduct(Offset,Segment)*InverseLengthSquared,0.,1.);
    return Offset-T*Segment;
}
}

FShoreMap::FShoreMap(UWorld& World)
{
    // Snapshot the actual decks, including the yard extension, before async physics begins.
    for (TActorIterator<ASailingMegaIsland> Island(&World); Island; ++Island)
    {
        TInlineComponentArray<UBoxComponent*> Boxes(*Island);
        for (const auto* Box : Boxes)
        {
            if (!Box->ComponentHasTag(TEXT("PierFender"))) continue;
            const FBox Bounds = Box->Bounds.GetBox();
            PierFenders.Emplace(FVector2D(Bounds.Min)*.01, FVector2D(Bounds.Max)*.01);
        }
    }
    if (World.GetMapName().EndsWith(TEXT("CoralPass")))
        for (const auto& Cay : Islands::Cays())
        {
            TArray<FVector2D> Rim, Shoal;
            for (int32 I=0; I<96; ++I)
            {
                const double Angle=I*UE_TWO_PI/96.;
                Rim.Add(Meridian::OriginM+Cay.Rim(Angle));
                Shoal.Add(Meridian::OriginM+Cay.Rim(Angle,10.));
            }
            AddBarrier(Barriers,Shoal);
            AddBarrier(Shorelines,Rim);
        }
    for (TActorIterator<AStaticMeshActor> It(&World); It; ++It)
    {
        UStaticMeshComponent* Mesh = It->GetStaticMeshComponent();
        if (Mesh && It->ActorHasTag(TEXT("SailingChannelBuoy")))
        {
            const FVector Extent = Mesh->Bounds.BoxExtent;
            WaterObstacles.Add({FVector2D(It->GetActorLocation())*.01,FMath::Clamp(FMath::Max(Extent.X,Extent.Y)*.01,.40,1.40)});
            continue;
        }
        const UMaterialInterface* Surface = Mesh ? Mesh->GetMaterial(0) : nullptr;
        const UMaterial* Base = Surface ? Surface->GetMaterial() : nullptr;
        if (!Base || !Mesh->IsCollisionEnabled() || Mesh->GetCollisionResponseToChannel(ECC_PhysicsBody)!=ECR_Block) continue;
        const FName Material = Base->GetFName();
        const bool bRock = It->ActorHasTag(TEXT("SailingRock"));
        const FBox Bounds = Mesh->Bounds.GetBox();
        if (Material==TEXT("M_QuayConcrete") && Bounds.Min.Z<0 && Bounds.Max.Z>0)
        {
            const FVector2D Min=FVector2D(Bounds.Min)*.01, Max=FVector2D(Bounds.Max)*.01;
            const FVector2D Quay[]={Min,{Min.X,Max.Y},Max,{Max.X,Min.Y}};
            AddBarrier(Shorelines,Quay);
        }
        if (!bRock && Material!=TEXT("M_CoastalGround") && Material!=TEXT("M_VolcanicRock") && Material!=TEXT("M_TrialSand")) continue;
        const double KeelZ = KeelContourM*100;
        const bool bAtKeel = bRock ? Bounds.Max.Z>KeelZ && Bounds.Min.Z<0 : Bounds.Min.Z<KeelZ && Bounds.Max.Z>=0;
        const bool bMeetsSurface = Bounds.Min.Z<0 && Bounds.Max.Z>0;
        if (!bAtKeel && !bMeetsSurface) continue;
        const FVector RockExtent = Bounds.GetExtent();
        if (bRock && FMath::Max(RockExtent.X,RockExtent.Y)<430.)
        {
            // A narrow rock can fit between every sampling station on the hull.
            WaterObstacles.Add({FVector2D(Bounds.GetCenter())*.01,FMath::Max(RockExtent.X,RockExtent.Y)*.01});
        }
        // A rock may begin above the keel plane. Use its lower face as the limit in that case.
        const double Z = bRock ? FMath::Max(KeelZ,FMath::Lerp(Bounds.Min.Z,Bounds.Max.Z,.15)) : KeelZ;

        // The islands are authored around their centres and the rocks around their bases.
        // A horizontal section reads the shape of the actual blocking mesh.
        const FVector2D Center(bRock ? Bounds.GetCenter() : Mesh->GetComponentLocation());
        const double Reach = 100 + FVector2D::Distance(Center,FVector2D(Bounds.GetCenter())) + FVector2D(Bounds.GetExtent()).Size();
        const int32 Directions = bRock ? 32 : 192;
        TArray<FVector2D> Rim, Waterline;
        Rim.Reserve(Directions);
        if (bMeetsSurface) Waterline.Reserve(Directions);
        const FCollisionQueryParams Query(NAME_None,true);
        for (int32 I=0; I<Directions; ++I)
        {
            const double Angle = I*(UE_DOUBLE_TWO_PI/Directions);
            const FVector2D Ray(FMath::Cos(Angle),FMath::Sin(Angle));
            FHitResult Hit;
            const FVector2D From = Center+Ray*Reach;
            if (bAtKeel && Mesh->LineTraceComponent(Hit,FVector(From,Z),FVector(Center,Z),Query))
                Rim.Add(FVector2D(Hit.ImpactPoint)*.01);
            if (bMeetsSurface && Mesh->LineTraceComponent(Hit,FVector(From,0.),FVector(Center,0.),Query))
                Waterline.Add(FVector2D(Hit.ImpactPoint)*.01);
        }
        AddBarrier(Barriers,Rim);
        AddBarrier(Shorelines,Waterline);
    }
}

void FShoreMap::AddBarrier(TArray<FBarrier>& Polygons, TConstArrayView<FVector2D> Rim, bool bMeridian)
{
    if (Rim.Num()<3) return;
    auto& Barrier=Polygons.Emplace_GetRef();
    Barrier.Edges.Reserve(Rim.Num());
    FVector2D A=Rim.Last();
    for (const FVector2D B : Rim)
    {
        const FVector2D Segment=B-A;
        const double QuayY=Meridian::OriginM.Y+Meridian::QuayV;
        const bool bBerth=bMeridian && FMath::Abs(A.Y-QuayY)<2. && FMath::Abs(B.Y-QuayY)<2.;
        if (!Segment.IsNearlyZero()) Barrier.Edges.Add({A,Segment,1./Segment.SizeSquared(),bBerth});
        Barrier.Bounds+=B;
        A=B;
    }
}

bool FShoreMap::CanPlant(FVector2D RootM) const
{
    // A radial setback is too narrow on oblique and concave stretches of beach.
    for (const FBarrier& Shore : Shorelines)
    {
        if (!Shore.Bounds.IsInside(RootM)) continue;
        bool bInside = false;
        for (const FEdge& Edge : Shore.Edges)
        {
            const FVector2D V = RootM - Edge.Start;
            if (OffsetFromSegment(V,Edge.Delta,Edge.InverseLengthSquared).SizeSquared() < BeachWidthM*BeachWidthM)
                return false;
            if (CrossesRightwardRay(V,Edge.Delta)) bInside = !bInside;
        }
        if (bInside) return true;
    }
    return false;
}

double FShoreMap::OffshoreDistanceM(FVector2D ListenerM, double LimitM) const
{
    double BestSquared = FMath::Square(LimitM);
    for (const FBarrier& Shore : Shorelines)
    {
        if (Shore.Bounds.ComputeSquaredDistanceToPoint(ListenerM) >= BestSquared) continue;
        bool bInside = false;
        for (const FEdge& Edge : Shore.Edges)
        {
            const FVector2D V = ListenerM - Edge.Start;
            if (CrossesRightwardRay(V,Edge.Delta)) bInside = !bInside;
            BestSquared = FMath::Min(BestSquared,OffsetFromSegment(V,Edge.Delta,Edge.InverseLengthSquared).SizeSquared());
        }
        if (bInside) return 0.;
    }
    return FMath::Sqrt(BestSquared);
}

bool FShoreMap::ByPier(FVector2D CenterM) const
{
    // Leave steering to the skipper within a hull radius plus two metres of manoeuvring room.
    constexpr double Reach = 6.2 + 2.;
    for (const auto& Pier : PierFenders)
        if (Pier.ComputeSquaredDistanceToPoint(CenterM) <= Reach*Reach) return true;
    return false;
}

FShoreContact FShoreMap::AtPier(FVector2D CenterM, FVector2D Bow) const
{
    // The closest pair is a pontoon end against a face or a pier corner
    // against a pontoon axis. Match the rounded Chaos floats at oblique angles.
    FShoreContact Contact;
    constexpr double HalfAxis=HullHalfLengthM-PontoonRadiusM;
    for (const auto& Pier : PierFenders)
    {
        if (Pier.ComputeSquaredDistanceToPoint(CenterM)>FMath::Square(8.2)) continue;
        for (double Side : {-1.,1.})
        {
            const FVector2D Axis=CenterM+Perpendicular(Bow)*(Side*(HullHalfBeamM-PontoonRadiusM));
            const auto Probe=[&](double Along)
            {
                const FVector2D Point=Axis+Bow*Along;
                const FVector2D Delta=Point-Pier.GetClosestPointTo(Point);
                const double Gap=Delta.Size()-PontoonRadiusM;
                if (Gap<Contact.ClearanceM) Contact={Gap,Delta.GetSafeNormal(),Point-CenterM,true};
            };
            Probe(-HalfAxis);
            Probe(HalfAxis);
            for (double X : {Pier.Min.X,Pier.Max.X})
                for (double Y : {Pier.Min.Y,Pier.Max.Y})
                    Probe(FMath::Clamp(FVector2D::DotProduct(FVector2D(X,Y)-Axis,Bow),-HalfAxis,HalfAxis));
        }
    }
    return Contact;
}

FShoreContact FShoreMap::AtHull(FVector2D CenterM, FVector2D Bow) const
{
    FShoreContact Contact;
    const FVector2D Beam = Perpendicular(Bow);
    for (const FWaterObstacle& Obstacle : WaterObstacles)
    {
        const FVector2D Relative=Obstacle.Center-CenterM;
        if (Relative.SizeSquared()>FMath::Square(LookAheadM+7.+Obstacle.Radius)) continue;
        const FVector2D Local(FVector2D::DotProduct(Relative,Bow),FVector2D::DotProduct(Relative,Beam));
        const FVector2D Near(FMath::Clamp(Local.X,-HullHalfLengthM,HullHalfLengthM),
            FMath::Clamp(Local.Y,-HullHalfBeamM,HullHalfBeamM));
        FVector2D Offset=Bow*Near.X+Beam*Near.Y;
        const FVector2D Out=Offset-Relative;
        double Clearance=Out.Size()-Obstacle.Radius;
        FVector2D Normal=Out.GetSafeNormal();
        if (Normal.IsNearlyZero())
        {
            const double End=HullHalfLengthM-FMath::Abs(Local.X), Side=HullHalfBeamM-FMath::Abs(Local.Y);
            Normal=End<Side ? -Bow*FMath::Sign(Local.X) : -Beam*FMath::Sign(Local.Y);
            Offset-=Normal*FMath::Min(End,Side);
            Clearance=-FMath::Min(End,Side)-Obstacle.Radius;
        }
        if (Clearance<Contact.ClearanceM) Contact={Clearance,Normal,Offset,false};
    }
    // Fore and aft steps, the widest part of each hull, and the bridge between them.
    constexpr double Stations[][2]={{5.65,2.1},{5.65,-2.1},{0,2.78},{0,-2.78},{-5.5,2.4},{-5.5,-2.4},{0,0}};
    for (const FBarrier& Barrier : Barriers)
    {
        if (!Barrier.Bounds.ExpandBy(LookAheadM+7.0).IsInside(CenterM)) continue;
        for (const auto& Station : Stations)
        {
            const FVector2D Offset=Bow*Station[0]+Beam*Station[1];
            const FVector2D P=CenterM+Offset;
            FVector2D Separation=FVector2D::ZeroVector, EdgeNormal=FVector2D::ZeroVector;
            double NearestSquared=TNumericLimits<double>::Max();
            bool Inside=false;
            bool bBerth=false;
            for (const FEdge& Edge : Barrier.Edges)
            {
                const FVector2D V=P-Edge.Start;
                // Crossings of the rightward ray give the sign even at a concave corner.
                if (CrossesRightwardRay(V,Edge.Delta)) Inside=!Inside;
                const FVector2D FromEdge=OffsetFromSegment(V,Edge.Delta,Edge.InverseLengthSquared);
                const double DistSquared=FromEdge.SizeSquared();
                if (DistSquared<NearestSquared)
                {
                    NearestSquared=DistSquared;
                    Separation=FromEdge;
                    EdgeNormal=-Perpendicular(Edge.Delta);
                    bBerth=Edge.bBerthWall;
                }
            }
            const double Distance=(Inside ? -1. : 1.)*FMath::Sqrt(NearestSquared);
            if (Distance<Contact.ClearanceM)
            {
                Contact={Distance,FMath::Abs(Distance)>1e-6 ? Separation/Distance : EdgeNormal.GetSafeNormal(),Offset,bBerth};
            }
        }
    }
    return Contact;
}

bool FShoreMap::CorridorClear(FVector2D StartM, FVector2D EndM, double MarginM) const
{
    const FVector2D Course = EndM - StartM;
    const double InverseLengthSquared = Course.IsNearlyZero() ? 0. : 1. / Course.SizeSquared();
    for (const FWaterObstacle& Obstacle : WaterObstacles)
        if (OffsetFromSegment(Obstacle.Center-StartM,Course,InverseLengthSquared).SizeSquared()<FMath::Square(MarginM+Obstacle.Radius))
            return false;
    return ClearOf(Barriers,StartM,EndM,MarginM);
}

bool FShoreMap::OffshoreLane(FVector2D StartM, FVector2D EndM, double MarginM) const
{
    // Quay faces and the waterline can differ from the yacht's keel contour.
    return !Shorelines.IsEmpty() && ClearOf(Shorelines,StartM,EndM,MarginM);
}

bool FShoreMap::ClearOf(TConstArrayView<FBarrier> Polygons, FVector2D StartM, FVector2D EndM, double MarginM)
{
    FBox2D Corridor(ForceInit);
    Corridor += StartM;
    Corridor += EndM;
    Corridor = Corridor.ExpandBy(MarginM);
    const double LimitSquared = FMath::Square(MarginM);
    const FVector2D Course = EndM - StartM;
    const double InverseLengthSquared = Course.IsNearlyZero() ? 0. : 1. / Course.SizeSquared();
    for (const FBarrier& Barrier : Polygons)
    {
        if (!Barrier.Bounds.Intersect(Corridor)) continue;
        bool bStartsOnLand = false;
        for (const FEdge& Edge : Barrier.Edges)
        {
            const FVector2D V = StartM - Edge.Start;
            if (CrossesRightwardRay(V,Edge.Delta)) bStartsOnLand = !bStartsOnLand;
            if (OffsetFromSegment(V, Edge.Delta, Edge.InverseLengthSquared).SizeSquared() < LimitSquared ||
                OffsetFromSegment(EndM - Edge.Start, Edge.Delta, Edge.InverseLengthSquared).SizeSquared() < LimitSquared ||
                OffsetFromSegment(-V, Course, InverseLengthSquared).SizeSquared() < LimitSquared) return false;

            const double Cross = FVector2D::CrossProduct(Course, Edge.Delta);
            if (FMath::IsNearlyZero(Cross)) continue;
            const double T = FVector2D::CrossProduct(Edge.Delta, V) / Cross;
            const double U = FVector2D::CrossProduct(Course, V) / Cross;
            if (T >= 0. && T <= 1. && U >= 0. && U <= 1.) return false;
        }
        if (bStartsOnLand) return false;
    }
    return true;
}

bool FShoreGuard::Constrain(const FShoreMap& Map, const FRigidState& Boat, const FHelm& Helm, double Dt, FLoads& Loads)
{
    const FVector2D Bow(Boat.Rotation.GetForwardVector().GetSafeNormal2D());
    if (Helm.bByPier && Helm.bEngineOn && !Helm.bHoveTo && !Helm.Mooring.Active() && FMath::Abs(Helm.Throttle)>.05)
    {
        const auto Pier=Map.AtPier(FVector2D(Boat.OriginM),Bow);
        const double Outward=FVector2D::DotProduct(Bow,Pier.Seaward)*FMath::Sign(Helm.Throttle);
        if (Pier.ClearanceM<.65 && Outward>-.35)
        {
            // Unload the fender while driving along it or away. Counter the
            // rudder's lateral grip only until the floats have separated.
            const double Speed=FVector2D::DotProduct(FVector2D(Boat.VelocityMps),Pier.Seaward);
            const double Push=FMath::SmoothStep(.05,.5,FMath::Abs(Helm.Throttle))*
                (1.-FMath::SmoothStep(.10,.65,Pier.ClearanceM))*FMath::Clamp((.45-Speed)*2.,0.,.85);
            Loads.ForceN+=FVector(Pier.Seaward,0.)*(MassKg*Push);
        }
    }
    const FShoreContact Contact=Map.AtHull(FVector2D(Boat.OriginM),Bow);
    const double D=Contact.ClearanceM;
    if (D>LookAheadM)
    {
        PassingSide=0;
        GroundedSeconds=0;
        StalledSeconds=0;
        return false;
    }
    const FVector2D Out=Contact.Seaward, Along=Perpendicular(Out);
    const FVector2D Velocity(Boat.VelocityMps);
    const double YawRate=Boat.AngularVelocityRad.Z;
    const FVector2D SpinLever=Perpendicular(Contact.HullOffsetM);
    const double OutSpeed=FVector2D::DotProduct(Velocity+SpinLever*YawRate,Out);
    const double Closing=FMath::Max(0.,-OutSpeed);
    const double Ahead=FVector2D::DotProduct(Velocity,Bow);
    // As the boat slows against the cushion a wave can briefly reverse surge.
    // Keep the commanded end leading through the low-speed part of the turn.
    const double DriveSign=Helm.bEngineOn && FMath::Abs(Helm.Throttle)>.05 && FMath::Abs(Ahead)<1.25 ?
        FMath::Sign(Helm.Throttle) : (FMath::Abs(Ahead)>.12 ? FMath::Sign(Ahead) : 1.);
    const FVector2D Travel=Bow*DriveSign;
    const double HeadingOut=FVector2D::DotProduct(Travel,Out);
    const double BrakingRoom=FMath::Min(LookAheadM,3.+Closing*1.2+Closing*Closing/4.);
    const bool SteeringOut=Helm.Rudder*DriveSign*FVector2D::CrossProduct(Travel,Out)>.12;
    const bool bAlongside=Contact.bBerthWall && FMath::Abs(HeadingOut)<.29 && Velocity.SizeSquared()<1.1 && Closing<.45;
    if (Helm.bByPier || Helm.bHoveTo || Helm.Mooring.Active() || bAlongside || SteeringOut ||
        D>BrakingRoom+(PassingSide ? 6. : 0.) || HeadingOut>.28) PassingSide=0;
    else if (!PassingSide && HeadingOut<-.12 && (FMath::Abs(Ahead)>.35 || (Helm.bEngineOn && FMath::Abs(Helm.Throttle)>.05)))
    {
        const double AlongSpeed=FVector2D::DotProduct(Travel,Along);
        PassingSide=FMath::Abs(AlongSpeed)>.15 ? FMath::Sign(AlongSpeed) : (Helm.Rudder*DriveSign<0 ? 1 : -1);
    }
    if (PassingSide)
    {
        const FVector2D Course=(Along*PassingSide+Out*.48).GetSafeNormal();
        const double Error=FMath::Atan2(FVector2D::CrossProduct(Travel,Course),FVector2D::DotProduct(Travel,Course));
        const double TargetRate=FMath::Clamp(Error*1.2,-.48,.48);
        // Apply a yaw moment about the mast. The helm and sheet settings stay with the skipper.
        constexpr double YawInertia=MassKg*(FMath::Square(2.*HullHalfLengthM)+FMath::Square(2.*HullHalfBeamM))/12.;
        Loads.TorqueNm.Z+=YawInertia*FMath::Clamp((TargetRate-YawRate)*2.6,-.85,.85);
    }

    // Limit only the component driving the nearest hull into the shoal.
    // Alongshore motion and an outward helm remain available, including in reverse.
    const double Margin=Contact.bBerthWall ? .70 : .8;
    const double MinOut=D>Margin ? -FMath::Sqrt(4.*(D-Margin)) : FMath::Min(2.2,1.8*(Margin-D));
    const double NextOut=OutSpeed+Dt*FVector2D::DotProduct(FVector2D(Loads.ForceN),Out)/MassKg;
    const double Push=FMath::Clamp((MinOut-NextOut)/Dt,0.,5.5);
    Loads.ForceN+=FVector(Out,0)*(MassKg*Push);

    // Under sustained power the rig can cancel astern thrust just outside the
    // keel contour. A velocity limit alone leaves her hanging in the surf there.
    const bool Driving = Helm.bEngineOn && FMath::Abs(Helm.Throttle)>.22 && !Helm.bHoveTo;
    const bool Stalled = Driving && !bAlongside && D<9. && Velocity.SizeSquared()<1.30*1.30 && OutSpeed<.65;
    StalledSeconds=FMath::Clamp(StalledSeconds+(Stalled ? Dt : -2.*Dt),0.,2.4);
    if (Driving && StalledSeconds>.55)
    {
        const double Lift=FMath::SmoothStep(.55,1.5,StalledSeconds);
        const double Drift=FMath::Clamp((1.65-OutSpeed)*1.65,0.,2.5);
        Loads.ForceN+=FVector(Out,0)*(MassKg*Lift*Drift);
    }

    const bool Pinned=!Helm.Mooring.Active() && (D<-.30 || (D<1.15 && !Helm.bHoveTo && HeadingOut<-.12 && Velocity.SizeSquared()<.25));
    GroundedSeconds=Pinned ? GroundedSeconds+Dt : 0.;
    if (GroundedSeconds<2.5) return false;
    GroundedSeconds=0;
    return true;
}
}
