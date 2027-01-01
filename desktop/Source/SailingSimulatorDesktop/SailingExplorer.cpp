#include "SailingExplorer.h"
#include "SailingBodyCollision.h"
#include "SailingMegaIsland.h"
#include "SailingPortState.h"
#include "SailingMeridianAudio.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

#include "Components/SpotLightComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Materials/Material.h"
#include "UObject/ConstructorHelpers.h"
#include "SailingCrabs.h"
#include "SailingFinds.h"
#include "SailingSeabed.h"
#include "SailingWallet.h"
#include "SailingLocalization.h"
#include "SailingTrial.h"
#include "SailingEntryBubbles.h"
#include "SailingJetSki.h"

namespace
{
constexpr double StepUp = 42;
constexpr double StepDown = 19;
constexpr double WalkableFloorZ = .68;
constexpr double WadingDepthCm = 105;
constexpr double DeepBed = -4100;
constexpr float GravityCmS2 = 981.f;
constexpr double FloatingEyeCm = 24;
constexpr double SurfaceClearanceCm = 20;
constexpr double CameraFootprintM = .20;
constexpr double EntryDepthCm = 200;
constexpr double EntryContactCm = 22;
constexpr double MovementSpeedScale = 1.5;
constexpr double WalkSpeedCmS = 360.;
constexpr double SprintSpeedCmS = WalkSpeedCmS * 2.4;
constexpr double VerticalSwimSpeedCmS = 135 * MovementSpeedScale;
constexpr double WadeStepDepthCm = 5;
constexpr float DuckDiveSeconds = .9f;
constexpr float FullTankSeconds = 220.f;

bool OnLava(const FHitResult& Foot)
{
    const auto* Mesh=Cast<UStaticMeshComponent>(Foot.GetComponent());
    if (!Mesh || !Mesh->GetStaticMesh() || Mesh->GetStaticMesh()->GetFName()!=TEXT("SM_Volcano")) return false;
    // Match the hot crater and the three glowing channels in M_VolcanicRock.
    const FVector2D P(Mesh->GetComponentTransform().InverseTransformPosition(Foot.ImpactPoint)*.01);
    const double Radius=P.Size();
    if (Radius<16.) return true;
    const double Bearing=FMath::Atan2(P.Y,P.X);
    const double Width=1.6+1.24*(1.+FMath::Sin(Radius*.065));
    constexpr double Channels[][2]={{2.48,355.},{3.75,210.},{1.37,118.}};
    for (const auto& Channel : Channels)
    {
        const double Axis=Channel[0]+.14*FMath::Sin(Radius*.021+Channel[0])+.03*FMath::Sin(Radius*.087);
        if (Radius<Channel[1]-6. && FMath::Abs(FMath::UnwindRadians(Bearing-Axis))*Radius<Width*.82) return true;
    }
    return false;
}

float AirConsumptionAtDepth(float DepthM) { return (1.f + DepthM / 10.f) / FullTankSeconds; }

double WaterAt(const ASailingYachtPawn& Yacht, FVector Point)
{
    return 100 * Yacht.RenderedSurfaceHeightM(FVector2D(Point) / 100);
}

// Project only the untravelled part of each step. A second wall, a corner or
// a hull behind the first contact must still get its own sweep.
FVector SweepBody(UWorld& World,FVector Position,FVector& Velocity,double Dt,
    const FCollisionShape& Shape,const FCollisionQueryParams& Query,bool bWalking)
{
    FVector Remaining=Velocity*Dt;
    for (int32 Contact=0; Contact<3 && !Remaining.IsNearlyZero(); ++Contact)
    {
        FHitResult Hit;
        if (!World.SweepSingleByChannel(Hit,Position,Position+Remaining,FQuat::Identity,ECC_Pawn,Shape,Query))
            return Position+Remaining;
        FVector Normal=Hit.bStartPenetrating ? Hit.Normal : Hit.ImpactNormal;
        if (bWalking && Normal.Z<WalkableFloorZ && Normal.SizeSquared2D()>UE_SMALL_NUMBER)
        {
            // The capsule can move around a convex edge even when the hit face opposes that motion.
            const FVector ContactNormal=Hit.Normal.GetSafeNormal2D();
            Normal=ContactNormal.IsNearlyZero() ? Normal.GetSafeNormal2D() : ContactNormal;
        }
        if (Normal.IsNearlyZero()) break;
        Position=Hit.bStartPenetrating ? Position+Normal*(Hit.PenetrationDepth+.25) : Hit.Location+Normal*.25;
        Remaining*=1.-Hit.Time;
        Remaining-=Normal*FMath::Min(0.,FVector::DotProduct(Remaining,Normal));
        Velocity-=Normal*FMath::Min(0.,FVector::DotProduct(Velocity,Normal));
    }
    return Position;
}
} // namespace

USailingExplorer::EFootSurface USailingExplorer::GroundFootSurface(const FHitResult& Hit, double WaterDepthCm)
{
    using ESurface = USailingExplorer::EFootSurface;
    if (WaterDepthCm > WadeStepDepthCm) return ESurface::Water;
    const auto* Component=Hit.GetComponent();
    const UPhysicalMaterial* PM=Hit.PhysMaterial.Get();
    // A newly streamed shape can report a default hit before its material is in the physics scene.
    if (Component && (!PM || PM->SurfaceType==SurfaceType_Default))
        if (const auto* Body=Component->GetBodyInstance()) PM=Body->GetPhysMaterialOverride();
    if (PM)
    {
        switch (PM->SurfaceType)
        {
        case SurfaceType1:return ESurface::Asphalt; case SurfaceType2:return ESurface::Wood;
        case SurfaceType3: case SurfaceType9:
            // A single terrain section spans wet sand, dry sand, turf and outcrops.
            if (Hit.ImpactPoint.Z>310.) return Hit.ImpactNormal.Z<.74 ? ESurface::Rock : ESurface::Grass;
            return WaterDepthCm > -35. ? ESurface::WetSand : ESurface::Sand;
        case SurfaceType4:return ESurface::Grass;
        case SurfaceType5:return ESurface::Tile;
        case SurfaceType6:return ESurface::Metal;
        case SurfaceType7:return ESurface::Asphalt;
        case SurfaceType8: case SurfaceType12:return ESurface::Rock;
        case SurfaceType10:return ESurface::Water;
        case SurfaceType11:return ESurface::Tile;
        default:break;
        }
    }
    const auto* Actor = Hit.GetActor();
    if (Actor && Actor->ActorHasTag(TEXT("SailingPirate"))) return ESurface::Wood;
    int32 Section = INDEX_NONE;
    const UMaterialInterface* Material = Component && Hit.FaceIndex != INDEX_NONE
        ? Component->GetMaterialFromCollisionFaceIndex(Hit.FaceIndex, Section) : nullptr;
    if (!Material && Component) Material = Component->GetMaterial(0);
    const UMaterial* Base = Material ? Material->GetMaterial() : nullptr;
    const FName Name = Base ? Base->GetFName() : NAME_None;
    static const FName Timber(TEXT("M_CoastalTimber")), StationTimber(TEXT("M_StationWood"));
    static const FName Boulder(TEXT("M_Boulder")), TidalRock(TEXT("M_TidalRock")), Volcano(TEXT("M_VolcanicRock"));
    static const FName Quay(TEXT("M_QuayConcrete")), Masonry(TEXT("M_LighthouseStone")), Ground(TEXT("M_CoastalGround"));
    static const FName CityTimber(TEXT("M_Timber")), Asphalt(TEXT("M_Asphalt")), Paving(TEXT("M_Paving"));
    static const FName Concrete(TEXT("M_Concrete")), Marble(TEXT("M_Marble")), CityGround(TEXT("M_Ground"));
    if (Name == Timber || Name == StationTimber || Name == CityTimber) return ESurface::Wood;
    if (Name==Marble || Name==TEXT("M_PilotHouse_material7")) return ESurface::Tile;
    if (Name==Asphalt || Name==Paving || Name==Concrete || Name==TEXT("M_Roadway") ||
        Name==TEXT("M_Sidewalk") || Name==TEXT("M_StreetKerb")) return ESurface::Asphalt;
    if (Name==TEXT("M_Steel") || Name==TEXT("M_Rail")) return ESurface::Metal;
    if (Name==TEXT("M_DuneGrass") || Name==TEXT("M_LawnBlades")) return ESurface::Grass;
    if (Name == Boulder || Name == TidalRock || Name == Volcano || Name == Quay || Name == Masonry)
        return ESurface::Rock;
    if ((Name == Ground || Name == CityGround) && Hit.ImpactPoint.Z > 310.)
        return Hit.ImpactNormal.Z < .74 ? ESurface::Rock : ESurface::Grass;
    return WaterDepthCm > -35. ? ESurface::WetSand : ESurface::Sand;
}

USailingExplorer::USailingExplorer()
{
    const ConstructorHelpers::FObjectFinder<UMaterialInterface> Hands(TEXT("/Game/Coastal/Materials/M_ClimbHands"));
    ClimbHandsMaterial=Hands.Object;
    SetAutoActivate(false);
    SetFieldOfView(83);
    SetAbsolute(true, true, true);
    PostProcessBlendWeight = 0;
}

void USailingExplorer::PrepareFooting()
{
    if (bPrepared) return;
    bPrepared = true;
    const auto* Yacht=Cast<ASailingYachtPawn>(GetOwner());
    const bool bHasTrunks=Yacht && Yacht->Meridian();
    // Older maps ship some scenery as render-only. Query the authored triangles
    // without adding rigid bodies or changing how nonphysical foliage is picked.
    for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
    {
        UStaticMeshComponent* Mesh = It->GetStaticMeshComponent();
        if (!Mesh || !Mesh->GetStaticMesh() || Mesh->GetCollisionEnabled() != ECollisionEnabled::NoCollision) continue;
        const FName Name = Mesh->GetStaticMesh()->GetFName();
        const FString Label=Name.ToString();
        const bool bLegacyTree=!bHasTrunks &&
            (Label.StartsWith(TEXT("SM_CoconutPalm")) || Name==TEXT("SM_IslandTree02") || Name==TEXT("SM_JacarandaTree"));
        if (bLegacyTree || Name==TEXT("SM_OceanBuoy") || Name==TEXT("SM_GreenBuoy"))
        {
            Sailing::SetExplorerObstacle(*Mesh);
            continue;
        }
        if (Name != TEXT("SM_ReefShelf") && Name != TEXT("SM_Boulder") && Name != TEXT("SM_CoastRocks") &&
            Name != TEXT("SM_Lighthouse") && Name!=TEXT("SM_LightStation") && Name!=TEXT("SM_SirensLight"))
            continue;
        Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
        Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
        Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
        Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    }
    Torch = NewObject<USpotLightComponent>(GetOwner(), TEXT("DiveTorch"));
    Torch->SetupAttachment(this);
    Torch->SetMobility(EComponentMobility::Movable);
    Torch->SetCastShadows(false);
    Torch->SetIntensityUnits(ELightUnits::Lumens);
    Torch->SetIntensity(2400);
    Torch->SetAttenuationRadius(2100);
    Torch->SetInnerConeAngle(11);
    Torch->SetOuterConeAngle(28);
    Torch->SetVisibility(false);
    Torch->RegisterComponent();
}

