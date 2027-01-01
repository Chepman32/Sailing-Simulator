#include "SailingChart.h"
#include "SailingDiveBuoy.h"
#include "SailingCanvasText.h"
#include "SailingJetSki.h"
#include "SailingIslandCoast.h"
#include "SailingMegaIsland.h"
#include "SailingMissionGuide.h"
#include "SailingPortState.h"

#include "Engine/Canvas.h"
#include "CanvasItem.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/HUD.h"
#include "Materials/MaterialInterface.h"
#include "Rendering/SlateRenderer.h"
#include "SailingExplorer.h"
#include "SailingTrial.h"

namespace
{
FVector2D OnPaper(FVector2D World)
{
    return {World.Y, -World.X};
}
FVector2D FromPaper(FVector2D Paper)
{
    return {-Paper.Y, Paper.X};
}

bool ClipChartLine(FVector2D& A, FVector2D& B, double Limit)
{
    const FVector2D Travel=B-A;
    double Enter=0., Exit=1.;
    for (int32 Axis=0; Axis<2; ++Axis)
    {
        if (FMath::IsNearlyZero(Travel[Axis]))
        {
            if (FMath::Abs(A[Axis])>Limit) return false;
            continue;
        }
        double Near=(-Limit-A[Axis])/Travel[Axis], Far=(Limit-A[Axis])/Travel[Axis];
        if (Near>Far) Swap(Near,Far);
        Enter=FMath::Max(Enter,Near);
        Exit=FMath::Min(Exit,Far);
        if (Enter>Exit) return false;
    }
    B=A+Travel*Exit;
    A+=Travel*Enter;
    return true;
}


FString LocalizedMark(const FString& Name)
{
    namespace Loc=Sailing::Localization;
    const FStringView Suffix=TEXT(" · Pier");
    if (FStringView(Name).EndsWith(Suffix))
        return Loc::Format(TEXT("{0} · Pier"),{Loc::String(Name.LeftChop(Suffix.Len()))});
    return Loc::String(Name);
}
} // namespace

FString FSailingChart::WaypointCaption() const
{
    return LocalizedMark(WaypointName);
}

void FSailingChart::Open(UWorld& World, const ASailingYachtPawn& Yacht)
{
    RefreshDiscoveries(Yacht);
    RefreshArrival(Yacht);
    if (!bSurveyed || bFollowing) Recenter(Yacht);
    if (bSurveyed) return;
    bSurveyed = true;
    if (Yacht.HasCoralCoast())
    {
        using namespace Sailing::Meridian;
        for (const auto& Cay : Sailing::Islands::Cays())
        {
            auto& Island=Land.AddDefaulted_GetRef();
            Island.Name=Cay.Name;
            Island.Center=OriginM+Cay.Centre;
            for (int32 I=0; I<96; ++I)
            {
                const double Angle=I*UE_TWO_PI/96.;
                Island.Coast.Add(OriginM+Cay.Rim(Angle));
                Island.Shoal.Add(OriginM+Cay.Rim(Angle,10.));
            }
            if (Cay.HasPier()) Marks.Add({FString(Cay.Name)+TEXT(" · Pier"),OriginM+Cay.Pier()});
            if (Cay.Service==EMeridianService::Market)
                Marks.Add({TEXT("Harbour shop"),OriginM+FVector2D(Cay.Counter())});
        }
    }
    // Sample the placed collision triangles at mean sea level. Editor labels
    // are stripped in Shipping; mesh identity and transforms survive cooking.
    for (TActorIterator<AStaticMeshActor> It(&World); It; ++It)
    {
        UStaticMeshComponent* Mesh = It->GetStaticMeshComponent();
        if (!Mesh || !Mesh->GetStaticMesh()) continue;
        FString Name = Mesh->GetStaticMesh()->GetName();
        Name.RemoveFromStart(TEXT("SM_"));
        const FVector2D Origin = FVector2D(Mesh->GetComponentLocation()) * .01;
        const bool bLight = Name == TEXT("LightStation") || Name == TEXT("Lighthouse");
        if (bLight || It->ActorHasTag(TEXT("SailingMerchant")))
        {
            const TCHAR* Label = bLight ? TEXT("Coral Pass Light")
                : Name == TEXT("ProductTanker") ? TEXT("Product tanker")
                : Name == TEXT("GasCarrier") ? TEXT("LNG carrier")
                : Name == TEXT("ContainerShip") ? TEXT("Container ship") : TEXT("Anchorage");
            Marks.Add({Label, Origin});
            continue;
        }
        // Sea Trial uses sand spheres for the shore and separate meshes for greenery and seabed.
        const bool bTrialCay = !Yacht.HasCoralCoast() && Name == TEXT("Sphere") && Mesh->GetMaterial(0) &&
            Mesh->GetMaterial(0)->GetFName() == TEXT("M_TrialSand");
        if (!bTrialCay && !Name.EndsWith(TEXT("Cay")) && Name != TEXT("CloudHead") && Name != TEXT("Volcano")) continue;
        FIsland Island{bTrialCay ? FString() : Name.Replace(TEXT("Cay"), TEXT(" Cay")).Replace(TEXT("CloudHead"), TEXT("Cloud Head")),
            Origin, {}, {}, {}};
        constexpr int32 Bearings = 64;
        const double RangeM = Mesh->Bounds.SphereRadius * .012;
        const double TraceTop = Mesh->Bounds.Origin.Z + Mesh->Bounds.BoxExtent.Z + 100;
        const FCollisionQueryParams Query(SCENE_QUERY_STAT(SailingChartCoast), true);
        for (int32 I = 0; I < Bearings; ++I)
        {
            const double Theta = UE_DOUBLE_TWO_PI * I / Bearings;
            const FVector2D Bearing(FMath::Cos(Theta), FMath::Sin(Theta));
            const auto AtDepth = [&](double FloorCm)
            {
                double Inner = 0, Outer = RangeM;
                for (int32 Step = 0; Step < 10; ++Step)
                {
                    const double Radius = (Inner + Outer) * .5;
                    const FVector2D XY = (Origin + Bearing * Radius) * 100.;
                    FHitResult Hit;
                    if (Mesh->LineTraceComponent(Hit, FVector(XY, TraceTop), FVector(XY, FloorCm), Query))
                        Inner = Radius;
                    else Outer = Radius;
                }
                return Origin + Bearing * Inner;
            };
            Island.Coast.Add(AtDepth(0.));
            Island.Shoal.Add(AtDepth(-200.));
        }
        Land.Add(MoveTemp(Island));
    }
    if (!Yacht.HasCoralCoast())
    {
        // The authored Cay 1–3 run south to north. Keep their labels independent of actor iteration order.
        Land.Sort([](const FIsland& A, const FIsland& B) { return A.Center.X < B.Center.X; });
        int32 Number = 0;
        for (FIsland& Island : Land)
            if (Island.Name.IsEmpty()) Island.Name = FString::Printf(TEXT("Cay %d"), ++Number);
    }
}

