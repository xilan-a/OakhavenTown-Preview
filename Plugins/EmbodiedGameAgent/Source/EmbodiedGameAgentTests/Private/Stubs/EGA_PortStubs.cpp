// Copyright Cooker Project. All Rights Reserved.

#include "Stubs/EGA_PortStubs.h"

#include "Containers/StringConv.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "UObject/Class.h"

namespace EGA_PortStubsInternal
{
	static FString EscapeJsonString(const FString& Raw)
	{
		FString Escaped;
		Escaped.Reserve(Raw.Len() + 16);
		for (TCHAR Ch : Raw)
		{
			switch (Ch)
			{
			case TEXT('\"'): Escaped += TEXT("\\\""); break;
			case TEXT('\\'): Escaped += TEXT("\\\\"); break;
			case TEXT('\b'): Escaped += TEXT("\\b"); break;
			case TEXT('\f'): Escaped += TEXT("\\f"); break;
			case TEXT('\n'): Escaped += TEXT("\\n"); break;
			case TEXT('\r'): Escaped += TEXT("\\r"); break;
			case TEXT('\t'): Escaped += TEXT("\\t"); break;
			default:
				if (static_cast<uint32>(Ch) < 0x20u)
				{
					Escaped += FString::Printf(TEXT("\\u%04x"), static_cast<uint32>(Ch));
				}
				else
				{
					Escaped.AppendChar(Ch);
				}
				break;
			}
		}
		return Escaped;
	}

	template <typename TEnum>
	static FString EnumValueToShortString(TEnum Value, const TCHAR* FallbackLiteral)
	{
		const UEnum* EnumPtr = StaticEnum<TEnum>();
		if (!EnumPtr) return FallbackLiteral;
		const FString NameStr = EnumPtr->GetNameStringByValue(static_cast<int64>(Value));
		return NameStr.IsEmpty() ? FString(FallbackLiteral) : NameStr;
	}

	static void AppendAsciiLiteralBytes(TArray<uint8>& Dest, const ANSICHAR* Literal)
	{
		if (!Literal) return;
		const int32 Len = FCStringAnsi::Strlen(Literal);
		if (Len > 0)
		{
			Dest.Append(reinterpret_cast<const uint8*>(Literal), Len);
		}
	}
}

FEGA_ScopedSettingsOverrideGuard::FEGA_ScopedSettingsOverrideGuard()
{
	CaptureCurrentSettingsSnapshot();
}

FEGA_ScopedSettingsOverrideGuard::FEGA_ScopedSettingsOverrideGuard(const FEGA_FeatureConfig& InRuntimeStructOverride)
{
	CaptureCurrentSettingsSnapshot();
	UEGA_DeveloperSettings::SetRuntimeConfigOverride(InRuntimeStructOverride);
}

FEGA_ScopedSettingsOverrideGuard::FEGA_ScopedSettingsOverrideGuard(const UEGA_ConfigDataAsset* InRuntimeAssetOverride)
{
	CaptureCurrentSettingsSnapshot();
	UEGA_DeveloperSettings::SetRuntimeAssetOverride(InRuntimeAssetOverride);
}

void FEGA_ScopedSettingsOverrideGuard::CaptureCurrentSettingsSnapshot()
{
	if (const UEGA_DeveloperSettings* Settings = UEGA_DeveloperSettings::Get())
	{
		SavedDefaultConfig = Settings->DefaultConfig;
		SavedOverrideConfigAsset = Settings->OverrideConfigAsset;
	}
	SavedRuntimeAsset = UEGA_DeveloperSettings::GetRuntimeAssetOverride();
	SavedRuntimeStruct = UEGA_DeveloperSettings::GetRuntimeConfigOverride();
}

FEGA_ScopedSettingsOverrideGuard::~FEGA_ScopedSettingsOverrideGuard()
{
	if (UEGA_DeveloperSettings* MutableSettings = GetMutableDefault<UEGA_DeveloperSettings>())
	{
		MutableSettings->DefaultConfig = SavedDefaultConfig;
		MutableSettings->OverrideConfigAsset = SavedOverrideConfigAsset;
		MutableSettings->RefreshCachedConfig();
	}

	if (SavedRuntimeAsset.IsValid())
	{
		UEGA_DeveloperSettings::SetRuntimeAssetOverride(SavedRuntimeAsset.Get());
	}
	else
	{
		UEGA_DeveloperSettings::ClearRuntimeAssetOverride();
	}

	if (SavedRuntimeStruct.IsSet())
	{
		UEGA_DeveloperSettings::SetRuntimeConfigOverride(SavedRuntimeStruct.GetValue());
	}
	else
	{
		UEGA_DeveloperSettings::ClearRuntimeConfigOverride();
	}
}

