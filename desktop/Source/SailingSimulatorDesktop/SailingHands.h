#pragma once

#include "CoreMinimal.h"

class UProceduralMeshComponent;

namespace Sailing::Hands
{
struct FRing { FVector Center; double Width, Depth; FColor Dye=FColor::White; };

// The same cuff, palm, finger joints and nail beds for both hands and all grips.
// Points and radii are in centimetres, in the local frame of the object being held.
struct FThumbPose
{
    FVector Base,Knuckle,Joint,Pad,Tip;
    double Slide=0.;
};
FThumbPose PhoneThumb(FVector Contact,double Reach);

struct FSurface
{
    static constexpr int32 SleeveSides=40;
    TArray<FVector> Vertices,Normals;
    TArray<FVector2D> UV;
    TArray<FColor> Colors;
    TArray<int32> Faces;
    int32 Fingers=0;

    void Loft(TConstArrayView<FRing> Path,FVector Across,int32 Sides,FColor Color=FColor::White);
    void Rod(FVector A,FVector B,double Radius,FVector Across);

    void Apply(UProceduralMeshComponent& Mesh,int32 Slot,bool bCollide=false) const;
    struct FDigit { FVector A, B, C, D, Across; };
    void Sleeve(FVector Shoulder,FVector Elbow,FVector Wrist,FVector Across);
    void Arm(FVector Shoulder,FVector Elbow,FVector Wrist,FVector Across,
             const FDigit (&Pose)[5],int32 Side,bool bPhone=false,bool bWithSleeve=true);
    void PhoneGrip(FVector Contact=FVector::ZeroVector,double Reach=0.,double Flex=0.);
};
}
