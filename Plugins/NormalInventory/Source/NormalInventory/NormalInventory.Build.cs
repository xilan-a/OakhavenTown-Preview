// Copyright @Xilan

using UnrealBuildTool;

public class NormalInventory : ModuleRules
{
	public NormalInventory(ReadOnlyTargetRules Target) : base(Target)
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
				"NetCore",
				"SlateCore",
				"StructUtils",
				"UMG",
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetRegistry",
				"Slate",
				"InputCore",
				"GameplayAbilities",
			}
			);
	}
}
