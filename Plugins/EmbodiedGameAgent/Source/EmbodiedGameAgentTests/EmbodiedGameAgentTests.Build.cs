// Copyright Cooker Project. All Rights Reserved.

using UnrealBuildTool;

public class EmbodiedGameAgentTests : ModuleRules
{
	public EmbodiedGameAgentTests(ReadOnlyTargetRules Target) : base(Target)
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
			"GameplayTasks",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"SmartObjectsModule",
			"EmbodiedGameAgent",
			"EmbodiedGameAgentLevel"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"HTTP",
			"InputCore",
			"Sockets",
			"Networking",
			"SQLiteCore"
		});
	}
}
