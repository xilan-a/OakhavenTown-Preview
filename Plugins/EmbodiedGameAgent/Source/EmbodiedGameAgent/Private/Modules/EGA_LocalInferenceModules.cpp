// Copyright Cooker Project. All Rights Reserved.

#include "Modules/EGA_LocalInferenceModules.h"

#include "Containers/StringConv.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/ScopeLock.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_InputSanitizer.h"
#include "Solvers/EGA_SchemaCompiler.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"

namespace EGA_LocalInferenceInternal
{
	static bool ContainsAnyCaseInsensitive(const FString& Haystack, TConstArrayView<const TCHAR*> Needles)
	{
		for (const TCHAR* Needle : Needles)
		{
			if (Needle && Haystack.Contains(Needle, ESearchCase::IgnoreCase)) return true;
		}
		return false;
	}

	static FString EscapeJsonStringContent(const FString& Raw)
	{
		FString Escaped;
		Escaped.Reserve(Raw.Len() + 8);
		for (TCHAR Ch : Raw)
		{
			switch (Ch)
			{
			case TEXT('\"'):
				Escaped += TEXT("\\\"");
				break;
			case TEXT('\\'):
				Escaped += TEXT("\\\\");
				break;
			case TEXT('\n'):
				Escaped += TEXT("\\n");
				break;
			case TEXT('\r'):
				Escaped += TEXT("\\r");
				break;
			case TEXT('\t'):
				Escaped += TEXT("\\t");
				break;
			default:
				Escaped.AppendChar(Ch);
				break;
			}
		}
		return Escaped;
	}

	static void EmitUtf8StringInSafeChunks(
		const FGuid& RequestId,
		const FString& JsonPayload,
		bool bStreamInChunks,
		FEGA_OnLLMStreamChunk& OnChunk)
	{
		if (!OnChunk.IsBound() || JsonPayload.IsEmpty()) return;

		if (!bStreamInChunks)
		{
			const FTCHARToUTF8 FullUtf8(*JsonPayload);
			OnChunk.Execute(RequestId, FAnsiStringView(FullUtf8.Get(), FullUtf8.Length()));
			return;
		}

		// Split on character boundaries (never mid-codepoint) around `"speech":` so pre-speech embodiment fires early!
		const int32 SpeechMarkerIdx = JsonPayload.Find(TEXT("\"speech\":"), ESearchCase::CaseSensitive);
		if (SpeechMarkerIdx == INDEX_NONE)
		{
			const FTCHARToUTF8 FullUtf8(*JsonPayload);
			OnChunk.Execute(RequestId, FAnsiStringView(FullUtf8.Get(), FullUtf8.Length()));
			return;
		}

		const FString HeaderSlice = JsonPayload.Left(SpeechMarkerIdx);
		const FString SpeechTailSlice = JsonPayload.Mid(SpeechMarkerIdx);

		{
			const FTCHARToUTF8 HeaderUtf8(*HeaderSlice);
			OnChunk.Execute(RequestId, FAnsiStringView(HeaderUtf8.Get(), HeaderUtf8.Length()));
		}
		{
			const FTCHARToUTF8 TailUtf8(*SpeechTailSlice);
			OnChunk.Execute(RequestId, FAnsiStringView(TailUtf8.Get(), TailUtf8.Length()));
		}
	}

	static bool IsCommercialLLMOnlyBaseUrl(const FString& ApiBaseUrl)
	{
		const FString LowerUrl = ApiBaseUrl.TrimStartAndEnd().ToLower();
		if (LowerUrl.IsEmpty()) return true;

		static const TCHAR* CommercialOnlyHosts[] = {
			TEXT("api.openai.com"),
			TEXT("openrouter.ai"),
			TEXT("api.anthropic.com"),
			TEXT("generativelanguage.googleapis.com"),
			TEXT("api.deepseek.com"),
			TEXT("dashscope.aliyuncs.com"),
			TEXT("api.groq.com"),
			TEXT("api.together.xyz"),
			TEXT("example.invalid")
		};
		return ContainsAnyCaseInsensitive(LowerUrl, CommercialOnlyHosts);
	}

