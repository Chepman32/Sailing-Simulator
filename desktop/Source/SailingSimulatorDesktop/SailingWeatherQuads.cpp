#include "SailingWeatherQuads.h"

#include "DynamicMeshBuilder.h"
#include "LocalVertexFactory.h"
#include "Materials/MaterialInterface.h"
#include "PrimitiveSceneProxy.h"
#include "Rendering/StaticMeshVertexBuffer.h"
#include "SceneManagement.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

struct FSailingQuadFrame
{
    TArray<FVector3f> Positions;
    TArray<FColor> Colors;
    int32 First = 0, End = 0;

    explicit FSailingQuadFrame(int32 Capacity)
    {
        Positions.SetNumZeroed(Capacity);
        Colors.SetNumZeroed(Capacity);
    }

    void Pack(TConstArrayView<FVector> Points, TConstArrayView<FLinearColor> Paint, int32 SheetStart)
    {
        // Pack towards the common seam so the two UV orientations remain
        // contiguous. Keep the order of all live triangles for alpha blending.
        First = End = SheetStart;
        auto Copy = [&](int32 From, bool bSheet)
        {
            if (Points[From] == Points[From+1] && Points[From] == Points[From+2] && Points[From] == Points[From+3]) return;
            // All four corners share a single color. Match the procedural
            // mesh's linear UNORM conversion before testing for zero opacity.
            const FColor Color = Paint[From].ToFColor(false);
            if (!Color.A) return;
            const int32 To = bSheet ? End : First-4;
            if (bSheet) End += 4;
            else First -= 4;
            for (int32 J=0; J<4; ++J)
            {
                Positions[To+J] = FVector3f(Points[From+J]);
                Colors[To+J] = Color;
            }
        };
        for (int32 V=SheetStart-4; V>=0; V-=4) Copy(V,false);
        for (int32 V=SheetStart; V<Points.Num(); V+=4) Copy(V,true);
    }
};

namespace
{
template<class T, EPixelFormat Format>
class TWeatherStream final : public FVertexBuffer
{
public:
    int32 Capacity = 0;
    FShaderResourceViewRHIRef SRV;

    void InitRHI(FRHICommandListBase& RHICmdList) override
    {
        VertexBufferRHI = RHICmdList.CreateBuffer(
            FRHIBufferCreateDesc::CreateVertex<T>(TEXT("SailingWeather"),Capacity)
                .AddUsage(EBufferUsageFlags::Dynamic | EBufferUsageFlags::ShaderResource)
                .SetInitialState(ERHIAccess::VertexOrIndexBuffer | ERHIAccess::SRVMask));
        SRV = RHICmdList.CreateShaderResourceView(VertexBufferRHI,FRHIViewDesc::CreateBufferSRV()
            .SetType(FRHIViewDesc::EBufferType::Typed).SetFormat(Format));
    }

    void ReleaseRHI() override
    {
        SRV.SafeRelease();
        FVertexBuffer::ReleaseRHI();
    }

    void Upload(FRHICommandListBase& RHICmdList, const TArray<T>& Data, int32 End)
    {
        // Metal's deferred transfer copies from byte zero, and can truncate
        // non-zero-offset locks. Keep the index/UV seam fixed and write the
        // entire prefix in both streams. Only the live range is drawn.
        const uint32 Bytes = End*sizeof(T);
        void* Dest = RHICmdList.LockBuffer(VertexBufferRHI,0,Bytes,RLM_WriteOnly);
        FMemory::Memcpy(Dest,Data.GetData(),Bytes);
        RHICmdList.UnlockBuffer(VertexBufferRHI);
    }
};

class FWeatherQuadProxy final : public FPrimitiveSceneProxy
{
    FLocalVertexFactory Factory;
    FStaticMeshVertexBuffer Corners;
    FDynamicMeshIndexBuffer16 Indices;
    TWeatherStream<FVector3f,PF_R32_FLOAT> Positions;
    TWeatherStream<FColor,PF_R8G8B8A8> Colors;
    FMaterialRenderProxy* Material;
    FMaterialRelevance Relevance;
    TSharedPtr<const FSailingQuadFrame> Initial;
    int32 First = 0, Count = 0;

public:
    FWeatherQuadProxy(USailingWeatherQuads* Component, int32 Capacity, int32 SheetStart,
                      TSharedPtr<const FSailingQuadFrame> Frame)
        : FPrimitiveSceneProxy(Component), Factory(GetScene().GetFeatureLevel(),"SailingWeather"),
          Material(Component->GetMaterial(0)->GetRenderProxy()),
          Relevance(Component->GetMaterialRelevance(GetScene().GetShaderPlatform())), Initial(MoveTemp(Frame))
    {
        Positions.Capacity = Colors.Capacity = Capacity;
        Corners.Init(Capacity,1);
        Indices.Indices.Reserve(Capacity/4*6);
        for (int32 V=0; V<Capacity; ++V)
        {
            Corners.SetVertexTangents(V,FVector3f(1,0,0),FVector3f(0,1,0),FVector3f(0,0,1));
            Corners.SetVertexUV(V,0,FVector2f(V&1, ((V>>1)&1) ^ int32(V<SheetStart)));
            if (!(V&3))
                for (int32 I : {0,1,2,1,3,2}) Indices.Indices.Add(uint16(V+I));
        }
    }

