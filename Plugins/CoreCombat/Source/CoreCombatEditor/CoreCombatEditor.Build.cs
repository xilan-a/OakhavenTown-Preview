// Copyright Cooker Game. All Rights Reserved.

using UnrealBuildTool;

public class CoreCombatEditor : ModuleRules
{
	public CoreCombatEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		IWYUSupport = IWYUSupport.Full;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags",
			"AssetDefinition",
			"UnrealEd"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CoreCombat",
			"Slate",
			"SlateCore",
			"InputCore",
			"EditorFramework",
			"MaterialEditor",
			"PropertyEditor",
			"AssetRegistry"
		});
	}
}