FBox2D FSailingChart::Plot(FVector2D Size)
{
    return FBox2D({32., 106.}, {Size.X - 369., Size.Y - 54.});
}

FVector2D FSailingChart::WorldAt(FVector2D Cursor, const FBox2D& Area) const
{
    return Center + FromPaper(Cursor - Area.GetCenter()) * MetersPerPixel;
}

void FSailingChart::RefreshDiscoveries(const ASailingYachtPawn& Yacht)
{
    // Set the initial course once. Keep a manual pin and respect Delete.
    const auto* City=Yacht.Meridian();
    RefreshMission(Yacht);
    const auto Target=City ? City->ContractLocation() : TOptional<FVector2D>{};
    if (LastDelivery!=Target)
    {
        LastDelivery=Target;
        if (Target && !Waypoint)
            SetMission(*Target,TEXT("Delivery"),Yacht,ESailingMission::Delivery,City->PhoneAccount().Active);
    }
    // Fieldwork can start at the tower as well as in the handset. Only
    // introduce it once, and leave an existing course alone.
    const int32 Chapter=City && City->PhoneAccount().SurveyStage==1 ? City->PhoneAccount().SurveyChapter : INDEX_NONE;
    if (Chapter!=LastResearch)
    {
        LastResearch=Chapter;
        if (Chapter!=INDEX_NONE && !Waypoint)
            if (const auto Site=Sailing::Missions::Target(Yacht,ESailingMission::Research,Chapter))
                SetMission(Site->PositionM,Site->Title,Yacht,ESailingMission::Research,Chapter,Site->ElevationM);
    }
    if (!bWreckMarked && Yacht.Meridian())
        if (const auto Place = Yacht.Meridian()->ChartedWreckM())
        {
            Marks.Add({TEXT("Pirate ship"), *Place});
            bWreckMarked = true;
        }
}

void FSailingChart::RefreshMission(const ASailingYachtPawn& Yacht)
{
    if (Mission==ESailingMission::None) return;
    if (Mission==ESailingMission::Service)
    {
        if (WaypointOffsetM(Yacht).Size2D()<8.) ClearMission();
        return;
    }
    const auto* City=Yacht.Meridian();
    if (!City || (Mission==ESailingMission::Cache && !City->SurveyLocation(TargetIndex)) ||
        (Mission==ESailingMission::Research && (City->PhoneAccount().SurveyChapter!=TargetIndex || City->PhoneAccount().SurveyStage!=1)) ||
        (Mission==ESailingMission::Delivery && City->PhoneAccount().Active!=TargetIndex))
    {
        ClearMission();
        return;
    }
    // Order targets can require a local world query. Avoid regenerating the
    // landing preview until the destination actually changes.
    const double Now=Yacht.GetWorld()->GetTimeSeconds();
    if (Now<NextTargetRefresh) return;
    NextTargetRefresh=Now+(Mission==ESailingMission::Order ? 2. : 1.);
    const auto Target=Sailing::Missions::Target(Yacht,Mission,TargetIndex);
    if (!Target) { ClearMission(); return; }
    if (!Waypoint || !Waypoint->Equals(Target->PositionM,.01))
    {
        Waypoint=Target->PositionM;
        RefreshArrival(Yacht);
    }
    if (WaypointName!=Target->Title) WaypointName=Target->Title;
    TargetElevationM=Target->ElevationM;
}

