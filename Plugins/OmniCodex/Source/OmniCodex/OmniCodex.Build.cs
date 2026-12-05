// Copyright Cooker Project. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class OmniCodex : ModuleRules
{
	public OmniCodex(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		IWYUSupport = IWYUSupport.Full;

		PublicIncludePaths.AddRange(
			new string[]
			{
				Path.Combine(ModuleDirectory, "Public"),
				Path.Combine(ModuleDirectory, "Public/Ports"),
				Path.Combine(ModuleDirectory, "Public/Types"),
				Path.Combine(ModuleDirectory, "Public/Data"),
				Path.Combine(ModuleDirectory, "Public/Settings"),
				Path.Combine(ModuleDirectory, "Public/SaveGame"),
				Path.Combine(ModuleDirectory, "Public/Subsystems"),
				Path.Combine(ModuleDirectory, "Public/Components"),
				Path.Combine(ModuleDirectory, "Public/Actors"),
				Path.Combine(ModuleDirectory, "Public/UI")
			}
		);

		PrivateIncludePaths.AddRange(
			new string[]
			{
				Path.Combine(ModuleDirectory, "Private")
			}
		);

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"DeveloperSettings",
				"GameplayTags",
				"UMG"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Slate",
				"SlateCore",
				"AssetRegistry"
			}
		);
	}
}
