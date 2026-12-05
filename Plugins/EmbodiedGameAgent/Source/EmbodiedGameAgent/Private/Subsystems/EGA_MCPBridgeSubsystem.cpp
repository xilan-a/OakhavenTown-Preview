// Copyright Cooker Project. All Rights Reserved.

#include "Subsystems/EGA_MCPBridgeSubsystem.h"

#include "Components/ActorComponent.h"
#include "EmbodiedGameAgent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/SubsystemCollection.h"
#include "Types/EGA_Tags.h"

namespace EGA_MCPBridgeInternal
{
	static IEGA_InventoryPort* FindInventoryPortOnActor(AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (IEGA_InventoryPort* DirectPort = Cast<IEGA_InventoryPort>(Actor)) return DirectPort;

		UActorComponent* Comp = Actor->FindComponentByInterface(UEGA_InventoryPort::StaticClass());
		return Comp ? Cast<IEGA_InventoryPort>(Comp) : nullptr;
	}

	static IEGA_AppearancePort* FindAppearancePortOnActor(AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (IEGA_AppearancePort* DirectPort = Cast<IEGA_AppearancePort>(Actor)) return DirectPort;

		UActorComponent* Comp = Actor->FindComponentByInterface(UEGA_AppearancePort::StaticClass());
		return Comp ? Cast<IEGA_AppearancePort>(Comp) : nullptr;
	}
}

UEGA_MCPBridgeSubsystem::UEGA_MCPBridgeSubsystem() = default;
UEGA_MCPBridgeSubsystem::~UEGA_MCPBridgeSubsystem() = default;

UEGA_MCPBridgeSubsystem* UEGA_MCPBridgeSubsystem::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	if (const UWorld* DirectWorld = Cast<UWorld>(WorldContextObject)) return DirectWorld->GetSubsystem<UEGA_MCPBridgeSubsystem>();

	const UWorld* World = GEngine
		? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)
		: WorldContextObject->GetWorld();
	if (!IsValid(World)) return nullptr;
	return World->GetSubsystem<UEGA_MCPBridgeSubsystem>();
}

bool UEGA_MCPBridgeSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType != EWorldType::EditorPreview;
}

bool UEGA_MCPBridgeSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer)) return false;
	const UWorld* World = Cast<UWorld>(Outer);
	if (!IsValid(World)) return false;
	return DoesSupportWorldType(World->WorldType);
}

void UEGA_MCPBridgeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UEGA_HarnessWorldSubsystem>();
	Super::Initialize(Collection);
}

void UEGA_MCPBridgeSubsystem::Deinitialize()
{
	PerNPCInventoryPorts.Reset();
	InventoryPort = nullptr;
	QuestGuardPort = nullptr;
	TimeWeatherPort = nullptr;
	AppearancePort = nullptr;
	SocialGraphPort = nullptr;
	HarnessSubsystemOverride.Reset();
	AuthorityOverrideForTesting.Reset();
	RegisteredToolHandlers.Reset();

	Super::Deinitialize();
}

bool UEGA_MCPBridgeSubsystem::HasMCPAuthority() const
{
	if (AuthorityOverrideForTesting.IsSet()) return AuthorityOverrideForTesting.GetValue();

	const UWorld* World = GetWorld();
	if (!IsValid(World)) return true;
	return World->GetNetMode() != NM_Client;
}

void UEGA_MCPBridgeSubsystem::SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride)
{
	AuthorityOverrideForTesting = InAuthorityOverride;
}

bool UEGA_MCPBridgeSubsystem::IsMCPRouterEnabled() const
{
	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	return Config.CoreAndTier.bEnableEmergentAgentEngine
		&& Config.CoreAndTier.ActiveTier != EEGA_HardwareTier::Tier0_PureStateTree
		&& Config.MCPAndSovereignty.bEnableInMemoryMCPRouter;
}

void UEGA_MCPBridgeSubsystem::SetInventoryPort(TScriptInterface<IEGA_InventoryPort> InInventoryPort)
{
	InventoryPort = InInventoryPort;
}

void UEGA_MCPBridgeSubsystem::ClearInventoryPort()
{
	InventoryPort = nullptr;
}

