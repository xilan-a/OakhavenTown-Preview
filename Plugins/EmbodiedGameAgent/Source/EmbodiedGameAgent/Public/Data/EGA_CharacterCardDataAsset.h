// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "EGA_CharacterCardDataAsset.generated.h"

/**
 * Tag-gated persona evolution or macro world situation rule (Master TDD v3.0 §4.1).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_PersonaOverrideRule
{
	GENERATED_BODY()

	/** Triggering state or world tag under EGA.* (e.g. EGA.State.Bankrupt, EGA.State.Bereaved). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|CharacterCard", meta = (Categories = "EGA"))
	FGameplayTag ConditionTag;

	/** Persona evolution or world-awareness prompt snippet appended when ConditionTag is active. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|CharacterCard", meta = (MultiLine = "true"))
	FString OverridePromptSnippet;

	/** Higher-priority rules assemble earlier when multiple overrides match. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|CharacterCard")
	int32 Priority = 0;
};

/**
 * Worldview-agnostic personality & value weights modulating bottom-up autonomous decisions & curiosity cadence.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_NPCDriveProfile
{
	GENERATED_BODY()

	/** Respect for law, property norms, and contracts [0=outlaw/opportunist .. 1=strictly law-abiding]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|CharacterCard", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Lawfulness01 = 0.7f;

	/** Material motivation / willingness to haggle, bribe, or cut corners for coin [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|CharacterCard", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Greed01 = 0.4f;

	/** Readiness to escalate disputes physically rather than yield or retreat [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|CharacterCard", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Aggression01 = 0.3f;

	/** Drive to seek peer chats, gossip, and communal venues [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|CharacterCard", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Sociability01 = 0.5f;

	/** Drive to explore, take detours, and investigate anomalies [0..1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|CharacterCard", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Curiosity01 = 0.5f;

	FString FormatCompact() const
	{
		return FString::Printf(
			TEXT("Law=%.2f,Greed=%.2f,Aggro=%.2f,Social=%.2f,Curiosity=%.2f"),
			Lawfulness01, Greed01, Aggression01, Sociability01, Curiosity01);
	}
};

/**
 * Data-driven initial directed social edge seeded into the host social graph (`USGAS_SocialGraphSubsystem`) on spawn.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_InitialSocialEdgeSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|CharacterCard")
	FName TargetEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|CharacterCard", meta = (ClampMin = "-100.0", ClampMax = "100.0"))
	float InitialAffinity = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|CharacterCard", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float InitialTrust = 50.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|CharacterCard", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float InitialFear = 0.0f;

	/** Signed initial debt (`> 0` means TargetEntityId owes this NPC; `< 0` means this NPC owes TargetEntityId). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|CharacterCard")
	int32 InitialDebtCoins = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|CharacterCard", meta = (Categories = "Sim.Relation"))
	FGameplayTagContainer InitialRelationTags;
};

/**
 * Dynamic SillyTavern-style Character Card DataAsset (Master TDD v3.0 §4.1 & EGA v3 Pillar 3).
 * Separates static <=150-char core persona from tag-gated life-event evolution, macro world awareness,
 * anti-spoiler knowledge masks, and worldview-agnostic schedule/drive/initial-social data.
 */