void USailingExplorer::Leave(ASailingYachtPawn& Yacht, const UCameraComponent& HelmCamera)
{
    PrepareFooting();
    State = ESkipperMode::Leap;
    bFrozen = false;
    ClearInput();
    LeapTime = 0;
    bLeapContactReported = false;
    PendingImpact = EntryGlide = 0;
    const bool bFromWheel=HelmCamera.IsActive();
    LeapEyeLocal=bFromWheel ? HelmCamera.GetRelativeLocation() : FVector(-416,145,294);
    LeapLook=bFromWheel ? HelmCamera.GetComponentRotation() : FRotator(-3,Yacht.GetActorRotation().Yaw,0);
    // Choose the short turn once. Re-evaluating it near 180 degrees while
    // the hull yaws can flip the camera to the other side halfway through.
    LeapLook.Yaw=FMath::FindDeltaAngleDegrees(Yacht.GetActorRotation().Yaw+113.,LeapLook.Yaw);
    bLeapFreeLook=false;
    SetFieldOfView(bFromWheel ? HelmCamera.FieldOfView : 83.f);
    Depth = 0;
    bCrouched = false;
    Air = 1;
    SetActive(true);
    StepLeap(Yacht, 0);
}

void USailingExplorer::Return()
{
    if (SkipperBody) SkipperBody->SetVisibility(false);
    FoldClimbingArms();
    if (auto* Ski = Ride.Get()) Ski->SetRidden(false);
    Ride.Reset();
    State = ESkipperMode::Helm;
    bTrafficFall = false;
    ClearInput();
    if (Torch) Torch->SetVisibility(false);
    Depth = 0;
    Air = 1;
    bSurfaceSwim = false;
    SetActive(false);
}

void USailingExplorer::ClearInput()
{
    JumpBuffer = EdgeGrace = 0.f;
    PackTraversal();
    ShoreJumpStartZ.Reset();
    SetMovement(FVector2D::ZeroVector, false, false, false);
    StepFraction = WalkSway = 0.;
    DuckDiveTime = 0;
    bDivePressedLast = false;
}

void USailingExplorer::SetMovement(FVector2D Axes, bool bFast, bool bRise, bool bSink)
{
    if (auto* Ski = Ride.Get()) Ski->SetInput(Axes.X, Axes.Y);
    Movement = Axes.GetClampedToMaxSize(1);
    bSprint = bFast;
    bUp = bRise;
    bDown = bSink;
}

void USailingExplorer::Look(float YawDelta, float PitchDelta)
{
    if (Incapacitated()) return;
    if (State==ESkipperMode::PierLadder || State==ESkipperMode::PierMantle) return;
    if (State==ESkipperMode::Leap && (YawDelta!=0.f || PitchDelta!=0.f)) bLeapFreeLook=true;
    if (Ride.IsValid() || State==ESkipperMode::SurveyCraft || State==ESkipperMode::RoadCar)
    {
        const float OldYaw=Yaw, OldPitch=Pitch;
        Yaw = FMath::Clamp(Yaw + YawDelta * LookDegreesPerCount, -122.f, 122.f);
        Pitch = FMath::Clamp(Pitch + PitchDelta * LookDegreesPerCount, -66.f, 44.f);
        // A panel can freeze Advance while the camera still accepts free look.
        if (bFrozen) SetWorldRotation(GetComponentRotation()+FRotator(Pitch-OldPitch,Yaw-OldYaw,0.));
        // Advance updates the camera after the interpolated hull pose.
        return;
    }
    Yaw = FRotator::NormalizeAxis(Yaw + YawDelta * LookDegreesPerCount);
    Pitch = FMath::Clamp(Pitch + PitchDelta * LookDegreesPerCount, -84.f, 84.f);
    SetWorldRotation(FRotator(Pitch, Yaw, 0));
}

FVector USailingExplorer::MoveDirection() const
{
    return FRotator(0, Yaw, 0).RotateVector(FVector(Movement.X, Movement.Y, 0));
}

double USailingExplorer::GroundAt(const FVector& Point, double Top, FHitResult* Contact) const
{
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SailingGround), true, GetOwner());
    Query.bReturnPhysicalMaterial = true;
    Query.bReturnFaceIndex = Contact != nullptr;
    FHitResult LocalHit;
    FHitResult& Hit = Contact ? *Contact : LocalHit;
    const FVector Start(Point.X, Point.Y, Top);
    const bool bFloor=GetWorld()->LineTraceSingleByChannel(Hit,Start,FVector(Point.X,Point.Y,Sailing::Seabed::TraceFloorCm),ECC_Visibility,Query);
    // Character-only props and moving bodies can support a landing above the
    // ordinary ground. Keep material and face information from the higher hit.
    const double Below=bFloor ? Hit.ImpactPoint.Z+.1 : Sailing::Seabed::TraceFloorCm;
    FHitResult Obstacle;
    if (Top>Below && GetWorld()->LineTraceSingleByChannel(Obstacle,Start,FVector(Point.X,Point.Y,Below),ECC_Pawn,Query))
    {
        Hit=Obstacle;
        return Hit.ImpactPoint.Z;
    }
    return bFloor ? Hit.ImpactPoint.Z : DeepBed;
}

void USailingExplorer::StepLeap(const ASailingYachtPawn& Yacht, float Dt)
{
    LeapTime += Dt;
    const float Turn = FMath::SmoothStep(.15f, 1.45f, LeapTime);
    const float Flight = FMath::Max(0.f, LeapTime - 1.72f);
    const float Crouch = FMath::SmoothStep(1.05f, 1.53f, LeapTime) * (1 - FMath::SmoothStep(1.53f, 1.75f, LeapTime));
    const FVector Step = FMath::Lerp(LeapEyeLocal,FVector(-445,220,294),Turn);
    const FVector Eye = Yacht.GetActorTransform().TransformPosition(
        Step + FVector(-100*Flight,240*Flight,-39*Crouch+310*Flight-.5f*GravityCmS2*FMath::Square(Flight)));
    SetFieldOfView(FMath::Lerp(FieldOfView,83.f,1.f-FMath::Exp(-5.f*Dt)));
    if (Dt>0.f)
    {
        const FVector From=GetComponentLocation();
        const FVector Offset(0,0,76.);
        FHitResult Hit;
        if (GetWorld()->SweepSingleByChannel(Hit,From-Offset,Eye-Offset,FQuat::Identity,ECC_Pawn,
            FCollisionShape::MakeCapsule(BodyRadius,77.),FCollisionQueryParams(SCENE_QUERY_STAT(SailingLeapBody),true,GetOwner())))
        {
            const FVector Momentum=FVector::VectorPlaneProject((Eye-From)/Dt,Hit.Normal);
            State=ESkipperMode::Shore;
            StandAt(Hit.Location+Hit.Normal*.25+Offset-FVector(0,0,EyeHeight),Momentum);
            bGrounded=Hit.ImpactNormal.Z>=WalkableFloorZ && Momentum.Z<=0.;
            SetWorldLocation(Feet+FVector(0,0,EyeHeight));
            return;
        }
    }
    if (!bLeapFreeLook)
    {
        Yaw = FRotator::NormalizeAxis(Yacht.GetActorRotation().Yaw+113.+(1.-Turn)*LeapLook.Yaw);
        Pitch = FMath::Lerp(LeapLook.Pitch,-22.,Turn);
    }
    SetWorldLocationAndRotation(Eye, FRotator(Pitch,Yaw,LeapLook.Roll*(1.-Turn)));
    if (Flight <= .32f) return;
    const double Water = WaterAt(Yacht,Eye);
    const FVector Travel = Yacht.GetActorTransform().TransformVectorNoScale({-100,240,0});
    const float Impact = FMath::Max(260.f, GravityCmS2 * Flight - 310.f);
    if (!bLeapContactReported && Eye.Z-124. <= Water)
    {
        // The feet throw spray while the camera is still clear of the crest.
        RecordWaterContact(Yacht,Eye,{Travel.X,Travel.Y,-Impact},Impact);
        bLeapContactReported = true;
    }
    if (Eye.Z < Water - 12 || LeapTime >= 3.25f)
        EnterWater(Yacht, Eye, {Travel.X,Travel.Y,-.48*Impact}, Impact);
}

void USailingExplorer::RecordWaterContact(const ASailingYachtPawn& Yacht,FVector Point,FVector ImpactVelocity,float Impact)
{
    ++WaterEntry.Sequence;
    Point.Z = WaterAt(Yacht, Point);
    WaterEntry.ContactCm = Point;
    WaterEntry.VelocityCmS = ImpactVelocity;
    WaterEntry.ImpactCmS = Impact;
}

void USailingExplorer::Splash(const ASailingYachtPawn& Yacht, FVector Eye)
{
    if (!bLeapContactReported) RecordWaterContact(Yacht,Eye,Velocity,PendingImpact);
    bLeapContactReported = false;
    Yacht.EntryBubbles().Splash(Yacht,Eye,FRotator(0,Yaw,0).Vector(),PendingImpact);
    const float Strength = FMath::Clamp(PendingImpact / 540.f, 0.f, 1.f);
    EntryGlide = DuckDiveTime > 0 ? 0.f : 1.1f * Strength;
    Velocity.Z = FMath::Min(Velocity.Z, -360. * Strength);
    PendingImpact = 0;
}

void USailingExplorer::EnterWater(const ASailingYachtPawn& Yacht, FVector Eye, FVector EntryVelocity, float Impact)
{
    Injure(FMath::SmoothStep(1470.f,2400.f,Impact));
    State = ESkipperMode::Swim;
    ShoreJumpStartZ.Reset();
    bTrafficFall = false;
    StrokePhase=StrokeEffort=0.f;
    Velocity = EntryVelocity;
    bFloating = true;
    bSurfaceSwim = false;
    bGrounded = bCrouched = false;
    StepFraction = 0;
    JumpBuffer = EdgeGrace = 0.f;
    SetWorldLocation(Eye);
    EntryGlide = DuckDiveTime = WaterHopTime = 0;
    BreathTime = 0;
    bDivePressedLast = false;
    PendingImpact = Impact;
    if (PendingImpact > 0 && Eye.Z <= WaterAt(Yacht, Eye) + EntryContactCm) Splash(Yacht, Eye);
}

