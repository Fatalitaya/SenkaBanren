using UnrealBuildTool;

public class AdventureToolkit : ModuleRules
{
	public AdventureToolkit(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "LevelSequence", "MovieScene", "UMG", "SlateCore", "InputCore" });
		PrivateDependencyModuleNames.AddRange(new[] { "EnhancedInput", "Slate", "RHI", "RenderCore", "MoviePlayer" });
	}
}
