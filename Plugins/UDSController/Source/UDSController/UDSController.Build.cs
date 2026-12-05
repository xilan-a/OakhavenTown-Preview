// Copyright @Cooker Dev

using System.IO;
using UnrealBuildTool;

public class UDSController : ModuleRules
{
	public UDSController(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(new string[]
		{
			Path.Combine(ModuleDirectory, "Public"),
			Path.Combine(ModuleDirectory, "Public/Types"),
			Path.Combine(ModuleDirectory, "Public/Data"),
			Path.Combine(ModuleDirectory, "Public/Subsystems"),
			Path.Combine(ModuleDirectory, "Public/Components"),
			Path.Combine(ModuleDirectory, "Public/Actors"),
			Path.Combine(ModuleDirectory, "Public/Solvers"),
			Path.Combine(ModuleDirectory, "Public/Settings"),
			Path.Combine(ModuleDirectory, "Public/UI")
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
			"DeveloperSettings",
			"InputCore",
			"UMG"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Json",
			"JsonUtilities",
			"NetCore",
			"Slate",
			"SlateCore"
		});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
		}
	}
}