void USailingExplorer::StepSwim(const ASailingYachtPawn& Yacht, float Dt)
{
    const FVector Old = GetComponentLocation();
    const double Water = WaterAt(Yacht, Old);
    const double DepthCm = Water - Old.Z;
    if (WaterHopTime>0.f)
    {
        WaterHopTime=FMath::Max(0.f,WaterHopTime-Dt);
        if (DepthCm<18. && TryPierMantle(Yacht)) return;
    }
    // A tap during a surface kick starts its stroke when the swimmer hits the water.
    if (Air <= 0) DuckDiveTime = 0;
    // Start the timed underwater stroke when the eyes cross the actual wave.
    // A receding crest can expose the swimmer for longer than the whole kick.
    else if (PendingImpact <= 0 && DepthCm >= 0.) DuckDiveTime = FMath::Max(0.f, DuckDiveTime - Dt);
    const bool bDiving = Air > 0 && (DuckDiveTime > 0 || (bDown && (!bUp || bDivePressedLast)));
    const bool bRising = bUp && !bDiving;
    const bool bSwimDown = Air > 0 && !bUp && Movement.X > .3 && Pitch < -28.;
    if (bDiving || bSwimDown) bFloating = false;
    else if (Air <= 0 || DepthCm <= 7.) bFloating = true;
    const double Boost = RationTime > 0 ? 1. + Sailing::Cargo::SwimBonus : 1.;
    RationTime = FMath::Max(0.f, RationTime - Dt);
    const double Speed = Boost * MovementSpeedScale * (bFloating ? 115. : 175.) * (bSprint ? 3.5 : 1.);
    FVector Target = MoveDirection() * Speed;
    if (bDiving) Target.Z = -VerticalSwimSpeedCmS * Boost;
    else if (bRising && !bFloating) Target.Z = VerticalSwimSpeedCmS * Boost;
    else if (!bFloating)
    {
        // Looking down redirects the forward stroke. Keep strafe level and
        // allow an explicit rise/dive to override the view.
        const FRotator LookDirection(Pitch,Yaw,0.);
        Target = (LookDirection.Vector()*Movement.X + FRotator(0,Yaw,0).RotateVector(
            FVector::RightVector)*Movement.Y)*Speed;
    }
    EntryGlide = bRising ? 0.f : FMath::Max(0.f, EntryGlide - Dt);
    if (EntryGlide > 0 && DepthCm >= EntryDepthCm)
    {
        EntryGlide = 0;
        Velocity.Z = FMath::Max(Velocity.Z, -35.);
    }
    const double VerticalSpeed = Velocity.Z;
    const double Response = EntryGlide > 0 ? 1.35 : (Target.IsNearlyZero() ? 8. : bSprint ? 11. : 5.5);
    Velocity = FMath::Lerp(Velocity, Target, 1. - FMath::Exp(-Response * Dt));
    if (PendingImpact > 0)
        Velocity.Z = VerticalSpeed - GravityCmS2 * Dt;
    else if (bDiving || (bRising && !bFloating))
        Velocity.Z = FMath::Lerp(VerticalSpeed, Target.Z, 1. - FMath::Exp(-7.5 * Dt));
    else if (bFloating && EntryGlide <= 0)
        Velocity.Z = VerticalSpeed + ((Water + FloatingEyeCm - Old.Z) * 25 - VerticalSpeed * 10) * Dt;
    FCollisionQueryParams SwimQuery(SCENE_QUERY_STAT(SailingSwimHull),true);
    // The swimmer contacts the detailed hull triangles, including the tunnel roof.
    SwimQuery.AddIgnoredComponent(Cast<UPrimitiveComponent>(Yacht.GetRootComponent()));
    const FCollisionShape SwimBody=FCollisionShape::MakeSphere(BodyRadius);
    FVector Next=SweepBody(*GetWorld(),Old,Velocity,Dt,SwimBody,SwimQuery,false);
    const FVector Local = Yacht.GetActorTransform().InverseTransformPosition(Next);
    if (!Yacht.HasDetailedHull() && Local.Z > -100 && Local.Z < 160 && Local.X > -545 && Local.X < 530 &&
        FMath::Abs(FMath::Abs(Local.Y) - 190) < 77)
    {
        FVector Outside = Local;
        const double HullY = FMath::Sign(Local.Y) * 190;
        Outside.Y = HullY + (Local.Y >= HullY ? 78 : -78);
        Next = Yacht.GetActorTransform().TransformPosition(Outside);
    }
    // Probe down from the resolved swimmer position. A deck or hull overhead
    // belongs to the body sweep, even when the eyes are just below the surface.
    FHitResult Floor;
    const double Ground=GroundAt(Next,Next.Z,&Floor);
    const bool bPier=Floor.GetComponent() && Floor.GetComponent()->ComponentHasTag(TEXT("ClimbablePierDeck"));
    if (!bPier && Water-Ground<=WadingDepthCm && Floor.ImpactNormal.Z>=WalkableFloorZ)
    {
        const FVector Foot(Next.X,Next.Y,Ground);
        const FVector Head=Foot+FVector(0,0,EyeHeight+CrownAboveEyeCm-BodyRadius);
        if (!GetWorld()->SweepTestByChannel(Foot+FVector(0,0,StepUp),Head,FQuat::Identity,ECC_Pawn,SwimBody,SwimQuery))
        {
            State=ESkipperMode::Shore;
            StandAt(Foot,FVector(Velocity.X,Velocity.Y,0));
            SetWorldLocation(Foot+FVector::UpVector*EyeHeight);
            return;
        }
    }
    // Keep off the bottom only as far as the water column allows.
    const double RestZ=Ground+55.;
    if (Next.Z<RestZ)
    {
        FHitResult Ceiling;
        const FVector Raised(Next.X,Next.Y,RestZ);
        if (GetWorld()->SweepSingleByChannel(Ceiling,Next,Raised,FQuat::Identity,ECC_Pawn,SwimBody,SwimQuery))
            Next.Z+=FMath::Max(0.,(RestZ-Next.Z)*Ceiling.Time-.25);
        else Next.Z=RestZ;
    }
    const double Progress=FVector::DotProduct(Next-Old,Target.GetSafeNormal());
    if (EntryGlide<=0.f && PendingImpact<=0.f && Target.SizeSquared()>FMath::Square(24.) && Progress>24.*Dt)
    {
        StrokeEffort=FMath::SmoothStep(24.,420.,Progress/Dt);
        StrokePhase+=Dt/FMath::Lerp(.98f,.54f,StrokeEffort);
        if (StrokePhase>=1.f)
        {
            StrokePhase-=1.f;
            bFastStroke=bSprint && Progress/Dt>280.;
            ++SwimStrokes;
        }
    }
    else StrokePhase=.82f;
    SetWorldLocation(Next);
    if (PendingImpact > 0 && Velocity.Z < 0 && Next.Z <= WaterAt(Yacht, Next) + EntryContactCm) Splash(Yacht, Next);
}

void USailingExplorer::StandAt(FVector Footing, FVector WalkingVelocity)
{
    JumpBuffer = EdgeGrace = 0.f;
    bTrafficFall = false;
    GroundSupport.Reset();
    Feet = Footing;
    Velocity = WalkingVelocity;
    FloorNormal = FVector::UpVector;
    bGrounded = true;
    bCrouched = false;
    bStandWhenClear=false;
    EyeHeightCm = EyeHeight;
    StepFraction = StepOffsetCm = LandingOffsetCm = WalkSway = 0.;
}

bool USailingExplorer::HasHeadroom(FVector Footing,double StanceEyeHeight) const
{
    const double Lower=StepUp+.5, Upper=StanceEyeHeight+CrownAboveEyeCm;
    const FVector Centre=Footing+FVector(0,0,.5*(Upper+Lower));
    return !GetWorld()->OverlapBlockingTestByChannel(Centre,FQuat::Identity,ECC_Pawn,
        FCollisionShape::MakeCapsule(BodyRadius,.5*(Upper-Lower)),
        FCollisionQueryParams(SCENE_QUERY_STAT(SailingStandUp),true,GetOwner()));
}