void UEGA_MCPBridgeSubsystem::RegisterNPCInventoryPort(FName NPCId, TScriptInterface<IEGA_InventoryPort> InInventoryPort)
{
	if (NPCId.IsNone()) return;
	if (!InInventoryPort.GetInterface())
	{
		PerNPCInventoryPorts.Remove(NPCId);
		return;
	}
	PerNPCInventoryPorts.Add(NPCId, InInventoryPort);
}

void UEGA_MCPBridgeSubsystem::UnregisterNPCInventoryPort(FName NPCId)
{
	if (NPCId.IsNone()) return;
	PerNPCInventoryPorts.Remove(NPCId);
}

void UEGA_MCPBridgeSubsystem::SetQuestGuardPort(TScriptInterface<IEGA_QuestGuardPort> InQuestGuardPort)
{
	QuestGuardPort = InQuestGuardPort;
}

void UEGA_MCPBridgeSubsystem::ClearQuestGuardPort()
{
	QuestGuardPort = nullptr;
}

void UEGA_MCPBridgeSubsystem::SetTimeWeatherPort(TScriptInterface<IEGA_TimeWeatherPort> InTimeWeatherPort)
{
	TimeWeatherPort = InTimeWeatherPort;
}

void UEGA_MCPBridgeSubsystem::ClearTimeWeatherPort()
{
	TimeWeatherPort = nullptr;
}

void UEGA_MCPBridgeSubsystem::SetAppearancePort(TScriptInterface<IEGA_AppearancePort> InAppearancePort)
{
	AppearancePort = InAppearancePort;
}

void UEGA_MCPBridgeSubsystem::ClearAppearancePort()
{
	AppearancePort = nullptr;
}

void UEGA_MCPBridgeSubsystem::SetSocialGraphPort(TScriptInterface<IEGA_SocialGraphPort> InSocialGraphPort)
{
	SocialGraphPort = InSocialGraphPort;
}

void UEGA_MCPBridgeSubsystem::ClearSocialGraphPort()
{
	SocialGraphPort = nullptr;
}

void UEGA_MCPBridgeSubsystem::SetHarnessSubsystemOverride(UEGA_HarnessWorldSubsystem* InHarnessSubsystem)
{
	HarnessSubsystemOverride = InHarnessSubsystem;
}

void UEGA_MCPBridgeSubsystem::ClearHarnessSubsystemOverride()
{
	HarnessSubsystemOverride.Reset();
}

void UEGA_MCPBridgeSubsystem::RegisterToolHandler(TScriptInterface<IEGA_MCPToolHandlerPort> InHandler)
{
	if (!InHandler.GetObject() || !InHandler.GetInterface()) return;

	for (const TScriptInterface<IEGA_MCPToolHandlerPort>& Existing : RegisteredToolHandlers)
	{
		if (Existing.GetObject() == InHandler.GetObject()) return;
	}
	RegisteredToolHandlers.Add(InHandler);
}

void UEGA_MCPBridgeSubsystem::UnregisterToolHandler(TScriptInterface<IEGA_MCPToolHandlerPort> InHandler)
{
	if (!InHandler.GetObject()) return;

	RegisteredToolHandlers.RemoveAll([&InHandler](const TScriptInterface<IEGA_MCPToolHandlerPort>& Existing)
	{
		return !IsValid(Existing.GetObject()) || Existing.GetObject() == InHandler.GetObject();
	});
}

void UEGA_MCPBridgeSubsystem::ClearToolHandlers()
{
	RegisteredToolHandlers.Reset();
}

int32 UEGA_MCPBridgeSubsystem::GetRegisteredToolHandlerCount() const
{
	int32 Count = 0;
	for (const TScriptInterface<IEGA_MCPToolHandlerPort>& Existing : RegisteredToolHandlers)
	{
		if (IsValid(Existing.GetObject()) && Existing.GetInterface()) ++Count;
	}
	return Count;
}

void UEGA_MCPBridgeSubsystem::RegisterCapabilityBundle(
	UEGA_SkillDataAsset* SkillAsset,
	TScriptInterface<IEGA_MCPToolHandlerPort> OptionalHandler,
	bool bRegisterAsGlobalDynamicSkill)
{
	if (OptionalHandler.GetObject() && OptionalHandler.GetInterface())
	{
		RegisterToolHandler(OptionalHandler);
	}

	if (bRegisterAsGlobalDynamicSkill && IsValid(SkillAsset))
	{
		if (UEGA_HarnessWorldSubsystem* Harness = ResolveHarnessSubsystem())
		{
			Harness->RegisterDynamicSkillCandidate(SkillAsset);
		}
	}
}

