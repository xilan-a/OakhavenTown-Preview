// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class ExampleInteractionEditor : ModuleRules
{
	public ExampleInteractionEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"AssetDefinition",
				"UnrealEd"
			}
			);
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Engine",
				"Slate",
				"SlateCore",
				"ExampleInteraction",
				"AssetTools"
			}
			);
		
		
		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				// ... add any modules that your module loads dynamically here ...
			}
			);
	}
}