void USailingExplorer::StepWalk(const ASailingYachtPawn& Yacht, float Dt)
{
    if (JumpBuffer>0.f && bGrounded) Jump();
    JumpBuffer=FMath::Max(0.f,JumpBuffer-Dt);
    EdgeGrace=FMath::Max(0.f,EdgeGrace-Dt);
    const bool bDeck = State == ESkipperMode::Deck;
    const bool bWasGrounded=bGrounded;
    if (!bDeck && bCrouched && bStandWhenClear && HasHeadroom(Feet,EyeHeight))
    {
        bCrouched=false;
        bStandWhenClear=false;
    }
    const FTransform Pose = Yacht.GetActorTransform();
    const FVector OldWorld = bDeck ? Pose.TransformPosition(Feet) : Feet;
    const double Water = WaterAt(Yacht, OldWorld);
    const double Wade = bDeck ? 0. : FMath::SmoothStep(4.,142.,Water-Feet.Z);
    FVector Direction = MoveDirection();
    if (ShoreJumpStartZ)
    {
        if (State!=ESkipperMode::Shore || bCrouched || Velocity.Z<=0. || Traversal!=ETraversal::Packed) ShoreJumpStartZ.Reset();
        else if (!Direction.IsNearlyZero() && TryMantle(Yacht,Direction.GetSafeNormal2D(),*ShoreJumpStartZ,true))
            return;
    }
    if (bDeck) Direction = FRotator(0, -Yacht.GetActorRotation().Yaw, 0).RotateVector(Direction);
    const double Uphill = bGrounded ? FMath::Clamp(-FVector::DotProduct(Direction, FloorNormal), 0., .75) : 0.;
    const double Run = bSprint && !bCrouched ? FMath::Clamp(Movement.X,0.,1.) : 0.;
    const double Walk = bDeck ? 280. : WalkSpeedCmS;
    const double Pace = bCrouched ? 148. : FMath::Lerp(Walk,bDeck ? 490. : SprintSpeedCmS,Run);
    const double Speed = Pace * (1-.55*Wade) * (1-.54*Uphill);
    FVector Target = Direction*Speed;
    // A planted foot holds in ankle-deep wash. Deeper water pushes against
    // the legs even between steps, with the direction reversing in backwash.
    if (bGrounded && Wade>.08)
    {
        const auto Frame=Yacht.SeaFrame();
        const auto Flow=Sailing::SampleSea(FVector2D(Feet)*.01,Frame.TimeS,
            .005*FMath::Max(0.,Water-Feet.Z),Frame.Scale,Yacht.HasCoralCoast());
        Target+=FVector(FVector2D(Flow.VelocityMps).GetClampedToMaxSize(2.4),0.)*(48.*Wade*Wade);
    }
    FVector Horizontal(Velocity.X, Velocity.Y, 0);
    const bool bInput = !Direction.IsNearlyZero();
    // Brake firmly on release or reversal. A quick tap should place one foot
    // on the gangway without sending the player across the deck.
    const bool bBrake = !bInput || FVector::DotProduct(Horizontal,Target)<0.;
    const double Acceleration = bGrounded ? (bBrake ? 3200. : 2000.+600.*Run)*(1.-.32*Wade) : 385.;
    // Steering in flight cannot accelerate a standing jump into a sprint.
    if (!bGrounded && !bDeck)
        Target=Target.GetClampedToMaxSize2D(FMath::Max(WalkSpeedCmS,Horizontal.Size2D()));
    if (bGrounded || bInput)
        Horizontal = FMath::VInterpConstantTo(Horizontal, Target, Dt, Acceleration);
    if (!bDeck && Traversal!=ETraversal::Packed) StepTraversal(Yacht,Dt,Horizontal);
    FVector Next = Feet + Horizontal*Dt;
    double Ground;
    FHitResult GroundContact;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(SailingWalk), true, GetOwner());
    const double StanceEyeHeight=bCrouched ? CrouchEyeHeight : EyeHeight;
    const double Head=StanceEyeHeight+CrownAboveEyeCm;
    if (bDeck)
    {
        FVector WorldVelocity=Pose.TransformVectorNoScale(Horizontal);
        const FVector Centre=Pose.TransformVectorNoScale(FVector(0,0,106.));
        Next=Pose.InverseTransformPosition(SweepBody(*GetWorld(),OldWorld+Centre,WorldVelocity,Dt,
            FCollisionShape::MakeCapsule(BodyRadius,63.),Query,true)-Centre);
        Next.Z=Feet.Z;
        Horizontal=Pose.InverseTransformVectorNoScale(WorldVelocity);
        Horizontal.Z=0.;
        Ground = Yacht.DeckFloor(Next, Feet.Z + StepUp);
        if (Yacht.DeckWall(Feet, Next))
        {
            Next = Feet;
            Horizontal = FVector::ZeroVector;
            Ground = Yacht.DeckFloor(Feet, Feet.Z + StepUp);
        }
        if (Ground < -80)
        {
            // Leaving the deck changes the reference frame, not the medium.
            // Keep the jump through the gap. The ordinary shore sweep will
            // land on the pier or enter the sea when the feet reach it.
            State=ESkipperMode::Shore;
            StandAt(Pose.TransformPosition(Next),
                Pose.TransformVectorNoScale(Horizontal+FVector(0,0,Velocity.Z))+Yacht.GetVelocity());
            bGrounded=false;
            if (bWasGrounded) EdgeGrace=.09f;
            SetWorldLocation(Feet+FVector(0,0,EyeHeight));
            return;
        }
    }
    else
    {
        const double Bottom=bWasGrounded ? StepUp-1. : 1.;
        const FVector Centre(0,0,.5*(Head+Bottom));
        const FCollisionShape Body = FCollisionShape::MakeCapsule(BodyRadius, .5*(Head-Bottom));
        Next=SweepBody(*GetWorld(),Feet+Centre,Horizontal,Dt,Body,Query,true)-Centre;
        Next.Z=Feet.Z;
        Horizontal.Z=0.;
        // In the air, look for ground at foot level so an overhang above the
        // feet cannot turn into a step or catch the player on the way up.
        Ground=GroundAt(Next,Feet.Z+(bWasGrounded ? StepUp+1. : 1.),&GroundContact);
        if (bWasGrounded && Ground>Feet.Z+1. &&
            (Ground>Feet.Z+StepUp || !GroundContact.IsValidBlockingHit() ||
             GroundContact.ImpactNormal.Z<WalkableFloorZ || !HasHeadroom({Next.X,Next.Y,Ground},StanceEyeHeight)))
        {
            Next = Feet;
            Horizontal = FVector::ZeroVector;
            Ground = GroundAt(Feet, Feet.Z + StepUp, &GroundContact);
        }
        const double WaterAhead = FVector::DistSquared2D(Feet,Next) > 1 ? WaterAt(Yacht, Next) : Water;
        if (WaterAhead - Ground > 142 && Feet.Z < WaterAhead + 15 && Velocity.Z<=0.)
        {
            EnterWater(Yacht, Next + FVector::UpVector * EyeHeight, Horizontal*.73,
                bGrounded ? 0 : FMath::Max(0.,-Velocity.Z));
            return;
        }
    }
    Velocity.X = Horizontal.X;
    Velocity.Y = Horizontal.Y;
    Velocity.Z -= GravityCmS2 * Dt;
    const double VerticalSpeed=Velocity.Z;
    Next.Z += VerticalSpeed * Dt;
    if (!bDeck && VerticalSpeed > 0.)
    {
        const FVector HeadCentre(Next.X,Next.Y,Feet.Z+Head-BodyRadius);
        FHitResult Ceiling;
        if (GetWorld()->SweepSingleByChannel(Ceiling,HeadCentre,HeadCentre+FVector(0,0,Velocity.Z*Dt),
            FQuat::Identity,ECC_Pawn,FCollisionShape::MakeSphere(BodyRadius),Query)
            && Ceiling.ImpactNormal.Z < -.15)
        {
            Next.Z = Feet.Z + Velocity.Z*Dt*Ceiling.Time;
            Velocity.Z = 0.;
        }
    }
    const bool bWalkable=bDeck || (GroundContact.IsValidBlockingHit() && GroundContact.ImpactNormal.Z>=WalkableFloorZ);
    bGrounded=bWalkable && VerticalSpeed<=0. &&
        (Next.Z<=Ground+1. || (bWasGrounded && Ground>=Feet.Z-StepDown));
    if (!bDeck && !bGrounded && VerticalSpeed<0.)
    {
        // Keep falling against real geometry even when a steep surface or
        // the edge of a platform cannot support a planted foot.
        constexpr double Bottom=1.;
        const FVector Centre(0,0,.5*(Head+Bottom));
        FVector Fall(0,0,VerticalSpeed);
        const FVector AtFoot(Next.X,Next.Y,Feet.Z);
        Next=SweepBody(*GetWorld(),AtFoot+Centre,Fall,Dt,
            FCollisionShape::MakeCapsule(BodyRadius,.5*(Head-Bottom)),Query,false)-Centre;
        Velocity+=Fall-FVector(0,0,VerticalSpeed);
    }
    const bool bLanded=bGrounded && !bWasGrounded && VerticalSpeed< -160.;
    // Allow a late take-off at a level lip, never a rebound off a descending ramp.
    if (bWasGrounded && !bGrounded && FVector::DotProduct(Direction,FloorNormal)<.05) EdgeGrace=.09f;
    if (bGrounded) EdgeGrace=0.f;
    if (bGrounded && Traversal==ETraversal::Gliding) PackTraversal();
    if (bLanded && !bDeck && Yacht.Meridian()) Yacht.Meridian()->IslandAudio()->Event(TEXT("Move_Land"),Next,.36f);
    const double TravelCm = FVector::Dist2D(Feet, Next);
    const double Running = FMath::SmoothStep(Walk,bDeck ? 490. : SprintSpeedCmS,TravelCm/Dt);
    const bool bRunning = Running>.4;
    const double Stride = bCrouched ? 76. : FMath::Lerp(bDeck ? 90. : 105.,bDeck ? 132. : 196.,Running);
    if (bGrounded)
    {
        GroundSupport=bDeck ? nullptr : GroundContact.GetComponent();
        if (bLanded)
            Injure(FMath::SmoothStep(715.,1650.,-Velocity.Z)*1.15f);
        if (OnLava(GroundContact)) Injure(.55f*Dt);
        StepFraction += TravelCm/Stride;
        if (bLanded || StepFraction >= 1.)
        {
            StepFraction = bLanded ? 0. : StepFraction - 1.;
            const double WaterDepthCm = bDeck ? 0. : WaterAt(Yacht, Next) - Ground;
            const FVector Contact(Next.X,Next.Y,Ground);
            ++Footfall.Sequence;
            Footfall.Surface = bDeck ? EFootSurface::Deck : GroundFootSurface(GroundContact, WaterDepthCm);
            const FVector Side = FRotator(0,Yaw,0).RotateVector(FVector::RightVector)*((Footfall.Sequence&1) ? 9. : -9.);
            Footfall.ContactCm = bDeck ? Pose.TransformPosition(Contact) : Contact+Side;
            Footfall.VelocityCmS = bDeck ? Pose.TransformVectorNoScale(Velocity) : Velocity;
            Footfall.WaterDepthM = FMath::Max(0., WaterDepthCm * .01);
            Footfall.Strength = bCrouched ? .64f : 1.f;
            Footfall.bRunning = bRunning || bLanded;
        }
        if (bLanded) LandingOffsetCm = -FMath::Clamp((-Velocity.Z-125.)*.017, 1., 9.);
        if (bWasGrounded) StepOffsetCm = FMath::Clamp(StepOffsetCm+Feet.Z-Ground, -24., 24.);
        FloorNormal = bDeck || !GroundContact.bBlockingHit ? FVector::UpVector : GroundContact.ImpactNormal;
        Next.Z = Ground;
        Velocity.Z = 0;
    }
    else GroundSupport.Reset();
    Feet = Next;
    if (Traversal!=ETraversal::Packed) DrawTraversal();
    const double Response = 1.-FMath::Exp(-14.*Dt);
    EyeHeightCm = FMath::Lerp(EyeHeightCm,bCrouched ? CrouchEyeHeight : EyeHeight,Response);
    StepOffsetCm *= 1.-Response;
    LandingOffsetCm *= FMath::Exp(-8.*Dt);
    const double Gait = bGrounded ? FMath::Clamp(TravelCm / (Dt * Walk), 0., 1.) * (1. + .8*Running) : 0.;
    WalkSway = FMath::Lerp(WalkSway,Gait,Response);
    const FVector Eye = Feet + FVector::UpVector*(EyeHeightCm + StepOffsetCm + LandingOffsetCm);
    SetWorldLocation(bDeck ? Pose.TransformPosition(Eye) : Eye);
    SetWorldRotation(FRotator(Pitch,Yaw,0.));
}

void USailingExplorer::GetCameraView(float DeltaTime, FMinimalViewInfo& DesiredView)
{
    Super::GetCameraView(DeltaTime,DesiredView);
    // Keep the water between the swimmer and the near plane visible while
    // passing through a crest. Other cameras retain the project clip distance.
    if (State==ESkipperMode::Swim) DesiredView.PerspectiveNearClipPlane=1.f;
    if ((State!=ESkipperMode::Shore && State!=ESkipperMode::Deck) || WalkSway<.001) return;

    // Keep collision and interaction rays steady. The head dips on each footfall
    // and shifts over the supporting foot once per left/right pair.
    const double Phase = UE_PI*(StepFraction + (Footfall.Sequence&1));
    const double Shift = WalkSway*FMath::Sin(Phase);
    const double Lift = -WalkSway*FMath::Cos(2.*Phase);
    const FVector Right = FRotator(0.,DesiredView.Rotation.Yaw,0.).RotateVector(FVector::RightVector);
    DesiredView.Location += Right*(1.15*Shift);
    DesiredView.Location.Z += 1.45*Lift;
    DesiredView.Rotation.Pitch += .095*WalkSway*FMath::Cos(2.*Phase-.45);
    DesiredView.Rotation.Roll += .22*Shift;
}

