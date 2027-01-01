#pragma once

#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "RHICommandList.h"
#include "TextureResource.h"

namespace Sailing
{
// Single-mip, uncompressed, non-streaming wake textures only. Hold both
// the texels and region list until the last RHI update has consumed them.
template<class Pixel>
struct TWaterUpload
{
    TArray<Pixel> Pixels;
    TArray<FIntRect,TInlineAllocator<4>> Regions;
    using FSlot = TSharedPtr<TWaterUpload,ESPMode::ThreadSafe>;
    using FPool = TArray<FSlot,TInlineAllocator<3>>;

    static FSlot Acquire(FPool& Pool, int32 Size)
    {
        for (const auto& Slot : Pool)
            if (Slot.IsUnique())
            {
                Slot->Regions.Reset();
                return Slot;
            }
        auto Slot=MakeShared<TWaterUpload,ESPMode::ThreadSafe>();
        Slot->Pixels.SetNumUninitialized(Size);
        Pool.Add(Slot);
        return Slot;
    }

    static void Submit(UTexture2D& Texture, FSlot Data)
    {
        auto* Resource=Texture.GetResource();
        if (!Resource || Data->Regions.IsEmpty()) return;
        const int32 Width=Texture.GetSizeX();
        check(Texture.NeverStream && Data->Pixels.Num()==Width*Texture.GetSizeY());
        ENQUEUE_RENDER_COMMAND(SailingWaterUpload)(
            [Resource,Width,Data=MoveTemp(Data)](FRHICommandListImmediate& RHICmdList)
            {
                if (!Resource->TextureRHI) return;
                for (const auto& R : Data->Regions)
                {
                    const FUpdateTextureRegion2D Region(R.Min.X,R.Min.Y,0,0,R.Width(),R.Height());
                    const auto* Start=Data->Pixels.GetData()+R.Min.Y*Width+R.Min.X;
                    RHICmdList.UpdateTexture2D(Resource->TextureRHI,0,Region,Width*sizeof(Pixel),
                        reinterpret_cast<const uint8*>(Start));
                }
                RHICmdList.EnqueueLambda([KeepAlive=Data](FRHICommandListBase&) {});
            });
    }
};
}