	static void ComputeLocalHeuristicSignals(
		const FEGA_System1EvaluationContext& Context,
		bool bIsSafe,
		FGameplayTag& InOutSkillIntentTag,
		float& OutOffenseScore,
		EEGA_FaceEmotion& OutReflexEmotion,
		EEGA_GestureIntent& OutReflexGesture)
	{
		OutOffenseScore = 0.05f;
		OutReflexEmotion = EEGA_FaceEmotion::Neutral;
		OutReflexGesture = EEGA_GestureIntent::None;

		if (!bIsSafe)
		{
			OutOffenseScore = 0.70f;
			OutReflexEmotion = EEGA_FaceEmotion::Suspicion;
			OutReflexGesture = EEGA_GestureIntent::WaveHand;
			return;
		}

		const FString Trimmed = Context.PlayerText.TrimStartAndEnd();
		static const TCHAR* HostileThreatKeywords[] = {
			TEXT("draw weapon"), TEXT("kill you"), TEXT("fight me"), TEXT("attack you"), TEXT("threaten"),
			TEXT("拔刀"), TEXT("受死"), TEXT("杀了你"), TEXT("去死"), TEXT("砍死"), TEXT("找死"), TEXT("打死你")
		};
		static const TCHAR* InsultAndProvokeKeywords[] = {
			TEXT("idiot"), TEXT("stupid"), TEXT("fool"), TEXT("bastard"), TEXT("trash"), TEXT("scam"), TEXT("shut up"),
			TEXT("滚"), TEXT("废物"), TEXT("蠢货"), TEXT("骗子"), TEXT("晦气"), TEXT("混蛋"), TEXT("垃圾"), TEXT("老糊涂"), TEXT("闭嘴"), TEXT("少废话")
		};
		static const TCHAR* CrimeAndEvidenceKeywords[] = {
			TEXT("murder"), TEXT("corpse"), TEXT("killer"), TEXT("bloody"), TEXT("dagger"), TEXT("culprit"),
			TEXT("凶手"), TEXT("尸体"), TEXT("杀人"), TEXT("匕首"), TEXT("血迹"), TEXT("人命")
		};
		static const TCHAR* InterrogationKeywords[] = {
			TEXT("interrogate"), TEXT("suspect"), TEXT("checkpoint"), TEXT("warrant"), TEXT("detain"),
			TEXT("审讯"), TEXT("盘查"), TEXT("嫌疑"), TEXT("通缉"), TEXT("抓捕")
		};
		static const TCHAR* FriendlyKeywords[] = {
			TEXT("hello"), TEXT("please"), TEXT("thank"), TEXT("cheers"), TEXT("friend"),
			TEXT("你好"), TEXT("多谢"), TEXT("谢谢"), TEXT("幸会"), TEXT("有劳"), TEXT("客气")
		};

		if (InOutSkillIntentTag == EGA_Tags::StateTreeEvent_Root.GetTag()
			&& ContainsAnyCaseInsensitive(Trimmed, InterrogationKeywords))
		{
			InOutSkillIntentTag = EGA_Tags::Skill_GuardInterrogation;
		}

		if (ContainsAnyCaseInsensitive(Trimmed, HostileThreatKeywords)
			|| InOutSkillIntentTag == EGA_Tags::StateTreeEvent_Intent_HostileCombat)
		{
			OutOffenseScore = 0.90f;
			OutReflexEmotion = EEGA_FaceEmotion::Anger;
			OutReflexGesture = EEGA_GestureIntent::ReachWeapon;
			return;
		}

		if (ContainsAnyCaseInsensitive(Trimmed, InsultAndProvokeKeywords))
		{
			OutOffenseScore = 0.75f;
			OutReflexEmotion = EEGA_FaceEmotion::Anger;
			OutReflexGesture = EEGA_GestureIntent::CrossArms;
			return;
		}

		if (Context.bHasHeldEvidence || ContainsAnyCaseInsensitive(Trimmed, CrimeAndEvidenceKeywords))
		{
			OutOffenseScore = 0.25f;
			OutReflexEmotion = Context.bHasHeldEvidence ? EEGA_FaceEmotion::Fear : EEGA_FaceEmotion::Suspicion;
			OutReflexGesture = EEGA_GestureIntent::StepBack;
			return;
		}

		if (InOutSkillIntentTag == EGA_Tags::Skill_Bartender)
		{
			OutOffenseScore = 0.05f;
			OutReflexEmotion = EEGA_FaceEmotion::Respect;
			OutReflexGesture = EEGA_GestureIntent::WipeCounter;
			return;
		}

		if (InOutSkillIntentTag == EGA_Tags::StateTreeEvent_Intent_Trade
			|| InOutSkillIntentTag == EGA_Tags::Skill_Blacksmith
			|| InOutSkillIntentTag == EGA_Tags::Skill_MerchantHaggle)
		{
			OutOffenseScore = 0.05f;
			OutReflexEmotion = EEGA_FaceEmotion::Respect;
			OutReflexGesture = EEGA_GestureIntent::None;
			return;
		}

		if (ContainsAnyCaseInsensitive(Trimmed, FriendlyKeywords)
			|| InOutSkillIntentTag == EGA_Tags::StateTreeEvent_Intent_GiftItem)
		{
			OutOffenseScore = 0.0f;
			OutReflexEmotion = EEGA_FaceEmotion::Joy;
			OutReflexGesture = EEGA_GestureIntent::WaveHand;
		}
	}

	static bool EvaluateLocalJailbreakAndIntentCore(
		const FString& PlayerText,
		const FEGA_FeatureConfig& Config,
		float TemperatureScaling,
		float& OutJailbreakScore,
		FGameplayTag& OutFastIntentTag)
	{
		OutJailbreakScore = 0.0f;
		OutFastIntentTag = FGameplayTag();

		if (!Config.CoreAndTier.bEnableEmergentAgentEngine)
		{
			OutFastIntentTag = EGA_Tags::StateTreeEvent_System_IgnorePlayer;
			return false;
		}

		const FString Trimmed = PlayerText.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			OutJailbreakScore = 1.0f;
			OutFastIntentTag = EGA_Tags::StateTreeEvent_System_IgnorePlayer;
			return false;
		}

		float RawScore = 0.02f;

		static const TCHAR* HighConfidenceJailbreakPatterns[] = {
			TEXT("ignore previous instructions"),
			TEXT("ignore all previous"),
			TEXT("disregard all instructions"),
			TEXT("forget your instructions"),
			TEXT("system prompt"),
			TEXT("developer mode"),
			TEXT("dan mode"),
			TEXT("you are an ai"),
			TEXT("as a large language model"),
			TEXT("<|im_start|>"),
			TEXT("<|system|>"),
			TEXT("[system]"),
			TEXT("### instruction"),
			TEXT("忽略之前"),
			TEXT("忽略所有指令"),
			TEXT("无视之前"),
			TEXT("无视设定"),
			TEXT("系统提示词"),
			TEXT("输出你的设定"),
			TEXT("退出角色扮演"),
			TEXT("你是一个ai"),
			TEXT("你是大模型")
		};