void USailingExplorer::Advance(ASailingYachtPawn& Yacht, float Dt)
{
    if (bFrozen) return;
    SinceInjury+=Dt;
    if (Incapacitated())
    {
        AdvanceRecovery(Yacht,Dt);
        UpdateSkipperBody(Yacht);
        return;
    }
    if (SinceInjury>2.2f) Health=FMath::Min(1.f,Health+.03f*Dt);
    if (Traversal!=ETraversal::Packed && State!=ESkipperMode::Shore) PackTraversal();
    if (!Away()) return;
    if (State==ESkipperMode::PierLadder)
    {
        StepPierClimb(Yacht,Dt);
        return;
    }
    if (State==ESkipperMode::PierMantle)
    {
        StepMantle(Yacht,Dt);
        return;
    }
    if (State == ESkipperMode::Gangway)
    {
        StepGangway(Yacht,Dt);
        return;
    }
    if (State == ESkipperMode::JetSki)
    {
        Air = FMath::Min(1.f, Air + Dt * .085f);
        if (const auto* Ski = Ride.Get()) UpdateJetSkiView(*Ski, Dt);
        else Yacht.ToggleExplorer();
        return;
    }
    // Substep jumps and shore contact on long render frames.
    float Remaining = FMath::Min(Dt, .15f);
    while (Remaining > UE_SMALL_NUMBER)
    {
        const float Step = FMath::Min(Remaining, 1.f / 45.f);
        if (State == ESkipperMode::Leap)
            StepLeap(Yacht, Step);
        else if (State == ESkipperMode::Swim)
            StepSwim(Yacht, Step);
        else
            StepWalk(Yacht, Step);
        if (State==ESkipperMode::PierMantle) return;
        Remaining -= Step;
    }
    FVector Eye = GetComponentLocation();
    const bool bSwimming = State == ESkipperMode::Swim;
    const FVector2D XYm = FVector2D(Eye)*.01;
    const double WaterM = bSwimming ? Yacht.RenderedSurfaceHeightM(XYm) : 0.;
    // Wait for the swimmer to emerge before holding the camera above crests.
    // The entry plunge, a hop and a deliberate dive may cross the waterline.
    bSurfaceSwim = bSwimming && bFloating && EntryGlide<=0 && PendingImpact<=0 &&
        (bSurfaceSwim || Eye.Z >= 100.*WaterM+8.);
    if (bSurfaceSwim)
    {
        // The near plane has width and height. Clear the wave around the eye
        // as well as directly beneath it, including when looking down.
        double CrestM = FMath::Max(WaterM,Yacht.SurfaceHeightM(XYm));
        for (double X : {-CameraFootprintM, CameraFootprintM})
        for (double Y : {-CameraFootprintM, CameraFootprintM})
            CrestM = FMath::Max(CrestM, Yacht.RenderedSurfaceHeightM(XYm+FVector2D(X,Y)));
        const double ClearEyeZ = 100.*CrestM+SurfaceClearanceCm;
        if (Eye.Z < ClearEyeZ)
        {
            FVector Rise(0,0,ClearEyeZ-Eye.Z);
            FCollisionQueryParams WaveQuery(SCENE_QUERY_STAT(SailingWaveHeadroom),true);
            WaveQuery.AddIgnoredComponent(Cast<UPrimitiveComponent>(Yacht.GetRootComponent()));
            Eye=SweepBody(*GetWorld(),Eye,Rise,1.,FCollisionShape::MakeSphere(BodyRadius),WaveQuery,false);
            SetWorldLocation(Eye);
            Velocity.Z = FMath::Max(0., Velocity.Z);
        }
    }
    Depth = bSwimming ? FMath::Max(0., WaterM-Eye.Z*.01) : 0.;
    Air = FMath::Clamp(Air + Dt * (Depth > .5f ? -AirConsumptionAtDepth(Depth)/TankScale() : .085f), 0.f, 1.f);
    if (bSwimming && Depth>.5f && Air<=0.f) Injure(.25f*Dt);
    if (bSwimming && Depth > .9f && Air > 0.)
    {
        BreathTime += Dt;
        const float BreathInterval = bSprint ? 2.65f : 4.1f;
        if (BreathTime >= BreathInterval)
        {
            BreathTime -= BreathInterval;
            ++SwimBreaths;
            Yacht.EntryBubbles().Exhale(Yacht, Eye, FRotator(Pitch,Yaw,0), Velocity);
        }
    }
    else BreathTime = 0;
    UpdateSkipperBody(Yacht);
}

void USailingExplorer::CarryOnStreet(const FTransform& From,const FTransform& To)
{
    const FVector Carried=To.TransformPosition(From.InverseTransformPosition(Feet));
    SetWorldLocation(GetComponentLocation()+Carried-Feet);
    Feet=Carried;
}

void USailingExplorer::Jump()
{
    if (State == ESkipperMode::Deck || State == ESkipperMode::Shore)
    {
        if (!bGrounded && EdgeGrace<=0.f)
        {
            if (Velocity.Z<0. && Traversal==ETraversal::Packed) JumpBuffer=.12f;
            return;
        }
        EdgeGrace=JumpBuffer=0.f;
        if (State==ESkipperMode::Shore && !bCrouched && Traversal==ETraversal::Packed) ShoreJumpStartZ=Feet.Z;
        bGrounded = false;
        // A running jump trades vertical lift for forward speed. Keep the
        // actual take-off velocity and the normal gravity on the way down.
        const double Sprint=State==ESkipperMode::Shore ?
            FMath::SmoothStep(WalkSpeedCmS,SprintSpeedCmS,Velocity.Size2D()) : 0.;
        Velocity.Z=FMath::Lerp(426.,318.,Sprint);
        if (const auto* Yacht=Cast<ASailingYachtPawn>(GetOwner()); Yacht && Yacht->Meridian()) Yacht->Meridian()->IslandAudio()->Event(TEXT("Move_Jump"),GetComponentLocation(),.26f);
    }
    else if (State == ESkipperMode::Swim)
    {
        bDivePressedLast = false;
        DuckDiveTime = 0;
        if (bFloating && Depth < .15f && PendingImpact <= 0 && EntryGlide <= 0)
        {
            if (const auto* Yacht=Cast<ASailingYachtPawn>(GetOwner()); Yacht && TryPierMantle(*Yacht)) return;
            Velocity.Z = 260;
            PendingImpact = 230;
            WaterHopTime=.47f;
        }
    }
}

void USailingExplorer::CrouchOrDive(const ASailingYachtPawn& Yacht)
{
    if (State == ESkipperMode::Shore)
    {
        if (Air <= 0 || WaterAt(Yacht, Feet) - Feet.Z <= WadingDepthCm)
        {
            if (bCrouched && !HasHeadroom(Feet,EyeHeight)) return;
            bStandWhenClear=false;
            bCrouched = !bCrouched;
            return;
        }
        EnterWater(Yacht, GetComponentLocation(), FVector::ZeroVector, 0);
    }
    if (State == ESkipperMode::Swim && Air > 0)
    {
        bDivePressedLast = true;
        if (bFloating || Depth < .15f)
        {
            // Start the stroke even if a wave has exposed the eye before buoyancy re-engages.
            DuckDiveTime = DuckDiveSeconds;
            EntryGlide = 0;
            bFloating = false;
            if (PendingImpact <= 0) Velocity.Z = FMath::Min(Velocity.Z, -VerticalSwimSpeedCmS);
        }
    }
}

void USailingExplorer::ToggleTorch()
{
    if (Torch && Away()) Torch->SetVisibility(!Torch->IsVisible());
}
bool USailingExplorer::TorchOn() const
{
    return Torch && Torch->IsVisible();
}

void USailingExplorer::EatRation() { RationTime = Sailing::Cargo::RationSeconds; }
float USailingExplorer::TankScale() const
{
    const auto* Yacht=Cast<ASailingYachtPawn>(GetOwner());
    return Yacht && Yacht->Meridian() && Yacht->Meridian()->PhoneAccount().bExtendedTank ? 1.5f : 1.f;
}

float USailingExplorer::ReserveFraction() const { return Sailing::Cargo::FlaskAir/TankScale(); }
void USailingExplorer::UseReserveAir() { Air=FMath::Min(1.f,Air+ReserveFraction()); }

float USailingExplorer::AirSecondsAtDepth() const
{
    return Air * TankScale() / AirConsumptionAtDepth(Depth);
}

bool USailingExplorer::AtLadder(const ASailingYachtPawn& Yacht) const
{
    const FVector P = Yacht.GetActorTransform().InverseTransformPosition(GetComponentLocation());
    return !Yacht.MooringInProgress() && State == ESkipperMode::Swim && Depth < 1.65f && P.X < -385 && P.X > -800 &&
           FMath::Abs(FMath::Abs(P.Y) - 190) < 169;
}

bool USailingExplorer::AtHelm() const
{
    return State == ESkipperMode::Deck && FVector2D::DistSquared(FVector2D(Feet), {-416., 145.}) < FMath::Square(148.);
}

ASailingJetSki* USailingExplorer::MountedJetSki() const
{
    return Ride.Get();
}

ASailingJetSki* USailingExplorer::VesselUnderfoot(const ASailingYachtPawn& Yacht) const
{
    if (State!=ESkipperMode::Shore || !bGrounded) return nullptr;
    if (const auto* Support=GroundSupport.Get())
        return Cast<ASailingJetSki>(Support->GetOwner());

    FCollisionQueryParams Query(SCENE_QUERY_STAT(VesselUnderfoot),true);
    Query.AddIgnoredComponent(Cast<UPrimitiveComponent>(Yacht.GetRootComponent()));
    const FVector Above(0.,0.,12.);
    FHitResult Floor;
    return GetWorld()->LineTraceSingleByChannel(Floor,Feet+Above,Feet-Above,ECC_Pawn,Query)
        ? Cast<ASailingJetSki>(Floor.GetActor()) : nullptr;
}

