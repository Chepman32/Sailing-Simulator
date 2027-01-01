using UnrealBuildTool;

public class SailingSimulatorDesktop : ModuleRules
{
    public SailingSimulatorDesktop(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        // Keep the layout and cargo namespaces local to their source files.
        bUseUnity = false;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "UMG" });
        PrivateDependencyModuleNames.AddRange(new[] { "EngineSettings", "ImageCore", "AudioMixer", "AssetRegistry", "Chaos", "InputCore", "MediaAssets", "PhysicsCore", "ProceduralMeshComponent", "Renderer", "RenderCore", "RHI" });
        PrivateDependencyModuleNames.AddRange(new[] { "ApplicationCore", "Slate", "SlateCore", "AnimGraphRuntime", "AnimationCore", "GeometryCache" });
        PrivateDependencyModuleNames.Add("SailingLoadingScreen");
        if (Target.bBuildEditor) PrivateDependencyModuleNames.AddRange(new[] { "UnrealEd", "MeshDescription", "StaticMeshDescription" });
        if (Target.Platform == UnrealTargetPlatform.Mac)
        {
            PublicFrameworks.AddRange(new[] { "CoreGraphics", "AVFoundation", "UniformTypeIdentifiers" });
            PrivateIncludePaths.Add(System.IO.Path.Combine(EngineDirectory, "Source/Runtime/Renderer/Private"));
            PrivateIncludePaths.Add(System.IO.Path.Combine(EngineDirectory, "Source/Runtime/Renderer/Internal"));
        }
    }
}
