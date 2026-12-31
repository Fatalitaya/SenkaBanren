using UnrealBuildTool;

public class AdventureToolkitEditor : ModuleRules
{
	public AdventureToolkitEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "AdventureToolkit", "UnrealEd", "PropertyEditor", "Slate", "SlateCore", "UMG", "UMGEditor", "LevelSequence", "MovieScene" });
	}
}