void FSailingChart::Track(const ASailingYachtPawn& Yacht)
{
    RefreshDiscoveries(Yacht);
    const FVector2D Point = FVector2D(Yacht.GetActorLocation()) * .01;
    if (!bBreakNext && !Trail.IsEmpty() && FVector2D::DistSquared(Point, Trail.Last().Point) < 64) return;
    if (Trail.Num() == 512) Trail.RemoveAt(0, 1, EAllowShrinking::No);
    Trail.Add({Point,bBreakNext});
    bBreakNext = false;
}

void FSailingChart::Recenter(const ASailingYachtPawn& Yacht)
{
    Center = FVector2D(Yacht.WorldFocus()) * .01;
    bFollowing = true;
}

void FSailingChart::Fit(FVector2D PlotSize, const ASailingYachtPawn& Yacht)
{
    FBox2D Bounds(ForceInit);
    Bounds += FVector2D(Yacht.WorldFocus()) * .01;
    for (const FIsland& Island : Land)
        for (const FVector2D Point : Island.Shoal) Bounds += Point;
    for (const FMark& Mark : Marks) Bounds += Mark.Position;
    if (Bounds.GetSize().IsNearlyZero()) return;
    const FVector2D Span = Bounds.GetSize();
    Center = Bounds.GetCenter();
    MetersPerPixel = FMath::Clamp(FMath::Max(Span.Y / (PlotSize.X * .84), Span.X / (PlotSize.Y * .84)), .1, 25.);
    bFollowing = false;
}

void FSailingChart::Pan(FVector2D Pixels)
{
    if (Pixels.IsNearlyZero()) return;
    Center -= FromPaper(Pixels) * MetersPerPixel;
    bFollowing = false;
}

void FSailingChart::Zoom(double Wheel, FVector2D Offset)
{
    const double Before = MetersPerPixel;
    MetersPerPixel = FMath::Clamp(Before * FMath::Pow(.80, Wheel), .1, 25.);
    if (!Offset.IsNearlyZero() && Before != MetersPerPixel)
    {
        Center += FromPaper(Offset) * (Before - MetersPerPixel);
        bFollowing = false;
    }
}

bool FSailingChart::DeployBuoy(ASailingYachtPawn& Yacht, const FString& Name)
{
    const FVector Focus = Yacht.WorldFocus();
    const FVector Position = Focus + (Yacht.Explorer().Away() ? FVector::ZeroVector : Yacht.GetActorRightVector() * 340.);
    FActorSpawnParameters Spawn;
    Spawn.Owner = &Yacht;
    auto* Buoy = Yacht.GetWorld()->SpawnActor<ASailingDiveBuoy>(Position, FRotator::ZeroRotator, Spawn);
    if (!Buoy) return false;
    Buoy->SiteName = Name;
    Buoy->Tick(0.f);
    Buoys.Add(Buoy);
    return true;
}
ASailingDiveBuoy* FSailingChart::NearbyBuoy(const ASailingYachtPawn& Yacht) const
{
    ASailingDiveBuoy* Nearest = nullptr;
    double Best = FMath::Square(650.);
    for (const auto& Mark : Buoys)
        if (auto* Buoy = Mark.Get())
        {
            const double D = FVector::DistSquared2D(Yacht.WorldFocus(), Buoy->GetActorLocation());
            if (D < Best) { Best = D; Nearest = Buoy; }
        }
    return Nearest;
}
void FSailingChart::RecoverBuoy(ASailingDiveBuoy& Buoy)
{
    Buoys.Remove(&Buoy);
    Buoy.Destroy();
}

void FSailingChart::SetWaypoint(FVector2D PositionM, const ASailingYachtPawn& Yacht)
{
    double Best = FMath::Square(14. * MetersPerPixel);
    ClearWaypoint();
    Waypoint = PositionM;
    WaypointName = TEXT("Custom waypoint");
    const auto Consider = [&](FVector2D Place, const FString& Label, int32 SurveyIndex=INDEX_NONE) {
        const double Distance = FVector2D::DistSquared(PositionM, Place);
        if (Distance >= Best) return;
        Best = Distance;
        Waypoint = Place;
        WaypointName = Label;
        TargetIndex=SurveyIndex;
    };
    for (const FMark& Mark : Marks) Consider(Mark.Position, Mark.Name);
    for (const FIsland& Island : Land) Consider(Island.Center, Island.Name);
    for (const auto& Mark : Buoys)
        if (const auto* Buoy = Mark.Get()) Consider(FVector2D(Buoy->GetActorLocation()) * .01, Buoy->SiteName);
    for (const ASailingJetSki* Ski : Yacht.JetSkis())
        if (IsValid(Ski)) Consider(FVector2D(Ski->GetActorLocation()) * .01, Ski->VesselName());
    if (const auto* Island=Yacht.Meridian(); Island && Island->HasSonar())
        for (int32 I=0; I<UE_ARRAY_COUNT(Sailing::Meridian::Outposts); ++I)
            if (const auto Site=Island->SurveyLocation(I))
                Consider(FVector2D(*Site)*.01,TEXT("Sonar contact"),I);
    // Keep the delivery selectable even where island and pier icons overlap.
    if (const auto* City=Yacht.Meridian())
        if (const auto Target=City->ContractLocation(); Target &&
            FVector2D::DistSquared(PositionM,*Target)<FMath::Square(14.*MetersPerPixel))
        {
            SetMission(*Target,TEXT("Delivery"),Yacht,ESailingMission::Delivery,City->PhoneAccount().Active);
            return;
        }
    if (TargetIndex!=INDEX_NONE)
    {
        const auto Site=Yacht.Meridian()->SurveyLocation(TargetIndex);
        if (Site)
        {
            SetMission(*Waypoint,TEXT("Sonar contact"),Yacht,ESailingMission::Cache,TargetIndex,Site->Z*.01);
            return;
        }
    }
    RefreshArrival(Yacht);
}

