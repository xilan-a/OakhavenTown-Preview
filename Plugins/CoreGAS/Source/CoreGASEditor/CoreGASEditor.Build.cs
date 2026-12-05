// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class CoreGASEditor : ModuleRules
{
	public CoreGASEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		IWYUSupport = IWYUSupport.Full;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"CoreGAS",
			"SlateCore",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"AdvancedPreviewScene",
			"AssetDefinition",
			"Engine",
			"GameplayAbilities",
			"GameplayTags",
			"GameplayTagsEditor",
			"PropertyEditor",
			"Slate",
			"InputCore",
			"UnrealEd",
			"ClassViewer",
			"AssetTools",
		});
	}
}
