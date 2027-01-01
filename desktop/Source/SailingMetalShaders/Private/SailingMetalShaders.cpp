#include "CoreMinimal.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/SecureHash.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"
#include "ShaderCompilerCore.h"

namespace
{
using FSourceFiles = TMap<FString,TArray<uint8>>;

// The editor and cook share this mapping. The player uses the cooked
// shader library. Never alter the installed engine or ship its sources.
bool LoadLumenSources(FSourceFiles& Files)
{
    const FString Root=FPaths::ConvertRelativePathToFull(FPaths::EngineDir()/TEXT("Shaders/Private/Lumen"));
    TArray<FString> Paths;
    IFileManager::Get().FindFilesRecursive(Paths,*Root,TEXT("*"),true,false);
    Paths.Sort();
    for (const FString& Path : Paths)
    {
        FString Name=Path;
        if (!Name.RemoveFromStart(Root+TEXT("/")) ||
            !FFileHelper::LoadFileToArray(Files.Add(Name),*Path)) return false;
    }

    // Pin the code we specialize as well as the feedback, trace-list and
    // distance contracts. Unknown revisions use UE's original mapping.
    static const struct { const TCHAR* Name; const TCHAR* Digest; } Expected[]={
        {TEXT("LumenReflectionHardwareRayTracing.usf"),TEXT("188b1db2db1ce069fe958b630f9677ccfb5ab4a7")},
        {TEXT("LumenScreenProbeHardwareRayTracing.usf"),TEXT("b85e3a58eded987bc7301a258fad15b811373d8f")},
        {TEXT("LumenHardwareRayTracingCommon.ush"),TEXT("f0f26701c366a85353b3c47fa59530629718ebf6")},
        {TEXT("SurfaceCache/LumenSurfaceCacheSampling.ush"),TEXT("6888e56261a10c197c5b9a1942d916129ec14068")},
        {TEXT("LumenReflectionTracing.usf"),TEXT("99474e6db6f23129b34eba634089497aa203a847")},
        {TEXT("LumenReflectionResolve.usf"),TEXT("7cfcd829d17053baa1323053710a8999b83d8b4d")},
        {TEXT("LumenReflectionCommon.ush"),TEXT("7ccef47769ad442a14b6f3ebef2c3c72727aebe6")},
        {TEXT("LumenScreenProbeCommon.ush"),TEXT("5bab147e44c95c29438813c1fd8ee669106a3808")},
        {TEXT("LumenScreenProbeGather.usf"),TEXT("a2283253ebb17555dbf71c661b2ae22bbae9d4a0")}
    };
    for (const auto& Source : Expected)
    {
        const auto* Data=Files.Find(Source.Name);
        if (!Data || !FSHA1::HashBuffer(Data->GetData(),Data->Num()).ToString().Equals(Source.Digest,ESearchCase::IgnoreCase))
            return false;
    }
    return true;
}

FString ReadSource(const TArray<uint8>& Bytes)
{
    FString Result;
    FFileHelper::BufferToString(Result,Bytes.GetData(),Bytes.Num());
    return Result;
}

void WriteSource(TArray<uint8>& Bytes,const FString& Text)
{
    const FTCHARToUTF8 Utf8(*Text);
    Bytes.Reset();
    Bytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()),Utf8.Length());
}