void FSailingChart::SetMission(FVector2D PositionM,const FString& LocalizedTitle,const ASailingYachtPawn& Yacht,
                               ESailingMission Kind,int32 Index,TOptional<double> ElevationM)
{
    // Explicit destinations (including shop links) bypass the chart's click
    // radius. A nearby buoy or delivery must never steal the route.
    Mission=Kind;
    TargetIndex=Index;
    TargetElevationM=ElevationM;
    Waypoint=PositionM;
    WaypointName=LocalizedTitle;
    NextTargetRefresh=Yacht.GetWorld()->GetTimeSeconds()+(Kind==ESailingMission::Order ? 2. : 1.);
    if (Kind==ESailingMission::Delivery && Yacht.Meridian()) LastDelivery=Yacht.Meridian()->ContractLocation();
    if (Kind==ESailingMission::Research) LastResearch=Index;
    RefreshArrival(Yacht);
}

void FSailingChart::ClearWaypoint()
{
    Waypoint.Reset();
    Landing.Reset();
    WaypointName.Reset();
    Mission=ESailingMission::None;
    TargetIndex=INDEX_NONE;
    TargetElevationM.Reset();
}

void FSailingChart::RefreshArrivalAt(FVector2D Pin,const ASailingYachtPawn& Yacht)
{
    Landing = Yacht.FindTravelSpot(Pin,&bArrivalOnFoot);
}

FString FSailingChart::ArrivalReadout() const
{
    namespace Loc=Sailing::Localization;
    if (!Landing || !Waypoint) return Loc::String(TEXT("No safe arrival nearby"));
    const int32 Offset=FMath::RoundToInt(FVector2D::Distance(*Waypoint,FVector2D(*Landing)*.01));
    const auto Surface=Loc::String(bArrivalOnFoot ? TEXT("On foot") : TEXT("On water"));
    return Offset>0 ? Loc::Format(TEXT("{0} · {1} m from pin"),{Surface,Offset}) :
        Loc::Format(TEXT("{0} · Green ring marks arrival"),{Surface});
}

FVector FSailingChart::WaypointOffsetM(const ASailingYachtPawn& Yacht) const
{
    if (!Waypoint) return FVector::ZeroVector;
    const FVector Here=Yacht.WorldFocus()*.01;
    return FVector(*Waypoint,TargetElevationM.Get(Here.Z))-Here;
}

FString FSailingChart::WaypointDistance(const ASailingYachtPawn& Yacht) const
{
    const double Distance=WaypointOffsetM(Yacht).Size();
    return Sailing::Localization::Format(TEXT("{0} m"),{FMath::RoundToInt(Distance)});
}

FString FSailingChart::WaypointReadout(const ASailingYachtPawn& Yacht) const
{
    if (!Waypoint.IsSet()) return {};
    const FVector Offset=WaypointOffsetM(Yacht);
    const int32 Bearing = FMath::RoundToInt(FMath::RadiansToDegrees(FMath::Atan2(Offset.Y, Offset.X)) + 360.) % 360;
    if (Mission==ESailingMission::None && Offset.Size()<8.) return Sailing::Localization::String(TEXT("At waypoint"));
    const auto Range=WaypointDistance(Yacht);
    return Offset.Size2D()<.5 ? Range : FString::Printf(TEXT("%s   /   %03d°"),*Range,Bearing);
}