// ------------------------------------------------------------------------------------------------
// UEGA_StubInventoryObject
// ------------------------------------------------------------------------------------------------

void UEGA_StubInventoryObject::SetItemStock(FName ItemId, int32 Quantity, float BaseCost)
{
	if (ItemId.IsNone()) return;

	if (Quantity > 0)
	{
		ItemStacks.Add(ItemId, Quantity);
	}
	else
	{
		ItemStacks.Remove(ItemId);
	}

	if (BaseCost >= 0.0f)
	{
		ItemBaseCosts.Add(ItemId, BaseCost);
	}
}

bool UEGA_StubInventoryObject::HasItem(FName ItemId, int32 MinQuantity) const
{
	if (ItemId.IsNone() || MinQuantity <= 0) return false;
	return GetItemQuantity(ItemId) >= MinQuantity;
}

int32 UEGA_StubInventoryObject::GetItemQuantity(FName ItemId) const
{
	const int32* Found = ItemStacks.Find(ItemId);
	if (!Found) return 0;
	return FMath::Max(0, *Found);
}

bool UEGA_StubInventoryObject::TransferOrGiftItem(AActor* TargetRecipient, FName ItemId, int32 Quantity)
{
	(void)TargetRecipient;
	if (ItemId.IsNone() || Quantity <= 0) return false;

	int32* Found = ItemStacks.Find(ItemId);
	if (!Found || *Found < Quantity) return false;

	*Found -= Quantity;
	if (*Found <= 0)
	{
		ItemStacks.Remove(ItemId);
	}
	LastTransferredItemId = ItemId;
	LastTransferredQuantity = Quantity;
	++TransferCallCount;
	return true;
}

float UEGA_StubInventoryObject::QueryItemBaseCost(FName ItemId) const
{
	const float* FoundCost = ItemBaseCosts.Find(ItemId);
	if (!FoundCost) return 0.0f;
	return *FoundCost;
}

bool UEGA_StubInventoryObject::GetHeldEvidenceDescriptor(FEGA_HeldEvidenceDescriptor& OutDescriptor) const
{
	if (!bHasHeldEvidence) return false;
	OutDescriptor = HeldEvidence;
	return true;
}

// ------------------------------------------------------------------------------------------------
// UEGA_StubQuestGuardObject
// ------------------------------------------------------------------------------------------------

bool UEGA_StubQuestGuardObject::IsQuestProtectedItem(FName ItemId) const
{
	return QuestProtectedItemIds.Contains(ItemId);
}

bool UEGA_StubQuestGuardObject::TriggerFallbackStaticDialogue(AActor* InitiatorActor, FName NpcId)
{
	(void)InitiatorActor;
	++FallbackDialogueTriggerCount;
	LastFallbackNpcId = NpcId;
	return true;
}

// ------------------------------------------------------------------------------------------------
// UEGA_StubTimeWeatherObject
// ------------------------------------------------------------------------------------------------

int32 UEGA_StubTimeWeatherObject::GetCurrentDayIndex() const
{
	return ProgrammableSnapshot.DayIndex;
}

FEGA_TimeWeatherSnapshot UEGA_StubTimeWeatherObject::GetTimeWeatherSnapshot() const
{
	return ProgrammableSnapshot;
}

// ------------------------------------------------------------------------------------------------
// UEGA_StubAppearanceObject
// ------------------------------------------------------------------------------------------------

void UEGA_StubAppearanceObject::GetActiveAppearanceTags(FGameplayTagContainer& OutAppearanceTags) const
{
	OutAppearanceTags = ProgrammableAppearanceTags;
}

bool UEGA_StubAppearanceObject::IsCurrentlyDisguised() const
{
	return bDisguised;
}

