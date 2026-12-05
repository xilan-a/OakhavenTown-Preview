// Copyright Cooker Project. All Rights Reserved.

using UnrealBuildTool;

public class EmbodiedGameAgent : ModuleRules
{
	public EmbodiedGameAgent(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		bEnforceIWYU = true;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"NetCore",
			"GameplayTags",
			"DeveloperSettings",
			"Json",
			"JsonUtilities",
			"UMG",
			"Slate",
			"SlateCore",
			"AIModule",
			"NavigationSystem",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"SmartObjectsModule"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"HTTP",
			"InputCore",
			"RHI",
			"SQLiteCore"
		});
	}
}