IEGA_InventoryPort* UEGA_MCPBridgeSubsystem::ResolveInventoryPortForNPC(FName NPCId, AActor* NPCActor) const
{
	if (!NPCId.IsNone())
	{
		if (const TScriptInterface<IEGA_InventoryPort>* FoundPerNPC = PerNPCInventoryPorts.Find(NPCId))
		{
			if (IEGA_InventoryPort* PerNPCInterface = FoundPerNPC->GetInterface()) return PerNPCInterface;
		}
	}

	if (IEGA_InventoryPort* ActorPort = EGA_MCPBridgeInternal::FindInventoryPortOnActor(NPCActor)) return ActorPort;
	return InventoryPort.GetInterface();
}

IEGA_AppearancePort* UEGA_MCPBridgeSubsystem::ResolveAppearancePortForActor(AActor* InterlocutorActor) const
{
	if (IEGA_AppearancePort* ActorPort = EGA_MCPBridgeInternal::FindAppearancePortOnActor(InterlocutorActor)) return ActorPort;
	return AppearancePort.GetInterface();
}

UEGA_HarnessWorldSubsystem* UEGA_MCPBridgeSubsystem::ResolveHarnessSubsystem() const
{
	if (UEGA_HarnessWorldSubsystem* OverrideSub = HarnessSubsystemOverride.Get()) return OverrideSub;
	return UEGA_HarnessWorldSubsystem::Get(GetWorld());
}

FEGA_MCPResourceSnapshot UEGA_MCPBridgeSubsystem::ReadNPCResourceSnapshot(
	FName NPCId,
	AActor* NPCActor,
	AActor* InterlocutorActor) const
{
	return ReadNPCResourceSnapshot(NPCId, TArray<FName>(), NPCActor, InterlocutorActor);
}

FEGA_MCPResourceSnapshot UEGA_MCPBridgeSubsystem::ReadNPCResourceSnapshot(
	FName NPCId,
	const TArray<FName>& ProbeItemIds,
	AActor* NPCActor,
	AActor* InterlocutorActor) const
{
	FEGA_MCPResourceSnapshot Snapshot;
	Snapshot.NPCId = NPCId;

	if (!IsMCPRouterEnabled())
	{
		Snapshot.bBypassedByDisabledRouter = true;
		return Snapshot;
	}

	// 1) Zero-copy NPC inventory probe via IEGA_InventoryPort
	const IEGA_InventoryPort* ResolvedNPCPort = ResolveInventoryPortForNPC(NPCId, NPCActor);
	if (ResolvedNPCPort && ProbeItemIds.Num() > 0)
	{
		TArray<FString> SummaryEntries;
		SummaryEntries.Reserve(ProbeItemIds.Num());

		for (const FName& ItemId : ProbeItemIds)
		{
			if (ItemId.IsNone()) continue;
			const int32 Qty = FMath::Max(0, ResolvedNPCPort->GetItemQuantity(ItemId));
			Snapshot.ProbedInventoryQuantities.Add(ItemId, Qty);
			if (Qty > 0)
			{
				SummaryEntries.Add(FString::Printf(TEXT("%s x%d"), *ItemId.ToString(), Qty));
			}
		}

		Snapshot.InventorySummary = SummaryEntries.Num() > 0
			? FString::Join(SummaryEntries, TEXT(", "))
			: TEXT("Empty");
	}

	// 2) Zero-copy Time & Weather snapshot via IEGA_TimeWeatherPort
	if (const IEGA_TimeWeatherPort* WeatherInterface = TimeWeatherPort.GetInterface())
	{
		Snapshot.TimeWeather = WeatherInterface->GetTimeWeatherSnapshot();
		Snapshot.FormattedTimeWeather = WeatherInterface->FormatTimeWeatherCompact();
	}

	// 3) Zero-copy Interlocutor Appearance & Disguise signature via IEGA_AppearancePort
	if (const IEGA_AppearancePort* AppearanceInterface = ResolveAppearancePortForActor(InterlocutorActor))
	{
		AppearanceInterface->GetActiveAppearanceTags(Snapshot.PlayerAppearanceTags);
		Snapshot.bIsPlayerDisguised = AppearanceInterface->IsCurrentlyDisguised();
		Snapshot.AppearanceSignatureKey = AppearanceInterface->BuildAppearanceSignatureKey();
	}

	// 4) Zero-copy Held Courtroom Physical Evidence descriptor:
	//    Prefer interlocutor's own IEGA_InventoryPort; fall back to the world-level default InventoryPort
	//    (CookerBridge host adapter), and NEVER misattribute a distinct per-NPC inventory as player evidence.
	const IEGA_InventoryPort* InterlocutorInvPort = EGA_MCPBridgeInternal::FindInventoryPortOnActor(InterlocutorActor);
	const IEGA_InventoryPort* WorldDefaultInvPort = InventoryPort.GetInterface();
	if (InterlocutorInvPort && InterlocutorInvPort->GetHeldEvidenceDescriptor(Snapshot.HeldEvidence))
	{
		Snapshot.bHasHeldEvidence = true;
	}
	else if (WorldDefaultInvPort && WorldDefaultInvPort->GetHeldEvidenceDescriptor(Snapshot.HeldEvidence))
	{
		Snapshot.bHasHeldEvidence = true;
	}
	else if ((!IsValid(InterlocutorActor) || InterlocutorActor == NPCActor)
		&& ResolvedNPCPort
		&& ResolvedNPCPort != WorldDefaultInvPort
		&& ResolvedNPCPort->GetHeldEvidenceDescriptor(Snapshot.HeldEvidence))
	{
		Snapshot.bHasHeldEvidence = true;
	}

	return Snapshot;
}

