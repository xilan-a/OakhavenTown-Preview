// Copyright Cooker Project. All Rights Reserved.

using UnrealBuildTool;

public class EmbodiedGameAgentEditor : ModuleRules
{
	public EmbodiedGameAgentEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		bEnforceIWYU = true;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags",
			"AssetDefinition",
			"EmbodiedGameAgent",
			"EmbodiedGameAgentLevel"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"ApplicationCore",
			"Slate",
			"SlateCore",
			"InputCore",
			"EditorFramework",
			"UnrealEd",
			"LevelEditor",
			"ToolMenus",
			"WorkspaceMenuStructure",
			"WorldBrowser",
			"PropertyEditor",
			"AssetRegistry",
			"AssetTools",
			"AIModule",
			"NavigationSystem",
			"StateTreeModule",
			"StateTreeEditorModule",
			"GameplayStateTreeModule",
			"PropertyBindingUtils"
		});
	}
}
