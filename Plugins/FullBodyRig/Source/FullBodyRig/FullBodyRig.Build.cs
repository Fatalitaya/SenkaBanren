using UnrealBuildTool;

public class FullBodyRig : ModuleRules
{
	public FullBodyRig(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] {
			"Core", "CoreUObject", "Engine", "InputCore", "AnimGraphRuntime", "ProceduralMeshComponent",
			"ControlRig", "RigVM", "AnimationCore"
		});
		PrivateDependencyModuleNames.AddRange(new[] { "RenderCore", "RHI", "LevelSequence", "MovieScene" });
	}
}
