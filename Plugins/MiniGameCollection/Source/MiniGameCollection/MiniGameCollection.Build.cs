// Copyright @Cooker Dev

using UnrealBuildTool;

public class MiniGameCollection : ModuleRules
{
	public MiniGameCollection(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"DeveloperSettings",
				"Engine",
				"GameplayTags",
				"EnhancedInput",
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"UMG",
				"Slate",
				"SlateCore",
				"InputCore",
				"NetCore",
			}
			);
	}
}
