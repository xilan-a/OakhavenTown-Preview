// Copyright Cooker Team. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class MultiNetArch : ModuleRules
{
	public MultiNetArch(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"NetCore",
			"DeveloperSettings",
			"GameplayTags",
			"InputCore",
			"EnhancedInput",
			"UMG",
			"OnlineSubsystem",
			"OnlineSubsystemUtils"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate",
			"SlateCore",
			"CoreOnline",
			"OnlineBase",
			"Json",
			"JsonUtilities",
			"Projects"
		});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
		}

		string BundledLexiconPath = Path.Combine(PluginDirectory, "Resources", "Lexicons", "MNA_SensitiveLexicon_CN_EN.txt");
		if (File.Exists(BundledLexiconPath))
		{
			RuntimeDependencies.Add(BundledLexiconPath, StagedFileType.UFS);
		}
	}
}