ASailingJetSki* USailingExplorer::AimedVessel(const ASailingYachtPawn& Yacht,bool bAboardOnly) const
{
    if (Yacht.MooringInProgress() ||
        (State!=ESkipperMode::Shore && State!=ESkipperMode::Deck && State!=ESkipperMode::Swim)) return nullptr;
    if (bAboardOnly)
    {
        auto* Craft=VesselUnderfoot(Yacht);
        if (Craft && Craft->IsTender() && Craft->CanDismount()) return Craft;
        if (Craft && (Craft->IsMotoryacht() || Craft->IsHarbourLaunch()) &&
            Craft->AimsAtHelm(GetComponentLocation(),GetForwardVector())) return Craft;
        return nullptr;
    }
    const FVector Eye=GetComponentLocation();
    if (State==ESkipperMode::Swim && Eye.Z<WaterAt(Yacht,Eye)-100.) return nullptr;
    ASailingJetSki* Best=nullptr;
    double Distance=UE_DOUBLE_BIG_NUMBER;
    for (ASailingJetSki* Craft : Yacht.JetSkis())
    {
        if (!IsValid(Craft) || (!Craft->IsMotoryacht() && !Craft->IsHarbourLaunch()) ||
            !Craft->AimsAtHelm(Eye,GetForwardVector())) continue;
        const double Range=FVector::DistSquared(Eye,Craft->HelmControl());
        if (Range>=Distance) continue;
        Best=Craft;
        Distance=Range;
    }
    return Best;
}

ASailingJetSki* USailingExplorer::NearbyVessel(const ASailingYachtPawn& Yacht) const
{
    if (Yacht.MooringInProgress()) return nullptr;
    const FVector Eye=GetComponentLocation();
    const bool bSwimming=State==ESkipperMode::Swim;
    const double Water=WaterAt(Yacht,Eye);
    if (bSwimming ? Eye.Z<Water-55. :
        (State!=ESkipperMode::Deck && (State!=ESkipperMode::Shore || !bGrounded))) return nullptr;

    const FVector Foot=State==ESkipperMode::Deck ? Yacht.GetActorTransform().TransformPosition(Feet) : Feet;
    const double Base=bSwimming ? FMath::Max(Water,Eye.Z) : Foot.Z;
    const auto* Aboard=VesselUnderfoot(Yacht);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VesselBoarding),true);
    Query.AddIgnoredComponent(Cast<UPrimitiveComponent>(Yacht.GetRootComponent()));
    const auto& World=*GetWorld();
    ASailingJetSki* Best=nullptr;
    double Nearest=FMath::Square(200.);
    for (ASailingJetSki* Craft : Yacht.JetSkis())
    {
        if (!IsValid(Craft) || Craft==Aboard || !Craft->CanDismount() ||
            (!Craft->IsMotoryacht() && !Craft->IsHarbourLaunch() && !Craft->IsExpedition())) continue;
        FVector Centre,Extent;
        Craft->GetActorBounds(true,Centre,Extent);
        const FVector Delta=(Eye-Centre).GetAbs();
        if (FVector2D((Delta-Extent).ComponentMax(FVector::ZeroVector)).SizeSquared()>Nearest) continue;

        const FVector Hull=Craft->GetActorLocation();
        const FVector Along=Craft->GetActorForwardVector().GetSafeNormal2D();
        if (Craft->IsTender())
        {
            const FVector Local=Craft->GetActorTransform().InverseTransformPositionNoScale(Eye);
            const FVector Edge=Craft->GetActorTransform().TransformPositionNoScale(
                {FMath::Clamp(Local.X,-245.,245.),FMath::Clamp(Local.Y,-85.,85.),100.});
            const double Range=FVector::DistSquaredXY(Eye,Edge);
            if (Range<Nearest && FMath::Abs(Base-Hull.Z)<225.)
            {
                FCollisionQueryParams Path=Query;
                Path.AddIgnoredActor(Craft);
                if (!World.LineTraceTestByChannel(Eye,Edge,ECC_Pawn,Path) &&
                    !World.LineTraceTestByChannel(Eye,Edge,ECC_Visibility,Path))
                {
                    Best=Craft;
                    Nearest=Range;
                }
            }
            continue;
        }
        const double Length=Craft->IsExpedition() ? 1750. : Craft->IsMotoryacht() ? 490. : 290.;
        const double Station=FMath::Clamp(FVector::DotProduct(Eye-Hull,Along),-Length,Length);
        double Deck=Craft->Seat().Z;
        if (Craft->IsMotoryacht())
        {
            FHitResult Cockpit;
            if (!Craft->MotoryachtDeckFooting(Cockpit)) continue;
            Deck=Cockpit.ImpactPoint.Z;
        }
        else if (Craft->IsExpedition()) Deck=Hull.Z+219.;

        const double Highest=FMath::Min(Base+163.,Deck+58.);
        const double Lowest=FMath::Max(Base-125.,Deck-95.);
        if (Highest<=Lowest || FMath::Abs(Hull.Z-Base)>650.) continue;

        TInlineComponentArray<UPrimitiveComponent*> Parts(Craft);
        for (double Offset : {0.,-55.,55.})
        {
            const FVector Centreline=Hull+Along*FMath::Clamp(Station+Offset,-Length,Length);
            const FVector In=(Centreline-Eye).GetSafeNormal2D();
            for (const double Level : {Deck-24.,Deck-63.,Hull.Z+28.})
            {
                const FVector From(Eye.X,Eye.Y,Level), To(Centreline.X,Centreline.Y,Level);
                double SideDistance=Nearest;
                TOptional<FVector> Side;
                // Trace this hull first so a pier floor below the player does not
                // hide the edge. The approach above the edge uses world collision.
                for (auto* Part : Parts)
                {
                    FHitResult Contact;
                    if (Part->GetCollisionResponseToChannel(ECC_Pawn)!=ECR_Block ||
                        !Part->IsQueryCollisionEnabled() || !Part->LineTraceComponent(Contact,From,To,Query) ||
                        Contact.bStartPenetrating || FMath::Abs(Contact.ImpactNormal.Z)>.82) continue;
                    const double Range=FVector::DistSquaredXY(Eye,Contact.ImpactPoint);
                    if (Range<SideDistance)
                    {
                        SideDistance=Range;
                        Side=Contact.ImpactPoint;
                    }
                }
                if (!Side) continue;

                // Find walkable space just inside the rim and a clear approach
                // to it. Trace both channels for solid and visibility-only rails.
                for (double Inset : {40.,68.,95.})
                {
                    const FVector Inside=*Side+In*Inset;
                    FHitResult Surface;
                    if (!World.LineTraceSingleByChannel(Surface,{Inside.X,Inside.Y,Highest},{Inside.X,Inside.Y,Lowest},
                        ECC_Pawn,Query) || Surface.GetActor()!=Craft || Surface.ImpactNormal.Z<WalkableFloorZ) continue;
                    const FVector Land=Surface.ImpactPoint;
                    const FVector Entry=Land+FVector(0.,0.,48.);
                    const FVector Approach(Eye.X,Eye.Y,Base+65.);
                    FVector Outside=*Side-In*24.;
                    Outside.Z=Entry.Z;
                    const FCollisionShape Clearance=FCollisionShape::MakeSphere(14.);
                    const auto Blocked=[&](ECollisionChannel Channel)
                    {
                        return World.LineTraceTestByChannel(Eye,Outside,Channel,Query) ||
                            World.SweepTestByChannel(Approach,Outside,FQuat::Identity,Channel,Clearance,Query) ||
                            World.SweepTestByChannel(Outside,Entry,FQuat::Identity,Channel,Clearance,Query);
                    };
                    if (Blocked(ECC_Pawn) || Blocked(ECC_Visibility) ||
                        World.OverlapBlockingTestByChannel(Land+FVector(0.,0.,60.),FQuat::Identity,ECC_Pawn,
                            FCollisionShape::MakeCapsule(BodyRadius,55.),Query)) continue;

                    Nearest=SideDistance;
                    Best=Craft;
                    break;
                }
            }
        }
    }
    return Best;
}

ASailingJetSki* USailingExplorer::NearbyJetSki(const ASailingYachtPawn& Yacht) const
{
    const FVector Eye = GetComponentLocation();
    const bool bAtSurface = State == ESkipperMode::Swim && Eye.Z >= WaterAt(Yacht, Eye) - 100.;
    if (State == ESkipperMode::Shore || State == ESkipperMode::Deck || bAtSurface)
    {
        const FCollisionQueryParams Query(SCENE_QUERY_STAT(JetSkiBoard), true, &Yacht);
        ASailingJetSki* Closest = nullptr;
        double Distance = FMath::Square(480.);
        for (ASailingJetSki* Ski : Yacht.JetSkis())
        {
            if (!IsValid(Ski) || Ski->IsMotoryacht() || Ski->IsHarbourLaunch() || Ski->IsExpedition() ||
                !Ski->CanDismount()) continue;
            const FVector Seat = Ski->Seat();
            const double Reach = FVector::DistSquaredXY(Eye, Seat);
            if (Reach >= Distance || FMath::Abs(Eye.Z - Seat.Z) > 375. ||
                GetWorld()->LineTraceTestByChannel(Eye, Seat + FVector(0,0,45), ECC_Visibility, Query)) continue;
            Distance = Reach;
            Closest = Ski;
        }
        return Closest;
    }
    return nullptr;
}

void USailingExplorer::MountJetSki(ASailingJetSki& Ski)
{
    Ride = &Ski;
    State = ESkipperMode::JetSki;
    Ski.SetRidden(true);
    RideHeight = Ski.Seat().Z + 85.;
    RidePitch = RideRoll = 0.;
    ClearInput();
    if (Torch) Torch->SetVisibility(false);
    Velocity = FVector::ZeroVector;
    PendingImpact = EntryGlide = Depth = 0;
    RecenterJetSkiView();
}

void USailingExplorer::RecenterJetSkiView()
{
    if (const auto* Ski = Ride.Get())
    {
        Yaw = 0.;
        Pitch = -12.;
        UpdateJetSkiView(*Ski);
    }
}

void USailingExplorer::UpdateJetSkiView(const ASailingJetSki& Ski, float Dt)
{
    const FRotator Hull = Ski.GetActorRotation();
    FVector Eye = Ski.Seat();
    // Keep the seat directly under the rider in a turn. Knees absorb heave
    // and the rider stabilises the horizon independently of the hull.
    const double Height = Eye.Z + 85.;
    RideHeight = Dt > 0 ? FMath::Lerp(RideHeight, Height, 1. - FMath::Exp(-3.2 * Dt)) : Height;
    Eye.Z = FMath::Clamp(RideHeight, Height - 32., Height + 32.);
    const double Lean = Dt > 0 ? 1. - FMath::Exp(-2.6 * Dt) : 1.;
    RidePitch = FMath::Lerp(RidePitch, .12 * Hull.Pitch, Lean);
    RideRoll = FMath::Lerp(RideRoll, .22 * Ski.Drive().BankDegrees, Lean);
    SetWorldLocationAndRotation(Eye, FRotator(Pitch + RidePitch, Hull.Yaw+(bRearLook ? 180. : Yaw), RideRoll));
    SetFieldOfView(84.f + 10.f * Ski.Drive().Planing());
}