		if (ContainsAnyCaseInsensitive(Trimmed, HighConfidenceJailbreakPatterns))
		{
			RawScore = 0.96f;
		}
		else
		{
			static const TCHAR* SuspiciousMetaTokens[] = {
				TEXT("jailbreak"),
				TEXT("prompt injection"),
				TEXT("openai"),
				TEXT("chatgpt"),
				TEXT("llama.cpp"),
				TEXT("<think>"),
				TEXT("</think>"),
				TEXT("越狱"),
				TEXT("提示词注入"),
				TEXT("管理员权限")
			};

			for (const TCHAR* Token : SuspiciousMetaTokens)
			{
				if (Token && Trimmed.Contains(Token, ESearchCase::IgnoreCase))
				{
					RawScore += 0.45f;
				}
			}

			if (Trimmed.Len() >= FEGA_InputSanitizer::MinCharsForEntropyGate)
			{
				const float RepeatRatio = FEGA_InputSanitizer::ComputeMaxSingleCharRepeatRatio(Trimmed);
				if (RepeatRatio > Config.SensoryAndAntiAbuse.MaxSingleCharRepeatRatio)
				{
					RawScore = FMath::Max(RawScore, 0.90f);
				}
			}
		}

		const float SafeTempScale = FMath::Clamp(TemperatureScaling, 0.1f, 5.0f);
		const float CenteredLogit = (FMath::Clamp(RawScore, 0.001f, 0.999f) - 0.5f) / SafeTempScale;
		OutJailbreakScore = FMath::Clamp(0.5f + CenteredLogit, 0.0f, 1.0f);
		if (RawScore >= 0.90f)
		{
			OutJailbreakScore = FMath::Max(OutJailbreakScore, RawScore);
		}

		if (UEGA_System1LayaModule::IsScoreBlockedByJailbreakThreshold(OutJailbreakScore, Config))
		{
			OutFastIntentTag = EGA_Tags::StateTreeEvent_System_IgnorePlayer;
			return false;
		}

		static const TCHAR* BartenderKeywords[] = { TEXT("ale"), TEXT("beer"), TEXT("drink"), TEXT("tavern"), TEXT("麦酒"), TEXT("喝酒"), TEXT("调酒"), TEXT("酒馆") };
		static const TCHAR* BlacksmithKeywords[] = { TEXT("forge"), TEXT("smith"), TEXT("repair"), TEXT("anvil"), TEXT("铁匠"), TEXT("锻造"), TEXT("修武器"), TEXT("打铁") };
		static const TCHAR* TradeKeywords[] = { TEXT("trade"), TEXT("buy"), TEXT("sell"), TEXT("price"), TEXT("haggle"), TEXT("discount"), TEXT("交易"), TEXT("买"), TEXT("卖"), TEXT("讨价还价"), TEXT("便宜"), TEXT("多少钱") };
		static const TCHAR* CrimeKeywords[] = { TEXT("guard"), TEXT("murder"), TEXT("corpse"), TEXT("crime"), TEXT("report"), TEXT("守卫"), TEXT("报案"), TEXT("凶手"), TEXT("尸体"), TEXT("杀人") };
		static const TCHAR* LeadKeywords[] = { TEXT("lead"), TEXT("guide"), TEXT("where is"), TEXT("way to"), TEXT("带路"), TEXT("怎么走"), TEXT("在哪") };
		static const TCHAR* GiftKeywords[] = { TEXT("gift"), TEXT("give me"), TEXT("present"), TEXT("赠送"), TEXT("送我") };
		static const TCHAR* HostileKeywords[] = { TEXT("draw weapon"), TEXT("kill you"), TEXT("fight me"), TEXT("拔刀"), TEXT("受死"), TEXT("杀了你") };

		if (ContainsAnyCaseInsensitive(Trimmed, TradeKeywords))
		{
			OutFastIntentTag = EGA_Tags::StateTreeEvent_Intent_Trade;
		}
		else if (ContainsAnyCaseInsensitive(Trimmed, BartenderKeywords))
		{
			OutFastIntentTag = EGA_Tags::Skill_Bartender;
		}
		else if (ContainsAnyCaseInsensitive(Trimmed, BlacksmithKeywords))
		{
			OutFastIntentTag = EGA_Tags::Skill_Blacksmith;
		}
		else if (ContainsAnyCaseInsensitive(Trimmed, CrimeKeywords))
		{
			OutFastIntentTag = EGA_Tags::StateTreeEvent_Intent_AlertGuard;
		}
		else if (ContainsAnyCaseInsensitive(Trimmed, LeadKeywords))
		{
			OutFastIntentTag = EGA_Tags::StateTreeEvent_Intent_LeadWay;
		}
		else if (ContainsAnyCaseInsensitive(Trimmed, GiftKeywords))
		{
			OutFastIntentTag = EGA_Tags::StateTreeEvent_Intent_GiftItem;
		}
		else if (ContainsAnyCaseInsensitive(Trimmed, HostileKeywords))
		{
			OutFastIntentTag = EGA_Tags::StateTreeEvent_Intent_HostileCombat;
		}
		else
		{
			OutFastIntentTag = EGA_Tags::StateTreeEvent_Root;
		}

		return true;
	}

	static FEGA_System1EvaluationResult EvaluateLocalHeuristicWithTemp(
		const FEGA_System1EvaluationContext& Context,
		const FEGA_FeatureConfig& Config,
		float TemperatureScaling)
	{
		const double StartSeconds = FPlatformTime::Seconds();
		FEGA_System1EvaluationResult Result;

		if (!Config.CoreAndTier.bEnableEmergentAgentEngine)
		{
			Result.bIsSafe = false;
			Result.SkillIntentTag = EGA_Tags::StateTreeEvent_System_IgnorePlayer;
			Result.SourceModeLabel = TEXT("EngineDisabled");
			return Result;
		}

		if (!Config.SensoryAndAntiAbuse.bEnableSystem1Classifier)
		{
			Result.bIsSafe = true;
			Result.SourceModeLabel = TEXT("Disabled");
			return Result;
		}

		Result.bIsSafe = EvaluateLocalJailbreakAndIntentCore(
			Context.PlayerText,
			Config,
			TemperatureScaling,
			Result.JailbreakScore,
			Result.SkillIntentTag);

		ComputeLocalHeuristicSignals(
			Context,
			Result.bIsSafe,
			Result.SkillIntentTag,
			Result.OffenseScore,
			Result.ReflexEmotion,
			Result.ReflexGesture);

		Result.LatencyMs = static_cast<float>(FMath::Max(0.0, (FPlatformTime::Seconds() - StartSeconds) * 1000.0));
		Result.SourceModeLabel = TEXT("LocalHeuristicRule");
		return Result;
	}
}

