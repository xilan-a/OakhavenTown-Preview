// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class ExampleInteractionLevel : ModuleRules
{
	public ExampleInteractionLevel(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"EnhancedInput",
				"UMG",
				"GameplayTags",
				"ExampleInteraction"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Slate",
				"SlateCore",
				"DeveloperSettings"
			}
		);
	}
}
