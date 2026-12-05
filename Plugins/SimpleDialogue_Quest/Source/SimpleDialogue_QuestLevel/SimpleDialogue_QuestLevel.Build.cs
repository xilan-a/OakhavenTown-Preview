// Copyright @Xilan. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class SimpleDialogue_QuestLevel : ModuleRules
{
	public SimpleDialogue_QuestLevel(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(
			new string[] {
				Path.Combine(ModuleDirectory, "Public"),
				Path.Combine(ModuleDirectory, "Public/Framework"),
				Path.Combine(ModuleDirectory, "Public/Actors"),
				Path.Combine(ModuleDirectory, "Public/Types"),
				Path.Combine(ModuleDirectory, "Public/UI"),
				Path.Combine(ModuleDirectory, "Public/Utils")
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
				"InputCore",
				"EnhancedInput",
				"GameplayTags",
				"NetCore",
				"UMG",
				"SimpleDialogue_Quest"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Slate",
				"SlateCore"
			}
		);

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
		}
	}
}
