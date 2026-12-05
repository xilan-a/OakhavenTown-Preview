// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class HomelandBuilder : ModuleRules
{
	public HomelandBuilder(ReadOnlyTargetRules Target) : base(Target)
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
				"NetCore",
				"StructUtils",
				"DeveloperSettings",
				"UMG",
				"ModelViewViewModel"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreOnline",
				"Slate",
				"SlateCore",
				"NavigationSystem",
				"AssetRegistry"
			}
		);
	}
}
