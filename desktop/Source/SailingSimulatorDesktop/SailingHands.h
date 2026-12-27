#pragma once

#include "CoreMinimal.h"

class UProceduralMeshComponent;

namespace Sailing::Hands
{
struct FRing { FVector Center; double Width, Depth; FColor Dye=FColor::White; };

// The same cuff, palm, finger joints and nail beds for both hands and all grips.
// Points and radii are in centimetres, in the local frame of the object being held.
struct FSurface
{
    TArray<FVector> Vertices,Normals;
    TArray<FVector2D> UV;
    TArray<FColor> Colors;
    TArray<int32> Faces;
    // Boundaries for the HUD pass, which has no hardware depth buffer.
    int32 Glove=0, Fingers=0, Thumb=0;

    void Loft(TConstArrayView<FRing> Path,FVector Across,int32 Sides,FColor Color=FColor::White);
    void Rod(FVector A,FVector B,double Radius,FVector Across);
    void Rounded(TConstArrayView<FRing> Shape,FVector Across,int32 Sides);
    void Apply(UProceduralMeshComponent& Mesh,int32 Slot,bool bCollide=false) const;
    void Arm(FVector Shoulder,FVector Elbow,FVector Wrist,FVector Across,TConstArrayView<FRing> Palm);
    void Digit(FVector Base,FVector Proximal,FVector Distal,FVector Tip,FVector Across,int32 Dorsal,double Scale,bool bThumb);
    void PhoneGrip();
};
}