bool SpecializeResolve(FSourceFiles& Files)
{
    auto& Bytes=Files.FindChecked(TEXT("LumenReflectionResolve.usf"));
    FString Resolve=ReadSource(Bytes);
    const int32 Definitions=Resolve.Find(TEXT("[numthreads("));
    const int32 BeforeBranch=Resolve.Find(TEXT("if (NeedRayTracedReflections(Material.TopLayerRoughness, Material))"));
    const int32 Read=Resolve.Find(TEXT("float2 NeighborScreenUV = GetScreenUVFromReflectionTracingCoord(NeighborTracingCoord);"));
    const int32 Weight=Resolve.Find(TEXT("// Clamp to center distance"));
    if (Definitions<0 || BeforeBranch<=Definitions || Read<=BeforeBranch || Weight<=Read) return false;

    // The original tap remains the fallback for anisotropic offsets that
    // extend past the halo. Share only values independent of the centre.
    const FString Fallback=Resolve.Mid(Read,Weight-Read);
    const FString Tiled=TEXT(R"(
#if SAILING_TILE_RESOLVE
    float3 NeighborTranslatedWorldPosition;
    FRayData RayData = (FRayData)0;
    float TraceHitDistance;
    uint2 TileOffset = uint2(NeighborTracingCoord - SailingTileBase);
    if (SailingDense && all(TileOffset < 24))
    {
        uint Tap = TileOffset.x + TileOffset.y * 24;
        float4 Point = SailingOriginAndDistance[Tap];
        if (Point.w < 0) continue;
        float4 Ray = SailingDirectionAndPDF[Tap];
        NeighborTranslatedWorldPosition = Point.xyz;
        TraceHitDistance = Point.w;
        RayData.Direction = Ray.xyz;
        RayData.PDF = Ray.w;
    }
    else
    {
        float Depth = DownsampledDepth[NeighborTracingCoord_Flatten].x;
        if (!(Depth > 0)) continue;
        float2 UV = GetScreenUVFromReflectionTracingCoord(NeighborTracingCoord);
        NeighborTranslatedWorldPosition = GetTranslatedWorldPositionFromScreenUV(UV, Depth);
        RayData = GetRayData(NeighborTracingCoord_Flatten);
        bool Hit;
        TraceHitDistance = DecodeRayDistance(TraceHit[NeighborTracingCoord_Flatten].x, Hit);
    }
    {
#else
)");
    Resolve.RemoveAt(Read,Weight-Read);
    Resolve.InsertAt(Read,Tiled+Fallback+TEXT("\n#endif\n"));
    Resolve.InsertAt(BeforeBranch,TEXT(R"(
#if SAILING_TILE_RESOLVE
    int2 SailingTileBase = int2(ScreenCoord - GroupThreadId) - 8;
    bool SailingDense = SailingLoadTile(GroupThreadId, SailingTileBase, Coord.ClosureIndex,
        NeedRayTracedReflections(Material.TopLayerRoughness, Material) && Material.TopLayerRoughness > 0.05f);
#endif
)"));
    Resolve.InsertAt(Definitions,TEXT("\n#include \"/Project/SailingReflectionTile.ush\"\n"));
    WriteSource(Bytes,Resolve);
    return true;
}

bool Specialize(FSourceFiles& Files)
{
    for (const TCHAR* Name : {TEXT("SailingLumenCache.ush"),TEXT("SailingLumenAdaptive.ush"),TEXT("SailingLumenProbeDepth.ush")})
        if (!FPaths::FileExists(FPaths::ProjectDir()/TEXT("Shaders")/Name)) return false;
    if (!FPaths::FileExists(FPaths::ProjectDir()/TEXT("Shaders/SailingReflectionTile.ush")) ||
        !SpecializeResolve(Files)) return false;

    // Reuse UE's traversal, self-intersection retries and payload assembly.
    // Only the two near-field passes below can opt out of the colour lookup.
    FString Trace=ReadSource(Files.FindChecked(TEXT("LumenHardwareRayTracingCommon.ush")));
    const int32 Start=Trace.Find(TEXT("FRayTracedLightingResult TraceSurfaceCacheRay("));
    const int32 Param=Trace.Find(TEXT("FRayTracedLightingContext Context)"),ESearchCase::CaseSensitive,ESearchDir::FromStart,Start);
    const int32 Guard=Trace.Find(TEXT("if (MinimalRayResult.bHit && MinimalRayResult.bCompleted && !Context.bIsShadowRay)"));
    if (Start<0 || Param<=Start || Guard<=Param) return false;
    Trace.InsertAt(Guard,TEXT("\n#include \"/Project/SailingLumenCache.ush\"\n[branch] if (SailingNeedsCache)\n"));
    Trace.InsertAt(Param+FCString::Strlen(TEXT("FRayTracedLightingContext Context")),TEXT(", float SailingUnusedBelow"));
    WriteSource(Files.Add(TEXT("SailingLumenTrace.ush")),Trace);

    for (bool bReflection : {false,true})
    {
        auto& Bytes=Files.FindChecked(bReflection ? TEXT("LumenReflectionHardwareRayTracing.usf") : TEXT("LumenScreenProbeHardwareRayTracing.usf"));
        FString Source=ReadSource(Bytes);
        if (Source.ReplaceInline(TEXT("\"LumenHardwareRayTracingCommon.ush\""),TEXT("\"SailingLumenTrace.ush\""))!=1) return false;
        // The probe path explicitly zeros lighting inside the engine bias.
        // Forced reflection hits either take scene color or are retraced.
        // Allow slack for R16F distance rounding at the compaction cutoff.
        const TCHAR* Call=bReflection ?
            TEXT("\n#if WRITE_DATA_FOR_HIT_LIGHTING_PASS && !DIM_HAIRSTRANDS_VOXEL\n")
            TEXT("float SailingLimit = HitLightingForceEnabled != 0 ? min(64000.0f, 0.99f * NearFieldMaxTraceDistance) : 0.0f;\n")
            TEXT("#else\nfloat SailingLimit = 0.0f;\n#endif\n")
            TEXT("Result = TraceSurfaceCacheRay(TLAS, Ray, Context, SailingLimit);") :
            TEXT("Result = TraceSurfaceCacheRay(TLAS, Ray, Context, Context.MinTraceDistanceToSampleSurfaceCache);");
        if (Source.ReplaceInline(TEXT("Result = TraceSurfaceCacheRay(TLAS, Ray, Context);"),Call)!=1) return false;
        WriteSource(Bytes,Source);
    }

    auto& GatherBytes=Files.FindChecked(TEXT("LumenScreenProbeGather.usf"));
    FString Gather=ReadSource(GatherBytes);
    const int32 First=Gather.Find(TEXT("CornerDepths.x = bIsUpsamplePass"));
    const int32 After=Gather.Find(TEXT("float4 InterpolationWeights = float4("),ESearchCase::CaseSensitive,ESearchDir::FromStart,First);
    const int32 Candidate=Gather.Find(TEXT("uint2 ScreenProbeAtlasCoord = uint2(ScreenProbeIndex %"),ESearchCase::CaseSensitive,ESearchDir::FromStart,After);
    if (First<0 || After<=First || Candidate<=After) return false;
    Gather.InsertAt(Candidate,TEXT("\n#include \"/Project/SailingLumenAdaptive.ush\"\n"));
    Gather.InsertAt(After,TEXT("}\n"));
    Gather.InsertAt(First,TEXT("\n#include \"/Project/SailingLumenProbeDepth.ush\"\n{\n"));
    WriteSource(GatherBytes,Gather);
    return true;
}

bool InstallShaders()
{
    const FString Mount=TEXT("/Engine/Private/Lumen");
    if (AllShaderSourceDirectoryMappings().Contains(Mount)) return false;
    FSourceFiles Files;
    if (!LoadLumenSources(Files) || !Specialize(Files)) return false;
    // ShaderCompileWorker also resolves untouched relative includes through
    // this directory. Publish the complete snapshot only after all writes.
    const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir()/TEXT("SailingMetal/Lumen"));
    for (const auto& File : Files)
    {
        const FString Dest=Root/File.Key;
        TArray<uint8> Existing;
        if (FPaths::FileExists(Dest) && FFileHelper::LoadFileToArray(Existing,*Dest) && Existing==File.Value) continue;
        if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(Dest),true) ||
            !FFileHelper::SaveArrayToFile(File.Value,*Dest)) return false;
    }
    AddShaderSourceDirectoryMapping(Mount,Root);
    return AllShaderSourceDirectoryMappings().Contains(Mount);
}
}

class FSailingMetalShadersModule final : public IModuleInterface
{
    void StartupModule() override
    {
        if (FParse::Param(FCommandLine::Get(),TEXT("SailingStockLumen")) || !AllowShaderCompiling()) return;
        if (InstallShaders())
        {
            UE_LOG(LogTemp,Display,TEXT("Sailing Metal Lumen shaders mounted"));
        }
        else
        {
            UE_LOG(LogTemp,Warning,TEXT("Sailing Metal Lumen sources unavailable or different. Using stock Lumen."));
        }
    }
};
IMPLEMENT_MODULE(FSailingMetalShadersModule,SailingMetalShaders)
