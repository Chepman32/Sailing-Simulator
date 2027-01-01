#include "SailingSaveThumbnail.h"
#include "Containers/Ticker.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "RHIGPUReadback.h"
#include "RenderGraphUtils.h"
#include "SailingSaveLibrary.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "ScreenPass.h"
#include <atomic>
#if PLATFORM_MAC
#include "Mac/MacSystemIncludes.h"
#import <Metal/Metal.h>
#endif

namespace
{
constexpr int32 ThumbnailWidth = USailingSaveLibrary::ThumbnailWidth;
constexpr int32 ThumbnailHeight = USailingSaveLibrary::ThumbnailHeight;

void ReadCompletedCopy(FRHIGPUTextureReadback& Copy, TArray<FColor>& Pixels)
{
#if PLATFORM_MAC
    // UE 5.8 Metal's MapStagingSurface waits for the entire GPU even after our
    // fence signals. Apple Silicon exposes this completed copy in shared memory.
    const auto& Staging = Copy.DestinationStagingTextures[Copy.GetLastCopyGPUMask().GetFirstIndex()];
    if (!Staging) return;
    id<MTLTexture> Texture = (__bridge id<MTLTexture>)Staging->GetNativeResource();
    if (!Texture || Texture.storageMode != MTLStorageModeShared) return;
    Pixels.SetNumUninitialized(ThumbnailWidth * ThumbnailHeight);
    [Texture getBytes:Pixels.GetData() bytesPerRow:ThumbnailWidth * sizeof(FColor)
        fromRegion:MTLRegionMake2D(0, 0, ThumbnailWidth, ThumbnailHeight) mipmapLevel:0];
#else
    int32 Pitch = 0, Height = 0;
    const auto* Source = static_cast<const FColor*>(Copy.Lock(Pitch, &Height));
    if (!Source) return;
    if (Pitch >= ThumbnailWidth && Height >= ThumbnailHeight)
    {
        Pixels.Reserve(ThumbnailWidth * ThumbnailHeight);
        for (int32 Y = 0; Y < ThumbnailHeight; ++Y)
            Pixels.Append(Source + Y * Pitch, ThumbnailWidth);
    }
    Copy.Unlock();
#endif
    for (FColor& Pixel : Pixels) Pixel.A = 255;
}

// The family output includes the display upscaler, before Canvas and UMG.
// Only the matching game viewport participates, including while paused.
class FSaveThumbnail final : public FSceneViewExtensionBase
{
public:
    FSaveThumbnail(const FAutoRegister& Registration, FViewport* InViewport)
        : FSceneViewExtensionBase(Registration), Viewport(InViewport) {}

    bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override
    {
        return Context.Viewport == Viewport && !bFinished;
    }

    void PostRenderViewFamily_RenderThread(FRDGBuilder& Graph, FSceneViewFamily& Family) override
    {
        if (bFinished || Family.RenderTarget != Viewport || Family.Views.IsEmpty()) return;
        if (Readback)
        {
            if (!Readback->IsReady()) return;
            ReadCompletedCopy(*Readback, Pixels);
            UE_LOG(LogTemp, Verbose, TEXT("Sailing save thumbnail read %d pixels"), Pixels.Num());
            bFinished = true;
            return;
        }

        FRDGTextureRef Source = TryCreateViewFamilyTexture(Graph, Family);
        if (!Source || Source->Desc.NumSamples != 1 || Source->Desc.IsTextureArray()) return;
        const FSceneView& View = *Family.Views[0];
        FIntRect Bounds = View.UnscaledViewRect;
        Bounds.Clip(FIntRect(FIntPoint::ZeroValue, Source->Desc.Extent));
        const int32 Unit = FMath::Min(Bounds.Width() / 16, Bounds.Height() / 9);
        if (Unit <= 0) return;
        FIntPoint Size(16 * Unit, 9 * Unit);
        FIntPoint Origin = Bounds.Min + (Bounds.Size() - Size) / 2;

        // Some swapchain surfaces cannot be sampled directly.
        if (!EnumHasAnyFlags(Source->Desc.Flags, TexCreate_ShaderResource))
        {
            FRDGTextureRef Sampleable = Graph.CreateTexture(FRDGTextureDesc::Create2D(
                Size, Source->Desc.Format, FClearValueBinding::None, TexCreate_ShaderResource),
                TEXT("Sailing.ThumbnailCrop"));
            AddCopyTexturePass(Graph, Source, Sampleable, Origin, FIntPoint::ZeroValue, Size);
            Source = Sampleable;
            Origin = FIntPoint::ZeroValue;
        }

        // Reduce in stages so that thin rigging survives a 4K to 320px reduction.
        const FIntPoint Target(ThumbnailWidth, ThumbnailHeight);
        do
        {
            const FIntPoint Next = Size.X > 2 * ThumbnailWidth ? Size / 2 : Target;
            FRDGTextureRef Scaled = Graph.CreateTexture(FRDGTextureDesc::Create2D(Next, PF_B8G8R8A8,
                FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_RenderTargetable),
                TEXT("Sailing.Thumbnail"));
            AddDrawTexturePass(Graph, View, Source, Scaled, Origin, Size, FIntPoint::ZeroValue, Next,
                TStaticSamplerState<SF_Bilinear>::GetRHI());
            Source = Scaled;
            Origin = FIntPoint::ZeroValue;
            Size = Next;
        } while (Size != Target);

        UE_LOG(LogTemp, Verbose, TEXT("Sailing save thumbnail submitted"));
        Readback = MakeUnique<FRHIGPUTextureReadback>(TEXT("Sailing.ThumbnailReadback"));
        AddEnqueueCopyPass(Graph, Readback.Get(), Source);
    }

    TArray<FColor> Pixels;
    std::atomic<bool> bFinished{false};

private:
    FViewport* const Viewport;
    TUniquePtr<FRHIGPUTextureReadback> Readback;
};
}

void Sailing::CaptureSaveThumbnail(UWorld* World, TFunction<void(TArray<FColor>)> OnReady)
{
    check(IsInGameThread());
    UGameViewportClient* Client = World ? World->GetGameViewport() : nullptr;
    if (!Client || !Client->Viewport || GUsingNullRHI || !FApp::CanEverRender())
    {
        OnReady({});
        return;
    }
    auto Capture = FSceneViewExtensions::NewExtension<FSaveThumbnail>(Client->Viewport);
    const double Deadline = FPlatformTime::Seconds() + 10.;
    // A single streaming frame can exceed the watchdog after level travel.
    // Allow time for the render graph and fence to advance before timing out.
    // A minimized window still ticks the core ticker, even if it stops drawing.
    FTSTicker::GetCoreTicker().AddTicker(TEXT("Sailing.Thumbnail"), 0.f,
        [Capture, Deadline, Owner = TWeakObjectPtr<UWorld>(World), OnReady = MoveTemp(OnReady), Ticks = 0](float) mutable
        {
            if (Capture->bFinished) OnReady(MoveTemp(Capture->Pixels));
            else if (!Owner.IsValid() || (++Ticks >= 12 && FPlatformTime::Seconds() >= Deadline))
            {
                UE_LOG(LogTemp, Warning, TEXT("Sailing save thumbnail timed out after %d ticks"), Ticks);
                Capture->bFinished = true;
                OnReady({});
            }
            else return true;
            return false;
        });
}
