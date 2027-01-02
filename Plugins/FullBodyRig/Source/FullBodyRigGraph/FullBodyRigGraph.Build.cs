using UnrealBuildTool;

public class FullBodyRigGraph : ModuleRules
{
	public FullBodyRigGraph(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[] {
			"Core", "CoreUObject", "Engine", "AnimGraph", "AnimGraphRuntime", "BlueprintGraph", "FullBodyRig"
		});
	}
}
