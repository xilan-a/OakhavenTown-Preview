// Copyright @Xilan

using UnrealBuildTool;

public class NormalInventoryLevel : ModuleRules
{
	public NormalInventoryLevel(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"GameplayTags",
				"GameplayAbilities",
				"StructUtils",
				"UMG",
				"NormalInventory",
				"ExampleInteraction",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ApplicationCore",
				"Slate",
				"SlateCore",
				"InputCore",
				"EnhancedInput",
			}
		);

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"UnrealEd",
					"UMGEditor",
					"BlueprintGraph",
					"KismetCompiler",
				}
			);
		}
	}
}