UCLASS(BlueprintType, meta = (DisplayName = "EGA Character Card Data Asset"))
class EMBODIEDGAMEAGENT_API UEGA_CharacterCardDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxCorePersonaChars = 150;

	/** Unique authoritative NPC identifier (e.g. "NPC_Bartender_OldTom"). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "01_Identity", AssetRegistrySearchable)
	FName NpcId = NAME_None;

	/** Localized display name shown in dialogue UI. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "01_Identity")
	FText DisplayName;

	/** Layer 1: Static core persona, values, speech quirks & few-shot anchor (strictly <= 150 chars). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "02_CorePersona", meta = (MultiLine = "true"))
	FString CorePersona;

	/** Layer 2/3: Persona evolution overrides gated by active NPC state tags (e.g. EGA.State.Bankrupt, EGA.State.Bereaved). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "03_PersonaEvolution")
	TArray<FEGA_PersonaOverrideRule> PersonaOverrideRules;

	/** Layer 3/4: Macro world situation tags this NPC is sensitive to (e.g. EGA.World.MartialLaw). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "04_WorldAwareness", meta = (Categories = "EGA"))
	FGameplayTagContainer WorldSituationAwarenessTags;

	/** Optional rich narrative snippets mapped to macro world situation tags. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "04_WorldAwareness")
	TArray<FEGA_PersonaOverrideRule> WorldSituationRules;

	/** Baseline knowledge permission mask controlling Lorebook anti-spoiler access (e.g. EGA.Knowledge.Public, EGA.Knowledge.TavernStaff). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "05_KnowledgePermissions", meta = (Categories = "EGA.Knowledge"))
	FGameplayTagContainer KnowledgePermissionTags;

	/** Static character archetype motion style axis (e.g. EGA.AnimStyle.Archetype.Drunkard / TownGuard / Elder). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "06_EmbodimentStyle", meta = (Categories = "EGA.AnimStyle.Archetype"))
	FGameplayTag ArchetypeStyleTag;

	/** Zero-shot TTS voice profile identifier forwarded to IEGA_TTSPort (e.g. "Voice_OldTom", "Voice_GuardRoderick"). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "06_EmbodimentStyle")
	FName VoiceId = NAME_None;

	/** Baseline TTS speech rate multiplier [0.7..1.4] for character voice pacing. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "06_EmbodimentStyle", meta = (ClampMin = "0.7", ClampMax = "1.4"))
	float VoiceSpeechRate = 1.0f;

	// --------------------------------------------------------------------------------------------
	// 07. Data-Driven Schedule, Drives & Initial Social Relations (EGA v3 Worldview-Agnostic)
	// --------------------------------------------------------------------------------------------

	/** Weekly rest days as `DayOfWeek` indices (`0=Monday .. 6=Sunday`). Replaces all hardcoded NPC rest-day checks! */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_ScheduleAndDrives")
	TArray<int32> WeeklyRestDays;

	/** Optional human-readable weekly routine / rest-day note injected into Autonomous ReAct planning. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_ScheduleAndDrives")
	FString WeeklyScheduleSummary;

	/** Data-driven personality value weights modulating bottom-up autonomous decisions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_ScheduleAndDrives")
	FEGA_NPCDriveProfile DriveProfile;

	/** Initial directed social edges seeded into the host social graph on spawn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_ScheduleAndDrives")
	TArray<FEGA_InitialSocialEdgeSpec> InitialSocialEdges;

	/** Optional data-driven personal workplace SmartObject ID (eliminates hardcoded name matching in Harness). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_ScheduleAndDrives")
	FName PersonalWorkplaceId = NAME_None;

	/** Optional data-driven personal home dining SmartObject ID. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_ScheduleAndDrives")
	FName PersonalHomeTableId = NAME_None;

	/** Optional data-driven personal bed / rest SmartObject ID. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_ScheduleAndDrives")
	FName PersonalBedId = NAME_None;

	/** Preferred social/leisure venue tag used during rest days and evening leisure. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_ScheduleAndDrives", meta = (Categories = "EGA.Location,EGA.Interactable"))
	FGameplayTag PreferredSocialVenueTag;

	/** EGA v5: Optional personal long-term life aspirations / curiosities sparking emergent `SelfMotivated` tasks during idle windows. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_ScheduleAndDrives")
	TArray<FString> AspirationSeeds;

	/** Returns true when `DayOfWeek` (`0..6`) appears in `WeeklyRestDays`. */
	UFUNCTION(BlueprintPure, Category = "EGA|CharacterCard")
	bool IsRestDay(int32 DayOfWeek) const { return WeeklyRestDays.Contains(FMath::Clamp(DayOfWeek, 0, 6)); }

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	/** Validates that CorePersona is non-empty and <= 150 characters. */
	bool IsCorePersonaWithinBudget(FString* OutReason = nullptr) const;

	/** Assembles the dynamic character card prompt block given active NPC state tags and global world tags. */
	FString AssembleCharacterPrompt(
		const FGameplayTagContainer& ActiveStateTags,
		const FGameplayTagContainer& ActiveWorldTags) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