void FSailingChart::DrawMeridianInset(UCanvas& Canvas,FVector2D TopLeft,double Size,FVector2D WorldM,
    FVector2D Heading)
{
    using namespace Sailing::Meridian;
    const double Half=Size*.5, MetresPerPixel=192.5/Size;
    const FVector2D Center=TopLeft+FVector2D(Half,Half);
    const FVector2D Position=WorldM-OriginM;
    FCanvasTileItem Background(TopLeft,FVector2D(Size),FLinearColor(.019f,.044f,.062f,.85f));
    Background.BlendMode=SE_BLEND_Translucent;
    Canvas.DrawItem(Background);
    const auto Line=[&](FVector2D From,FVector2D To,FLinearColor Ink,float Width)
    {
        FVector2D A=OnPaper(From-Position)/MetresPerPixel;
        FVector2D B=OnPaper(To-Position)/MetresPerPixel;
        if (ClipChartLine(A,B,Half-5.)) Canvas.K2_DrawLine(Center+A,Center+B,Width,Ink);
    };
    for (const auto& Cay : Sailing::Islands::Cays())
    {
        if (FVector2D::Distance(Position,Cay.Centre)>Cay.Radii.GetMax()*1.4+150.) continue;
        FVector2D Previous=Cay.Rim(0.);
        for (int32 I=1; I<=64; ++I)
        {
            const FVector2D Next=Cay.Rim(I*UE_TWO_PI/64.);
            Line(Previous,Next,FLinearColor(.27f,.69f,.68f),1.3f);
            Previous=Next;
        }
        if (Cay.HasPier()) Line(Cay.Pier(),Cay.Rim(-UE_HALF_PI),FLinearColor(.95f,.69f,.33f),2.f);
    }
    const FVector2D Forward=OnPaper(Heading.GetSafeNormal());
    const FVector2D Side(-Forward.Y,Forward.X);
    const FVector2D Tip=Center+Forward*10.;
    const FVector2D Left=Center-Forward*6.+Side*5., Right=Center-Forward*6.-Side*5.;
    FCanvasUVTri Arrow{};
    Arrow.V0_Pos=Tip; Arrow.V1_Pos=Left; Arrow.V2_Pos=Right;
    Arrow.V0_Color=Arrow.V1_Color=Arrow.V2_Color=FLinearColor(.25f,.97f,.78f);
    Canvas.K2_DrawTriangle(nullptr,{Arrow});
    Sailing::DrawCanvasText(Canvas,TEXT("N"),TopLeft+FVector2D(7.,4.),
        Sailing::Localization::Font(TEXT("Bold"),10),FLinearColor::White);
}

void FSailingChart::DrawLand(UCanvas& Canvas,TFunctionRef<FVector2D(FVector2D)> XY,
    FLinearColor LandInk,FLinearColor ShoalInk) const
{
    TArray<FCanvasUVTri> Faces;
    const auto Fill = [&](const FIsland& Island, const TArray<FVector2D>& Coast, FLinearColor Color)
    {
        if (!Island.Faces.IsEmpty())
        {
            for (const FIntVector& Face : Island.Faces)
            {
                FCanvasUVTri Tri{};
                Tri.V0_Pos=XY(Coast[Face.X]); Tri.V1_Pos=XY(Coast[Face.Y]); Tri.V2_Pos=XY(Coast[Face.Z]);
                Tri.V0_Color=Tri.V1_Color=Tri.V2_Color=Color;
                Faces.Add(Tri);
            }
            return;
        }
        const FVector2D Origin = XY(Island.Center);
        for (int32 I = 0; I < Coast.Num(); ++I)
        {
            FCanvasUVTri Face{};
            Face.V0_Pos = Origin;
            Face.V1_Pos = XY(Coast[I]);
            Face.V2_Pos = XY(Coast[(I + 1) % Coast.Num()]);
            Face.V0_Color = Face.V1_Color = Face.V2_Color = Color;
            Faces.Add(Face);
        }
    };
    for (const FIsland& Island : Land) Fill(Island, Island.Shoal, ShoalInk);
    for (const FIsland& Island : Land) Fill(Island, Island.Coast, LandInk);
    Canvas.K2_DrawTriangle(nullptr, MoveTemp(Faces));
}

void FSailingChart::DrawPhoneMap(UCanvas& Canvas,FVector2D TopLeft,double Size,FVector2D Position,double Zoom,FVector2D Heading) const
{
    // Keep the full chart's zoom, pan and follow mode intact.
    FBox2D Bounds(ForceInit);
    Bounds+=Position;
    if (Waypoint) Bounds+=*Waypoint;
    for (const auto& Island : Land)
        for (const auto& Point : Island.Shoal) Bounds+=Point;
    const double T=FMath::SmoothStep(0.,1.,Zoom);
    const double Full=(Size-38.)/FMath::Max(1.,Bounds.GetSize().GetMax());
    const double Scale=Full*FMath::Pow(Size/192.5/Full,T);
    const FVector2D Middle=TopLeft+FVector2D(Size*.5);
    // Interpolate the player's position in screen space, so it remains visible throughout.
    const FVector2D Marker=Middle+OnPaper(Position-Bounds.GetCenter())*(Full*(1.-T));
    const auto XY=[&](FVector2D Point){return Marker+OnPaper(Point-Position)*Scale;};
    FCanvasTileItem Background(TopLeft,FVector2D(Size),FLinearColor(.095,.405,.65));
    Canvas.DrawItem(Background);
    DrawLand(Canvas,XY,FLinearColor(.32,.73,.4),FLinearColor(.93,.91,.65));
    const auto Line=[&](FVector2D A,FVector2D B,FLinearColor Ink)
    {
        A-=Middle; B-=Middle;
        if (ClipChartLine(A,B,Size*.5-1.)) Canvas.K2_DrawLine(Middle+A,Middle+B,2,Ink);
    };
    if (T>.5)
        for (const auto& Cay : Sailing::Islands::Cays())
            if (Cay.HasPier()) Line(XY(Cay.Pier()+Sailing::Meridian::OriginM),
                XY(Cay.Rim(-UE_HALF_PI)+Sailing::Meridian::OriginM),FLinearColor(.98,.64,.21));
    if (Waypoint)
    {
        Line(Marker,XY(*Waypoint),FLinearColor::White);
        Canvas.K2_DrawPolygon(nullptr,XY(*Waypoint),FVector2D(7),24,FLinearColor(1,.15,.07));
    }
    Line(Marker,Marker+OnPaper(Heading.GetSafeNormal())*16.,FLinearColor::White);
    Canvas.K2_DrawPolygon(nullptr,Marker,FVector2D(8),24,FLinearColor::White);
    Canvas.K2_DrawPolygon(nullptr,Marker,FVector2D(6),24,FLinearColor(.03,.1,.95));
}

