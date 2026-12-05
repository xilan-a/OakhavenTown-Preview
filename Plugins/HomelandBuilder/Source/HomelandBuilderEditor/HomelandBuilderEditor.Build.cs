// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class HomelandBuilderEditor : ModuleRules
{
	public HomelandBuilderEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"GameplayTags",
				"StructUtils",
				"AssetDefinition",
				"HomelandBuilder"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Slate",
				"SlateCore",
				"UnrealEd",
				"PropertyEditor",
				"AssetTools",
				"AssetRegistry",
				"DeveloperSettings"
			}
		);
	}
}
