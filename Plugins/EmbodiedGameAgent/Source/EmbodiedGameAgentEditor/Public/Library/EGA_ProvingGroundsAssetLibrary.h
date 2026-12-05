// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "EGA_ProvingGroundsAssetLibrary.generated.h"

class UEGA_CharacterCardDataAsset;
class UEGA_ConfigDataAsset;
class UEGA_LorebookDataAsset;
class UEGA_SkillDataAsset;
class UStateTree;

/**
 * Deterministic C++ Showcase Content & Map Generator for `EmbodiedGameAgent` (`/EmbodiedGameAgent/...`).
 *
 * Materializes 100% self-contained `.uasset` and `.umap` packages into `Plugins/EmbodiedGameAgent/Content/`:
 * 1. `/EmbodiedGameAgent/Settings/DA_EGA_DefaultConfig` (`UEGA_ConfigDataAsset` initialized from `MakeRealisticPreset()`)
 * 2. `/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_InnkeeperTom`, `DA_EGA_Card_WitnessMara`, `DA_EGA_Card_GuardRoderick`,
 *    `DA_EGA_Card_BardFinn`, `DA_EGA_Card_MerchantGarrick` (`UEGA_CharacterCardDataAsset`, `<=150`-char Chinese personas)
 * 3. `/EmbodiedGameAgent/Data/Lorebooks/DA_EGA_Lore_OakhavenTavern` (`UEGA_LorebookDataAsset`, Blue-Light + permission-masked Green-Light)
 * 4. `/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_Bartender`, `DA_EGA_Skill_MerchantHaggle`, `DA_EGA_Skill_GuardInterrogation`
 * 5. `/EmbodiedGameAgent/AI/ST_EGA_NPCMaster` (`UStateTree` using `UStateTreeAIComponentSchema`, evaluator, and compiled Step-3 graph)
 * 6. `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds` (`.umap` pre-wired with `AEGA_ProvingGroundsGameMode`, lit hall geometry,
 *    NavMesh bounds + built `RecastNavMesh`, `PlayerStart`, `AEGA_ProvingGroundsBuilder`, and `AEGA_SandboxArenaManager`).
 */
UCLASS()
class EMBODIEDGAMEAGENTEDITOR_API UEGA_ProvingGroundsAssetLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Deterministically creates and saves all Proving Grounds `.uasset` DataAssets and `L_EGA_ProvingGrounds.umap`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|ProvingGrounds")
	static bool GenerateAllProvingGroundsAssets();

	/** Generates `/EmbodiedGameAgent/Settings/DA_EGA_DefaultConfig` from `FEGA_FeatureConfig::MakeRealisticPreset()`. */
	static UEGA_ConfigDataAsset* GenerateDefaultConfigAsset();

	/** Generates all 5 showcase `UEGA_CharacterCardDataAsset` packages under `/EmbodiedGameAgent/Data/Cards/`. */
	static bool GenerateShowcaseCharacterCards(TArray<UEGA_CharacterCardDataAsset*>& OutCards);

	/** Generates `/EmbodiedGameAgent/Data/Lorebooks/DA_EGA_Lore_OakhavenTavern`. */
	static UEGA_LorebookDataAsset* GenerateOakhavenLorebookAsset();

	/** Generates all 3 showcase `UEGA_SkillDataAsset` packages under `/EmbodiedGameAgent/Data/Skills/`. */
	static bool GenerateShowcaseSkillAssets(
		UEGA_SkillDataAsset*& OutBartenderSkill,
		UEGA_SkillDataAsset*& OutMerchantHaggleSkill,
		UEGA_SkillDataAsset*& OutGuardInterrogationSkill);

	/** Generates `/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_UniversalEmbodied` (core 6 universal embodied MCP primitives). */
	static UEGA_SkillDataAsset* GenerateUniversalEmbodiedSkillAsset();

	/** Generates contextual hot-mounted skills (`DA_EGA_Skill_Commerce` & `DA_EGA_Skill_CrisisResponse`) keeping total <= 8 tools. */
	static bool GenerateContextualSkillAssets(
		UEGA_SkillDataAsset*& OutCommerceSkill,
		UEGA_SkillDataAsset*& OutCrisisSkill);

	/**
	 * Generates `/EmbodiedGameAgent/AI/ST_EGA_NPCMaster` as the EGA v4 6-State Pure Physical StateTree
	 * (`Incapacitated` > `CombatReflex` > `ActiveConversation` > `AwaitingDeliberation` > `State_ExecuteActionPlan` > `DailyLivingUtility`),
	 * strictly depth `<= 4`, ZERO legacy `State_MCP_*` branches, and compiled with 0 errors/warnings.
	 */
	static UStateTree* GenerateMasterNPCStateTreeAsset(FString* OutValidationReport = nullptr);

	/** Blueprint/Editor alias forwarding directly to `GenerateMasterNPCStateTreeAsset` (EGA v4 Blueprint §1). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|ProvingGrounds")
	static UStateTree* BuildAndSaveMasterStateTreeAsset(FString& OutValidationReport);

	/** Generates `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds.umap` wired to the generated `DA_EGA_*` and `ST_EGA_NPCMaster` assets. */
	static bool GenerateProvingGroundsMapAsset(
		UEGA_ConfigDataAsset* InDefaultConfig,
		UEGA_LorebookDataAsset* InTavernLorebook,
		UEGA_SkillDataAsset* InBartenderSkill,
		UEGA_SkillDataAsset* InMerchantHaggleSkill,
		UEGA_SkillDataAsset* InGuardInterrogationSkill,
		UStateTree* InMasterStateTree = nullptr);
};

/**
 * Headless C++ Commandlet (`-run=EmbodiedGameAgentEditor.EGA_BuildProvingGrounds`) invoking `UEGA_ProvingGroundsAssetLibrary::GenerateAllProvingGroundsAssets()`
 * to materialize all `Plugins/EmbodiedGameAgent/Content/` `.uasset` and `.umap` showcase packages without Python scripts.
 */
UCLASS()
class EMBODIEDGAMEAGENTEDITOR_API UEGA_BuildProvingGroundsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UEGA_BuildProvingGroundsCommandlet();

	virtual int32 Main(const FString& Params) override;
};
