// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "SmartObjectDefinition.h"
#include "SmartObjectTypes.h"
#include "EGA_SmartObjectSkillData.generated.h"

class UEGA_SkillDataAsset;
class USmartObjectDefinition;
struct FSmartObjectDefinitionDataProxy;

/**
 * Concrete UE 5.9 SmartObject behavior definition enabling `USmartObjectSubsystem::MarkSlotAsOccupied<UEGA_SmartObjectBehaviorDefinition>`
 * for EGA-managed world props, workstations, doors, chairs, and beds.
 */
UCLASS(EditInlineNew)
class EMBODIEDGAMEAGENT_API UEGA_SmartObjectBehaviorDefinition : public USmartObjectBehaviorDefinition
{
	GENERATED_BODY()
};

/**
 * Progressive-disclosure Skill & location station metadata attached to a SmartObject definition or slot
 * (`USmartObjectDefinition` / `FSmartObjectSlotDefinition::DefinitionData`, Master TDD v3.0 §4.3 & §7.1).
 *
 * Allows any NPC claiming a SmartObject station (e.g. tavern bar counter, blacksmith anvil, guard desk)
 * to hot-mount station-specific `UEGA_SkillDataAsset` SOPs and local MCP tool signatures (`<= 8` active cap)
 * while occupying the slot, and cleanly unmount them when leaving the station.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "EGA SmartObject Progressive Skill Data"))
struct EMBODIEDGAMEAGENT_API FEGA_SmartObjectSkillDefinitionData : public FSmartObjectDefinitionData
{
	GENERATED_BODY()

	/** Progressive Skill DataAssets mounted onto `UEGA_AgentComponent` while occupying this SmartObject / slot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent")
	TArray<TObjectPtr<UEGA_SkillDataAsset>> ProgressiveSkills;

	/** Optional geographic station location tag applied to `UEGA_AgentComponent::CurrentLocationTag` while mounted. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent", meta = (Categories = "EGA.Location"))
	FGameplayTag StationLocationTag;

	/** Wraps this struct into an `FSmartObjectDefinitionDataProxy` for `FSmartObjectSlotDefinition::DefinitionData`. */
	FSmartObjectDefinitionDataProxy ToDefinitionDataProxy() const;

	/** Extracts progressive skills and station location tag from a `USmartObjectDefinition` (slot-level overriding object-level). */
	static bool ExtractSkillsFromSmartObjectDefinition(
		const USmartObjectDefinition* Definition,
		int32 SlotIndex,
		TArray<const UEGA_SkillDataAsset*>& OutSkills,
		FGameplayTag& OutLocationTag);
};

/**
 * Extracts progressive `UEGA_SkillDataAsset` pointers and `StationLocationTag` from `Definition` at `SlotIndex`
 * (combining object-level default `FEGA_SmartObjectSkillDefinitionData` with slot-level `DefinitionData` when valid).
 */
EMBODIEDGAMEAGENT_API bool ExtractSkillsFromSmartObjectDefinition(
	const USmartObjectDefinition* Definition,
	int32 SlotIndex,
	TArray<const UEGA_SkillDataAsset*>& OutSkills,
	FGameplayTag& OutLocationTag);
