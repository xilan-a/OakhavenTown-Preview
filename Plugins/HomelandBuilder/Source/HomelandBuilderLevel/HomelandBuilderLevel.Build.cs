// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class HomelandBuilderLevel : ModuleRules
{
	public HomelandBuilderLevel(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"GameplayTags",
				"InputCore",
				"EnhancedInput",
				"UMG",
				"HomelandBuilder"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Slate",
				"SlateCore",
				"AssetRegistry"
			}
		);
	}
}