FEGA_SovereigntyArbitrationResult UEGA_MCPBridgeSubsystem::ExecuteToolCallAuthoritative(
	FName NPCId,
	FName TargetSubjectKey,
	const FEGA_MCPToolCallPayload& ToolCall,
	const TArray<FEGA_MCPToolSignature>& ActiveToolSignatures,
	AActor* TargetRecipientActor,
	AActor* NPCActor)
{
	// --------------------------------------------------------------------------------------------
	// Gate 0: Server-Authority Gate (`AGENTS.md` — block mutating MCP execution on NM_Client!)
	// --------------------------------------------------------------------------------------------
	if (!HasMCPAuthority())
	{
		UE_LOG(LogEGA, Warning, TEXT("[EGA_MCPBridgeSubsystem] ExecuteToolCallAuthoritative blocked on NM_Client (NPC=%s, Tool=%s)."),
			*NPCId.ToString(),
			*ToolCall.ToolName);

		FEGA_SovereigntyArbitrationResult ClientBlockedResult;
		ClientBlockedResult.Verdict = EEGA_SovereigntyVerdict::RejectedNoAuthority;
		ClientBlockedResult.bPermittedToExecute = false;
		return ClientBlockedResult;
	}

	const FEGA_FeatureConfig& ActiveConfig = UEGA_DeveloperSettings::GetActiveConfig();
	IEGA_InventoryPort* EffectiveInventoryPort = ResolveInventoryPortForNPC(NPCId, NPCActor);
	const IEGA_QuestGuardPort* EffectiveQuestPort = QuestGuardPort.GetInterface();

	// --------------------------------------------------------------------------------------------
	// Gates 1..4: C++ Triple Sovereignty Gate Arbitration
	// --------------------------------------------------------------------------------------------
	FEGA_SovereigntyArbitrationResult Arbitration = FEGA_SovereigntyGateSolver::ArbitrateToolCall(
		NPCId,
		TargetSubjectKey,
		ToolCall,
		ActiveToolSignatures,
		EffectiveInventoryPort,
		EffectiveQuestPort,
		ActiveConfig);

	if (Arbitration.bPermittedToExecute)
	{
		// Execute authoritative physical item transfer strictly according to explicit `InventoryCommitTiming`
		// declared on `FEGA_MCPToolSignature` (eliminating fragile `!ToolName.Contains("Sell")` heuristics!).
		if (const FEGA_IntentPayloadBase* BasePayload = Arbitration.IntentPayload.GetPtr<FEGA_IntentPayloadBase>())
		{
			const bool bCommitImmediate = (BasePayload->InventoryCommitTiming == EEGA_InventoryCommitTiming::ImmediateOnApproval);
			if (bCommitImmediate && !BasePayload->ItemOrTargetId.IsNone() && Arbitration.SanitizedQuantity > 0)
			{
				if (EffectiveInventoryPort)
				{
					const bool bTransferred = EffectiveInventoryPort->TransferOrGiftItem(
						TargetRecipientActor,
						BasePayload->ItemOrTargetId,
						Arbitration.SanitizedQuantity);

					if (!bTransferred && ActiveConfig.MCPAndSovereignty.bEnableSovereigntyGate)
					{
						Arbitration.Verdict = EEGA_SovereigntyVerdict::RejectedHallucinatedInventory;
						Arbitration.bPermittedToExecute = false;
						Arbitration.IntentPayload.Reset();
						Arbitration.DepthZeroRejectionFeedback = FString::Printf(
							TEXT("[SovereigntyRejected: %s, Reason: Item_Not_In_NPC_Inventory]"),
							*BasePayload->ToolName);
					}
				}
				else if (ActiveConfig.MCPAndSovereignty.bEnableSovereigntyGate)
				{
					Arbitration.Verdict = EEGA_SovereigntyVerdict::RejectedHallucinatedInventory;
					Arbitration.bPermittedToExecute = false;
					Arbitration.IntentPayload.Reset();
					Arbitration.DepthZeroRejectionFeedback = FString::Printf(
						TEXT("[SovereigntyRejected: %s, Reason: Item_Not_In_NPC_Inventory]"),
						*BasePayload->ToolName);
				}
			}
		}
	}

	// Re-check `bPermittedToExecute` in case `TransferOrGiftItem` rejected atomically at execution time
	bool bHandledSynchronouslyByCustomHandler = false;
	if (Arbitration.bPermittedToExecute && !RegisteredToolHandlers.IsEmpty())
	{
		for (TScriptInterface<IEGA_MCPToolHandlerPort>& HandlerRef : RegisteredToolHandlers)
		{
			IEGA_MCPToolHandlerPort* Handler = IsValid(HandlerRef.GetObject()) ? HandlerRef.GetInterface() : nullptr;
			if (!Handler) continue;
			if (!Handler->CanHandleMCPTool(ToolCall.ToolName, Arbitration.ResolvedStateTreeEventTag)) continue;

			FString CustomRejectionReason;
			if (!Handler->ValidateMCPToolCallAuthoritative(
				NPCId,
				NPCActor,
				TargetRecipientActor,
				ToolCall,
				CustomRejectionReason))
			{
				const FString CleanReason = CustomRejectionReason.TrimStartAndEnd().IsEmpty()
					? TEXT("Custom_Handler_Rejected")
					: CustomRejectionReason.TrimStartAndEnd();
				Arbitration.Verdict = EEGA_SovereigntyVerdict::RejectedUnauthorizedTool;
				Arbitration.bPermittedToExecute = false;
				Arbitration.IntentPayload.Reset();
				Arbitration.DepthZeroRejectionFeedback = FString::Printf(
					TEXT("[SovereigntyRejected: %s, Reason: %s]"),
					*ToolCall.ToolName,
					*CleanReason);
				break;
			}

			FString SyncFailureReason;
			if (Handler->ExecuteToolCallSynchronously(
				NPCId,
				NPCActor,
				TargetRecipientActor,
				ToolCall,
				SyncFailureReason))
			{
				bHandledSynchronouslyByCustomHandler = true;
				// Clear action-plan payload so synchronous mutations (shop/price/backroom/commission/bribe) do not also queue a redundant StateTree ActionPlan!
				Arbitration.IntentPayload.Reset();
				break;
			}

			if (!SyncFailureReason.TrimStartAndEnd().IsEmpty())
			{
				Arbitration.Verdict = EEGA_SovereigntyVerdict::RejectedUnauthorizedTool;
				Arbitration.bPermittedToExecute = false;
				Arbitration.IntentPayload.Reset();
				Arbitration.DepthZeroRejectionFeedback = FString::Printf(
					TEXT("[SovereigntyRejected: %s, Reason: %s]"),
					*ToolCall.ToolName,
					*SyncFailureReason.TrimStartAndEnd());
				break;
			}

			TArray<FEGA_ActionStep> CustomSteps;
			if (Handler->BuildCustomActionPlanSteps(
				NPCId,
				NPCActor,
				TargetRecipientActor,
				ToolCall,
				CustomSteps) && !CustomSteps.IsEmpty())
			{
				if (FEGA_IntentPayloadBase* MutableBasePayload = Arbitration.IntentPayload.GetMutablePtr<FEGA_IntentPayloadBase>())
				{
					MutableBasePayload->ActionPlanSteps = MoveTemp(CustomSteps);
				}
			}
			break;
		}
	}

	if (Arbitration.bPermittedToExecute)
	{
		if (!bHandledSynchronouslyByCustomHandler)
		{
			OnMCPIntentApproved.Broadcast(NPCId, Arbitration.ResolvedStateTreeEventTag, Arbitration.IntentPayload);
		}
		return Arbitration;
	}

	// --------------------------------------------------------------------------------------------
	// Rejection Feedback Loop -> `@Depth 0` on `UEGA_HarnessWorldSubsystem`
	// --------------------------------------------------------------------------------------------
	if (Arbitration.IsRejected() && !NPCId.IsNone() && !Arbitration.DepthZeroRejectionFeedback.IsEmpty())
	{
		if (UEGA_HarnessWorldSubsystem* Harness = ResolveHarnessSubsystem())
		{
			const FString ActionLabel = ToolCall.ToolName.TrimStartAndEnd().IsEmpty()
				? TEXT("MCPTool")
				: ToolCall.ToolName.TrimStartAndEnd();
			Harness->ReportNPCActionFailure(NPCId, ActionLabel, Arbitration.DepthZeroRejectionFeedback);
		}
		OnMCPToolCallRejected.Broadcast(NPCId, ToolCall, Arbitration);
	}

	return Arbitration;
}

