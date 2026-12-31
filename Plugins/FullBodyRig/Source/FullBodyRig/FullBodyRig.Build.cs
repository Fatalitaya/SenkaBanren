using UnrealBuildTool;

public class FullBodyRig : ModuleRules
{
	public FullBodyRig(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ProceduralMeshComponent" });
		PrivateDependencyModuleNames.AddRange(new[] { "RenderCore", "RHI" });
	}
}
