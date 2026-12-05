using UnrealBuildTool;

public class CoreCombat : ModuleRules
{
	public CoreCombat(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"NetCore",
			"PhysicsCore",
			"GameplayTags",
			"InputCore",
			"UMG",
			"Slate",
			"SlateCore",
			"Niagara",
			"AudioExtensions",
			"DeveloperSettings",
			"AIModule"
		});
	}
}
