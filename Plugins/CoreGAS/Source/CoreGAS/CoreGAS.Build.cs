// Copyright Cooker. All Rights Reserved.

using UnrealBuildTool;

public class CoreGAS : ModuleRules
{
	public CoreGAS(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(
			new string[] {
				System.IO.Path.Combine(ModuleDirectory, "Public"),
			}
			);

		PrivateIncludePaths.AddRange(
			new string[] {
				System.IO.Path.Combine(ModuleDirectory, "Private"),
			}
			);

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"GameplayAbilities",
				"GameplayTags",
				"GameplayTasks",
				"DeveloperSettings",
				"ModelViewViewModel",
				"UMG",
				"EnhancedInput",
				"InputCore",
				"NetCore"
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Slate",
				"SlateCore",
				"CoreOnline",
			}
			);

		if (Target.bUseGameplayDebugger)
		{
			PrivateDependencyModuleNames.Add("GameplayDebugger");
		}

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
		}
	}
}