void FSailingChart::Draw(AHUD& HUD, UCanvas& Canvas, UFont& Font, FVector2D Size, const ASailingYachtPawn& Yacht) const
{
    const FBox2D Area = Plot(Size);
    const FVector2D Middle = Area.GetCenter();
    const auto XY = [&](FVector2D Point) { return Middle + OnPaper(Point - Center) / MetersPerPixel; };
    const auto Line = [&](FVector2D A, FVector2D B, FLinearColor Ink, float Thick = 1) {
        HUD.DrawLine(A.X, A.Y, B.X, B.Y, Ink, Thick);
    };
    const auto Text = [&](const FString& Value, FVector2D At, FLinearColor Ink, float TextSize = 13, bool bBold = false) {
        Sailing::DrawCanvasText(Canvas, Value, At, Sailing::Localization::Font(bBold ? TEXT("Bold") : TEXT("Regular"), TextSize), Ink);
    };
    const auto Diamond = [&](FVector2D P, double Radius, FLinearColor Ink, float Thick) {
        const FVector2D Top(P.X, P.Y - Radius), Right(P.X + Radius, P.Y), Bottom(P.X, P.Y + Radius), Left(P.X - Radius, P.Y);
        Line(Top, Right, Ink, Thick);
        Line(Right, Bottom, Ink, Thick);
        Line(Bottom, Left, Ink, Thick);
        Line(Left, Top, Ink, Thick);
    };
    const FLinearColor Ink(.79, .92, .90), Grid(.055, .19, .22), TrackInk(.27, .64, .69);
    const FLinearColor Surf(.18, .47, .44), LandInk(.49, .58, .40), Landmark(.97, .65, .31), SkiInk(.31, .94, .87);
    const FLinearColor RouteInk(1., .64, .29);
    const FLinearColor LabelBase(.023, .085, .107, .92);
    HUD.DrawRect(FLinearColor(.020, .112, .151), 0, 0, Size.X, Size.Y);
    double GridM = 5000.;
    for (double Step : {10., 25., 50., 100., 250., 500., 1000., 2000., 5000.})
        if (Step / MetersPerPixel >= 80.) { GridM = Step; break; }
    const double Spacing = GridM / MetersPerPixel;
    const FVector2D Zero = XY(FVector2D::ZeroVector);
    for (double X = Zero.X + FMath::CeilToDouble((Area.Min.X - Zero.X) / Spacing) * Spacing; X < Area.Max.X; X += Spacing)
        Line({X, Area.Min.Y}, {X, Area.Max.Y}, Grid);
    for (double Y = Zero.Y + FMath::CeilToDouble((Area.Min.Y - Zero.Y) / Spacing) * Spacing; Y < Area.Max.Y; Y += Spacing)
        Line({Area.Min.X, Y}, {Area.Max.X, Y}, Grid);
    DrawLand(Canvas,XY,LandInk,FLinearColor(.078, .284, .31));
    for (const FIsland& Island : Land)
    {
        for (int32 I = 0; I < Island.Coast.Num(); ++I)
        {
            const int32 Next = (I + 1) % Island.Coast.Num();
            Line(XY(Island.Shoal[I]), XY(Island.Shoal[Next]), Surf);
            Line(XY(Island.Coast[I]), XY(Island.Coast[Next]), FLinearColor(.80, .79, .60), 1.4f);
        }
    }
    if (Yacht.HasCoralCoast())
    {
        using namespace Sailing::Meridian;
        for (const auto& Cay : Sailing::Islands::Cays())
            if (Cay.HasPier() && MetersPerPixel<2.8)
                Line(XY(OriginM+Cay.Pier()),XY(OriginM+Cay.Rim(-UE_HALF_PI)),Landmark,2.f);
    }
    for (int32 I = 1; I < Trail.Num(); ++I)
        if (!Trail[I].bStart) Line(XY(Trail[I-1].Point), XY(Trail[I].Point), TrackInk, 1.7f);
    if (!bFollowing)
    {
        const FLinearColor Reticle(.29, .51, .54);
        Line(Middle - FVector2D(7, 0), Middle + FVector2D(7, 0), Reticle);
        Line(Middle - FVector2D(0, 7), Middle + FVector2D(0, 7), Reticle);
    }
    for (const FMark& Mark : Marks)
    {
        const FVector2D Pos = XY(Mark.Position);
        if (!Area.IsInside(Pos)) continue;
        HUD.DrawRect(Landmark, Pos.X - 3, Pos.Y - 3, 6, 6);
    }
    for (const auto& Mark : Buoys)
        if (const auto* Buoy = Mark.Get())
        {
            const FVector2D Pos = XY(FVector2D(Buoy->GetActorLocation()) * .01);
            if (Area.IsInside(Pos)) Diamond(Pos, 6., RouteInk, 2.f);
        }
    for (const ASailingJetSki* Ski : Yacht.JetSkis())
    {
        if (!IsValid(Ski)) continue;
        const FVector2D Pos = XY(FVector2D(Ski->GetActorLocation()) * .01);
        if (!Area.IsInside(Pos)) continue;
        Diamond(Pos, 4., SkiInk, 1.5f);
    }
    const FVector2D Focus = XY(FVector2D(Yacht.WorldFocus()) * .01);
    const auto* City=Yacht.Meridian();
    const auto Delivery=City ? City->ContractLocation() : TOptional<FVector2D>{};
    const auto Cargo=City ? City->EventLocation() : TOptional<FVector2D>{};
    const auto Race=City ? City->RaceLocation() : TOptional<FVector2D>{};
    const auto Survey=City ? City->ResearchLocation() : TOptional<FVector2D>{};
    const FLinearColor DeliveryInk(1.f,.39f,.12f);
    if (Delivery && Area.IsInside(XY(*Delivery)))
    {
        const auto D=XY(*Delivery);
        Diamond(D,14.,FLinearColor::Black,5.f);
        Diamond(D,14.,DeliveryInk,3.f);
        HUD.DrawRect(DeliveryInk,D.X-3,D.Y-3,6,6);
    }
    if (Cargo && Area.IsInside(XY(*Cargo))) Diamond(XY(*Cargo),8.,FLinearColor(.80,.61,1.),2.4f);
    if (Race && Area.IsInside(XY(*Race))) Diamond(XY(*Race),8.,RouteInk,2.5f);
    if (Survey && Area.IsInside(XY(*Survey)))
    {
        const FLinearColor ResearchInk(.44,.94,.80);
        Diamond(XY(*Survey),10.,ResearchInk,2.4f);
        if (MetersPerPixel<7. && Waypoint!=Survey) Text(Sailing::Localization::String(TEXT("Survey commission")),XY(*Survey)+FVector2D(13,-8),ResearchInk,12);
    }
    TArray<FVector2D,TInlineAllocator<4>> Contacts;
    const FLinearColor SonarInk(1.f,.85f,.34f);
    if (City && City->HasSonar())
        for (int32 I=0; I<UE_ARRAY_COUNT(Sailing::Meridian::Outposts); ++I)
            if (const auto Site=City->SurveyLocation(I); Site && Area.IsInside(XY(FVector2D(*Site)*.01)))
            {
                const FVector2D At=XY(FVector2D(*Site)*.01);
                Contacts.Add(At);
                Diamond(At,7.,SonarInk,2.f);
                HUD.DrawRect(SonarInk,At.X-1.5,At.Y-1.5,3.,3.);
            }
    if (Waypoint.IsSet())
    {
        const FVector2D Pos = XY(Waypoint.GetValue());
        const FVector2D Direction = (Pos - Focus).GetSafeNormal();
        const double Length = (Pos - Focus).Size();
        for (double Offset = 12.; Offset < FMath::Min(Length - 13., 2000.); Offset += 14.)
            Line(Focus + Direction * Offset, Focus + Direction * FMath::Min(Offset + 6., Length - 13.), RouteInk, 1.1f);
        if (Area.IsInside(Pos) && Waypoint!=Delivery) Diamond(Pos, 8., RouteInk, 2.2f);
        if (Landing)
        {
            const FVector2D At = XY(FVector2D(*Landing)*.01);
            if (Area.IsInside(At))
            {
                for (int32 I=0; I<16; ++I)
                {
                    const double A=I*UE_TWO_PI/16., B=(I+1)*UE_TWO_PI/16.;
                    Line(At+11.*FVector2D(FMath::Cos(A),FMath::Sin(A)),At+11.*FVector2D(FMath::Cos(B),FMath::Sin(B)),FLinearColor(.2,.93,.55),2.);
                }
            }
        }
    }
    const FVector2D Boat = XY(FVector2D(Yacht.GetActorLocation()) * .01);
    const FVector2D Forward = OnPaper(FVector2D(Yacht.GetActorForwardVector()).GetSafeNormal());
    const FVector2D Right(-Forward.Y, Forward.X);
    const FVector2D Bow = Boat + Forward * 11, A = Boat - Forward * 7 + Right * 6, B = Boat - Forward * 7 - Right * 6;
    Line(A, Bow, FLinearColor::White, 2);
    Line(Bow, B, FLinearColor::White, 2);
    Line(B, A, FLinearColor::White, 2);
    if (Yacht.Explorer().Away() && Area.IsInside(Focus))
    {
        Diamond(Focus, 8., FLinearColor::White, 1.8f);
        HUD.DrawRect(FLinearColor::White, Focus.X - 2, Focus.Y - 2, 4, 4);
    }
    const FVector2D North = Area.Min + FVector2D(42, 42);
    HUD.DrawRect(FLinearColor(.026, .105, .135, .91), North.X - 24, North.Y - 24, 48, 74);
    Text(TEXT("N"), North - FVector2D(5, 19), Ink, 15, true);
    Line(North, North + FVector2D(-7, 12), Ink, 1.6f);
    Line(North, North + FVector2D(7, 12), Ink, 1.6f);
    Line(North, North + FVector2D(0, 31), Ink, 1.6f);
    const double Bar = GridM / MetersPerPixel;
    const FVector2D Scale(Area.Min.X + 24., Area.Max.Y - 26.);
    HUD.DrawRect(FLinearColor(.026, .105, .135, .92), Scale.X - 12, Scale.Y - 28, Bar + 24, 42);
    Line(Scale, Scale + FVector2D(Bar, 0.), Ink, 1.8f);
    Line(Scale - FVector2D(0, 4), Scale + FVector2D(0, 4), Ink);
    Line(Scale + FVector2D(Bar, -4), Scale + FVector2D(Bar, 4), Ink);
    Text(GridM >= 1000. ? FString::Printf(TEXT("%.0f km"), GridM / 1000.) : FString::Printf(TEXT("%.0f m"), GridM),
         Scale - FVector2D(0., 23.), Ink, 13);

    TArray<FBox2D, TInlineAllocator<40>> Occupied;
    Occupied.Emplace(North - FVector2D(24, 24), North + FVector2D(24, 50));
    Occupied.Emplace(Scale - FVector2D(12, 28), Scale + FVector2D(Bar + 12, 14));
    const auto Reserve = [&](FVector2D Pos, double Radius)
    {
        if (Area.IsInside(Pos)) Occupied.Emplace(Pos - FVector2D(Radius), Pos + FVector2D(Radius));
    };
    for (const FVector2D At : Contacts) Reserve(At,8.);
    Reserve(Boat, 12.);
    Reserve(Focus, 9.);
    if (Waypoint.IsSet()) Reserve(XY(Waypoint.GetValue()), 9.);
    for (const FMark& Mark : Marks) Reserve(XY(Mark.Position), 5.);
    for (const ASailingJetSki* Ski : Yacht.JetSkis())
        if (IsValid(Ski)) Reserve(XY(FVector2D(Ski->GetActorLocation()) * .01), 6.);

    const auto Label = [&](const FString& Name, FVector2D Point, FLinearColor Color, bool bIsland)
    {
        if (!Area.IsInside(Point)) return;
        const auto Typeface = Sailing::Localization::Font(bIsland ? TEXT("Bold") : TEXT("Regular"), bIsland ? 14 : 13);
        const FVector2D Pad(5, 1);
        const auto Glyphs = Sailing::ShapeCanvasText(Name, Typeface);
        const FVector2D Dim = FVector2D(Glyphs->GetMeasuredWidth(), Glyphs->GetMaxTextHeight()) + Pad * 2.;
        const FVector2D Choices[] = {
            {-Dim.X * .5, -Dim.Y * .5},
            {12, -Dim.Y * .5}, {-Dim.X - 12, -Dim.Y * .5},
            {-Dim.X * .5, 12}, {-Dim.X * .5, -Dim.Y - 12}
        };
        for (int32 I = bIsland ? 0 : 1; I < UE_ARRAY_COUNT(Choices); ++I)
        {
            const FVector2D Top = Point + Choices[I];
            const FBox2D Box(Top, Top + Dim);
            if (!Area.IsInside(Box.Min) || !Area.IsInside(Box.Max)) continue;
            if (Occupied.ContainsByPredicate([&](const FBox2D& Other) { return Other.Intersect(Box); })) continue;
            HUD.DrawRect(LabelBase, Top.X, Top.Y, Dim.X, Dim.Y);
            FCanvasShapedTextItem Item(Top + Pad, Glyphs, Color);
            Canvas.DrawItem(Item);
            Occupied.Add(Box.ExpandBy(3.));
            return;
        }
    };
    if (Delivery) Label(Waypoint==Delivery ? WaypointCaption() : Sailing::Localization::String(TEXT("Delivery")),XY(*Delivery),DeliveryInk,false);
    if (Waypoint && (!Delivery || *Waypoint!=*Delivery)) Label(WaypointCaption(), XY(Waypoint.GetValue()), RouteInk, false);
    for (const FVector2D At : Contacts)
        if (!Waypoint || !XY(*Waypoint).Equals(At,1.)) Label(Sailing::Localization::String(TEXT("Sonar contact")),At,SonarInk,false);
    if (Cargo && City) Label(Sailing::Localization::String(City->EventName()),XY(*Cargo),FLinearColor(.80,.61,1.),false);
    if (Race) Label(Sailing::Localization::String(TEXT("Race checkpoint")),XY(*Race),RouteInk,false);
    for (const auto& Mark : Buoys)
        if (const auto* Buoy = Mark.Get()) Label(Buoy->SiteName, XY(FVector2D(Buoy->GetActorLocation()) * .01), RouteInk, false);
    for (const FIsland& Island : Land) Label(Sailing::Localization::String(Island.Name), XY(Island.Center), Ink, true);
    for (const FMark& Mark : Marks)
        if (!Waypoint.IsSet() || Mark.Position != Waypoint.GetValue()) Label(LocalizedMark(Mark.Name), XY(Mark.Position), Ink, false);
    if (MetersPerPixel < 1.4)
        for (const ASailingJetSki* Ski : Yacht.JetSkis())
            if (IsValid(Ski) && (!Waypoint.IsSet() || FVector2D(Ski->GetActorLocation()) * .01 != Waypoint.GetValue()))
                Label(Sailing::Localization::String(Ski->VesselName()), XY(FVector2D(Ski->GetActorLocation()) * .01), SkiInk, false);
}
