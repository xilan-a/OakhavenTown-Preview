// Copyright Cooker Team. All Rights Reserved.

using UnrealBuildTool;

public class MultiNetArchLevel : ModuleRules
{
	public MultiNetArchLevel(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"UMG",
				"Slate",
				"SlateCore",
				"MultiNetArch"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"InputCore",
				"GameplayTags"
			}
		);
	}
}
