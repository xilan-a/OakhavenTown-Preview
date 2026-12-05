// Copyright @Xilan. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class GeneralWorldMap : ModuleRules
{
	public GeneralWorldMap(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(
			new string[] {
				Path.Combine(ModuleDirectory, "Public"),
				// Retained while Public/Data/GWM_MapDataAsset.h includes "GWM_MapData.h" without subfolder prefix
				Path.Combine(ModuleDirectory, "Public/Types")
			}
		);

		PrivateIncludePaths.AddRange(
			new string[] {
				Path.Combine(ModuleDirectory, "Private")
			}
		);

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"GameplayTags",
				"UMG",
				"SlateCore",
				"DeveloperSettings"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreOnline",
				"Slate",
				"InputCore"
			}
		);

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"RenderCore",
					"ImageCore"
				}
			);
		}
	}
}