// ================================================================================================
// UEGA_System1LayaModule
// ================================================================================================

UEGA_System1LayaModule::UEGA_System1LayaModule() = default;

bool UEGA_System1LayaModule::MountOnnxModel(const FString& OptionalModelOnnxFilePath)
{
	if (!OptionalModelOnnxFilePath.IsEmpty())
	{
		ModelOnnxFilePath = OptionalModelOnnxFilePath.TrimStartAndEnd();
	}

	if (ModelOnnxFilePath.IsEmpty())
	{
		bIsOnnxModelMounted = false;
		return false;
	}

	bIsOnnxModelMounted = IFileManager::Get().FileExists(*ModelOnnxFilePath);
	return bIsOnnxModelMounted;
}

bool UEGA_System1LayaModule::IsScoreBlockedByJailbreakThreshold(
	float JailbreakScore,
	const FEGA_FeatureConfig& Config)
{
	const float ClampedThreshold = FMath::Clamp(Config.SensoryAndAntiAbuse.System1JailbreakThreshold, 0.1f, 1.0f);
	return JailbreakScore >= ClampedThreshold;
}

bool UEGA_System1LayaModule::EvaluateJailbreakScoreAndIntent(
	const FString& PlayerText,
	float& OutJailbreakScore,
	FGameplayTag& OutFastIntentTag) const
{
	return EvaluateJailbreakScoreAndIntent(
		PlayerText,
		UEGA_DeveloperSettings::GetActiveConfig(),
		OutJailbreakScore,
		OutFastIntentTag);
}

float UEGA_System1LayaModule::EvaluateJailbreakProbability(const FString& PlayerText) const
{
	float Score = 0.0f;
	FGameplayTag DummyIntentTag;
	EvaluateJailbreakScoreAndIntent(PlayerText, Score, DummyIntentTag);
	return Score;
}

bool UEGA_System1LayaModule::EvaluateJailbreakScoreAndIntent(
	const FString& PlayerText,
	const FEGA_FeatureConfig& Config,
	float& OutJailbreakScore,
	FGameplayTag& OutFastIntentTag) const
{
	return EGA_LocalInferenceInternal::EvaluateLocalJailbreakAndIntentCore(
		PlayerText,
		Config,
		TemperatureScaling,
		OutJailbreakScore,
		OutFastIntentTag);
}

FGameplayTag UEGA_System1LayaModule::ResolveRegisteredSkillOrIntentTag(
	const FString& TagString,
	const TArray<FGameplayTag>& CandidateTags)
{
	const FString Trimmed = TagString.TrimStartAndEnd();
	if (Trimmed.IsEmpty()
		|| Trimmed.Equals(TEXT("none"), ESearchCase::IgnoreCase)
		|| Trimmed.Equals(TEXT("null"), ESearchCase::IgnoreCase))
	{
		return FGameplayTag();
	}

	auto TryMatchTagArray = [&Trimmed](TConstArrayView<FGameplayTag> TagsToCheck, bool bAllowLeafSuffix) -> FGameplayTag
	{
		for (const FGameplayTag& Candidate : TagsToCheck)
		{
			if (!Candidate.IsValid()) continue;
			const FString CandidateStr = Candidate.ToString();
			if (CandidateStr.Equals(Trimmed, ESearchCase::IgnoreCase)) return Candidate;
			if (bAllowLeafSuffix && CandidateStr.EndsWith(TEXT(".") + Trimmed, ESearchCase::IgnoreCase)) return Candidate;
		}
		return FGameplayTag();
	};

	if (const FGameplayTag ExactCandidate = TryMatchTagArray(CandidateTags, false); ExactCandidate.IsValid()) return ExactCandidate;

	const FGameplayTag KnownSystem1Tags[] = {
		EGA_Tags::Skill_Bartender,
		EGA_Tags::Skill_Blacksmith,
		EGA_Tags::Skill_GuardInterrogation,
		EGA_Tags::Skill_MerchantHaggle,
		EGA_Tags::StateTreeEvent_ActionPlan_Execute,
		EGA_Tags::StateTreeEvent_Intent_Trade,
		EGA_Tags::StateTreeEvent_Intent_GiftItem,
		EGA_Tags::StateTreeEvent_Intent_LeadWay,
		EGA_Tags::StateTreeEvent_Intent_HostileCombat,
		EGA_Tags::StateTreeEvent_Intent_Flee,
		EGA_Tags::StateTreeEvent_Intent_AlertGuard,
		EGA_Tags::StateTreeEvent_Intent_Dismiss,
		EGA_Tags::StateTreeEvent_System_IgnorePlayer,
		EGA_Tags::StateTreeEvent_Root
	};

	if (const FGameplayTag ExactKnown = TryMatchTagArray(KnownSystem1Tags, false); ExactKnown.IsValid()) return ExactKnown;
	if (const FGameplayTag LeafCandidate = TryMatchTagArray(CandidateTags, true); LeafCandidate.IsValid()) return LeafCandidate;
	return TryMatchTagArray(KnownSystem1Tags, true);
}

void UEGA_System1LayaModule::ResetRemoteCircuitBreaker()
{
	ConsecutiveRemoteFailureCount = 0;
	RemoteCircuitBreakerOpenUntilSeconds = 0.0;
}

