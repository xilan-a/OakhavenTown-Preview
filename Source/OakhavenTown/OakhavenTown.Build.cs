// Copyright @Cooker Dev

using System.IO;
using UnrealBuildTool;

public class OakhavenTown : ModuleRules
{
	public OakhavenTown(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(new string[]
		{
			Path.Combine(ModuleDirectory, "Public")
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
			"GameplayAbilities",
			"GameplayTags",
			"Cooker",
			"EmbodiedGameAgent",
			"ExampleInteraction",
			"MiniGameCollection",
			"OmniCodex",
			"UMG"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CookerBridge",
			"CoreCombat",
			"CoreGAS",
			"GASP",
			"GASPExtras",
			"Mover",
			"GeneralWorldMap",
			"NormalInventory",
			"SimpleDialogue_Quest",
			"UDSController",
			"StateTreeModule",
			"NetCore",
			"Slate",
			"SlateCore",
			"InputCore",
			"AIModule",
			"NavigationSystem",
			"Foliage",
			"Niagara",
			"SmartObjectsModule"
		});
	}
}
