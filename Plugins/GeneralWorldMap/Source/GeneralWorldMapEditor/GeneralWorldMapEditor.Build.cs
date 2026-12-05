// Copyright @Xilan

using System.IO;
using UnrealBuildTool;

public class GeneralWorldMapEditor : ModuleRules
{
	public GeneralWorldMapEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(
			new string[] {
				Path.Combine(ModuleDirectory, "Public")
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
				"Core"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"GameplayTags",
				"GeneralWorldMap",
				"Slate",
				"SlateCore",
				"UnrealEd",
				"AssetDefinition",
				"PropertyEditor"
			}
		);
	}
}