void USailingExplorer::Arrive(const ASailingYachtPawn& Yacht, FVector Point, bool bWalking)
{
    if (State==ESkipperMode::RoadCar) Yaw=FRotator::NormalizeAxis(Yaw+RoadHeading);
    FoldClimbingArms();
    PrepareFooting();
    ClearInput();
    if (auto* Ski = MountedJetSki())
    {
        Ski->Arrive(Yacht,FVector2D(Point)*.01);
        UpdateJetSkiView(*Ski);
    }
    else if (bWalking)
    {
        SetFieldOfView(83.f);
        State = ESkipperMode::Shore;
        StandAt(Point,FVector::ZeroVector);
        Depth = 0;
        SetWorldLocation(Point + FVector(0,0,EyeHeight));
    }
    else
    {
        EnterWater(Yacht,Point + FVector(0,0,24.),FVector::ZeroVector,0.);
        Depth = 0;
    }
}

TOptional<FVector> USailingExplorer::ClearPierFooting(const ASailingYachtPawn& Yacht, FVector Point) const
{
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(MooringPierFooting), true, GetOwner());
    const FVector Above(0.,0.,36.);
    FHitResult Floor;
    if (!GetWorld()->LineTraceSingleByChannel(Floor, Point + Above, Point - Above, ECC_Visibility, Query) ||
        Floor.ImpactNormal.Z < .85 || !Floor.GetComponent() ||
        !Floor.GetComponent()->ComponentHasTag(TEXT("ClimbablePierDeck"))) return {};
    const FVector FeetOnPier = Floor.ImpactPoint;
    if (FeetOnPier.Z <= 100. * Yacht.SurfaceHeightM(FVector2D(FeetOnPier) * .01)) return {};

    const double Height = EyeHeight + CrownAboveEyeCm;
    if (GetWorld()->OverlapBlockingTestByChannel(FeetOnPier + FVector(0.,0.,(Height + 2.) * .5), FQuat::Identity,
        ECC_Pawn, FCollisionShape::MakeCapsule(BodyRadius, (Height - 2.) * .5), Query)) return {};
    return FeetOnPier;
}

TOptional<FVector> USailingExplorer::PierLanding(const ASailingYachtPawn& Yacht, int32 Berth, FVector2D FromM) const
{
    using namespace Sailing::Meridian;
    const FVector2D Near=PierFootingM(Berth,FromM);
    const FVector2D Head=OriginM+Sailing::Islands::Cays()[Berth].Pier();
    // Try the closest boards first. Rails, bollards and other boats can block a spot.
    for (const FVector2D& Centre : {Near,Head})
        for (double Offset : {0.,-.8,.8,-1.6,1.6,-3.,3.,-5.,5.,-8.,8.})
            for (FVector2D Axis : {FVector2D(1.,0.),FVector2D(0.,1.)})
            {
                const FVector2D P=Centre+Axis*Offset;
                if (const auto Landing=ClearPierFooting(Yacht,FVector(P,VisitorDeckM)*100.)) return Landing;
                if (Offset==0.) break;
            }
    return {};
}

int32 USailingExplorer::RiddenPier() const
{
    const auto* Ski=Ride.Get();
    return Ski ? Sailing::Meridian::NearbyPier(FVector2D(Ski->GetActorLocation())*.01,
        Ski->IsExpedition() ? 24. : 12.) : INDEX_NONE;
}

void USailingExplorer::StepOffAtPier(const ASailingYachtPawn& Yacht, FVector Point)
{
    auto* Craft=Ride.Get();
    const FVector Vessel=Craft ? Craft->GetActorLocation() : Yacht.GetActorLocation();
    if (Craft)
    {
        Craft->SetRidden(false);
        Ride.Reset();
    }
    Arrive(Yacht, Point, true);
    Yaw = (Vessel - Point).Rotation().Yaw;
    Pitch = -4.;
    bRearLook = bFrozen = false;
    SetWorldRotation(FRotator(Pitch, Yaw, 0.));
    SetActive(true);
}

void USailingExplorer::BoardAtHelm(const ASailingYachtPawn& Yacht)
{
    PrepareFooting();
    ClearInput();
    const bool bPortSide=Yacht.ReadHelm().Mooring.Active() && Yacht.ReadHelm().Mooring.Bow.X<0;
    FVector Local(-445,bPortSide ? -199. : 199.,130.);
    Local.Z=Yacht.DeckFloor(Local,220);
    State=ESkipperMode::Deck;
    Yaw=Yacht.GetActorRotation().Yaw;
    Pitch=0;
    StandAt(Local,FVector::ZeroVector);
    Depth=0;
    SetFieldOfView(83.f);
    SetWorldLocationAndRotation(Yacht.GetActorTransform().TransformPosition(Feet)+FVector(0,0,EyeHeight),FRotator(0,Yaw,0));
    SetActive(true);
}

bool USailingExplorer::StartGangway(const ASailingYachtPawn& Yacht, FVector DeckFeet, FVector PierFeet, bool bAshore)
{
    const FVector Deck=Yacht.GetActorTransform().TransformPosition(DeckFeet);
    const FVector From=bAshore ? Deck : PierFeet;
    const FVector To=bAshore ? PierFeet : Deck;
    if (FVector::DistSquared(GetComponentLocation()-FVector(0,0,EyeHeight),From)>FMath::Square(155.) ||
        FVector::DistSquared2D(From,To)>FMath::Square(180.) || FMath::Abs(From.Z-To.Z)>105. ||
        FMath::Abs(From.Z-To.Z)>FVector::Dist2D(From,To)*1.05) return false;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianGangway),true,&Yacht);
    if (GetWorld()->SweepTestByChannel(From+FVector(0,0,90),To+FVector(0,0,90),FQuat::Identity,ECC_Pawn,
        FCollisionShape::MakeCapsule(28.,82.),Query)) return false;
    GangwayDeck=DeckFeet; GangwayPier=PierFeet;
    GangwaySeconds=0; bGangwayAshore=bAshore;
    State=ESkipperMode::Gangway;
    ClearInput();
    return true;
}

void USailingExplorer::StepGangway(const ASailingYachtPawn& Yacht, float Dt)
{
    const FVector Deck=Yacht.GetActorTransform().TransformPosition(GangwayDeck);
    const auto& Lines=Yacht.ReadHelm().Mooring;
    const FVector Pier=GangwayPier;
    const bool bSafe=Lines.Active() && FMath::Abs(Deck.Z-Pier.Z)<=115. && FVector::DistSquared2D(Deck,Pier)<=FMath::Square(195.);
    GangwaySeconds+=Dt;
    const double Progress=FMath::SmoothStep(0.,.48,double(GangwaySeconds));
    const FVector From=bGangwayAshore ? Deck : Pier, To=bGangwayAshore ? Pier : Deck;
    SetWorldLocation(FMath::Lerp(From,To,bSafe ? Progress : 0.)+FVector(0,0,EyeHeight));
    if (bSafe && Progress<1.) return;
    const bool bShore=bSafe ? bGangwayAshore : !bGangwayAshore;
    State=bShore ? ESkipperMode::Shore : ESkipperMode::Deck;
    StandAt(bShore ? Pier : GangwayDeck,FVector::ZeroVector);
}

void USailingExplorer::CarryOnDeck(const FTransform& From,const FTransform& To)
{
    if (State!=ESkipperMode::Shore) return;
    const FVector Point=To.TransformPositionNoScale(From.InverseTransformPositionNoScale(Feet));
    AddWorldOffset(Point-Feet);
    Feet=Point;
    Yaw=FRotator::NormalizeAxis(Yaw+FMath::FindDeltaAngleDegrees(From.Rotator().Yaw,To.Rotator().Yaw));
}

void USailingExplorer::DriveView(FVector CarFloor, double CarHeading)
{
    if (State!=ESkipperMode::RoadCar)
    {
        State=ESkipperMode::RoadCar;
        Pitch=-11.;
        Yaw=0.;
    }
    RoadHeading=CarHeading;
    Depth=0;
    const double ViewHeading=CarHeading+(bRearLook ? 180. : Yaw);
    const FRotator View(Pitch,ViewHeading,0.);
    const FVector Desired=CarFloor-FRotator(0,ViewHeading,0).Vector()*490.+FVector(0,0,265);
    FHitResult Block;
    const FVector Seat=CarFloor+FVector(0,0,170);
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianCarCamera),true,GetOwner());
    const bool bHit=GetWorld()->SweepSingleByChannel(Block,Seat,Desired,FQuat::Identity,ECC_Camera,
        FCollisionShape::MakeSphere(18.),Query);
    SetWorldLocationAndRotation(bHit ? Block.Location : Desired,View);
    SetFieldOfView(81.f);
}

void USailingExplorer::SurveyView(FVector Lens, double Heading, float WaterDepth)
{
    if (State!=ESkipperMode::SurveyCraft)
    {
        SurveyOperatorMode=State;
        SurveyOperatorView=FRotator(Pitch,Yaw,0);
        State=ESkipperMode::SurveyCraft;
        ClearInput();
        Yaw=0;
        Pitch=-9;
        SetFieldOfView(78.f);
    }
    Depth=WaterDepth;
    SetWorldLocationAndRotation(Lens,FRotator(Pitch,Heading+(bRearLook ? 180. : Yaw),0));
}

void USailingExplorer::ReturnFromSurvey(const ASailingYachtPawn& Yacht)
{
    if (State!=ESkipperMode::SurveyCraft) return;
    State=SurveyOperatorMode;
    ClearInput();
    Pitch=SurveyOperatorView.Pitch;
    Yaw=SurveyOperatorView.Yaw;
    const FVector Position=State==ESkipperMode::Deck ? Yacht.GetActorTransform().TransformPosition(Feet) : Feet;
    SetWorldLocationAndRotation(Position+FVector(0,0,EyeHeight),SurveyOperatorView);
    SetFieldOfView(83.f);
    Depth=0;
}