// ------------------------------------------------------------------------------------------------
// UEGA_StubLLMBackendObject
// ------------------------------------------------------------------------------------------------

void UEGA_StubLLMBackendObject::StreamAndFinishResponse(
	const FGuid& AssignedId,
	const FString& PayloadText,
	bool bSuccess,
	const FEGA_OnLLMStreamChunk& OnChunk,
	const FEGA_OnLLMRequestCompleted& OnCompleted)
{
	const FTCHARToUTF8 Utf8Conv(*PayloadText);
	const ANSICHAR* RawUtf8 = Utf8Conv.Get();
	const int32 TotalBytes = Utf8Conv.Length();

	if (TotalBytes > 0 && OnChunk.IsBound())
	{
		const int32 Step = StreamChunkByteSize > 0 ? StreamChunkByteSize : TotalBytes;
		for (int32 Offset = 0; Offset < TotalBytes; Offset += Step)
		{
			if (CancelledRequestIds.Contains(AssignedId)) break;
			const int32 SliceLen = FMath::Min(Step, TotalBytes - Offset);
			OnChunk.Execute(AssignedId, FAnsiStringView(RawUtf8 + Offset, SliceLen));
		}
	}

	if (!CancelledRequestIds.Contains(AssignedId))
	{
		OnCompleted.ExecuteIfBound(AssignedId, bSuccess, PayloadText);
	}
}

FGuid UEGA_StubLLMBackendObject::SubmitStreamingChatRequest(
	const FEGA_LLMChatRequest& Request,
	FEGA_OnLLMStreamChunk OnChunk,
	FEGA_OnLLMRequestCompleted OnCompleted)
{
	const FGuid AssignedId = Request.RequestId.IsValid() ? Request.RequestId : FGuid::NewGuid();
	RecordedRequests.Add(Request);

	if (!bAvailable)
	{
		OnCompleted.ExecuteIfBound(AssignedId, false, TEXT("Stub LLM backend unavailable."));
		return AssignedId;
	}

	if (bDeferCompletion)
	{
		FDeferredStreamEntry Deferred;
		Deferred.Request = Request;
		Deferred.Request.RequestId = AssignedId;
		Deferred.OnChunk = MoveTemp(OnChunk);
		Deferred.OnCompleted = MoveTemp(OnCompleted);
		DeferredRequests.Add(AssignedId, MoveTemp(Deferred));
		return AssignedId;
	}

	StreamAndFinishResponse(AssignedId, CannedResponseText, bSucceedOnComplete, OnChunk, OnCompleted);
	return AssignedId;
}

bool UEGA_StubLLMBackendObject::CancelChatRequest(const FGuid& RequestId)
{
	if (!RequestId.IsValid()) return false;
	CancelledRequestIds.Add(RequestId);
	DeferredRequests.Remove(RequestId);
	return true;
}

bool UEGA_StubLLMBackendObject::IsBackendAvailable() const
{
	return bAvailable;
}

bool UEGA_StubLLMBackendObject::HasDeferredRequest(const FGuid& RequestId) const
{
	return RequestId.IsValid() && DeferredRequests.Contains(RequestId);
}

int32 UEGA_StubLLMBackendObject::GetDeferredRequestCount() const
{
	return DeferredRequests.Num();
}

bool UEGA_StubLLMBackendObject::CompleteDeferredRequest(
	const FGuid& RequestId,
	bool bSuccess,
	const FString& OptionalResponseOverride)
{
	if (!RequestId.IsValid()) return false;

	FDeferredStreamEntry Entry;
	if (!DeferredRequests.RemoveAndCopyValue(RequestId, Entry)) return false;

	const FString Payload = OptionalResponseOverride.IsEmpty() ? CannedResponseText : OptionalResponseOverride;
	StreamAndFinishResponse(RequestId, Payload, bSuccess, Entry.OnChunk, Entry.OnCompleted);
	return true;
}

// ------------------------------------------------------------------------------------------------
// UEGA_MockSSEStreamingBackend
// ------------------------------------------------------------------------------------------------

