// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class NormalInventoryEditor : ModuleRules
{
	public NormalInventoryEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bEnforceIWYU = true;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"NormalInventory",
			"SlateCore",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"AssetDefinition",
			"AssetRegistry",
			"Engine",
			"PropertyEditor",
			"Slate",
			"StructUtils",
			"UnrealEd",
			"GameplayTags",
			"GameplayTagsEditor",
			"ClassViewer",
			"AssetTools",
		});
	}
}