    void CreateRenderThreadResources(FRHICommandListBase& RHICmdList) override
    {
        Indices.InitResource(RHICmdList);
        Corners.InitResource(RHICmdList);
        Positions.InitResource(RHICmdList);
        Colors.InitResource(RHICmdList);
        FLocalVertexFactory::FDataType Data;
        Data.PositionComponent = FVertexStreamComponent(&Positions,0,sizeof(FVector3f),VET_Float3);
        Data.PositionComponentSRV = Positions.SRV;
        Data.ColorComponent = FVertexStreamComponent(&Colors,0,sizeof(FColor),VET_Color,EVertexStreamUsage::ManualFetch);
        Data.ColorComponentsSRV = Colors.SRV;
        Data.ColorIndexMask = ~0u;
        Corners.BindTangentVertexBuffer(&Factory,Data);
        Corners.BindPackedTexCoordVertexBuffer(&Factory,Data);
        Corners.BindLightMapVertexBuffer(&Factory,Data,0);
        Factory.SetData(RHICmdList,Data);
        Factory.InitResource(RHICmdList);
        if (Initial) Upload(RHICmdList,*Initial);
        Initial.Reset();
    }

    void DestroyRenderThreadResources() override
    {
        Factory.ReleaseResource();
        Positions.ReleaseResource();
        Colors.ReleaseResource();
        Corners.ReleaseResource();
        Indices.ReleaseResource();
    }

    void Upload(FRHICommandListBase& RHICmdList, const FSailingQuadFrame& Frame)
    {
        First = Frame.First;
        Count = Frame.End-First;
        if (!Count) return;
        Positions.Upload(RHICmdList,Frame.Positions,Frame.End);
        Colors.Upload(RHICmdList,Frame.Colors,Frame.End);
    }

    void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& Family,
                                uint32 Visibility, FMeshElementCollector& Collector) const override
    {
        if (!Count) return;
        for (int32 I=0; I<Views.Num(); ++I)
        {
            if (!(Visibility & (1u<<I))) continue;
            FMeshBatch& Mesh = Collector.AllocateMesh();
            Mesh.VertexFactory = &Factory;
            Mesh.MaterialRenderProxy = Material;
            Mesh.ReverseCulling = IsLocalToWorldDeterminantNegative();
            Mesh.Type = PT_TriangleList;
            Mesh.DepthPriorityGroup = SDPG_World;
            Mesh.bCanApplyViewModeOverrides = false;
            Mesh.bWireframe = AllowDebugViewmodes() && Family.EngineShowFlags.Wireframe;
            FMeshBatchElement& Batch = Mesh.Elements[0];
            Batch.IndexBuffer = &Indices;
            Batch.FirstIndex = First/4*6;
            Batch.NumPrimitives = Count/2;
            Batch.MinVertexIndex = First;
            Batch.MaxVertexIndex = First+Count-1;
            Batch.PrimitiveUniformBuffer = GetUniformBuffer();
            Collector.AddMesh(I,Mesh);
        }
    }

    FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
    {
        FPrimitiveViewRelevance Result;
        Result.bDrawRelevance = IsShown(View);
        Result.bDynamicRelevance = true;
        Result.bRenderInMainPass = ShouldRenderInMainPass();
        Result.bRenderCustomDepth = ShouldRenderCustomDepth();
        Relevance.SetPrimitiveViewRelevance(Result);
        return Result;
    }