UEGA_MockSSEStreamingBackend::UEGA_MockSSEStreamingBackend()
{
	DefaultThinkTrace = TEXT("先审视来客语气与地窖库存状况，保持酒馆老板沉稳口吻作答。");
	DefaultActorOutput.Subtext = TEXT("不动声色观察");
	DefaultActorOutput.FaceEmotion = EEGA_FaceEmotion::Neutral;
	DefaultActorOutput.LeakEmotion = EEGA_MicroLeakEmotion::None;
	DefaultActorOutput.Gesture = EEGA_GestureIntent::WipeCounter;
	DefaultActorOutput.McpToolCall.ToolName = TEXT("none");
	DefaultActorOutput.McpToolCall.PayloadJson = TEXT("{}");
	DefaultActorOutput.Speech = TEXT("客官请坐，热麦酒这就给您满上。外头风急，先暖暖身子吧。");
}

FString UEGA_MockSSEStreamingBackend::BuildActorStreamPayload(
	const FString& ThinkTrace,
	const FEGA_ActorStreamOutput& Output)
{
	const FString ThinkPrefix = ThinkTrace.IsEmpty()
		? FString()
		: FString::Printf(TEXT("<think>%s</think>"), *ThinkTrace);

	const FString ToolNameStr = EGA_PortStubsInternal::EscapeJsonString(Output.McpToolCall.ToolName);
	const FString TargetIdStr = EGA_PortStubsInternal::EscapeJsonString(Output.McpToolCall.TargetId);
	const FString PayloadJsonStr = EGA_PortStubsInternal::EscapeJsonString(
		Output.McpToolCall.PayloadJson.IsEmpty() ? TEXT("{}") : Output.McpToolCall.PayloadJson);

	const FString OrderedJson = FString::Printf(
		TEXT("{\"subtext\":\"%s\",\"face_emotion\":\"%s\",\"leak_emotion\":\"%s\",\"gesture\":\"%s\",\"mcp_tool_call\":{\"tool_name\":\"%s\",\"target_id\":\"%s\",\"quantity\":%d,\"unit_price_ratio\":%.2f,\"payload_json\":\"%s\"},\"speech\":\"%s\"}"),
		*EGA_PortStubsInternal::EscapeJsonString(Output.Subtext),
		*EGA_PortStubsInternal::EnumValueToShortString(Output.FaceEmotion, TEXT("Neutral")),
		*EGA_PortStubsInternal::EnumValueToShortString(Output.LeakEmotion, TEXT("None")),
		*EGA_PortStubsInternal::EnumValueToShortString(Output.Gesture, TEXT("None")),
		*ToolNameStr,
		*TargetIdStr,
		Output.McpToolCall.Quantity,
		Output.McpToolCall.UnitPriceRatio,
		*PayloadJsonStr,
		*EGA_PortStubsInternal::EscapeJsonString(Output.Speech));

	return ThinkPrefix + OrderedJson;
}

FString UEGA_MockSSEStreamingBackend::BuildConsolidationStreamPayload(
	const FString& ThinkTrace,
	const FEGA_MemoryConsolidationOutput& Output)
{
	const FString ThinkPrefix = ThinkTrace.IsEmpty()
		? FString()
		: FString::Printf(TEXT("<think>%s</think>"), *ThinkTrace);

	const FString GoalTagStr = Output.TomorrowAutonomousGoalTag.IsValid()
		? EGA_PortStubsInternal::EscapeJsonString(Output.TomorrowAutonomousGoalTag.ToString())
		: FString();

	const FString OrderedJson = FString::Printf(
		TEXT("{\"operation\":\"%s\",\"target_slot_index\":%d,\"rewritten_impression_80\":\"%s\",\"fear_score\":%.2f,\"respect_score\":%.2f,\"disgust_score\":%.2f,\"tomorrow_autonomous_goal_tag\":\"%s\"}"),
		*EGA_PortStubsInternal::EnumValueToShortString(Output.Operation, TEXT("Ignore")),
		Output.TargetSlotIndex,
		*EGA_PortStubsInternal::EscapeJsonString(Output.RewrittenImpression80),
		Output.FearScore,
		Output.RespectScore,
		Output.DisgustScore,
		*GoalTagStr);

	return ThinkPrefix + OrderedJson;
}