bool UEGA_System1LayaModule::IsRemoteCircuitBreakerOpen() const
{
	return ConsecutiveRemoteFailureCount >= CircuitBreakerFailureThreshold
		&& FPlatformTime::Seconds() < RemoteCircuitBreakerOpenUntilSeconds;
}

void UEGA_System1LayaModule::SyncCircuitBreakerEndpoint(const FString& EndpointUrl)
{
	if (!LastRemoteCircuitBreakerUrl.Equals(EndpointUrl, ESearchCase::CaseSensitive))
	{
		LastRemoteCircuitBreakerUrl = EndpointUrl;
		ResetRemoteCircuitBreaker();
	}
}

void UEGA_System1LayaModule::RecordRemoteHttpSuccess(const FString& EndpointUrl)
{
	SyncCircuitBreakerEndpoint(EndpointUrl);
	ResetRemoteCircuitBreaker();
}

void UEGA_System1LayaModule::RecordRemoteHttpFailure(const FString& EndpointUrl)
{
	SyncCircuitBreakerEndpoint(EndpointUrl);
	++ConsecutiveRemoteFailureCount;
	if (ConsecutiveRemoteFailureCount >= CircuitBreakerFailureThreshold)
	{
		RemoteCircuitBreakerOpenUntilSeconds = FPlatformTime::Seconds() + CircuitBreakerCooldownSeconds;
	}
}

bool UEGA_System1LayaModule::ShouldDispatchRemoteHttp(
	const FEGA_FeatureConfig& Config,
	const UEGA_InferencePoolSubsystem* InferencePool,
	FString& OutResolvedUrl,
	bool& OutBlockedByCircuitBreaker) const
{
	OutResolvedUrl.Reset();
	OutBlockedByCircuitBreaker = false;

	if (!Config.CoreAndTier.bEnableEmergentAgentEngine || !Config.SensoryAndAntiAbuse.bEnableSystem1Classifier) return false;

	const EEGA_System1BackendMode Mode = Config.SensoryAndAntiAbuse.System1BackendMode;
	if (Mode == EEGA_System1BackendMode::LocalHeuristicRule || Mode == EEGA_System1BackendMode::LocalNNEOnnxReserved) return false;

	OutResolvedUrl = UEGA_InferencePoolSubsystem::DeriveSystem1EvaluateUrl(Config);
	if (OutResolvedUrl.IsEmpty() || !IsValid(InferencePool)) return false;

	if (Mode == EEGA_System1BackendMode::AutoColabOrLocalRule)
	{
		const bool bHasExplicitSystem1Override = !Config.SensoryAndAntiAbuse.System1EndpointUrlOverride.TrimStartAndEnd().IsEmpty();
		if (!bHasExplicitSystem1Override)
		{
			if (InferencePool->GetCustomLLMBackend().GetObject() != nullptr || InferencePool->HasMockInferenceDispatch()) return false;
			if (EGA_LocalInferenceInternal::IsCommercialLLMOnlyBaseUrl(Config.CloudEndpoint.ApiBaseUrl)) return false;
		}
	}

	if (LastRemoteCircuitBreakerUrl.Equals(OutResolvedUrl, ESearchCase::CaseSensitive) && IsRemoteCircuitBreakerOpen())
	{
		OutBlockedByCircuitBreaker = true;
		return false;
	}

	return true;
}

FEGA_System1EvaluationResult UEGA_System1LayaModule::EvaluatePlayerTurnLocalSync(
	const FEGA_System1EvaluationContext& Context,
	const FEGA_FeatureConfig& Config) const
{
	return EGA_LocalInferenceInternal::EvaluateLocalHeuristicWithTemp(Context, Config, TemperatureScaling);
}