    bool CanBeOccluded() const override { return !Relevance.bDisableDepthTest; }
    SIZE_T GetTypeHash() const override { static int Tag; return reinterpret_cast<SIZE_T>(&Tag); }
    uint32 GetMemoryFootprint() const override
    {
        return sizeof(*this)+GetAllocatedSize()+Indices.Indices.GetAllocatedSize()+Corners.GetResourceSize();
    }
};
}

USailingWeatherQuads::USailingWeatherQuads()
{
    SetAbsolute(true,true,true);
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetGenerateOverlapEvents(false);
    SetCastShadow(false);
    SetVisibleInRayTracing(false);
    SetVisibility(false);
}

void USailingWeatherQuads::Initialize(int32 ParticleCount, int32 SheetCount)
{
    SheetStart = ParticleCount*4;
    VertexCount = SheetStart + SheetCount*4;
    check(VertexCount > 0 && VertexCount <= 65536);
    Current.Reset();
    Pool.Reset();
    for (int32 I=0; I<3; ++I) Pool.Add(MakeShared<FSailingQuadFrame>(VertexCount));
    MarkRenderStateDirty();
}

void USailingWeatherQuads::Submit(TConstArrayView<FVector> Points, TConstArrayView<FLinearColor> Colors)
{
    check(Points.Num() == VertexCount && Colors.Num() == VertexCount);
    // Preserve the original sort centre, including the inactive points at
    // the eye. A compacted AABB would reorder spray against glass and rain.
    LocalBounds = FBoxSphereBounds(FBox(Points.GetData(),Points.Num()));
    Current.Reset();
    for (const auto& Slot : Pool)
    {
        if (Slot.IsUnique())
        {
            Current = Slot;
            break;
        }
    }
    // Do not stall the game thread or overwrite a queued render command.
    if (!Current) Current = Pool.Add_GetRef(MakeShared<FSailingQuadFrame>(VertexCount));
    Current->Pack(Points,Colors,SheetStart);
    UpdateBounds();
    MarkRenderTransformDirty();
    MarkRenderDynamicDataDirty();
}

FBoxSphereBounds USailingWeatherQuads::CalcBounds(const FTransform& Transform) const
{
    return LocalBounds.TransformBy(Transform);
}

FPrimitiveSceneProxy* USailingWeatherQuads::CreateSceneProxy()
{
    if (!VertexCount || !GetMaterial(0)) return nullptr;
    return new FWeatherQuadProxy(this,VertexCount,SheetStart,Current);
}

void USailingWeatherQuads::SendRenderDynamicData_Concurrent()
{
    Super::SendRenderDynamicData_Concurrent();
    if (!GetSceneProxy() || !Current) return;
    auto* Proxy = static_cast<FWeatherQuadProxy*>(GetSceneProxy());
    ENQUEUE_RENDER_COMMAND(SailingWeatherParticles)(
        [Proxy,Frame=Current](FRHICommandListImmediate& RHICmdList)
        {
            Proxy->Upload(RHICmdList,*Frame);
        });
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingWeatherQuadTest,"Sailing.Sea.WeatherQuads",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSailingWeatherQuadTest::RunTest(const FString&)
{
    FSailingQuadFrame Frame(24);
    TArray<FVector> Points;
    TArray<FLinearColor> Colors;
    for (int32 I=0; I<24; ++I)
    {
        // One collapsed puff before the UV seam and one transparent sheet after it.
        const int32 Quad=I/4;
        Points.Emplace(Quad,Quad==1 ? 0 : I%2,Quad==1 ? 0 : (I/2)%2);
        Colors.Emplace(.965f,.1f*Quad,.375f,Quad==4 ? 0.f : .625f);
    }
    Frame.Pack(Points,Colors,12);
    TestEqual(TEXT("Live puffs end at the seam"),Frame.First,4);
    TestEqual(TEXT("Only live sheet quads follow"),Frame.End,20);
    int32 At=4;
    for (int32 Quad : {0,2,3,5})
    {
        for (int32 Corner=0; Corner<4; ++Corner,++At)
        {
            const int32 From=Quad*4+Corner;
            TestTrue(TEXT("Same draw order and diagonal"),Frame.Positions[At]==FVector3f(Points[From]));
            TestTrue(TEXT("Same atlas and opacity bytes"),Frame.Colors[At]==Colors[From].ToFColor(false));
        }
    }
    Colors.Init(FLinearColor::Transparent,24);
    Frame.Pack(Points,Colors,24);
    TestEqual(TEXT("An empty frame cannot draw stale particles"),Frame.End,Frame.First);
    return true;
}
#endif