FString UEGA_MockSSEStreamingBackend::BuildDirectorBatchStreamPayload(
	const FString& ThinkTrace,
	const FEGA_DirectorBatchOutput& Output)
{
	const FString ThinkPrefix = ThinkTrace.IsEmpty()
		? FString()
		: FString::Printf(TEXT("<think>%s</think>"), *ThinkTrace);

	TArray<FString> ReactionJsonEntries;
	ReactionJsonEntries.Reserve(Output.Reactions.Num());
	for (const FEGA_DirectorBystanderReaction& Entry : Output.Reactions)
	{
		ReactionJsonEntries.Add(FString::Printf(
			TEXT("{\"npc_id\":\"%s\",\"face_emotion\":\"%s\",\"gesture\":\"%s\",\"short_bark\":\"%s\"}"),
			*EGA_PortStubsInternal::EscapeJsonString(Entry.NpcId),
			*EGA_PortStubsInternal::EnumValueToShortString(Entry.FaceEmotion, TEXT("Neutral")),
			*EGA_PortStubsInternal::EnumValueToShortString(Entry.Gesture, TEXT("None")),
			*EGA_PortStubsInternal::EscapeJsonString(Entry.ShortBark)));
	}

	return FString::Printf(
		TEXT("%s{\"reactions\":[%s]}"),
		*ThinkPrefix,
		*FString::Join(ReactionJsonEntries, TEXT(",")));
}

TArray<uint8> UEGA_MockSSEStreamingBackend::BuildOpenAISSEFrameFromRawContentBytes(TConstArrayView<uint8> RawContentUtf8Bytes)
{
	TArray<uint8> FrameBytes;
	FrameBytes.Reserve(RawContentUtf8Bytes.Num() + 48);
	EGA_PortStubsInternal::AppendAsciiLiteralBytes(FrameBytes, "data: {\"choices\":[{\"delta\":{\"content\":\"");

	for (uint8 Byte : RawContentUtf8Bytes)
	{
		if (Byte == static_cast<uint8>('"'))
		{
			FrameBytes.Add(static_cast<uint8>('\\'));
			FrameBytes.Add(static_cast<uint8>('"'));
		}
		else if (Byte == static_cast<uint8>('\\'))
		{
			FrameBytes.Add(static_cast<uint8>('\\'));
			FrameBytes.Add(static_cast<uint8>('\\'));
		}
		else if (Byte == static_cast<uint8>('\n'))
		{
			FrameBytes.Add(static_cast<uint8>('\\'));
			FrameBytes.Add(static_cast<uint8>('n'));
		}
		else if (Byte == static_cast<uint8>('\r'))
		{
			FrameBytes.Add(static_cast<uint8>('\\'));
			FrameBytes.Add(static_cast<uint8>('r'));
		}
		else if (Byte == static_cast<uint8>('\t'))
		{
			FrameBytes.Add(static_cast<uint8>('\\'));
			FrameBytes.Add(static_cast<uint8>('t'));
		}
		else
		{
			// Preserve raw UTF-8 continuation/lead bytes >= 0x80 verbatim without transcoding!
			FrameBytes.Add(Byte);
		}
	}

	EGA_PortStubsInternal::AppendAsciiLiteralBytes(FrameBytes, "\"}}]}\n\n");
	return FrameBytes;
}

TArray<uint8> UEGA_MockSSEStreamingBackend::BuildOpenAISSEDoneFrameBytes()
{
	TArray<uint8> DoneBytes;
	EGA_PortStubsInternal::AppendAsciiLiteralBytes(DoneBytes, "data: [DONE]\n\n");
	return DoneBytes;
}

FString UEGA_MockSSEStreamingBackend::ResolveEffectiveStreamPayload(const FString& OptionalCustomPayload) const
{
	if (!OptionalCustomPayload.IsEmpty()) return OptionalCustomPayload;
	if (!OverrideRawModelStreamText.IsEmpty()) return OverrideRawModelStreamText;
	return BuildActorStreamPayload(DefaultThinkTrace, DefaultActorOutput);
}

