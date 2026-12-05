// Copyright Cooker Project. All Rights Reserved.

using UnrealBuildTool;

public class EmbodiedGameAgentLevel : ModuleRules
{
	public EmbodiedGameAgentLevel(ReadOnlyTargetRules Target) : base(Target)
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
			"AIModule",
			"NavigationSystem",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"SmartObjectsModule",
			"EmbodiedGameAgent",
			"Slate",
			"SlateCore",
			"UMG",
			"InputCore",
			"RenderCore",
			"DeveloperSettings"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"RHI",
			"ApplicationCore"
		});
	}
}
