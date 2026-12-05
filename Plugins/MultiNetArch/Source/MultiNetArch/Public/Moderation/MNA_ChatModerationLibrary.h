// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "MNA_ChatModerationLibrary.generated.h"

struct FMNA_FeatureConfig;

UENUM(BlueprintType)
enum class EMNA_ChatModerationVerdict : uint8
{
	Allowed,
	AllowedMasked,
	RejectedEmpty,
	RejectedTooLong,
	RejectedCharset,
	RejectedUrl,
	RejectedSensitive,
	RejectedSpamDuplicate,
	RejectedSpamFlood,
	RejectedRateLimited,
	RejectedMuted,
	RejectedSlowMode
};

USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_ChatModerationResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Moderation")
	EMNA_ChatModerationVerdict Verdict = EMNA_ChatModerationVerdict::Allowed;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Moderation")
	FString SanitizedText;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Moderation")
	FString FeedbackText;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Moderation")
	int32 MaskedHitCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Moderation")
	float MuteRemainingSeconds = 0.0f;

	bool IsAllowed() const
	{
		return Verdict == EMNA_ChatModerationVerdict::Allowed || Verdict == EMNA_ChatModerationVerdict::AllowedMasked;
	}
};

struct FMNA_RecentNormalizedChatEntry
{
	FString NormalizedText;
	double TimestampSeconds = 0.0;
};

USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_ChatSpamState
{
	GENERATED_BODY()

	TArray<double> RecentSendTimestamps;
	TArray<FMNA_RecentNormalizedChatEntry> RecentNormalizedMessages;
	int32 StrikeCount = 0;
	double LastStrikeTimeSeconds = 0.0;
	double AutoMuteUntilSeconds = 0.0;
	double LastAcceptedSendTimeSeconds = -1000.0;

	void Reset()
	{
		RecentSendTimestamps.Reset();
		RecentNormalizedMessages.Reset();
		StrikeCount = 0;
		LastStrikeTimeSeconds = 0.0;
		AutoMuteUntilSeconds = 0.0;
		LastAcceptedSendTimeSeconds = -1000.0;
	}
};

DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FMNA_OnExternalChatModerationHook,
	const FString& /*RawText*/,
	const FMNA_FeatureConfig& /*Config*/,
	FMNA_ChatModerationResult& /*InOutResult*/);

/**
 * Commercial-grade stateless/per-sender chat content moderation, script whitelist, URL blocker,
 * O(N) Aho-Corasick multi-pattern sensitive word matcher, and escalating anti-spam engine.
 */
UCLASS()
class MULTINETARCH_API UMNA_ChatModerationLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static FMNA_ChatModerationResult ModerateChatMessage(
		const FString& RawText,
		const struct FMNA_FeatureConfig& Config,
		FMNA_ChatSpamState& InOutSpamState,
		double NowSeconds,
		float RoomSlowModeSeconds = 0.0f,
		const UObject* WorldContextObject = nullptr);

	/** Surrogate-pair-safe UTF-16 truncation (never splits a high/low surrogate Emoji or CJK Ext-B character) */
	UFUNCTION(BlueprintPure, Category = "MNA|Moderation")
	static FString TruncateUtf16Safe(const FString& InText, int32 MaxCodeUnits);

	/** Unconditionally strips BiDi override/embedding controls, malformed surrogates, and isolated zero-width characters */
	UFUNCTION(BlueprintPure, Category = "MNA|Moderation")
	static FString StripUnsafeInvisibleChars(const FString& InText);

	UFUNCTION(BlueprintPure, Category = "MNA|Moderation")
	static bool ContainsDisallowedCharacters(const FString& Text, FString& OutFirstBadChar);

	UFUNCTION(BlueprintPure, Category = "MNA|Moderation")
	static bool ContainsUrl(const FString& Text);

	UFUNCTION(BlueprintPure, Category = "MNA|Moderation")
	static bool ContainsSensitiveWords(const FString& Text);

	UFUNCTION(BlueprintPure, Category = "MNA|Moderation")
	static FString MaskSensitiveWords(const FString& Text, int32& OutHitCount);

	static FString MaskSensitiveWordsWithConfig(const FString& Text, const struct FMNA_FeatureConfig& Config, int32& OutHitCount);

	UFUNCTION(BlueprintPure, Category = "MNA|Moderation")
	static FString SanitizeNicknameForDisplay(const FString& Nickname);

	static FString NormalizeForMatching(const FString& Text);
	static void ReloadSensitiveLexicon();

	/** Asynchronously pre-compile the active sensitive lexicon automaton on a background thread pool worker */
	UFUNCTION(BlueprintCallable, Category = "MNA|Moderation")
	static void PrewarmSensitiveLexiconAsync();

	/** Asynchronously pre-compile the sensitive lexicon automaton for an explicit configuration snapshot */
	static void PrewarmSensitiveLexiconWithConfigAsync(const struct FMNA_FeatureConfig& Config);

	/** Returns total number of unique normalized sensitive patterns currently compiled in the Aho-Corasick automaton */
	UFUNCTION(BlueprintPure, Category = "MNA|Moderation")
	static int32 GetLoadedSensitiveWordCount();

	/** Returns path to the bundled MultiNetArch CN+EN curated sensitive lexicon file */
	UFUNCTION(BlueprintPure, Category = "MNA|Moderation")
	static FString GetBundledLexiconFilePath();

	/** Optional global native hook for cloud/platform content moderation providers (prefer scoped RegisterExternalModerationHook for multi-PIE isolation) */
	static FMNA_OnExternalChatModerationHook& GetExternalModerationHook();

	/** Register a cloud/external moderation hook isolated to a UWorld or UGameInstance (auto-pruned when scope object expires) */
	static FDelegateHandle RegisterExternalModerationHook(
		const UObject* ScopeContextObject,
		const FMNA_OnExternalChatModerationHook::FDelegate& Delegate);

	/** Unregister a previously registered scoped moderation hook */
	static void UnregisterExternalModerationHook(FDelegateHandle Handle);

	/** Clear all scoped moderation hooks bound to the given UWorld or UGameInstance context */
	static void ClearExternalModerationHooksForContext(const UObject* ScopeContextObject);
};
