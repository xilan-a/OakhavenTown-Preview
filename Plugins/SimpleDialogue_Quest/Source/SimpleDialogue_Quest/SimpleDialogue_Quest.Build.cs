// Copyright Epic Games, Inc. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class SimpleDialogue_Quest : ModuleRules
{
	public SimpleDialogue_Quest(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(
			new string[] {
				Path.Combine(ModuleDirectory, "Public"),
				Path.Combine(ModuleDirectory, "Public/Interfaces"),
				Path.Combine(ModuleDirectory, "Public/Types"),
				Path.Combine(ModuleDirectory, "Public/Data"),
				Path.Combine(ModuleDirectory, "Public/Settings"),
				Path.Combine(ModuleDirectory, "Public/SaveGame"),
				Path.Combine(ModuleDirectory, "Public/Modules"),
				Path.Combine(ModuleDirectory, "Public/Solvers"),
				Path.Combine(ModuleDirectory, "Public/Subsystems"),
				Path.Combine(ModuleDirectory, "Public/Components"),
				Path.Combine(ModuleDirectory, "Public/Actors"),
				Path.Combine(ModuleDirectory, "Public/UI")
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
				"DeveloperSettings",
				"Engine",
				"GameplayTags",
				"NetCore",
				"UMG",
				"SlateCore",
				"ModelViewViewModel"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreOnline",
				"InputCore",
				"Slate"
			}
		);

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
		}
	}
}