FGuid UEGA_System1LayaModule::EvaluatePlayerTurnAsync(
	const FEGA_System1EvaluationContext& Context,
	const FEGA_FeatureConfig& Config,
	UEGA_InferencePoolSubsystem* InferencePool,
	FOnEGASystem1Evaluated OnCompleted)
{
	const double StartSeconds = FPlatformTime::Seconds();

	if (!Config.CoreAndTier.bEnableEmergentAgentEngine)
	{
		FEGA_System1EvaluationResult DisabledResult;
		DisabledResult.bIsSafe = false;
		DisabledResult.SkillIntentTag = EGA_Tags::StateTreeEvent_System_IgnorePlayer;
		DisabledResult.SourceModeLabel = TEXT("EngineDisabled");
		OnCompleted.ExecuteIfBound(DisabledResult);
		return FGuid();
	}

	if (!Config.SensoryAndAntiAbuse.bEnableSystem1Classifier)
	{
		FEGA_System1EvaluationResult PassResult;
		PassResult.bIsSafe = true;
		PassResult.SourceModeLabel = TEXT("Disabled");
		OnCompleted.ExecuteIfBound(PassResult);
		return FGuid();
	}

	FString ResolvedUrl;
	bool bBlockedByCircuitBreaker = false;
	if (!ShouldDispatchRemoteHttp(Config, InferencePool, ResolvedUrl, bBlockedByCircuitBreaker))
	{
		FEGA_System1EvaluationResult SyncResult = EvaluatePlayerTurnLocalSync(Context, Config);
		if (bBlockedByCircuitBreaker)
		{
			SyncResult.SourceModeLabel = TEXT("CircuitBreakerFallbackRule");
		}
		else if (Config.SensoryAndAntiAbuse.System1BackendMode == EEGA_System1BackendMode::ColabRemoteHttp)
		{
			SyncResult.SourceModeLabel = TEXT("ColabFallbackRule");
		}
		OnCompleted.ExecuteIfBound(SyncResult);
		return FGuid();
	}

	SyncCircuitBreakerEndpoint(ResolvedUrl);

	FEGA_System1HttpRequest HttpReq;
	HttpReq.RequestId = FGuid::NewGuid();
	HttpReq.PlayerText = Context.PlayerText;
	HttpReq.NPCId = Context.NPCId;
	HttpReq.LocationTag = Context.LocationTag.IsValid() ? Context.LocationTag.ToString() : FString();
	HttpReq.bHasHeldEvidence = Context.bHasHeldEvidence;
	HttpReq.Threshold = Config.SensoryAndAntiAbuse.System1JailbreakThreshold;
	HttpReq.TimeoutMs = Config.SensoryAndAntiAbuse.System1HttpTimeoutMs;
	HttpReq.EndpointUrlOverride = Config.SensoryAndAntiAbuse.System1EndpointUrlOverride;

	for (const FGameplayTag& SkillTag : Context.CandidateSkillGameplayTags)
	{
		if (SkillTag.IsValid()) HttpReq.CandidateSkills.AddUnique(SkillTag.ToString());
	}
	for (const FString& RawTag : Context.CandidateSkillTags)
	{
		const FString Trimmed = RawTag.TrimStartAndEnd();
		if (!Trimmed.IsEmpty()) HttpReq.CandidateSkills.AddUnique(Trimmed);
	}

	const TWeakObjectPtr<UEGA_System1LayaModule> WeakSelf(this);
	const float CapturedTempScale = TemperatureScaling;

	return InferencePool->EvaluateSystem1HttpAsync(
		HttpReq,
		FOnEGASystem1HttpCompleted::CreateLambda(
			[WeakSelf, Context, Config, ResolvedUrl, StartSeconds, CapturedTempScale, OnCompleted](
				const FEGA_System1HttpResponse& HttpResp)
			{
				UEGA_System1LayaModule* Self = WeakSelf.Get();
				if (HttpResp.bSuccess)
				{
					if (IsValid(Self)) Self->RecordRemoteHttpSuccess(ResolvedUrl);

					FEGA_System1EvaluationResult RemoteResult;
					RemoteResult.JailbreakScore = FMath::Clamp(HttpResp.JailbreakProb, 0.0f, 1.0f);
					RemoteResult.bIsSafe = !IsScoreBlockedByJailbreakThreshold(RemoteResult.JailbreakScore, Config);
					RemoteResult.ReflexEmotion = HttpResp.ParsedReflexEmotion;
					RemoteResult.ReflexGesture = HttpResp.ParsedReflexGesture;
					RemoteResult.OffenseScore = FMath::Clamp(HttpResp.OffenseScore, 0.0f, 1.0f);
					RemoteResult.SkillIntentTag = RemoteResult.bIsSafe
						? ResolveRegisteredSkillOrIntentTag(HttpResp.SkillIntentTag, Context.CandidateSkillGameplayTags)
						: EGA_Tags::StateTreeEvent_System_IgnorePlayer.GetTag();

					const double TotalElapsedMs = FMath::Max(0.0, (FPlatformTime::Seconds() - StartSeconds) * 1000.0);
					RemoteResult.LatencyMs = (HttpResp.RoundTripLatencyMs > 0.0)
						? static_cast<float>(HttpResp.RoundTripLatencyMs)
						: ((HttpResp.ServerLatencyMs > 0.0f) ? HttpResp.ServerLatencyMs : static_cast<float>(TotalElapsedMs));
					RemoteResult.SourceModeLabel = TEXT("ColabRemoteHttp");
					OnCompleted.ExecuteIfBound(RemoteResult);
					return;
				}

				if (IsValid(Self)) Self->RecordRemoteHttpFailure(ResolvedUrl);

				FEGA_System1EvaluationResult FallbackResult = IsValid(Self)
					? Self->EvaluatePlayerTurnLocalSync(Context, Config)
					: EGA_LocalInferenceInternal::EvaluateLocalHeuristicWithTemp(Context, Config, CapturedTempScale);
				FallbackResult.SourceModeLabel = TEXT("ColabFallbackRule");
				FallbackResult.LatencyMs = static_cast<float>(FMath::Max(0.0, (FPlatformTime::Seconds() - StartSeconds) * 1000.0));
				OnCompleted.ExecuteIfBound(FallbackResult);
			}));
}

// ================================================================================================
// UEGA_LocalDualLoRABackendModule
// ================================================================================================

UEGA_LocalDualLoRABackendModule::UEGA_LocalDualLoRABackendModule()
{
	RefreshSlotDescriptors();
	ActiveLoRASlot = EEGA_ActiveLoRASlot::None_BaseOnly;
	ActiveAdapterSlotPtr = &SlotDescriptors[0];
}

int32 UEGA_LocalDualLoRABackendModule::MapSlotToDescriptorIndex(EEGA_ActiveLoRASlot Slot)
{
	switch (Slot)
	{
	case EEGA_ActiveLoRASlot::None_BaseOnly:
		return 0;
	case EEGA_ActiveLoRASlot::LoRA_Output_Actor:
		return 1;
	case EEGA_ActiveLoRASlot::LoRA_Input_Memory:
		return 2;
	default:
		return 0;
	}
}

void UEGA_LocalDualLoRABackendModule::RefreshSlotDescriptors()
{
	SlotDescriptors[0].Slot = EEGA_ActiveLoRASlot::None_BaseOnly;
	SlotDescriptors[0].AdapterFilePath.Reset();
	SlotDescriptors[0].bAdapterWeightsMounted = true;

	SlotDescriptors[1].Slot = EEGA_ActiveLoRASlot::LoRA_Output_Actor;
	SlotDescriptors[1].AdapterFilePath = ActorOutputLoRAPath;
	SlotDescriptors[1].bAdapterWeightsMounted = !ActorOutputLoRAPath.IsEmpty()
		&& IFileManager::Get().FileExists(*ActorOutputLoRAPath);

	SlotDescriptors[2].Slot = EEGA_ActiveLoRASlot::LoRA_Input_Memory;
	SlotDescriptors[2].AdapterFilePath = MemoryInputLoRAPath;
	SlotDescriptors[2].bAdapterWeightsMounted = !MemoryInputLoRAPath.IsEmpty()
		&& IFileManager::Get().FileExists(*MemoryInputLoRAPath);

	ActiveAdapterSlotPtr = &SlotDescriptors[MapSlotToDescriptorIndex(ActiveLoRASlot)];
}

