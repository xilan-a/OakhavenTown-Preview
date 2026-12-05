// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "EGA_SkillDataAsset.generated.h"

/**
 * Parameter descriptor for a progressive Skill MCP tool signature (Master TDD v3.0 §4.3 & §5.1).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_MCPToolParamDescriptor
{
	GENERATED_BODY()

	/** Argument field name exposed to LLM tool schema (e.g. "TargetId", "Quantity", "UnitPriceRatio"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Skill")
	FString ParamName;

	/** JSON primitive type label ("string", "integer", "number", "boolean"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Skill")
	FString ParamType = TEXT("string");

	/** Concise semantic hint for parameter filling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Skill")
	FString Description;

	/** Whether this parameter is mandatory when invoking the tool. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Skill")
	bool bRequired = true;
};

/**
 * Local MCP tool signature bundled inside a progressive UEGA_SkillDataAsset (Master TDD v3.0 §4.3, §5.1 & §7.1).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_MCPToolSignature
{
	GENERATED_BODY()

	/** High-level semantic verb tool name (e.g. "ServeDrink", "OpenTrade", "ReportSuspect"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Skill")
	FString ToolName;

	/** Concise natural-language description of when the NPC should invoke this tool. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Skill")
	FString Description;

	/** Downstream StateTree event tag fired upon Sovereignty Gate approval (MUST be under StateTreeEvent.EGA.*). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Skill", meta = (Categories = "StateTreeEvent.EGA"))
	FGameplayTag IntentEventTag;

	/** Structured parameter descriptors for this tool. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Skill")
	TArray<FEGA_MCPToolParamDescriptor> Parameters;

	/** When true, Sovereignty Gate verifies NPC inventory ownership of TargetId before dispatch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Skill")
	bool bRequiresInventoryOwnershipCheck = false;

	/** When true, Sovereignty Gate clamps UnitPriceRatio >= MinTradePriceFloorRatio. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Skill")
	bool bRequiresPriceFloorClamp = false;

	/**
	 * Explicit inventory commit timing policy (Refactor 1) eliminating fragile tool-name string guesses:
	 * - `ImmediateOnApproval`: transfer inside `ExecuteToolCallAuthoritative`.
	 * - `DeferredToActionPlanStep`: transfer inside `CommitInventoryOrTrade` step of `ActionPlanSteps`.
	 * - `None`: never transfer stock.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Skill|ActionPlan")
	EEGA_InventoryCommitTiming InventoryCommitTiming = EEGA_InventoryCommitTiming::None;

	/**
	 * Data-driven HTN-lite atomic step sequence executed by `ST_EGA_NPCMaster::State_ExecuteActionPlan` (Refactor 1).
	 * Adding new tools (e.g. `Forge_Sword`, `Unlock_Chest`) only populates this array — zero StateTree edits needed!
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Skill|ActionPlan")
	TArray<FEGA_ActionStep> ActionPlanSteps;

	/** When true, a physical step failure walks the NPC back to its assigned workstation after reporting `@Depth 0`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Skill|ActionPlan")
	bool bReturnToWorkStationOnFailure = false;

	/** When true, a physical step failure triggers immediate proactive NPC apology/explanation speech. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Skill|ActionPlan")
	bool bProactiveSpeakOnFailure = false;
};

/**
 * Progressive Disclosure Skill DataAsset decoupling "who the NPC is" from "how a job/SmartObject is operated" (Master TDD v3.0 §4.3).
 * Enforces <= 200-char SOP instruction and 2..4 local MCP tool signatures per skill to prevent small-model attention collapse.
 */
UCLASS(BlueprintType, meta = (DisplayName = "EGA Skill Data Asset"))
class EMBODIEDGAMEAGENT_API UEGA_SkillDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxSOPInstructionChars = 200;
	static constexpr int32 MinToolsPerSkill = 2;
	static constexpr int32 MaxToolsPerSkill = 4;
	static constexpr int32 MaxUniversalToolsPerSkill = 6;

	/** Unique skill identifier tag under EGA.Skill.* (e.g. EGA.Skill.Bartender). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "EGA|Skill", meta = (Categories = "EGA.Skill"), AssetRegistrySearchable)
	FGameplayTag SkillTag;

	/** Human-readable skill display name. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "EGA|Skill")
	FText DisplayName;

	/** Standard Operating Procedure & negotiation rules (strictly <= 200 characters). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "EGA|Skill", meta = (MultiLine = "true"))
	FString SOPInstruction;

	/** Exclusive local MCP tool signatures granted while this skill is mounted (strictly 2..4 tools). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "EGA|Skill")
	TArray<FEGA_MCPToolSignature> ToolSignatures;

	/**
	 * Optional `EGA.Knowledge.*` authority tags required for System 1 to dynamically hot-mount this skill
	 * from the global world registry (e.g. `EGA.Knowledge.TownGuard` prevents Blacksmiths/Citizens from
	 * receiving `GuardInterrogation`). Leave empty for general/per-NPC candidate skills.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "EGA|Skill", meta = (Categories = "EGA.Knowledge"))
	FGameplayTagContainer RequiredKnowledgeTagsForDynamicMount;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	/** Validates SkillTag, <= 200-char SOPInstruction budget, and 2..4 valid unique ToolSignatures with StateTreeEvent.EGA tags. */
	bool ValidateSkillContract(FString* OutError = nullptr) const;

	/** Formats SOP + tool list into a compact prompt block for Harness slot #4. */
	FString FormatSkillPromptBlock() const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
