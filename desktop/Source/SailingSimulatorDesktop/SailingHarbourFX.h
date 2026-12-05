#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"
#include "SailingHarbourFX.generated.h"

class ASailingYachtPawn;
class ASailingWeather;
class UPointLightComponent;
class USailingPlume;

namespace Sailing::Meridian
{
inline const FVector2D Chimneys[]={{-79.,-296.},{74.,-300.}};
inline const FVector2D Braziers[]={{-268.3,-88.4},{202.,44.}};
inline const FVector2D WeldingBench(-339.8,-217.8);
}

UCLASS()
class USailingHarbourFX final : public UProceduralMeshComponent
{
    GENERATED_BODY()
public:
    void Prepare();
    void Advance(const ASailingYachtPawn& Yacht,const ASailingWeather& Weather,float Seconds);
    void WheelTrail(FVector WorldCm,FVector Heading,double Speed,bool bLoose,float Seconds);
    void Exhaust(USceneComponent& Vehicle,FVector Tailpipe,FVector Heading,double Speed,float Seconds);
    void RotorWash(FVector ContactCm,double ClearanceM,bool bWater,float Seconds);
    int32 VisibleParticles() const { return DrawOrder.Num(); }
    float WeldingPower() const { return ArcPower; }
private:
    enum class EKind : uint8 { Smoke, Dust, Spray, Flame, Spark, RainRing, Arc };
    struct FParticle
    {
        EKind Kind=EKind::Smoke;
        FVector Position=FVector::ZeroVector, Velocity=FVector::ZeroVector;
        float Age=0, Lifetime=0, Radius=0, Height=0, Alpha=0, Seed=0;
    };
    void Emit(EKind Kind,FVector Position,FVector Velocity,float Lifetime,float Radius,float Height,float Alpha);
    void Machinery(double Dt);
    void Fires(double Dt);
    void Surf(const ASailingYachtPawn& Yacht);
    void RainHits(const ASailingYachtPawn& Yacht,double Dt);
    void Draw(const FRotator& View,float Dt);
    UPointLightComponent* Lamp(FVector Position,FLinearColor Color,float Range);

    static constexpr int32 Capacity=560;
    TArray<FParticle> Particles;
    TArray<int32> DrawOrder;
    TArray<FVector> Vertices;
    TArray<FVector2D> UVs;
    TArray<FLinearColor> Colors;
    UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> Lights;
    UPROPERTY() TObjectPtr<USailingPlume> ExhaustVolume;
    FVector Stack[2], Fire[2], Weld, Eye, Wind;
    double Time=0, StackDebt[2]={}, FireDebt[2]={}, WeldDebt=0, RainDebt=0, NextSurf=0;
    double LastWave[2]={}, LastSplash[2]={-10.,-10.};
    int32 Cursor=0,Limit=Capacity;
    float Rain=0, Film=0, Night=0, Quality=1, ArcPower=0;
    bool bNear=false;
    FRandomStream Random{935171};
};