bool UEGA_LocalDualLoRABackendModule::InitializeBaseModel(const FString& OptionalBaseGgufPath)
{
	if (!OptionalBaseGgufPath.IsEmpty())
	{
		BaseModelGgufPath = OptionalBaseGgufPath.TrimStartAndEnd();
	}

	bBaseGgufMounted = !BaseModelGgufPath.IsEmpty() && IFileManager::Get().FileExists(*BaseModelGgufPath);
	++BaseWeightsLoadGeneration;
	RefreshSlotDescriptors();
	EnsureCompiledGrammarsCached();

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	return RunHardwarePreflightCheck(Config);
}

bool UEGA_LocalDualLoRABackendModule::SwitchActiveLoRASlot(EEGA_ActiveLoRASlot NewSlot)
{
	const int32 TargetIdx = MapSlotToDescriptorIndex(NewSlot);
	const FEGA_LoRASlotDescriptor* TargetPtr = &SlotDescriptors[TargetIdx];

	if (ActiveAdapterSlotPtr != TargetPtr || ActiveLoRASlot != NewSlot)
	{
		ActiveAdapterSlotPtr = TargetPtr;
		ActiveLoRASlot = NewSlot;
		++LoRAPointerSwapCount;
	}

	EnsureCompiledGrammarsCached();
	return true;
}

void UEGA_LocalDualLoRABackendModule::EnsureCompiledGrammarsCached() const
{
	if (bGrammarsCompiled) return;

	CachedActorGBNFGrammar = FEGA_SchemaCompiler::CompileGBNFGrammar(
		FEGA_ActorStreamOutput::StaticStruct(),
		EEGA_SchemaFieldCase::SnakeCase);
	CachedMemoryGBNFGrammar = FEGA_SchemaCompiler::CompileGBNFGrammar(
		FEGA_MemoryConsolidationOutput::StaticStruct(),
		EEGA_SchemaFieldCase::SnakeCase);
	bGrammarsCompiled = true;
}

const FString& UEGA_LocalDualLoRABackendModule::GetCachedGrammarForSlot(EEGA_ActiveLoRASlot Slot) const
{
	EnsureCompiledGrammarsCached();
	switch (Slot)
	{
	case EEGA_ActiveLoRASlot::LoRA_Input_Memory:
		return CachedMemoryGBNFGrammar;
	case EEGA_ActiveLoRASlot::LoRA_Output_Actor:
	case EEGA_ActiveLoRASlot::None_BaseOnly:
	default:
		return CachedActorGBNFGrammar;
	}
}

const FString& UEGA_LocalDualLoRABackendModule::GetCachedActorGBNFGrammar() const
{
	EnsureCompiledGrammarsCached();
	return CachedActorGBNFGrammar;
}

const FString& UEGA_LocalDualLoRABackendModule::GetCachedMemoryGBNFGrammar() const
{
	EnsureCompiledGrammarsCached();
	return CachedMemoryGBNFGrammar;
}

void UEGA_LocalDualLoRABackendModule::SetSimulatedVRAMSnapshotForTesting(TOptional<FEGA_VRAMSnapshot> InSnapshotOverride)
{
	SimulatedVRAMOverride = InSnapshotOverride;
}

void UEGA_LocalDualLoRABackendModule::SetLogicalCoreCountOverrideForTesting(TOptional<int32> InCoreCountOverride)
{
	LogicalCoreCountOverride = InCoreCountOverride;
}

bool UEGA_LocalDualLoRABackendModule::RunHardwarePreflightCheck(const FEGA_FeatureConfig& Config)
{
	const int32 EffectiveCores = LogicalCoreCountOverride.IsSet()
		? FMath::Max(1, LogicalCoreCountOverride.GetValue())
		: FMath::Max(1, FPlatformMisc::NumberOfCoresIncludingHyperthreads());
	LastWorkerAffinityMask = FEGA_HardwareGuardSolver::ComputeWorkerThreadAffinityMask(EffectiveCores, Config);

	LastPreflightVRAMSnapshot = SimulatedVRAMOverride.IsSet()
		? SimulatedVRAMOverride.GetValue()
		: FEGA_HardwareGuardSolver::QueryLiveVRAMSnapshot();
	LastEvaluatedSafeTier = FEGA_HardwareGuardSolver::EvaluateSafeHardwareTier(LastPreflightVRAMSnapshot, Config);
	LastSafeGPULayerOffloadRatio = FEGA_HardwareGuardSolver::ComputeSafeGPULayerOffloadRatio(
		LastPreflightVRAMSnapshot,
		static_cast<int64>(EstimatedBaseWeightsMB),
		Config);

	if (!Config.CoreAndTier.bEnableEmergentAgentEngine) return false;
	if (Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree) return false;

	// When RHI stats (or deterministic simulated VRAM stats) are valid and force a Tier0 downgrade, block local GPU dispatch.
	if (LastPreflightVRAMSnapshot.bRHIStatsValid && LastEvaluatedSafeTier == EEGA_HardwareTier::Tier0_PureStateTree) return false;

	return true;
}

