// Copyright @Xilan

using System.IO;
using UnrealBuildTool;

public class SimpleDialogue_QuestEditor : ModuleRules
{
	public SimpleDialogue_QuestEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(
			new string[] {
				Path.Combine(ModuleDirectory, "Public"),
				Path.Combine(ModuleDirectory, "Public/Localization"),
				Path.Combine(ModuleDirectory, "Public/Utils"),
				Path.Combine(ModuleDirectory, "Public/Workbench")
			}
		);

		PrivateIncludePaths.AddRange(
			new string[] {
				Path.Combine(ModuleDirectory, "Private"),
				Path.Combine(ModuleDirectory, "Private/Localization"),
				Path.Combine(ModuleDirectory, "Private/Utils"),
				Path.Combine(ModuleDirectory, "Private/Workbench")
			}
		);

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"UnrealEd",
				"AssetDefinition",
				"SimpleDialogue_Quest"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Slate",
				"SlateCore",
				"GraphEditor",
				"PropertyEditor",
				"KismetWidgets",
				"ApplicationCore",
				"InputCore",
				"ToolMenus",
				"GameplayTags",
				"GameplayTagsEditor",
				"WorkspaceMenuStructure",
				"UMG",
				"UMGEditor",
				"Kismet",
				"KismetCompiler",
				"AssetTools",
				"AssetRegistry",
				"Projects"
			}
		);
	}
}
