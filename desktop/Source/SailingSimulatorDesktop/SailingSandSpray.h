#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"
#include "SailingSand.h"
#include "SailingSandSpray.generated.h"
// The loose grains and moving ground share the input clock.
UCLASS(Transient)
class USailingSandSpray final : public UProceduralMeshComponent
{
    GENERATED_BODY()
public:
    explicit USailingSandSpray(const FObjectInitializer& ObjectInitializer);
    void Toss(UProceduralMeshComponent& Ground,FVector Eye,FVector Start,FVector Landing,
              Sailing::Sand::FTransfer&& Transfer);
    const Sailing::Sand::FStroke& Stroke() const { return Motion.Stroke; }
    bool Advance(double Dt);
    void Finish();

private:
    struct FClump
    {
        FVector LocalLip, Origin, End, Roll;
        double Radius, Delay, Flight, Spin, Drag, Bounce;
    };
    static constexpr int32 Count=168;
    FClump Clumps[Count];
    Sailing::Sand::FTransfer Motion;
    TWeakObjectPtr<UProceduralMeshComponent> Terrain;
    TArray<FVector> Positions,Normals,GroundPositions;
    FRandomStream Random{243157};
    double Age=0., FirstImpact=0., Settled=0.;
    double Height(const Sailing::Sand::FColumn& C,double Time) const;
    void BuildGrains();
    void AdvanceSurface(double Previous);
    void AdvanceGrains(double Previous);
};