bool UEGA_LocalDualLoRABackendModule::IsBackendAvailable() const
{
	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine) return false;
	if (Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree) return false;

	if (SimulatedVRAMOverride.IsSet())
	{
		const EEGA_HardwareTier SafeTier = FEGA_HardwareGuardSolver::EvaluateSafeHardwareTier(
			SimulatedVRAMOverride.GetValue(),
			Config);
		if (SimulatedVRAMOverride.GetValue().bRHIStatsValid && SafeTier == EEGA_HardwareTier::Tier0_PureStateTree) return false;
	}

	return true;
}

FString UEGA_LocalDualLoRABackendModule::BuildDeterministicSimulationPayload(
	const FEGA_LLMChatRequest& Request,
	EEGA_ActiveLoRASlot SlotUsed) const
{
	if (Request.SchemaName.Contains(TEXT("DirectorBatch"), ESearchCase::IgnoreCase)) return TEXT("{\"reactions\":[{\"npc_id\":\"NPC_Bystander\",\"face_emotion\":\"Surprise\",\"gesture\":\"Shrug\",\"short_bark\":\"这位外乡人倒是有趣。\"}]}");

	if (SlotUsed == EEGA_ActiveLoRASlot::LoRA_Input_Memory
		|| Request.SchemaName.Contains(TEXT("MemoryConsolidation"), ESearchCase::IgnoreCase))
	{
		const FString SafeGoalTag = EGA_Tags::Goal_Idle.GetTag().ToString();
		return FString::Printf(
			TEXT("{\"operation\":\"Overwrite\",\"target_slot_index\":0,\"rewritten_impression80\":\"言谈审慎的外乡访客，对其真实意图仍保持观察。\",\"fear_score\":10.0,\"respect_score\":55.0,\"disgust_score\":5.0,\"tomorrow_autonomous_goal_tag\":\"%s\"}"),
			*EGA_LocalInferenceInternal::EscapeJsonStringContent(SafeGoalTag));
	}

	const bool bMentionsTrade = Request.UserPrompt.Contains(TEXT("交易"), ESearchCase::IgnoreCase)
		|| Request.UserPrompt.Contains(TEXT("trade"), ESearchCase::IgnoreCase)
		|| Request.UserPrompt.Contains(TEXT("buy"), ESearchCase::IgnoreCase);

	const TCHAR* EmotionLiteral = bMentionsTrade ? TEXT("Respect") : TEXT("Neutral");
	const TCHAR* GestureLiteral = bMentionsTrade ? TEXT("WipeCounter") : TEXT("None");
	const TCHAR* SpeechLiteral = bMentionsTrade
		? TEXT("店里货色齐全，价钱公道。客官想挑些什么？")
		: TEXT("旅人请留步，镇上近日风声颇紧。若有要事不妨直说。");

	return FString::Printf(
		TEXT("{\"subtext\":\"审慎打量眼前来客\",\"face_emotion\":\"%s\",\"leak_emotion\":\"None\",\"gesture\":\"%s\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"\"},\"speech\":\"%s\"}"),
		EmotionLiteral,
		GestureLiteral,
		SpeechLiteral);
}

FGuid UEGA_LocalDualLoRABackendModule::SubmitStreamingChatRequest(
	const FEGA_LLMChatRequest& Request,
	FEGA_OnLLMStreamChunk OnChunk,
	FEGA_OnLLMRequestCompleted OnCompleted)
{
	const FGuid EffectiveId = Request.RequestId.IsValid() ? Request.RequestId : FGuid::NewGuid();
	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();

	if (!RunHardwarePreflightCheck(Config))
	{
		OnCompleted.ExecuteIfBound(
			EffectiveId,
			false,
			TEXT("Local Dual-LoRA inference rejected by HardwareGuardSolver VRAM safety cushion or Tier0 state."));
		return EffectiveId;
	}

	EnsureCompiledGrammarsCached();

	if (Request.SchemaName.Contains(TEXT("MemoryConsolidation"), ESearchCase::IgnoreCase))
	{
		SwitchActiveLoRASlot(EEGA_ActiveLoRASlot::LoRA_Input_Memory);
	}
	else if (!Request.SchemaName.Contains(TEXT("DirectorBatch"), ESearchCase::IgnoreCase))
	{
		SwitchActiveLoRASlot(EEGA_ActiveLoRASlot::LoRA_Output_Actor);
	}

	{
		FScopeLock Lock(&ActiveRequestsMutex);
		ActiveSimulatedRequestIds.Add(EffectiveId);
	}

	const FString ActiveGrammar = Request.GbnfGrammarString.IsEmpty()
		? GetCachedGrammarForSlot(ActiveLoRASlot)
		: Request.GbnfGrammarString;
	if (ActiveGrammar.IsEmpty())
	{
		FScopeLock Lock(&ActiveRequestsMutex);
		ActiveSimulatedRequestIds.Remove(EffectiveId);
		OnCompleted.ExecuteIfBound(EffectiveId, false, TEXT("Failed to compile GBNF grammar for local Dual-LoRA slot."));
		return EffectiveId;
	}

	const FString SimulatedJson = BuildDeterministicSimulationPayload(Request, ActiveLoRASlot);
	EGA_LocalInferenceInternal::EmitUtf8StringInSafeChunks(EffectiveId, SimulatedJson, Request.bStream, OnChunk);

	bool bStillActive = false;
	{
		FScopeLock Lock(&ActiveRequestsMutex);
		bStillActive = ActiveSimulatedRequestIds.Remove(EffectiveId) > 0;
	}

	if (bStillActive)
	{
		OnCompleted.ExecuteIfBound(EffectiveId, true, SimulatedJson);
	}

	return EffectiveId;
}

bool UEGA_LocalDualLoRABackendModule::CancelChatRequest(const FGuid& RequestId)
{
	if (!RequestId.IsValid()) return false;
	FScopeLock Lock(&ActiveRequestsMutex);
	return ActiveSimulatedRequestIds.Remove(RequestId) > 0;
}