void UEGA_MockSSEStreamingBackend::ExecuteByteChunkStream(
	const FGuid& AssignedId,
	const FString& FullStreamPayload,
	bool bSuccess,
	const FEGA_OnLLMStreamChunk& OnChunk,
	const FEGA_OnLLMRequestCompleted& OnCompleted)
{
	const FTCHARToUTF8 Utf8Conv(*FullStreamPayload);
	const ANSICHAR* RawUtf8 = Utf8Conv.Get();
	const int32 TotalBytes = Utf8Conv.Length();

	if (bSuccess && TotalBytes > 0 && OnChunk.IsBound())
	{
		const int32 Step = StreamChunkByteSize > 0 ? StreamChunkByteSize : TotalBytes;
		for (int32 Offset = 0; Offset < TotalBytes; Offset += Step)
		{
			if (CancelledRequestIds.Contains(AssignedId)) break;
			const int32 SliceLen = FMath::Min(Step, TotalBytes - Offset);
			OnChunk.Execute(AssignedId, FAnsiStringView(RawUtf8 + Offset, SliceLen));
		}
	}

	if (!CancelledRequestIds.Contains(AssignedId))
	{
		OnCompleted.ExecuteIfBound(AssignedId, bSuccess, FullStreamPayload);
	}
}

FGuid UEGA_MockSSEStreamingBackend::SubmitStreamingChatRequest(
	const FEGA_LLMChatRequest& Request,
	FEGA_OnLLMStreamChunk OnChunk,
	FEGA_OnLLMRequestCompleted OnCompleted)
{
	const FGuid AssignedId = Request.RequestId.IsValid() ? Request.RequestId : FGuid::NewGuid();
	RecordedRequests.Add(Request);

	if (!bAvailable)
	{
		OnCompleted.ExecuteIfBound(AssignedId, false, TEXT("Mock 31B SSE backend unavailable."));
		return AssignedId;
	}

	if (bDeferCompletion)
	{
		FPendingMockStream Pending;
		Pending.Request = Request;
		Pending.Request.RequestId = AssignedId;
		Pending.OnChunk = MoveTemp(OnChunk);
		Pending.OnCompleted = MoveTemp(OnCompleted);
		PendingStreams.Add(AssignedId, MoveTemp(Pending));
		PendingOrder.AddUnique(AssignedId);
		return AssignedId;
	}

	const FString QueuedPayload = !QueuedRawStreamResponses.IsEmpty()
		? QueuedRawStreamResponses[0]
		: FString();
	if (!QueuedRawStreamResponses.IsEmpty())
	{
		QueuedRawStreamResponses.RemoveAt(0);
	}
	const FString Payload = ResolveEffectiveStreamPayload(QueuedPayload);
	ExecuteByteChunkStream(AssignedId, Payload, bSucceedOnComplete, OnChunk, OnCompleted);
	return AssignedId;
}

bool UEGA_MockSSEStreamingBackend::CancelChatRequest(const FGuid& RequestId)
{
	if (!RequestId.IsValid()) return false;
	CancelledRequestIds.Add(RequestId);
	PendingStreams.Remove(RequestId);
	PendingOrder.Remove(RequestId);
	return true;
}

bool UEGA_MockSSEStreamingBackend::IsBackendAvailable() const
{
	return bAvailable;
}

bool UEGA_MockSSEStreamingBackend::HasPendingRequest(const FGuid& RequestId) const
{
	return RequestId.IsValid() && PendingStreams.Contains(RequestId);
}

int32 UEGA_MockSSEStreamingBackend::GetPendingRequestCount() const
{
	return PendingStreams.Num();
}

bool UEGA_MockSSEStreamingBackend::PumpAndCompleteRequest(
	const FGuid& RequestId,
	bool bSuccess,
	const FString& OptionalCustomStreamPayload)
{
	if (!RequestId.IsValid()) return false;

	FPendingMockStream StreamEntry;
	if (!PendingStreams.RemoveAndCopyValue(RequestId, StreamEntry)) return false;
	PendingOrder.Remove(RequestId);

	FString EffectiveCustomPayload = OptionalCustomStreamPayload;
	if (EffectiveCustomPayload.IsEmpty() && !QueuedRawStreamResponses.IsEmpty())
	{
		EffectiveCustomPayload = QueuedRawStreamResponses[0];
		QueuedRawStreamResponses.RemoveAt(0);
	}
	const FString Payload = ResolveEffectiveStreamPayload(EffectiveCustomPayload);
	ExecuteByteChunkStream(RequestId, Payload, bSuccess, StreamEntry.OnChunk, StreamEntry.OnCompleted);
	return true;
}

