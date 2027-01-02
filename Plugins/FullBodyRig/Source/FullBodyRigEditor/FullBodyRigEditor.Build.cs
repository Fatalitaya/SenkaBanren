using UnrealBuildTool;

public class FullBodyRigEditor : ModuleRules
{
	public FullBodyRigEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[] {
			"Core", "CoreUObject", "Engine", "FullBodyRig", "UnrealEd", "LevelEditor",
			"Slate", "SlateCore", "InputCore", "ToolMenus", "PropertyEditor", "WorkspaceMenuStructure",
			"AssetRegistry", "AssetTools", "ContentBrowser", "ControlRig", "ControlRigEditor",
			"RigVM", "MovieScene", "MovieSceneTracks", "LevelSequence", "LevelSequenceEditor",
			"Sequencer", "SequencerCore", "EditorFramework", "TimeManagement",
			"RenderCore", "RHI", "Json", "Projects"
		});
	}
}
