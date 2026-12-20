#include "SailingHullComponent.h"

#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodySetup.h"
#include "SailingShoreGuard.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr double RadiusCm=Sailing::PontoonRadiusM*100.;
constexpr double HalfLengthCm=Sailing::HullHalfLengthM*100.;
constexpr double HalfBeamCm=Sailing::HullHalfBeamM*100.;
constexpr double DeckTopCm=76.;
}

USailingHullComponent::USailingHullComponent()
{
    SetCollisionProfileName(TEXT("PhysicsActor"));
    SetGenerateOverlapEvents(false);
    SetCanEverAffectNavigation(false);
    static ConstructorHelpers::FObjectFinder<UPhysicalMaterial> Gelcoat(TEXT("/Game/Coastal/Physics/PM_Gelcoat"));
    Skin=Gelcoat.Object;
    BodyInstance.bUseCCD=true;
    BodyInstance.SetPositionSolverIterationCount(8);
    BodyInstance.SetVelocitySolverIterationCount(2);
    BodyInstance.SetMaxDepenetrationVelocity(150.f);
    // The separated pontoons already include the beam's contribution to roll
    // inertia. Retain the added water inertia and the low load in both hulls.
    BodyInstance.InertiaTensorScale=FVector(1.12,1.42,1.);
    BodyInstance.COMNudge=FVector(0.,0.,-30.);
    BodyInstance.SetMassOverride(Sailing::MassKg);
    // Residual mechanical damping only. Water-relative drag lives in CalculateLoads.
    SetLinearDamping(.002f);
    SetAngularDamping(.025f);
}

void USailingHullComponent::UpdateBodySetup()
{
    if (ShapeBodySetup) return;
    ShapeBodySetup=NewObject<UBodySetup>(this,NAME_None,RF_Transient);
    ShapeBodySetup->PhysMaterial=Skin;
    ShapeBodySetup->bNeverNeedsCookedCollisionData=true;
    ShapeBodySetup->CollisionTraceFlag=CTF_UseSimpleAsComplex;
    auto& Shapes=ShapeBodySetup->AggGeom;
    for (double Side : {-1.,1.})
    {
        FKSphylElem& Float=Shapes.SphylElems.AddDefaulted_GetRef();
        Float.Center=FVector(0.,Side*(HalfBeamCm-RadiusCm),0.);
        Float.Rotation=FRotator(90.,0.,0.);
        Float.Radius=RadiusCm;
        Float.Length=2.*(HalfLengthCm-RadiusCm);
    }
    FKBoxElem& Bridge=Shapes.BoxElems.AddDefaulted_GetRef();
    Bridge.Center=FVector(-94.,0.,66.);
    Bridge.X=620.;
    Bridge.Y=422.;
    Bridge.Z=20.;
    // The load and COM include the bridge. Its off-centre contact proxy
    // must not move the waterline reference used by the async wave solver.
    Bridge.SetContributeToMass(false);
}

FVector USailingHullComponent::EnvelopeCm() const
{
    return FVector(HalfLengthCm,HalfBeamCm,DeckTopCm)*GetComponentScale().GetAbs();
}

FBoxSphereBounds USailingHullComponent::CalcBounds(const FTransform& LocalToWorld) const
{
    const FVector Extent(HalfLengthCm,HalfBeamCm,DeckTopCm);
    return FBoxSphereBounds(FVector::ZeroVector,Extent,Extent.Size()).TransformBy(LocalToWorld);
}

FCollisionShape USailingHullComponent::GetCollisionShape(float Inflation) const
{
    // Placement queries and mooring route sweeps require a conservative single shape.
    return FCollisionShape::MakeBox((EnvelopeCm()+FVector(Inflation)).ComponentMax(FVector::ZeroVector));
}
