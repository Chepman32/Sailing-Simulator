#pragma once

#include "CoreMinimal.h"
#include "SailingWaterUpload.h"

class UProceduralMeshComponent;
class UMaterialInstanceDynamic;
class USailingPortSave;

namespace Sailing
{
struct FSeaFrame;

namespace Sand
{
struct FTransfer;

// Cells are anchored to the world, independent of both the moving sea mesh
// and changes to the triangulation of the beach. SI units throughout.
class FBeachFlow
{
public:
    static constexpr double StepM=.08;
    static constexpr int32 Width=256;
    void Track(UProceduralMeshComponent& Mesh,const FTransfer* Stroke,FName Name=NAME_None,
               TConstArrayView<FIntVector> Saved={});
    void Save(USailingPortSave& Profile) const;
    void Advance(float Seconds,const FSeaFrame& Frame,FVector2D FocusM);
    void Publish(UMaterialInstanceDynamic& Water,TObjectPtr<UTexture2D>& Texture,FVector2D FocusM);
    double Height(FVector2D P,double Ocean) const;

private:
    struct FCell
    {
        FIntPoint Key;
        FIntVector Triangle;
        FVector3f Weights;
        int32 East=-1,North=-1;
        float Bed=0, Depth=0, Air=0, Blend=0;
        bool bBoundary=false;
        FVector2f Velocity=FVector2f::ZeroVector;
        FVector4f Delta{0,0,0,0};
        float Shear=0;
    };
    struct FBeach
    {
        TWeakObjectPtr<UProceduralMeshComponent> Mesh;
        FName Name;
        int32 VertexCount=0;
        TArray<FCell> Cells;
        TMap<FIntPoint,int32> Index;
        TArray<int32> Boundary;
        FBox2D Bounds{ForceInit};
        void Rebuild(UProceduralMeshComponent& Ground,const FTransfer* Stroke);
        void Step(float Dt);
        void Advance(float Seconds,const FSeaFrame& Frame);
    };
    TArray<FBeach> Beaches;
    using FUpload=TWaterUpload<FFloat16Color>;
    FUpload::FPool Uploads;
    static FLinearColor Texel(const FCell& C);
    bool bBound=false;
};
}
}