bool UEGA_MCPBridgeSubsystem::CommitDeferredTradeTransferAuthoritative(
	FName NPCId,
	AActor* TargetRecipientActor,
	FName ItemId,
	int32 Quantity,
	AActor* NPCActor)
{
	if (!HasMCPAuthority()) return false;
	if (!IsMCPRouterEnabled()) return false;
	if (ItemId.IsNone() || Quantity <= 0) return false;

	const FEGA_FeatureConfig& ActiveConfig = UEGA_DeveloperSettings::GetActiveConfig();
	if (ActiveConfig.MCPAndSovereignty.bEnforceQuestItemProtection)
	{
		if (const IEGA_QuestGuardPort* EffectiveQuestPort = QuestGuardPort.GetInterface(); EffectiveQuestPort && EffectiveQuestPort->IsQuestProtectedItem(ItemId))
		{
			if (UEGA_HarnessWorldSubsystem* Harness = ResolveHarnessSubsystem(); Harness && !NPCId.IsNone())
			{
				Harness->ReportNPCActionFailure(NPCId, TEXT("TradeServeCommit"), TEXT("[SovereigntyRejected: TradeServeCommit, Reason: Quest_Protected_Item]"));
			}
			return false;
		}
	}

	IEGA_InventoryPort* EffectiveInventoryPort = ResolveInventoryPortForNPC(NPCId, NPCActor);
	if (!EffectiveInventoryPort)
	{
		if (UEGA_HarnessWorldSubsystem* Harness = ResolveHarnessSubsystem(); Harness && !NPCId.IsNone())
		{
			Harness->ReportNPCActionFailure(NPCId, TEXT("TradeServeCommit"), TEXT("Inventory_Port_Unavailable"));
		}
		return false;
	}

	const bool bTransferred = EffectiveInventoryPort->TransferOrGiftItem(TargetRecipientActor, ItemId, Quantity);
	if (!bTransferred)
	{
		if (UEGA_HarnessWorldSubsystem* Harness = ResolveHarnessSubsystem(); Harness && !NPCId.IsNone())
		{
			Harness->ReportNPCActionFailure(NPCId, TEXT("TradeServeCommit"), TEXT("Item_Not_In_NPC_Inventory"));
		}
		return false;
	}

	return true;
}
