using UnrealBuildTool;

public class SailingMetalShaders : ModuleRules
{
    public SailingMetalShaders(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "RenderCore" });
    }
}
