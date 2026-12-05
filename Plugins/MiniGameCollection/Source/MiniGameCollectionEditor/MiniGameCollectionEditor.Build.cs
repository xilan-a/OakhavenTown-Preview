// Copyright @Cooker Dev

using UnrealBuildTool;

public class MiniGameCollectionEditor : ModuleRules
{
	public MiniGameCollectionEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"MiniGameCollection",
			"SlateCore",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"AssetDefinition",
			"AssetTools",
			"ClassViewer",
			"EditorFramework",
			"Engine",
			"InputCore",
			"PropertyEditor",
			"Slate",
			"ToolMenus",
			"UnrealEd",
		});
	}
}