int32 UEGA_MockSSEStreamingBackend::PumpAndCompleteAllPending(bool bSuccess)
{
	const TArray<FGuid> SnapshotOrder = PendingOrder;
	int32 CompletedCount = 0;
	for (const FGuid& Id : SnapshotOrder)
	{
		if (PumpAndCompleteRequest(Id, bSuccess))
		{
			++CompletedCount;
		}
	}
	return CompletedCount;
}

// ------------------------------------------------------------------------------------------------
// UEGA_StubTTSObject
// ------------------------------------------------------------------------------------------------

FGuid UEGA_StubTTSObject::SynthesizeSentenceChunk(
	const FString& SentenceText,
	FName VoiceId,
	EEGA_FaceEmotion EmotionHint,
	FEGA_OnTTSSynthesisCompleted OnCompleted)
{
	(void)VoiceId;
	const FGuid RequestId = FGuid::NewGuid();
	SynthesizedSentences.Add(SentenceText);
	RecordedEmotionHints.Add(EmotionHint);

	const int32 SampleCount = FMath::Max(16, SentenceText.Len() * FMath::Max(1, SamplesPerChar));
	TArray<float> SyntheticPcm;
	SyntheticPcm.SetNumZeroed(SampleCount);
	for (int32 Index = 0; Index < SampleCount; ++Index)
	{
		SyntheticPcm[Index] = 0.25f * FMath::Sin(static_cast<float>(Index) * 0.1f);
	}

	OnCompleted.ExecuteIfBound(RequestId, true, SyntheticPcm, OutputSampleRate);
	return RequestId;
}

bool UEGA_StubTTSObject::CancelSynthesis(const FGuid& RequestId)
{
	if (!RequestId.IsValid()) return false;
	CancelledSynthesisIds.Add(RequestId);
	return true;
}

// ------------------------------------------------------------------------------------------------
// UEGA_StubLipSyncObject
// ------------------------------------------------------------------------------------------------

void UEGA_StubLipSyncObject::PushPcmSamplesToViseme(TConstArrayView<float> PcmSamples, int32 SampleRate)
{
	++PushPcmCallCount;
	TotalPcmSamplesReceived += PcmSamples.Num();
	LastSampleRate = SampleRate;
}

void UEGA_StubLipSyncObject::PushAmplitudeEnvelopeToViseme(float NormalizedEnvelope01)
{
	++PushEnvelopeCallCount;
	LastEnvelopeValue = FMath::Clamp(NormalizedEnvelope01, 0.0f, 1.0f);
}

void UEGA_StubLipSyncObject::ResetVisemeState()
{
	++ResetCallCount;
	LastEnvelopeValue = 0.0f;
}

// ------------------------------------------------------------------------------------------------
// AEGA_StubWorldInteractableActor
// ------------------------------------------------------------------------------------------------

AEGA_StubWorldInteractableActor::AEGA_StubWorldInteractableActor()
{
	PrimaryActorTick.bCanEverTick = false;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(Root);
}

FVector AEGA_StubWorldInteractableActor::GetInteractionApproachLocation(const AActor* /*RequestingActor*/) const
{
	return GetActorLocation();
}

bool AEGA_StubWorldInteractableActor::CanInteractWithPort(
	const AActor* /*RequestingActor*/,
	FName /*ItemOrParamId*/,
	FString& OutBlockedReason) const
{
	if (bBlocked)
	{
		OutBlockedReason = BlockedReason;
		return false;
	}
	OutBlockedReason.Reset();
	return true;
}

bool AEGA_StubWorldInteractableActor::ExecutePortInteraction(
	AActor* /*RequestingActor*/,
	FName ItemOrParamId,
	const FString& ExtraArgsJson,
	FString& OutFailureReason)
{
	LastInteractedItemId = ItemOrParamId;
	LastExtraArgsJson = ExtraArgsJson;
	if (bBlocked)
	{
		++RejectedInteractionCount;
		OutFailureReason = BlockedReason.IsEmpty() ? TEXT("Port_Blocked") : BlockedReason;
		return false;
	}

	++ApprovedInteractionCount;
	OutFailureReason.Reset();
	return true;
}
