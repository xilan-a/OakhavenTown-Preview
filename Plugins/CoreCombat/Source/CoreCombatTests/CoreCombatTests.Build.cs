using UnrealBuildTool;

public class CoreCombatTests : ModuleRules
{
	public CoreCombatTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags",
			"CoreCombat",
			"AssetRegistry",
			"Json",
			"UMG",
			"Slate",
			"SlateCore"
		});
	}
}