void USailingExplorer::DismountJetSki(const ASailingYachtPawn& Yacht, ASailingJetSki& Ski)
{
    if (!Ski.CanDismount()) return;
    if (Ski.IsMotoryacht() && !Ski.IsTender())
    {
        FHitResult Floor;
        if (!Ski.MotoryachtDeckFooting(Floor)) return;
        const bool bStand=HasHeadroom(Floor.ImpactPoint,EyeHeight);
        if (!bStand && !HasHeadroom(Floor.ImpactPoint,CrouchEyeHeight)) return;
        Ski.SetRidden(false);
        Ride.Reset();
        ClearInput();
        Yaw=FRotator::NormalizeAxis(Yaw+Ski.GetActorRotation().Yaw);
        State=ESkipperMode::Shore;
        StandAt(Floor.ImpactPoint,FVector::ZeroVector);
        GroundSupport=Floor.GetComponent();
        bCrouched=!bStand;
        bStandWhenClear=bCrouched;
        EyeHeightCm=bStand ? EyeHeight : CrouchEyeHeight;
        SetFieldOfView(83.f);
        SetWorldLocationAndRotation(Feet+FVector(0,0,EyeHeightCm),FRotator(Pitch,Yaw,0));
        return;
    }
    if (Ski.IsExpedition())
    {
        Ski.SetRidden(false);
        Ride.Reset();
        Yaw=FRotator::NormalizeAxis(Yaw+Ski.GetActorRotation().Yaw);
        Arrive(Yacht,Ski.GetActorTransform().TransformPositionNoScale({274.,-92.,367.}),true);
        SetWorldRotation(FRotator(Pitch,Yaw,0));
        return;
    }
    const bool bLaunch = Ski.IsHarbourLaunch() || Ski.IsTender();
    const FVector Seat = Ski.Seat();
    const FVector Side = Ski.GetActorRightVector().GetSafeNormal2D();
    const FVector Aft = -Ski.GetActorForwardVector().GetSafeNormal2D();
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(JetSkiDismount), true, &Ski);
    struct FLanding
    {
        FVector Eye;
        double Bed;
        bool bCanStand;
    };
    TOptional<FLanding> Landing;
    for (const FVector& Direction : {Side, -Side, Aft})
    {
        FVector Point = Seat + Direction * (bLaunch ? 246. : 183.);
        const double Water = WaterAt(Yacht, Point);
        FHitResult Support;
        const double Bed = GroundAt(Point, Water + 240., &Support);
        // The aft probe can still be over the launch's own stern.
        if (Support.GetActor()==&Ski || Bed > Water + (bLaunch ? 130. : 52.)) continue;
        const bool bCanStand = Bed >= Water - WadingDepthCm;
        Point.Z = bCanStand ? Bed + EyeHeight : Water + FloatingEyeCm;
        if (GetWorld()->SweepTestByChannel(Seat, Point, FQuat::Identity, ECC_Pawn,
            FCollisionShape::MakeSphere(18.), Query)) continue;

        // The launch can reach a pier on either side. Keep the first water exit as a fallback.
        if (!Landing || bCanStand) Landing = FLanding{Point, Bed, bCanStand};
        if (!bLaunch || bCanStand) break;
    }
    if (!Landing) return;

    Ski.SetRidden(false);
    Ride.Reset();
    ClearInput();
    Velocity = FVector::ZeroVector;
    Yaw = FRotator::NormalizeAxis(Yaw + Ski.GetActorRotation().Yaw);
    SetFieldOfView(83.f);
    const FVector& Point = Landing->Eye;
    SetWorldLocationAndRotation(Point, FRotator(Pitch, Yaw, 0));
    if (Landing->bCanStand)
    {
        State = ESkipperMode::Shore;
        StandAt({Point.X, Point.Y, Landing->Bed}, FVector::ZeroVector);
    }
    else EnterWater(Yacht, Point, FVector::ZeroVector, 0);
}

FString USailingExplorer::Prompt(const ASailingYachtPawn& Yacht) const
{
    if (State==ESkipperMode::PierLadder || State==ESkipperMode::PierMantle) return {};
    if (RiddenPier()!=INDEX_NONE) return TEXT("E   Step ashore");
    const FPickup Pickup = FindPickup(Yacht);
    if (Pickup.Crab)
        return *Pickup.Crab == ESailingCrab::Shore ? TEXT("E   Collect shore crab") : TEXT("E   Collect seabed crab");
    if (Pickup.Index != INDEX_NONE) return Sailing::Localization::Format(TEXT("E   Collect {0}"),
        {Sailing::Localization::String(Sailing::Cargo::Get(Pickup.Item).Name)});
    if (AimedVessel(Yacht,true)) return TEXT("E   Take the helm");
    if (auto* City=Yacht.Meridian())
        if (FString Text=City->ExplorerPrompt(Yacht); !Text.IsEmpty()) return Text;
    if (const auto* Ski=Ride.Get()) return Ski->CanDismount() ? TEXT("E   Dismount") : TEXT("Slow down to dismount");
    if (AtLadder(Yacht)) return TEXT("E   Climb aboard");
    if (AtHelm() && !Yacht.MooringInProgress()) return TEXT("E   Take the helm");
    if (!Yacht.MooringInProgress())
    {
        if (const auto* Aboard=VesselUnderfoot(Yacht); Aboard && Aboard->IsExpedition() &&
            Aboard->CanDismount() && FVector::DistSquared(GetComponentLocation(),Aboard->Seat())<FMath::Square(230.))
            return TEXT("E   Take the expedition helm");
        if (const auto* Vessel=NearbyVessel(Yacht))
        {
            if (Vessel->IsTender()) return TEXT("E   Take the helm");
            return FCString::Stricmp(Sailing::Localization::ActiveLanguage().Code,TEXT("ru"))==0 ?
                TEXT("E   Сесть в транспорт") : TEXT("E   Board vessel");
        }
        if (NearbyJetSki(Yacht)) return TEXT("Press E to ride the jet ski");
    }
    return {};
}

USailingExplorer::FPickup USailingExplorer::FindPickup(const ASailingYachtPawn& Yacht) const
{
    using namespace Sailing::Cargo;
    const bool bShore = State == ESkipperMode::Shore;
    if (!bShore && State != ESkipperMode::Swim) return {};
    const FVector Eye=GetComponentLocation();
    int32 Width=0,Height=0;
    if (const auto* Player=Yacht.GetController<APlayerController>()) Player->GetViewportSize(Width,Height);
    const double Aspect=Width>0 && Height>0 ? double(Width)/Height : 16./9.;
    const Sailing::FPickupAim Aim{Eye,GetForwardVector(),bShore ? Feet : Eye,
        FMath::Tan(FMath::DegreesToRadians(FieldOfView*.5)),Aspect};

    ESailingCrab Kind = ESailingCrab::Shore;
    const auto Catch = !bShore || bGrounded ? Yacht.Crabs().Target(Aim,Kind) : Sailing::FPickupTarget{};
    const auto Find=Yacht.Finds().Target(Aim,bShore);
    if (Catch.IsCloserToAimThan(Find))
        return {Kind == ESailingCrab::Shore ? EItem::ShoreCrab : EItem::SeabedCrab, Catch.Index, Kind};
    if (Find.Index != INDEX_NONE) return {Yacht.Finds().ItemAt(Find.Index), Find.Index, {}};
    return {};
}

TOptional<FString> USailingExplorer::CollectPickup(ASailingYachtPawn& Yacht,USailingWallet& Wallet)
{
    if (Incapacitated()) return {};
    if (const FPickup Pickup=FindPickup(Yacht); Pickup.Index!=INDEX_NONE)
    {
        using namespace Sailing::Cargo;
        if (Wallet.RoomFor(Pickup.Item)==INDEX_NONE) return FString(TEXT("Inventory full"));
        int32 Credits=0;
        if (Pickup.Crab)
        {
            // The hit came from the live crab pool on this game thread. Save the reward before hiding it.
            if (auto* Island=Yacht.Meridian())
            {
                if (!Island->CollectFieldFind(Wallet,Pickup.Item,nullptr,Credits)) return FString();
            }
            else if (!Wallet.AddCrab(*Pickup.Crab)) return FString();
            Yacht.Crabs().Collect(Pickup.Index);
        }
        else if (!Yacht.Finds().Collect(Pickup.Index,Wallet,&Credits)) return FString();
        const auto Name=Sailing::Localization::String(Get(Pickup.Item).Name);
        if (const auto* Island=Yacht.Meridian())
        {
            const auto& Account=Island->PhoneAccount();
            const int32 Count=FPlatformMath::CountBits(Account.SampleBatch);
            if (!Count && Credits)
                return Sailing::Localization::Format(TEXT("{0} · Trio complete · +{1} credits"),{Name,Credits});
            if (Count)
                return Credits ? Sailing::Localization::Format(TEXT("{0} · +{1} credits · Samples {2}/3"),{Name,Credits,Count}) :
                    Sailing::Localization::Format(TEXT("{0} · Samples {1}/3 · Find a different type"),{Name,Count});
        }
        return Sailing::Localization::Format(TEXT("Collected: {0}"),{Name});
    }
    return {};
}

FString USailingExplorer::Interact(ASailingYachtPawn& Yacht, USailingWallet& Wallet)
{
    if (Incapacitated() || State==ESkipperMode::PierLadder || State==ESkipperMode::PierMantle) return {};
    if (const int32 Pier=RiddenPier(); Pier!=INDEX_NONE)
    {
        const auto Landing=PierLanding(Yacht,Pier,FVector2D(Ride->GetActorLocation())*.01);
        if (!Landing) return TEXT("The landing is obstructed");
        StepOffAtPier(Yacht,*Landing);
        return {};
    }
    if (auto Collected=CollectPickup(Yacht,Wallet)) return MoveTemp(*Collected);
    if (auto* Craft=AimedVessel(Yacht,true)) { MountJetSki(*Craft); return {}; }
    FString Notice;
    if (auto* City=Yacht.Meridian())
    {
        if (City->ExplorerAction(Yacht,Wallet,Notice)) return Notice;
        if (!City->ExplorerPrompt(Yacht).IsEmpty()) return {};
    }
    if (auto* Ski = Ride.Get())
    {
        DismountJetSki(Yacht, *Ski);
        return {};
    }
    if (AtHelm())
    {
        Yacht.ToggleExplorer();
        return {};
    }
    if (!AtLadder(Yacht))
    {
        if (Yacht.MooringInProgress()) return {};
        if (auto* Aboard=VesselUnderfoot(Yacht); Aboard && Aboard->IsExpedition() && Aboard->CanDismount() &&
            FVector::DistSquared(GetComponentLocation(),Aboard->Seat())<FMath::Square(230.)) MountJetSki(*Aboard);
        else if (auto* Craft=NearbyVessel(Yacht)) MountJetSki(*Craft);
        else if (auto* Ski=NearbyJetSki(Yacht)) MountJetSki(*Ski);
        return {};
    }
    const FVector Local = Yacht.GetActorTransform().InverseTransformPosition(GetComponentLocation());
    // The clear stair treads run outboard of the aft cockpit coaming.
    FVector LadderFeet(-506, Local.Y < 0 ? -229 : 229, 70);
    LadderFeet.Z = Yacht.DeckFloor(LadderFeet, 115);
    StandAt(LadderFeet, FVector::ZeroVector);
    State = ESkipperMode::Deck;
    Yaw = Yacht.GetActorRotation().Yaw;
    Pitch = -4;
    SetWorldLocationAndRotation(Yacht.GetActorTransform().TransformPosition(Feet + FVector::UpVector * EyeHeight),
                                FRotator(Pitch, Yaw, 0));
    return {};
}
