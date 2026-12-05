// Copyright Cooker Game. All Rights Reserved.

using UnrealBuildTool;

public class CoreCombatLevel : ModuleRules
{
	public CoreCombatLevel(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"Slate",
			"SlateCore",
			"GameplayTags",
			"CoreCombat",
			"GameplayAbilities",
			"CoreGAS"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"InputCore",
			"CoreCombatTests",
			"AIModule"
		});
	}
}
// Trigger UBT file discovery - Hub UI & Catalog added
