// Copyright @Cooker Dev

using System.IO;
using UnrealBuildTool;

public class UDSControllerLevel : ModuleRules
{
	public UDSControllerLevel(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(new string[]
		{
			Path.Combine(ModuleDirectory, "Public"),
			Path.Combine(ModuleDirectory, "Public/Framework"),
			Path.Combine(ModuleDirectory, "Public/Actors"),
			Path.Combine(ModuleDirectory, "Public/UI"),
			Path.Combine(ModuleDirectory, "Public/Utils")
		});

		PrivateIncludePaths.AddRange(new string[]
		{
			Path.Combine(ModuleDirectory, "Private")
		});

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"NetCore",
			"UMG",
			"Slate",
			"SlateCore",
			"UDSController"
		});
	}
}
