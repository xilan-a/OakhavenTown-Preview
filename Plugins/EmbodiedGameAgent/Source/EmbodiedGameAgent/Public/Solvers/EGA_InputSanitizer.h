// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "EGA_InputSanitizer.generated.h"

struct FEGA_FeatureConfig;

/**
 * Deterministic System 0 player input sanitization & anti-repeat escalation verdict (Master TDD v3.0 §8.1, §8.2 & §8.3).
 */
UENUM(BlueprintType)
enum class EEGA_InputSanitizeVerdict : uint8
{
	Normal					UMETA(DisplayName = "Normal Valid Input"),
	BypassDisabledEngine	UMETA(DisplayName = "Bypass - Emergent Agent Engine Disabled"),
	RejectedEmptyInput		UMETA(DisplayName = "Rejected - Empty or Pure Control Tokens"),
	RejectedLowEntropySpam	UMETA(DisplayName = "Rejected - Low Entropy or Single-Char Spam"),
	RepeatWarning1			UMETA(DisplayName = "1st Repeat - Mild Confusion Directive"),
	RepeatIrritated2		UMETA(DisplayName = "2nd Repeat - Irritated Impatience Directive"),
	QuarantineIgnore3		UMETA(DisplayName = "3rd+ Repeat - Zero-LLM Quarantine & IgnorePlayer")
};

/**
 * Result packet emitted by FEGA_InputSanitizer::SanitizePlayerInput.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_InputSanitizeResult
{
	GENERATED_BODY()

	/** Final gate classification for this turn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	EEGA_InputSanitizeVerdict Verdict = EEGA_InputSanitizeVerdict::Normal;

	/** Cleaned and (when length gate is enabled) length-truncated player utterance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	FString SanitizedInput;

	/** Fictional-world sandwich-wrapped utterance ready for Harness Slot #7 injection. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	FString SandwichWrappedInput;

	/** Optional @Depth 0 Author's Note / Director Directive injected when player repeats questions (1st/2nd repeat). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	FString DirectorDirectiveAtDepth0;

	/** Local 0-LLM fallback NPC bark used when input is rejected or quarantined. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	FString LocalFallbackBark;

	/** Downstream StateTree event tag fired on zero-LLM quarantine (e.g. StateTreeEvent.EGA.System.IgnorePlayer). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer", meta = (Categories = "StateTreeEvent.EGA"))
	FGameplayTag TriggeredStateTreeEventTag;

	/** Computed character-level Shannon information entropy in bits. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	float ShannonEntropyBits = 0.0f;

	/** Highest single-character frequency ratio in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	float MaxSingleCharRepeatRatio = 0.0f;

	/** Highest similarity score against recent 4-turn player input history in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	float MaxHistorySimilarity = 0.0f;

	/** Cooldown duration in seconds when entering QuarantineIgnore3. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	float CooldownSeconds = 0.0f;

	/** Number of matching turns found in recent player input history. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	int32 MatchedRepeatCount = 0;

	/** True when raw input exceeded MaxPlayerInputChars and was hard-truncated. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	bool bWasTruncated = false;

	/** True when fake system delimiters or prompt-injection control tokens were stripped. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	bool bStrippedControlTokens = false;

	/** True only when System 2 LLM inference is permitted for this turn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	bool bAllowLLMCall = true;

	/** Context Quarantine law (TDD §8.3): false for spam/quarantine turns so garbage never enters Sliding Context or SQLite memory. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	bool bAllowContextAndMemoryWrite = true;

	/** True when bEnableEmergentAgentEngine == false and host should route to IEGA_QuestGuardPort::TriggerFallbackStaticDialogue. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sanitizer")
	bool bTriggerStaticFallbackDialogue = false;
};

/**
 * Stateless 0ms System 0 player input sanitizer, Shannon entropy anti-spam filter, 4-turn anti-repeat escalator,
 * and TDD §8.1 fictional-world sandwich wrapper.
 */
struct EMBODIEDGAMEAGENT_API FEGA_InputSanitizer
{
	/** Minimum character count required before applying statistical entropy / single-char repeat rejection. */
	static constexpr int32 MinCharsForEntropyGate = 4;

	/** Bigram Jaccard similarity threshold above which two utterances count as semantically/literally repeated. */
	static constexpr float RepeatSimilarityThreshold = 0.80f;

	/** Evaluates player input using UEGA_DeveloperSettings::GetActiveConfig(). */
	static FEGA_InputSanitizeResult SanitizePlayerInput(
		const FString& RawInput,
		const TArray<FString>& RecentPlayerHistory,
		const FString& PersonaName = TEXT("NPC"));

	/** Evaluates player input against an explicit FEGA_FeatureConfig snapshot. */
	static FEGA_InputSanitizeResult SanitizePlayerInput(
		const FString& RawInput,
		const TArray<FString>& RecentPlayerHistory,
		const FEGA_FeatureConfig& Config,
		const FString& PersonaName = TEXT("NPC"));

	/** Strips fake chat-template delimiters, <think> tags, and prompt-injection markers. */
	static FString StripControlAndInjectionTokens(const FString& RawInput, bool* bOutModified = nullptr);

	/** Computes character-level Shannon entropy H = -sum(p_i * log2(p_i)) in bits. */
	static float ComputeShannonEntropyBits(const FString& Text);

	/** Computes max(count(c)) / len(Text) in [0.0, 1.0]. */
	static float ComputeMaxSingleCharRepeatRatio(const FString& Text);

	/** Computes literal + character-bigram Jaccard similarity between two utterances in [0.0, 1.0]. */
	static float ComputeBigramJaccardSimilarity(const FString& TextA, const FString& TextB);

	/** Wraps sanitized player speech inside Master TDD v3.0 §8.1 fictional-world sandwich delimiters. */
	static FString WrapSandwichBoundary(const FString& SanitizedInput, const FString& PersonaName = TEXT("NPC"));
};
