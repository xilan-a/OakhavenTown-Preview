// Copyright @Cooker Dev

#include "Components/CB_EGAPlayerSessionComponent.h"

#include "Actors/CB_EGATownNPCCharacter.h"
#include "Components/CB_EGADialogueInteractableComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "EmbodiedGameAgent/CB_EGACombatEscalationComponent.h"
#include "EmbodiedGameAgent/CB_EGADomainToolsets.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "ExampleInteraction/CB_InteractionPromptCoordinatorComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/C_PlayerController.h"
#include "Framework/C_TownShowcasePlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "Ports/CB_PlayerBridgeInterface.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Styling/CoreStyle.h"
#include "Subsystems/CB_EGATownDirectorWorldSubsystem.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_LiveTelemetryWorldSubsystem.h"
#include "Types/CB_GameplayTags.h"
#include "Types/EGA_EpistemicContractTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "UI/SDQ_DialogueWidget.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	const FName OakhavenEGADialogueBlockingSourceName(TEXT("OakhavenEGADialogue"));
	constexpr int32 MaxTranscriptHistoryLines = 30;
	constexpr int32 MaxNonBlockingVisibleLines = 3;
	constexpr float BreakDistanceCheckIntervalSeconds = 0.25f;

	TMap<TWeakObjectPtr<const UCB_EGAPlayerSessionComponent>, int32> ObservedPlayerGoldBySession;
	TMap<TWeakObjectPtr<const UCB_EGAPlayerSessionComponent>, FDelegateHandle> ItemExchangeDelegateHandlesBySession;
	TMap<TWeakObjectPtr<const UCB_EGAPlayerSessionComponent>, TPair<TWeakObjectPtr<UEGA_HarnessWorldSubsystem>, FDelegateHandle>> ProactiveReportHandlesBySession;
	TMap<TWeakObjectPtr<const UCB_EGAPlayerSessionComponent>, TPair<TWeakObjectPtr<UEGA_HarnessWorldSubsystem>, FDelegateHandle>> ConversationReleaseHarnessHandlesBySession;

	struct FPendingProactiveItemDeliveryNote
	{
		FName NPCId = NAME_None;
		FString SystemText;
		double WorldSeconds = 0.0;
	};
	TMap<TWeakObjectPtr<const UCB_EGAPlayerSessionComponent>, FPendingProactiveItemDeliveryNote> PendingProactiveDeliveryNotesBySession;

	void UnbindProactiveReportDelegate(const UCB_EGAPlayerSessionComponent* Session)
	{
		if (Session)
		{
			if (auto* Existing = ProactiveReportHandlesBySession.Find(Session))
			{
				if (UEGA_HarnessWorldSubsystem* Harness = Existing->Key.Get(); IsValid(Harness) && Existing->Value.IsValid())
				{
					Harness->OnNPCProactiveReportToPlayerNative.Remove(Existing->Value);
				}
				ProactiveReportHandlesBySession.Remove(Session);
			}
			if (auto* RelExisting = ConversationReleaseHarnessHandlesBySession.Find(Session))
			{
				if (UEGA_HarnessWorldSubsystem* Harness = RelExisting->Key.Get(); IsValid(Harness) && RelExisting->Value.IsValid())
				{
					Harness->OnConversationReleaseRequestedNative.Remove(RelExisting->Value);
				}
				ConversationReleaseHarnessHandlesBySession.Remove(Session);
			}
			PendingProactiveDeliveryNotesBySession.Remove(Session);
		}
		for (auto It = ProactiveReportHandlesBySession.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				if (UEGA_HarnessWorldSubsystem* Harness = It.Value().Key.Get(); IsValid(Harness) && It.Value().Value.IsValid())
				{
					Harness->OnNPCProactiveReportToPlayerNative.Remove(It.Value().Value);
				}
				It.RemoveCurrent();
			}
		}
		for (auto It = ConversationReleaseHarnessHandlesBySession.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				if (UEGA_HarnessWorldSubsystem* Harness = It.Value().Key.Get(); IsValid(Harness) && It.Value().Value.IsValid())
				{
					Harness->OnConversationReleaseRequestedNative.Remove(It.Value().Value);
				}
				It.RemoveCurrent();
			}
		}
		for (auto It = PendingProactiveDeliveryNotesBySession.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
	}

	void UnbindDomainItemExchangeDelegate(const UCB_EGAPlayerSessionComponent* Session)
	{
		if (Session)
		{
			if (FDelegateHandle* Existing = ItemExchangeDelegateHandlesBySession.Find(Session))
			{
				if (Existing->IsValid()) UCB_EGADomainToolsets::OnItemExchangeCompletedNative.Remove(*Existing);
				ItemExchangeDelegateHandlesBySession.Remove(Session);
			}
		}
		for (auto It = ItemExchangeDelegateHandlesBySession.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				if (It.Value().IsValid()) UCB_EGADomainToolsets::OnItemExchangeCompletedNative.Remove(It.Value());
				It.RemoveCurrent();
			}
		}
	}

	bool DoesActorMatchSessionPlayer(const UCB_EGAPlayerSessionComponent* Session, const AActor* CandidatePlayerActor)
	{
		if (!IsValid(Session) || !IsValid(CandidatePlayerActor)) return false;
		const APlayerController* PC = Cast<APlayerController>(Session->GetOwner());
		if (!IsValid(PC)) return false;
		if (CandidatePlayerActor == PC) return true;
		if (CandidatePlayerActor == PC->GetPawn()) return true;
		if (const APawn* CandidatePawn = Cast<APawn>(CandidatePlayerActor))
		{
			if (CandidatePawn->GetController() == PC) return true;
		}
		if (PC->PlayerState && CandidatePlayerActor == PC->PlayerState.Get()) return true;
		return false;
	}

	void PruneStaleObservedPlayerGold()
	{
		for (auto It = ObservedPlayerGoldBySession.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
	}

	UNI_InventoryBaseComponent* ResolvePlayerWalletInventory(const UCB_EGAPlayerSessionComponent* Session)
	{
		if (!IsValid(Session)) return nullptr;
		APlayerController* PC = Cast<APlayerController>(Session->GetOwner());
		if (!IsValid(PC)) return nullptr;
		if (UNI_InventoryBaseComponent* DirectInv = PC->FindComponentByClass<UNI_InventoryBaseComponent>()) return DirectInv;
		return UNI_InventoryStatics::ResolveAutoResolveTargetFor(PC);
	}

	void SnapshotObservedPlayerGoldBaseline(const UCB_EGAPlayerSessionComponent* Session, bool bOnlyIfMissingOrIncreased)
	{
		PruneStaleObservedPlayerGold();
		UNI_InventoryBaseComponent* PlayerInv = ResolvePlayerWalletInventory(Session);
		if (!IsValid(PlayerInv)) return;

		const int32 CurrentGold = FMath::Max(0, PlayerInv->GetMoney());
		if (bOnlyIfMissingOrIncreased)
		{
			if (int32* Existing = ObservedPlayerGoldBySession.Find(Session))
			{
				if (CurrentGold > *Existing) *Existing = CurrentGold;
				return;
			}
		}
		ObservedPlayerGoldBySession.Add(Session, CurrentGold);
	}

	void ClearObservedPlayerGoldBaseline(const UCB_EGAPlayerSessionComponent* Session)
	{
		if (Session) ObservedPlayerGoldBySession.Remove(Session);
		PruneStaleObservedPlayerGold();
	}

	bool ConsumeObservedPlayerGoldPayment(
		const UCB_EGAPlayerSessionComponent* Session,
		int32& OutPaidCoins,
		int32& OutRemainingCoins)
	{
		OutPaidCoins = 0;
		OutRemainingCoins = 0;
		if (!IsValid(Session)) return false;

		UNI_InventoryBaseComponent* PlayerInv = ResolvePlayerWalletInventory(Session);
		if (!IsValid(PlayerInv)) return false;

		const int32 CurrentGold = FMath::Max(0, PlayerInv->GetMoney());
		int32* PrevGoldPtr = ObservedPlayerGoldBySession.Find(Session);
		if (!PrevGoldPtr)
		{
			ObservedPlayerGoldBySession.Add(Session, CurrentGold);
			return false;
		}

		const int32 DeltaPaid = (*PrevGoldPtr) - CurrentGold;
		*PrevGoldPtr = CurrentGold;
		if (DeltaPaid <= 0) return false;

		OutPaidCoins = DeltaPaid;
		OutRemainingCoins = CurrentGold;
		return true;
	}

	FString FormatItemExchangeSystemText(
		const UCB_EGAPlayerSessionComponent* Session,
		const FString& RawSummaryText,
		int32 GoldDeltaForPlayer)
	{
		FString CleanSummary = RawSummaryText.TrimStartAndEnd();
		if (CleanSummary.IsEmpty()) return FString();
		if (CleanSummary.StartsWith(TEXT("[系统]")))
		{
			CleanSummary = CleanSummary.Mid(4).TrimStartAndEnd();
		}
		if (GoldDeltaForPlayer != 0 && !CleanSummary.Contains(TEXT("余额")))
		{
			if (const UNI_InventoryBaseComponent* PlayerInv = ResolvePlayerWalletInventory(Session))
			{
				return FString::Printf(TEXT("[系统] %s（当前余额：%dg）"), *CleanSummary, FMath::Max(0, PlayerInv->GetMoney()));
			}
		}
		return FString::Printf(TEXT("[系统] %s"), *CleanSummary);
	}

	FString FormatFriendlyReActStepLabel(const FString& RawLabel)
	{
		const FString Clean = RawLabel.TrimStartAndEnd();
		if (Clean.IsEmpty()) return FString();

		// EGA v4 3-Tier Canonical Toolset Labels (Tier 1 / Tier 2 / Tier 3)
		if (Clean.Equals(TEXT("inv_query_self"), ESearchCase::IgnoreCase)) return TEXT("盘点随身物品与钱袋");
		if (Clean.Equals(TEXT("inv_query_target"), ESearchCase::IgnoreCase)) return TEXT("查验货架目录或对方随身物");
		if (Clean.Equals(TEXT("inv_transfer_gold"), ESearchCase::IgnoreCase)) return TEXT("清点并交接金币");
		if (Clean.Equals(TEXT("inv_transfer_item"), ESearchCase::IgnoreCase)) return TEXT("清点并交接物品");
		if (Clean.Equals(TEXT("inv_barter_exchange"), ESearchCase::IgnoreCase)) return TEXT("核对钱货交换");
		if (Clean.Equals(TEXT("inv_loot_body"), ESearchCase::IgnoreCase)) return TEXT("搜寻倒地者随身物品");
		if (Clean.Equals(TEXT("inv_pickup_or_drop_world_item"), ESearchCase::IgnoreCase)) return TEXT("拾取或放下物品");
		if (Clean.Equals(TEXT("inv_equip_or_consume_item"), ESearchCase::IgnoreCase)) return TEXT("整备或食用物品");
		if (Clean.Equals(TEXT("task_list_active"), ESearchCase::IgnoreCase)) return TEXT("核查待办任务清单");
		if (Clean.Equals(TEXT("task_create_or_update"), ESearchCase::IgnoreCase)) return TEXT("记录并更新待办任务");
		if (Clean.Equals(TEXT("task_complete_or_abandon"), ESearchCase::IgnoreCase)) return TEXT("结清待办任务");
		if (Clean.Equals(TEXT("body_execute_action"), ESearchCase::IgnoreCase)) return TEXT("规划并执行行动");
		if (Clean.Equals(TEXT("self_query_state"), ESearchCase::IgnoreCase)) return TEXT("核实自身状态");
		if (Clean.Equals(TEXT("social_query_relation"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("social_query_top_relations"), ESearchCase::IgnoreCase))
		{
			return TEXT("回忆双方关系");
		}
		if (Clean.Equals(TEXT("memory_query"), ESearchCase::IgnoreCase)) return TEXT("检索往事记忆");
		if (Clean.Equals(TEXT("social_record_or_settle_debt"), ESearchCase::IgnoreCase)) return TEXT("核对账目与欠款");
		if (Clean.Equals(TEXT("social_modify_stance"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("social_spread_rumor"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("social_start_conversation"), ESearchCase::IgnoreCase))
		{
			return TEXT("思索人情往来");
		}
		if (Clean.Equals(TEXT("combat_query_status"), ESearchCase::IgnoreCase)) return TEXT("评估威胁与治安状况");
		if (Clean.Equals(TEXT("combat_escalate"), ESearchCase::IgnoreCase)) return TEXT("权衡冲突局势");
		if (Clean.Equals(TEXT("civic_report_crime"), ESearchCase::IgnoreCase)) return TEXT("向守卫报案");
		if (Clean.Equals(TEXT("combat_surrender_or_pay_fine"), ESearchCase::IgnoreCase)) return TEXT("商议认罚与停手");
		if (Clean.Equals(TEXT("contract_accept_enforcement"), ESearchCase::IgnoreCase)) return TEXT("核实委托与酬金");
		if (Clean.Equals(TEXT("world_search_affordances"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("world_locate_entity"), ESearchCase::IgnoreCase))
		{
			return TEXT("环顾四周环境");
		}
		if (Clean.Equals(TEXT("world_query_environment"), ESearchCase::IgnoreCase)) return TEXT("查看时辰天气与节气");
		if (Clean.Equals(TEXT("world_scout_risk"), ESearchCase::IgnoreCase)) return TEXT("侦察周围目击风险");
		if (Clean.Equals(TEXT("world_steal_prop_item"), ESearchCase::IgnoreCase)) return TEXT("观察货架动静");
		if (Clean.Equals(TEXT("world_operate_door_or_container"), ESearchCase::IgnoreCase)) return TEXT("查看门锁与箱柜");
		if (Clean.Equals(TEXT("shop_query_management"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("shop_open_ui"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("shop_negotiate_or_adjust_price"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("shop_reveal_backroom"), ESearchCase::IgnoreCase))
		{
			return TEXT("盘点店铺货架与价格");
		}
		if (Clean.Equals(TEXT("shop_manage_craft_commission"), ESearchCase::IgnoreCase)) return TEXT("核查工坊锻造委托");
		if (Clean.Equals(TEXT("law_enforce_or_confront"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("law_full_search_suspect"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("law_confiscate_or_fine"), ESearchCase::IgnoreCase))
		{
			return TEXT("执行治安稽查与罚没");
		}
		if (Clean.StartsWith(TEXT("station_"), ESearchCase::IgnoreCase)) return TEXT("操作当前工位设施");
		// EGA v4.1 Unified SDQ Toolset (Conversation + Dynamic Quests & Notice Board + Guard Interrogation/Bounties)
		if (Clean.Equals(TEXT("sdq_query_conversation_state"), ESearchCase::IgnoreCase)) return TEXT("确认当前交谈状态");
		if (Clean.Equals(TEXT("sdq_start_conversation"), ESearchCase::IgnoreCase)) return TEXT("上前搭话交谈");
		if (Clean.Equals(TEXT("sdq_end_conversation"), ESearchCase::IgnoreCase)) return TEXT("收尾结束对话");
		if (Clean.Equals(TEXT("sdq_inject_dialogue_options"), ESearchCase::IgnoreCase)) return TEXT("整理回应选项");
		if (Clean.Equals(TEXT("sdq_switch_dialogue_mode"), ESearchCase::IgnoreCase)) return TEXT("调整交谈专注度");
		if (Clean.Equals(TEXT("sdq_query_quests"), ESearchCase::IgnoreCase)) return TEXT("翻看公告栏与委托清单");
		if (Clean.Equals(TEXT("sdq_author_and_publish_quest"), ESearchCase::IgnoreCase)) return TEXT("拟定并张贴新委托");
		if (Clean.Equals(TEXT("sdq_accept_quest"), ESearchCase::IgnoreCase)) return TEXT("揭榜承接委托");
		if (Clean.Equals(TEXT("sdq_update_or_turnin_quest"), ESearchCase::IgnoreCase)) return TEXT("核验交付并结算委托");
		if (Clean.Equals(TEXT("sdq_cancel_or_abandon_quest"), ESearchCase::IgnoreCase)) return TEXT("撤回或放弃委托");
		if (Clean.Equals(TEXT("sdq_guard_force_interrogate"), ESearchCase::IgnoreCase)) return TEXT("依法截停并盘问嫌犯");
		if (Clean.Equals(TEXT("sdq_guard_post_bounty"), ESearchCase::IgnoreCase)) return TEXT("签发并张贴城镇通缉令");
		if (Clean.Equals(TEXT("sdq_guard_revoke_bounty"), ESearchCase::IgnoreCase)) return TEXT("撤销城镇通缉令");
		if (Clean.Equals(TEXT("manage_active_goal"), ESearchCase::IgnoreCase)) return TEXT("记录并更新待办目标");
		if (Clean.Equals(TEXT("proactively_report_to_entity"), ESearchCase::IgnoreCase)) return TEXT("主动上前汇报进展");
		if (Clean.Equals(TEXT("commit_embodied_plan"), ESearchCase::IgnoreCase)) return TEXT("规划行动路线");
		if (Clean.Equals(TEXT("ni_query_self_inventory"), ESearchCase::IgnoreCase)) return TEXT("盘点随身物品与钱袋");
		if (Clean.Equals(TEXT("ni_query_target_inventory"), ESearchCase::IgnoreCase)) return TEXT("查验对方携带物品");
		if (Clean.Equals(TEXT("ni_transfer_gold"), ESearchCase::IgnoreCase)) return TEXT("清点并交接金币");
		if (Clean.Equals(TEXT("ni_transfer_item"), ESearchCase::IgnoreCase)) return TEXT("清点并交接物品");
		if (Clean.Equals(TEXT("ni_barter_exchange"), ESearchCase::IgnoreCase)) return TEXT("核对物物交换");
		if (Clean.Equals(TEXT("commerce_query_shop_stock"), ESearchCase::IgnoreCase)) return TEXT("盘点店铺库存与价格");
		if (Clean.Equals(TEXT("contracts_query_debts"), ESearchCase::IgnoreCase)) return TEXT("核查双方欠款与委托");
		if (Clean.Equals(TEXT("combat_query_threat_and_law_status"), ESearchCase::IgnoreCase)) return TEXT("评估威胁与治安通缉");
		if (Clean.Equals(TEXT("social_query_nearby_peers"), ESearchCase::IgnoreCase)) return TEXT("环顾身旁邻里关系");
		if (Clean.Equals(TEXT("stealth_scout_target_risk"), ESearchCase::IgnoreCase)) return TEXT("侦察目标与目击风险");
		if (Clean.Equals(TEXT("env_query_time_weather_calendar"), ESearchCase::IgnoreCase)) return TEXT("查看时辰天气与节气");
		if (Clean.Equals(TEXT("ReceiveGoldPayment"), ESearchCase::IgnoreCase)) return TEXT("清点并收取金币");
		if (Clean.Equals(TEXT("AcceptBribeContract"), ESearchCase::IgnoreCase)) return TEXT("核实委托与酬金");
		if (Clean.Equals(TEXT("TransferGoldToEntity"), ESearchCase::IgnoreCase)) return TEXT("清点并交付金币");
		if (Clean.Equals(TEXT("RecordOrSettleDebt"), ESearchCase::IgnoreCase)) return TEXT("核对账目与欠款");
		if (Clean.Equals(TEXT("query_self_state"), ESearchCase::IgnoreCase)) return TEXT("核实自身状态");
		if (Clean.Equals(TEXT("query_relation"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("query_top_relations"), ESearchCase::IgnoreCase))
		{
			return TEXT("回忆双方关系");
		}
		if (Clean.Equals(TEXT("query_memories"), ESearchCase::IgnoreCase)) return TEXT("检索往事记忆");
		if (Clean.Equals(TEXT("search_world_affordances"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("locate_entity"), ESearchCase::IgnoreCase))
		{
			return TEXT("环顾四周环境");
		}
		if (Clean.Equals(TEXT("list_toolsets"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("describe_toolset"), ESearchCase::IgnoreCase))
		{
			return TEXT("思索应对方式");
		}
		if (Clean.Equals(TEXT("OpenMerchantShop"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("NegotiateShopPrice"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("RevealBackroomStock"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("AdjustShopPrice"), ESearchCase::IgnoreCase))
		{
			return TEXT("盘点货架与价格");
		}
		if (Clean.Equals(TEXT("DirectTradeOrServe"), ESearchCase::IgnoreCase)) return TEXT("准备货品与交易");
		if (Clean.Equals(TEXT("ManageCraftCommission"), ESearchCase::IgnoreCase)) return TEXT("核查锻造委托");
		if (Clean.Equals(TEXT("EnforceLawOrConfront"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("OfferSurrenderOrPayFine"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("ReportCrimeToGuard"), ESearchCase::IgnoreCase))
		{
			return TEXT("核查治安与罚金");
		}
		if (Clean.Equals(TEXT("EscalateConflict"), ESearchCase::IgnoreCase)) return TEXT("权衡局势");
		if (Clean.Equals(TEXT("SpreadRumorToNearby"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("StartPeerConversation"), ESearchCase::IgnoreCase)
			|| Clean.Equals(TEXT("ModifySocialStance"), ESearchCase::IgnoreCase))
		{
			return TEXT("思索人情往来");
		}
		if (Clean.Equals(TEXT("AttemptTakeOwnedItem"), ESearchCase::IgnoreCase)) return TEXT("观察周围动静");
		return Clean;
	}

	FString BuildDisplayedTranscriptText(const TArray<FString>& Lines, bool bIsNonBlocking)
	{
		if (Lines.IsEmpty()) return FString();
		if (!bIsNonBlocking || Lines.Num() <= MaxNonBlockingVisibleLines)
		{
			return FString::Join(Lines, TEXT("\n"));
		}

		TArray<FString> RecentSlice;
		RecentSlice.Reserve(MaxNonBlockingVisibleLines);
		const int32 StartIdx = FMath::Max(0, Lines.Num() - MaxNonBlockingVisibleLines);
		for (int32 Idx = StartIdx; Idx < Lines.Num(); ++Idx)
		{
			RecentSlice.Add(Lines[Idx]);
		}
		return FString::Join(RecentSlice, TEXT("\n"));
	}

	FString EscalationLevelToTelemetryString(EEGA_CombatEscalationLevel Level)
	{
		switch (Level)
		{
		case EEGA_CombatEscalationLevel::L1_VerbalWarning: return TEXT("L1_VerbalWarning");
		case EEGA_CombatEscalationLevel::L2_UnarmedBrawl: return TEXT("L2_UnarmedBrawl");
		case EEGA_CombatEscalationLevel::L3_LethalArmed: return TEXT("L3_LethalArmed");
		case EEGA_CombatEscalationLevel::L4_PostCombatSettlement: return TEXT("L4_PostCombatSettlement");
		default: return TEXT("Peaceful");
		}
	}

	FName ResolveTargetNPCIdForTelemetry(const AActor* TargetNPC)
	{
		if (!IsValid(TargetNPC)) return NAME_None;
		if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(TargetNPC))
		{
			if (!TownNPC->NPCId.IsNone()) return TownNPC->NPCId;
		}
		if (const UEGA_AgentComponent* AgentComp = TargetNPC->FindComponentByClass<UEGA_AgentComponent>())
		{
			const FName ResolvedId = AgentComp->ResolveEffectiveNPCId();
			if (!ResolvedId.IsNone()) return ResolvedId;
		}
		return TargetNPC->GetFName();
	}

	float ResolveActorDistanceCm(const AActor* ActorA, const AActor* ActorB)
	{
		if (!IsValid(ActorA) || !IsValid(ActorB)) return 0.0f;
		return FVector::Dist(ActorA->GetActorLocation(), ActorB->GetActorLocation());
	}

	bool IsActiveConflictEscalationLevel(EEGA_CombatEscalationLevel Level)
	{
		return Level == EEGA_CombatEscalationLevel::L1_VerbalWarning
			|| Level == EEGA_CombatEscalationLevel::L2_UnarmedBrawl
			|| Level == EEGA_CombatEscalationLevel::L3_LethalArmed;
	}

	FString EscapeRichTextContent(const FString& InText)
	{
		FString Out = InText;
		Out.ReplaceInline(TEXT("&"), TEXT("&amp;"));
		Out.ReplaceInline(TEXT("<"), TEXT("&lt;"));
		Out.ReplaceInline(TEXT(">"), TEXT("&gt;"));
		return Out;
	}

	FText FormatEmotionLabel(EEGA_FaceEmotion Emotion)
	{
		switch (Emotion)
		{
		case EEGA_FaceEmotion::Joy: return NSLOCTEXT("OakhavenTown", "Emotion_Joy", "愉悦");
		case EEGA_FaceEmotion::Anger: return NSLOCTEXT("OakhavenTown", "Emotion_Anger", "愤怒");
		case EEGA_FaceEmotion::Sadness: return NSLOCTEXT("OakhavenTown", "Emotion_Sadness", "忧伤");
		case EEGA_FaceEmotion::Fear: return NSLOCTEXT("OakhavenTown", "Emotion_Fear", "恐惧");
		case EEGA_FaceEmotion::Disgust: return NSLOCTEXT("OakhavenTown", "Emotion_Disgust", "厌恶");
		case EEGA_FaceEmotion::Surprise: return NSLOCTEXT("OakhavenTown", "Emotion_Surprise", "惊讶");
		case EEGA_FaceEmotion::Contempt: return NSLOCTEXT("OakhavenTown", "Emotion_Contempt", "轻蔑");
		case EEGA_FaceEmotion::Suspicion: return NSLOCTEXT("OakhavenTown", "Emotion_Suspicion", "怀疑");
		case EEGA_FaceEmotion::Guilt: return NSLOCTEXT("OakhavenTown", "Emotion_Guilt", "内疚");
		case EEGA_FaceEmotion::Respect: return NSLOCTEXT("OakhavenTown", "Emotion_Respect", "敬重");
		case EEGA_FaceEmotion::Amusement: return NSLOCTEXT("OakhavenTown", "Emotion_Amusement", "风趣");
		default: return NSLOCTEXT("OakhavenTown", "Emotion_Neutral", "平静");
		}
	}

	FLinearColor ResolveEmotionColor(EEGA_FaceEmotion Emotion)
	{
		switch (Emotion)
		{
		case EEGA_FaceEmotion::Joy:
		case EEGA_FaceEmotion::Amusement:
		case EEGA_FaceEmotion::Respect:
			return FLinearColor(0.32f, 0.85f, 0.55f, 1.0f);
		case EEGA_FaceEmotion::Anger:
		case EEGA_FaceEmotion::Disgust:
		case EEGA_FaceEmotion::Contempt:
			return FLinearColor(0.92f, 0.34f, 0.30f, 1.0f);
		case EEGA_FaceEmotion::Fear:
		case EEGA_FaceEmotion::Surprise:
			return FLinearColor(0.95f, 0.72f, 0.24f, 1.0f);
		case EEGA_FaceEmotion::Suspicion:
		case EEGA_FaceEmotion::Guilt:
			return FLinearColor(0.75f, 0.52f, 0.96f, 1.0f);
		default:
			return FLinearColor(0.76f, 0.78f, 0.84f, 1.0f);
		}
	}

	FText FormatCognitiveLODLabel(EEGA_CognitiveLOD LOD)
	{
		switch (LOD)
		{
		case EEGA_CognitiveLOD::LOD0_HeroFocus: return NSLOCTEXT("OakhavenTown", "LOD_HeroFocus", "LOD0 焦点对话");
		case EEGA_CognitiveLOD::LOD1_DirectorBystander: return NSLOCTEXT("OakhavenTown", "LOD_DirectorBystander", "LOD1 群体旁观");
		case EEGA_CognitiveLOD::LOD2_SymbolicBackground: return NSLOCTEXT("OakhavenTown", "LOD_SymbolicBackground", "LOD2 符号后台");
		case EEGA_CognitiveLOD::LOD3_MassCrowd: return NSLOCTEXT("OakhavenTown", "LOD_MassCrowd", "LOD3 远景人群");
		default: return NSLOCTEXT("OakhavenTown", "LOD_SleepQueue", "睡眠反刍队列");
		}
	}

	void ResolveNPCPresentationMeta(
		const AActor* TargetNPC,
		FText& OutName,
		FText& OutRole,
		FLinearColor& OutAccentColor)
	{
		OutName = NSLOCTEXT("OakhavenTown", "DefaultNPCName", "城镇居民");
		OutRole = NSLOCTEXT("OakhavenTown", "DefaultNPCRole", "橡木镇 · EGA 自主生态");
		OutAccentColor = FLinearColor(0.94f, 0.80f, 0.46f, 1.0f);

		if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(TargetNPC))
		{
			OutName = TownNPC->GetEffectiveDisplayTitle();
			if (!TownNPC->GetEffectiveRoleSubtitle().IsEmpty()) OutRole = TownNPC->GetEffectiveRoleSubtitle();
			OutAccentColor = TownNPC->GetAccentColor();
		}
	}
}

UCB_EGAPlayerSessionComponent::UCB_EGAPlayerSessionComponent()
{
	SetIsReplicatedByDefault(true);
	DialogueWidgetClass = FSoftClassPath(TEXT("/SimpleDialogue_Quest/UI/Dialogue/WBP_DialogueWidget.WBP_DialogueWidget_C"));
	NonBlockingDialogueWidgetClass = FSoftClassPath(TEXT("/SimpleDialogue_Quest/UI/Dialogue/WBP_NonBlockingDialogueWidget.WBP_NonBlockingDialogueWidget_C"));
}

void UCB_EGAPlayerSessionComponent::BeginPlay()
{
	Super::BeginPlay();

	if (HasDialogueAuthority())
	{
		if (UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(GetWorld()))
		{
			if (!HarnessSub->GetDialoguePresentationPort().GetInterface())
			{
				TScriptInterface<IEGA_DialoguePresentationPort> PortRef;
				PortRef.SetObject(this);
				PortRef.SetInterface(static_cast<IEGA_DialoguePresentationPort*>(this));
				HarnessSub->SetDialoguePresentationPort(PortRef);
			}
		}
	}

	EnsureHarnessAndDomainDelegatesBound();
}

void UCB_EGAPlayerSessionComponent::EnsureHarnessAndDomainDelegatesBound()
{
	if (!ItemExchangeDelegateHandlesBySession.Contains(this))
	{
		const FDelegateHandle ExchangeHandle = UCB_EGADomainToolsets::OnItemExchangeCompletedNative.AddWeakLambda(
			this,
			[this](FName CallerNPCId, AActor* PlayerActor, const FString& SummaryText, int32 GoldDeltaForPlayer)
			{
				if (!DoesActorMatchSessionPlayer(this, PlayerActor)) return;
				const FString SystemText = FormatItemExchangeSystemText(this, SummaryText, GoldDeltaForPlayer);
				if (SystemText.IsEmpty()) return;

				if (bDialogueUIOpen && CurrentDialogueNPC.IsValid())
				{
					if (!CallerNPCId.IsNone() && ResolveTargetNPCIdForTelemetry(CurrentDialogueNPC.Get()) != CallerNPCId) return;
					if (GoldDeltaForPlayer != 0)
					{
						SnapshotObservedPlayerGoldBaseline(this, /*bOnlyIfMissingOrIncreased=*/false);
					}
					AppendTranscriptRichLine(FString::Printf(TEXT("<Info>%s</>"), *EscapeRichTextContent(SystemText)));
					if (IsValid(ActiveDialogueWidget) && !HasPendingShopOpen())
					{
						ActiveDialogueWidget->SetExternalFooterFeedback(
							FText::FromString(SystemText),
							FLinearColor(0.56f, 0.90f, 0.72f, 0.96f));
					}
					return;
				}

				if (HasDialogueAuthority() && ServerActiveDialogueNPC.IsValid())
				{
					if (!CallerNPCId.IsNone() && ResolveTargetNPCIdForTelemetry(ServerActiveDialogueNPC.Get()) != CallerNPCId) return;
					Client_ShowNonBlockingFeedbackLine(ServerActiveDialogueNPC.Get(), SystemText);
					return;
				}

				// Errand NPC delivered item while dialogue box was closed: cache briefly so proactive report-back shows it cleanly.
				FPendingProactiveItemDeliveryNote PendingNote;
				PendingNote.NPCId = CallerNPCId;
				PendingNote.SystemText = SystemText;
				PendingNote.WorldSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
				PendingProactiveDeliveryNotesBySession.Add(this, MoveTemp(PendingNote));
			});
		ItemExchangeDelegateHandlesBySession.Add(this, ExchangeHandle);
	}

	if (HasDialogueAuthority() && !ProactiveReportHandlesBySession.Contains(this))
	{
		if (UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(GetWorld()); IsValid(HarnessSub))
		{
			const FDelegateHandle ReportHandle = HarnessSub->OnNPCProactiveReportToPlayerNative.AddWeakLambda(
				this,
				[this](AActor* SpeakerActor, AActor* PlayerActor, const FString& SpeechText)
				{
					if (!IsValid(SpeakerActor)) return;
					const FString CleanReport = SpeechText.TrimStartAndEnd();
					if (CleanReport.IsEmpty()) return;
					if (IsValid(PlayerActor) && !DoesActorMatchSessionPlayer(this, PlayerActor)) return;

					const FName SpeakerId = ResolveTargetNPCIdForTelemetry(SpeakerActor);
					FString PendingDeliveryLine;
					if (const FPendingProactiveItemDeliveryNote* Pending = PendingProactiveDeliveryNotesBySession.Find(this))
					{
						const double NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
						const bool bSameNPC = Pending->NPCId.IsNone() || SpeakerId.IsNone() || Pending->NPCId == SpeakerId;
						if (bSameNPC && (NowSec - Pending->WorldSeconds) <= 15.0)
						{
							PendingDeliveryLine = Pending->SystemText;
						}
						PendingProactiveDeliveryNotesBySession.Remove(this);
					}

					const bool bAlreadyTalkingToSpeaker = (bDialogueUIOpen && CurrentDialogueNPC.Get() == SpeakerActor)
						|| (ServerActiveDialogueNPC.Get() == SpeakerActor);
					if (bAlreadyTalkingToSpeaker)
					{
						if (!PendingDeliveryLine.IsEmpty()) Client_ShowNonBlockingFeedbackLine(SpeakerActor, PendingDeliveryLine);
						Client_ShowNonBlockingFeedbackLine(SpeakerActor, CleanReport);
						return;
					}

					NotifyServerDialogueSessionStarted(SpeakerActor);
					if (!PendingDeliveryLine.IsEmpty())
					{
						Client_OpenNonBlockingDialogueWithNPC(SpeakerActor, CleanReport, /*bIsSeriousWarningOrDebt=*/false);
						Client_ShowNonBlockingFeedbackLine(SpeakerActor, PendingDeliveryLine);
					}
					else
					{
						Client_OpenNonBlockingDialogueWithNPC(SpeakerActor, CleanReport, /*bIsSeriousWarningOrDebt=*/false);
					}
				});
			ProactiveReportHandlesBySession.Add(this, TPair<TWeakObjectPtr<UEGA_HarnessWorldSubsystem>, FDelegateHandle>(HarnessSub, ReportHandle));
		}
	}

	if (HasDialogueAuthority() && !ConversationReleaseHarnessHandlesBySession.Contains(this))
	{
		if (UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(GetWorld()); IsValid(HarnessSub))
		{
			const FDelegateHandle RelHandle = HarnessSub->OnConversationReleaseRequestedNative.AddWeakLambda(
				this,
				[this](AActor* SpeakerActor, AActor* InterlocutorActor, const FString& FinalSpeechText, float BubbleHoldSeconds)
				{
					if (!IsValid(SpeakerActor)) return;
					if (IsValid(InterlocutorActor) && !DoesActorMatchSessionPlayer(this, InterlocutorActor)) return;
					ReleaseConversationLockKeepBubble(SpeakerActor, InterlocutorActor, FinalSpeechText, BubbleHoldSeconds);
				});
			ConversationReleaseHarnessHandlesBySession.Add(this, TPair<TWeakObjectPtr<UEGA_HarnessWorldSubsystem>, FDelegateHandle>(HarnessSub, RelHandle));
		}
	}
}

void UCB_EGAPlayerSessionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HasDialogueAuthority())
	{
		if (UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(GetWorld()))
		{
			if (HarnessSub->GetDialoguePresentationPort().GetObject() == this)
			{
				TScriptInterface<IEGA_DialoguePresentationPort> ReplacementPort;
				if (UWorld* World = GetWorld())
				{
					for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
					{
						APlayerController* OtherPC = It->Get();
						if (!IsValid(OtherPC) || OtherPC == GetOwner()) continue;
						if (UCB_EGAPlayerSessionComponent* OtherSession = OtherPC->FindComponentByClass<UCB_EGAPlayerSessionComponent>())
						{
							if (IsValid(OtherSession) && OtherSession != this && !OtherSession->IsBeingDestroyed())
							{
								ReplacementPort.SetObject(OtherSession);
								ReplacementPort.SetInterface(static_cast<IEGA_DialoguePresentationPort*>(OtherSession));
								break;
							}
						}
					}
				}
				HarnessSub->SetDialoguePresentationPort(ReplacementPort);
			}
		}
		ReleaseServerActiveDialogueSession();
	}

	CancelPendingShopOpen();
	StopBreakDistanceCheckTimer();
	CloseInlineFreeTextBar(false);
	CloseDialogueUI(false);
	UnbindProactiveReportDelegate(this);
	UnbindDomainItemExchangeDelegate(this);
	ClearObservedPlayerGoldBaseline(this);
	Super::EndPlay(EndPlayReason);
}

bool UCB_EGAPlayerSessionComponent::ShowNonBlockingUtterance(
	AActor* SpeakerActor,
	AActor* TargetPlayer,
	const FString& LineText,
	const TArray<FEGA_QuickReplyOption>& QuickOptions,
	float BreakDistanceCm)
{
	if (!IsValid(SpeakerActor)) return false;

	UCB_EGAPlayerSessionComponent* TargetSession = ResolveTargetPlayerSessionComponent(TargetPlayer);
	if (!IsValid(TargetSession)) return false;

	bool bIsSeriousWarning = false;
	if (const UCB_EGACombatEscalationComponent* CombatEscalationComp =
		SpeakerActor->FindComponentByClass<UCB_EGACombatEscalationComponent>())
	{
		bIsSeriousWarning = IsActiveConflictEscalationLevel(CombatEscalationComp->GetCombatEscalationLevel(SpeakerActor));
	}
	if (!bIsSeriousWarning)
	{
		for (const FEGA_QuickReplyOption& Opt : QuickOptions)
		{
			if (Opt.bIsEmergencyOption)
			{
				bIsSeriousWarning = true;
				break;
			}
		}
	}

	if (TargetSession->HasDialogueAuthority())
	{
		TargetSession->NotifyServerDialogueSessionStarted(SpeakerActor);
	}

	TargetSession->Client_OpenNonBlockingDialogueWithNPC(SpeakerActor, LineText, bIsSeriousWarning);

	if (BreakDistanceCm >= 150.0f)
	{
		TargetSession->ActiveSessionBreakDistanceOverrideCm = BreakDistanceCm;
	}

	if (QuickOptions.Num() > 0
		&& TargetSession->IsNonBlockingDialogueOpen()
		&& TargetSession->CurrentDialogueNPC.Get() == SpeakerActor)
	{
		TargetSession->RebuildDynamicQuickReplyOptions(SpeakerActor, &QuickOptions);
		TargetSession->RenderActiveQuickReplyOptions();
	}

	return true;
}

bool UCB_EGAPlayerSessionComponent::UpgradeToBlockingModal(
	AActor* SpeakerActor,
	AActor* TargetPlayer,
	FName UpgradeReasonTag)
{
	UCB_EGAPlayerSessionComponent* TargetSession = ResolveTargetPlayerSessionComponent(TargetPlayer);
	if (!IsValid(TargetSession)) return false;

	TargetSession->Client_UpgradeDialogueToBlockingModal(SpeakerActor, UpgradeReasonTag);
	return true;
}

void UCB_EGAPlayerSessionComponent::DismissDialoguePresentation(AActor* SpeakerActor, AActor* TargetPlayer)
{
	UCB_EGAPlayerSessionComponent* TargetSession = ResolveTargetPlayerSessionComponent(TargetPlayer);
	if (!IsValid(TargetSession)) return;

	if (IsValid(SpeakerActor))
	{
		const bool bMatchesServer = TargetSession->ServerActiveDialogueNPC.Get() == SpeakerActor;
		const bool bMatchesClient = TargetSession->CurrentDialogueNPC.Get() == SpeakerActor;
		if (!bMatchesServer && !bMatchesClient) return;
	}

	if (TargetSession->HasDialogueAuthority()
		&& (!IsValid(SpeakerActor) || TargetSession->ServerActiveDialogueNPC.Get() == SpeakerActor))
	{
		TargetSession->ServerActiveDialogueNPC.Reset();
	}

	TargetSession->Client_CloseDialogue();
}

void UCB_EGAPlayerSessionComponent::ReleaseConversationLockKeepBubble(
	AActor* SpeakerActor,
	AActor* TargetPlayer,
	const FString& FinalSpeechText,
	float BubbleHoldSeconds)
{
	UCB_EGAPlayerSessionComponent* TargetSession = IsValid(TargetPlayer)
		? ResolveTargetPlayerSessionComponent(TargetPlayer)
		: this;
	if (!IsValid(TargetSession)) return;

	// Immediately release server-side dialogue lock so the NPC can depart right away on its outbound Task (EGA v4 RC-1)!
	if (TargetSession->HasDialogueAuthority() && IsValid(SpeakerActor))
	{
		if (TargetSession->ServerActiveDialogueNPC.Get() == SpeakerActor)
		{
			TargetSession->ServerActiveDialogueNPC.Reset();
		}
		AActor* InitiatorActor = TargetSession->ResolveInitiatorPawnOrActor();
		if (UEGA_AgentComponent* AgentComp = SpeakerActor->FindComponentByClass<UEGA_AgentComponent>())
		{
			if (AgentComp->IsInActiveDialogue())
			{
				AgentComp->ClearActiveDialogueSession(nullptr);
			}
		}
		TargetSession->ClearDialogueOccupancyOnNPC(SpeakerActor, InitiatorActor);
	}

	TargetSession->Client_ReleaseDialogueKeepBubble(SpeakerActor, FinalSpeechText, FMath::Clamp(BubbleHoldSeconds, 0.5f, 8.0f));
}

bool UCB_EGAPlayerSessionComponent::InjectRuntimeDialogueOptions(
	AActor* SpeakerActor,
	AActor* TargetPlayer,
	const TArray<FString>& Options,
	const FString& PromptHint)
{
	UCB_EGAPlayerSessionComponent* TargetSession = IsValid(TargetPlayer)
		? ResolveTargetPlayerSessionComponent(TargetPlayer)
		: this;
	if (!IsValid(TargetSession)) return false;

	TArray<FString> CleanOptions;
	CleanOptions.Reserve(3);
	for (const FString& RawOpt : Options)
	{
		const FString Trimmed = RawOpt.TrimStartAndEnd().Left(32);
		if (Trimmed.IsEmpty()) continue;
		CleanOptions.Add(Trimmed);
		if (CleanOptions.Num() >= 3) break;
	}
	if (CleanOptions.IsEmpty()) return false;

	TargetSession->Client_InjectRuntimeDialogueOptions(
		SpeakerActor,
		CleanOptions,
		PromptHint.TrimStartAndEnd().Left(96));
	return true;
}

bool UCB_EGAPlayerSessionComponent::InjectStructuredDialogueOptions(
	AActor* SpeakerActor,
	AActor* TargetPlayer,
	const TArray<FEGA_QuickReplyOption>& StructuredOptions,
	const FString& PromptHint)
{
	UCB_EGAPlayerSessionComponent* TargetSession = IsValid(TargetPlayer)
		? ResolveTargetPlayerSessionComponent(TargetPlayer)
		: this;
	if (!IsValid(TargetSession)) return false;

	TArray<FEGA_QuickReplyOption> CleanOptions;
	CleanOptions.Reserve(3);
	for (const FEGA_QuickReplyOption& RawOpt : StructuredOptions)
	{
		const FString CleanLabel = RawOpt.Label.ToString().TrimStartAndEnd().Left(32);
		const FString CleanSpoken = RawOpt.SpokenText.TrimStartAndEnd().Left(120);
		if (CleanLabel.IsEmpty() && CleanSpoken.IsEmpty()) continue;

		FEGA_QuickReplyOption Sanitized = RawOpt;
		Sanitized.Label = FText::FromString(CleanLabel.IsEmpty() ? CleanSpoken.Left(32) : CleanLabel);
		Sanitized.SpokenText = CleanSpoken.IsEmpty() ? CleanLabel : CleanSpoken;
		CleanOptions.Add(MoveTemp(Sanitized));
		if (CleanOptions.Num() >= 3) break;
	}
	if (CleanOptions.IsEmpty()) return false;

	TargetSession->Client_InjectStructuredDialogueOptions(
		SpeakerActor,
		CleanOptions,
		PromptHint.TrimStartAndEnd().Left(96));
	return true;
}

bool UCB_EGAPlayerSessionComponent::SetActiveDialogueMode(
	AActor* SpeakerActor,
	AActor* TargetPlayer,
	bool bBlockingMode,
	bool bPaused)
{
	UCB_EGAPlayerSessionComponent* TargetSession = IsValid(TargetPlayer)
		? ResolveTargetPlayerSessionComponent(TargetPlayer)
		: this;
	if (!IsValid(TargetSession)) return false;

	if (TargetSession->HasDialogueAuthority() && IsValid(SpeakerActor))
	{
		if (UEGA_AgentComponent* AgentComp = SpeakerActor->FindComponentByClass<UEGA_AgentComponent>())
		{
			AgentComp->SetActiveDialogueModeFlagsAuthoritative(bBlockingMode, bPaused);
		}
	}

	TargetSession->Client_SetActiveDialogueMode(SpeakerActor, bBlockingMode, bPaused);
	return true;
}

bool UCB_EGAPlayerSessionComponent::ForceStartInterrogationSession(
	AActor* GuardActor,
	AActor* TargetActor,
	const FString& OpeningLine,
	const TArray<FString>& Options,
	bool bBlockingMode)
{
	if (!IsValid(GuardActor)) return false;

	UCB_EGAPlayerSessionComponent* TargetSession = IsValid(TargetActor)
		? ResolveTargetPlayerSessionComponent(TargetActor)
		: this;
	if (!IsValid(TargetSession)) return false;

	if (TargetSession->HasDialogueAuthority())
	{
		// Preempt any unrelated active dialogue so Guard interrogation takes unobstructed priority.
		if (TargetSession->ServerActiveDialogueNPC.IsValid() && TargetSession->ServerActiveDialogueNPC.Get() != GuardActor)
		{
			TargetSession->ReleaseServerActiveDialogueSession();
		}
		TargetSession->NotifyServerDialogueSessionStarted(GuardActor);
		if (UEGA_AgentComponent* GuardAgent = GuardActor->FindComponentByClass<UEGA_AgentComponent>())
		{
			GuardAgent->SetActiveDialogueModeFlagsAuthoritative(bBlockingMode, /*bNewPaused=*/false);
		}
	}

	TargetSession->Client_ForceStartInterrogationSession(
		GuardActor,
		OpeningLine.TrimStartAndEnd().Left(240),
		Options,
		bBlockingMode);
	return true;
}

void UCB_EGAPlayerSessionComponent::Client_InjectRuntimeDialogueOptions_Implementation(
	AActor* TargetNPC,
	const TArray<FString>& Options,
	const FString& PromptHint)
{
	if (IsValid(TargetNPC) && CurrentDialogueNPC.IsValid() && CurrentDialogueNPC.Get() != TargetNPC) return;

	PinnedStructuredQuickOptions.Reset();
	PinnedStructuredOptionsNPC.Reset();
	LastInjectedRuntimeOptions.Reset();
	ActiveDialogueOptionPromptHint = PromptHint.TrimStartAndEnd().Left(96);

	TArray<FEGA_QuickReplyOption> BuiltOptions;
	BuiltOptions.Reserve(3);
	for (int32 Index = 0; Index < Options.Num() && BuiltOptions.Num() < 3; ++Index)
	{
		const FString Clean = Options[Index].TrimStartAndEnd().Left(32);
		if (Clean.IsEmpty()) continue;

		LastInjectedRuntimeOptions.Add(Clean);

		FEGA_QuickReplyOption Opt;
		Opt.Label = FText::FromString(Clean);
		Opt.SpokenText = Clean;
		Opt.bUpgradesToModal = false;

		if (Clean.Contains(TEXT("缴纳罚款")) || Clean.Contains(TEXT("认罚")) || Clean.Contains(TEXT("投降")))
		{
			Opt.OptionId = FName(TEXT("EmergencySurrender"));
			Opt.bIsEmergencyOption = true;
		}
		else if (Clean.Contains(TEXT("拒绝配合")) || Clean.Contains(TEXT("挑衅")))
		{
			Opt.OptionId = FName(TEXT("Provoke"));
			Opt.bIsEmergencyOption = false;
		}
		else
		{
			Opt.OptionId = FName(*FString::Printf(TEXT("InjectedOpt_%d"), Index + 1));
			Opt.bIsEmergencyOption = false;
		}
		BuiltOptions.Add(MoveTemp(Opt));
	}

	if (BuiltOptions.IsEmpty()) return;

	ActiveQuickReplyOptions = MoveTemp(BuiltOptions);
	CachedQuickPrompts = LastInjectedRuntimeOptions;

	if (IsNonBlockingDialogueOpen())
	{
		RenderActiveQuickReplyOptions();
		return;
	}

	if (IsBlockingModalDialogueOpen() && IsValid(ActiveDialogueWidget))
	{
		TArray<FText> OptionLabels;
		OptionLabels.Reserve(ActiveQuickReplyOptions.Num());
		for (int32 Index = 0; Index < ActiveQuickReplyOptions.Num(); ++Index)
		{
			OptionLabels.Add(FText::FromString(FString::Printf(
				TEXT("[Shift+%d] %s"),
				Index + 1,
				*ActiveQuickReplyOptions[Index].Label.ToString())));
		}
		ActiveDialogueWidget->SetExternalOptions(OptionLabels);

		if (!ActiveDialogueOptionPromptHint.IsEmpty())
		{
			ActiveDialogueWidget->SetExternalFooterFeedback(
				FText::FromString(ActiveDialogueOptionPromptHint),
				bForcedInterrogationActive
					? FLinearColor(0.98f, 0.56f, 0.30f, 0.98f)
					: FLinearColor(0.76f, 0.86f, 0.96f, 0.96f));
		}
	}
}

void UCB_EGAPlayerSessionComponent::Client_InjectStructuredDialogueOptions_Implementation(
	AActor* TargetNPC,
	const TArray<FEGA_QuickReplyOption>& StructuredOptions,
	const FString& PromptHint)
{
	if (IsValid(TargetNPC) && CurrentDialogueNPC.IsValid() && CurrentDialogueNPC.Get() != TargetNPC) return;

	PinnedStructuredQuickOptions.Reset();
	PinnedStructuredOptionsNPC.Reset();
	LastInjectedRuntimeOptions.Reset();
	ActiveDialogueOptionPromptHint = PromptHint.TrimStartAndEnd().Left(96);

	TArray<FEGA_QuickReplyOption> BuiltOptions;
	BuiltOptions.Reserve(3);
	for (int32 Index = 0; Index < StructuredOptions.Num() && BuiltOptions.Num() < 3; ++Index)
	{
		FEGA_QuickReplyOption Opt = StructuredOptions[Index];
		const FString CleanLabel = Opt.Label.ToString().TrimStartAndEnd().Left(32);
		const FString CleanSpoken = Opt.SpokenText.TrimStartAndEnd().Left(120);
		if (CleanLabel.IsEmpty() && CleanSpoken.IsEmpty()) continue;

		Opt.Label = FText::FromString(CleanLabel.IsEmpty() ? CleanSpoken.Left(32) : CleanLabel);
		Opt.SpokenText = CleanSpoken.IsEmpty() ? CleanLabel : CleanSpoken;
		if (Opt.OptionId.IsNone())
		{
			Opt.OptionId = FName(*FString::Printf(TEXT("InjectedOpt_%d"), Index + 1));
		}
		LastInjectedRuntimeOptions.Add(Opt.Label.ToString());
		BuiltOptions.Add(MoveTemp(Opt));
	}
	if (BuiltOptions.IsEmpty()) return;

	PinnedStructuredQuickOptions = BuiltOptions;
	PinnedStructuredOptionsNPC = IsValid(TargetNPC) ? TargetNPC : CurrentDialogueNPC.Get();
	ActiveQuickReplyOptions = MoveTemp(BuiltOptions);
	CachedQuickPrompts = LastInjectedRuntimeOptions;

	if (IsNonBlockingDialogueOpen())
	{
		RenderActiveQuickReplyOptions();
		return;
	}

	if (IsBlockingModalDialogueOpen() && IsValid(ActiveDialogueWidget))
	{
		TArray<FText> OptionLabels;
		OptionLabels.Reserve(ActiveQuickReplyOptions.Num());
		for (int32 Index = 0; Index < ActiveQuickReplyOptions.Num(); ++Index)
		{
			OptionLabels.Add(FText::FromString(FString::Printf(
				TEXT("[Shift+%d] %s"),
				Index + 1,
				*ActiveQuickReplyOptions[Index].Label.ToString())));
		}
		ActiveDialogueWidget->SetExternalOptions(OptionLabels);

		if (!ActiveDialogueOptionPromptHint.IsEmpty())
		{
			ActiveDialogueWidget->SetExternalFooterFeedback(
				FText::FromString(ActiveDialogueOptionPromptHint),
				bForcedInterrogationActive
					? FLinearColor(0.98f, 0.56f, 0.30f, 0.98f)
					: FLinearColor(0.76f, 0.86f, 0.96f, 0.96f));
		}
	}
}

void UCB_EGAPlayerSessionComponent::Client_SetActiveDialogueMode_Implementation(
	AActor* TargetNPC,
	bool bBlockingMode,
	bool bPaused)
{
	if (IsValid(TargetNPC) && CurrentDialogueNPC.IsValid() && CurrentDialogueNPC.Get() != TargetNPC) return;

	bDialogueSessionPaused = bPaused;
	if (bPaused)
	{
		StopBreakDistanceCheckTimer();
		if (IsValid(ActiveDialogueWidget))
		{
			ActiveDialogueWidget->SetExternalFooterFeedback(
				NSLOCTEXT("OakhavenTown", "DialoguePausedFooter", "对话已暂时挂起，稍后可继续交谈。"),
				FLinearColor(0.78f, 0.78f, 0.84f, 0.95f));
		}
		return;
	}

	AActor* EffectiveNPC = IsValid(TargetNPC) ? TargetNPC : CurrentDialogueNPC.Get();
	if (!bDialogueUIOpen)
	{
		if (!IsValid(EffectiveNPC)) return;
		if (bBlockingMode)
		{
			OpenDialogueUI(EffectiveNPC);
			if (!bDialogueUIOpen && GIsAutomationTesting)
			{
				CurrentDialogueNPC = EffectiveNPC;
				ActivePresentationMode = EEGA_DialoguePresentationMode::BlockingModal;
				bDialogueUIOpen = true;
				BindTargetNPCDelegates(EffectiveNPC);
			}
		}
		else
		{
			OpenNonBlockingDialogueUI(EffectiveNPC, TEXT(""), false);
		}
		return;
	}

	if (bBlockingMode && ActivePresentationMode != EEGA_DialoguePresentationMode::BlockingModal)
	{
		UpgradeDialogueToBlockingModal(FName(TEXT("SDQ_SetBlocking")));
		if (ActivePresentationMode != EEGA_DialoguePresentationMode::BlockingModal && GIsAutomationTesting)
		{
			ActivePresentationMode = EEGA_DialoguePresentationMode::BlockingModal;
		}
	}
	else if (!bBlockingMode && ActivePresentationMode == EEGA_DialoguePresentationMode::BlockingModal)
	{
		bForcedInterrogationActive = false;
		TArray<FString> PreservedTranscript = TranscriptRichLines;
		CloseDialogueUIInternal(/*bNotifyServerConsolidate=*/false, /*bRestoreGameInputMode=*/true);
		if (IsValid(EffectiveNPC))
		{
			OpenNonBlockingDialogueUI(EffectiveNPC, TEXT(""), bCurrentSessionIsSeriousWarning);
			if (!PreservedTranscript.IsEmpty())
			{
				TranscriptRichLines = MoveTemp(PreservedTranscript);
				if (IsValid(ActiveDialogueWidget))
				{
					const FString Combined = BuildDisplayedTranscriptText(TranscriptRichLines, /*bIsNonBlocking=*/true);
					ActiveDialogueWidget->PresentExternalDialogueText(FText::FromString(Combined), false);
				}
			}
		}
	}
	else if (!bBlockingMode && IsNonBlockingDialogueOpen())
	{
		StartBreakDistanceCheckTimer();
		RenderActiveQuickReplyOptions();
	}
}

void UCB_EGAPlayerSessionComponent::Client_ForceStartInterrogationSession_Implementation(
	AActor* GuardActor,
	const FString& OpeningLine,
	const TArray<FString>& Options,
	bool bBlockingMode)
{
	if (!IsValid(GuardActor)) return;

	if (AC_TownShowcasePlayerController* ShowcasePC = Cast<AC_TownShowcasePlayerController>(GetOwner()))
	{
		if (ShowcasePC->IsNoticeBoardOverlayOpen()) ShowcasePC->CloseNoticeBoardOverlay();
	}

	if (bDialogueUIOpen && CurrentDialogueNPC.IsValid() && CurrentDialogueNPC.Get() != GuardActor)
	{
		CloseDialogueUIInternal(/*bNotifyServerConsolidate=*/false, /*bRestoreGameInputMode=*/false);
	}

	CancelPendingSelfEndDismiss();
	bForcedInterrogationActive = true;
	bCurrentSessionIsSeriousWarning = true;
	bDialogueSessionPaused = false;

	const FString CleanOpening = OpeningLine.TrimStartAndEnd();
	if (bBlockingMode)
	{
		if (!bDialogueUIOpen)
		{
			OpenDialogueUI(GuardActor);
		}
		else if (ActivePresentationMode != EEGA_DialoguePresentationMode::BlockingModal)
		{
			UpgradeDialogueToBlockingModal(FName(TEXT("GuardForceInterrogate")));
		}

		// Headless automation fallback when no local viewport exists to spawn UUserWidget.
		if (!bDialogueUIOpen && GIsAutomationTesting)
		{
			CurrentDialogueNPC = GuardActor;
			ActivePresentationMode = EEGA_DialoguePresentationMode::BlockingModal;
			bDialogueUIOpen = true;
			BindTargetNPCDelegates(GuardActor);
		}
		else if (GIsAutomationTesting && ActivePresentationMode != EEGA_DialoguePresentationMode::BlockingModal)
		{
			ActivePresentationMode = EEGA_DialoguePresentationMode::BlockingModal;
		}

		if (!CleanOpening.IsEmpty())
		{
			FText GuardName;
			FText GuardRole;
			FLinearColor AccentColor;
			ResolveNPCPresentationMeta(GuardActor, GuardName, GuardRole, AccentColor);
			const FString RichLine = FString::Printf(
				TEXT("<Speaker>%s：</> %s"),
				*EscapeRichTextContent(GuardName.ToString()),
				*EscapeRichTextContent(CleanOpening));
			if (TranscriptRichLines.IsEmpty() || TranscriptRichLines.Last() != RichLine)
			{
				AppendTranscriptRichLine(RichLine);
			}
		}
	}
	else
	{
		OpenNonBlockingDialogueUI(GuardActor, CleanOpening, /*bIsSeriousWarningOrDebt=*/true);
	}

	TArray<FString> EffectiveOptions = Options;
	if (EffectiveOptions.IsEmpty())
	{
		EffectiveOptions = { TEXT("配合搜身"), TEXT("缴纳罚款"), TEXT("申辩") };
	}

	Client_InjectRuntimeDialogueOptions_Implementation(
		GuardActor,
		EffectiveOptions,
		TEXT("镇卫依法盘问中 — 请按 Shift+1~3 选择回应或自由申辩"));
}

void UCB_EGAPlayerSessionComponent::Client_ReleaseDialogueKeepBubble_Implementation(
	AActor* TargetNPC,
	const FString& FinalSpeechText,
	float BubbleHoldSeconds)
{
	if (!bDialogueUIOpen && !IsValid(ActiveDialogueWidget)) return;
	if (IsValid(TargetNPC) && CurrentDialogueNPC.IsValid() && CurrentDialogueNPC.Get() != TargetNPC) return;

	ActiveReActThinkingCue.Reset();
	CloseInlineFreeTextBar(false);

	// Emit any pending player gold deduction line before keeping the final farewell bubble visible.
	int32 PaidCoins = 0;
	int32 RemainingCoins = 0;
	if (ConsumeObservedPlayerGoldPayment(this, PaidCoins, RemainingCoins))
	{
		FText SpeakerName = NSLOCTEXT("OakhavenTown", "DefaultSpeakerNPC", "居民");
		if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(CurrentDialogueNPC.Get()))
		{
			SpeakerName = TownNPC->GetEffectiveDisplayTitle();
		}
		const FString SystemPaymentText = FString::Printf(
			TEXT("[系统] 已支付 %d 金币给 %s（当前余额：%dg）"),
			PaidCoins,
			*SpeakerName.ToString(),
			RemainingCoins);
		AppendTranscriptRichLine(FString::Printf(TEXT("<Info>%s</>"), *EscapeRichTextContent(SystemPaymentText)));
	}

	const FString CleanFinal = FinalSpeechText.TrimStartAndEnd();
	if (!CleanFinal.IsEmpty())
	{
		FText SpeakerName = NSLOCTEXT("OakhavenTown", "DefaultSpeakerNPC", "居民");
		if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(CurrentDialogueNPC.Get()))
		{
			SpeakerName = TownNPC->GetEffectiveDisplayTitle();
		}
		const FString RichLine = FString::Printf(
			TEXT("<Speaker>%s：</> %s"),
			*EscapeRichTextContent(SpeakerName.ToString()),
			*EscapeRichTextContent(CleanFinal));
		if (TranscriptRichLines.IsEmpty() || TranscriptRichLines.Last() != RichLine)
		{
			AppendTranscriptRichLine(RichLine);
		}
	}

	// Preserve scheduled shop handoff if one is already pending.
	if (HasPendingShopOpen()) return;

	// If in blocking modal, downgrade/release input lock immediately so the player can also walk freely while the NPC departs!
	if (IsBlockingModalDialogueOpen())
	{
		ApplyDialogueInputMode(false);
	}

	if (IsValid(ActiveDialogueWidget))
	{
		ActiveDialogueWidget->SetExternalFooterFeedback(
			NSLOCTEXT("OakhavenTown", "DialogueReleasedForTaskHint", "对方已动身去办事（消息即将自动淡出）..."),
			FLinearColor(0.76f, 0.88f, 0.96f, 0.95f));
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		CloseDialogueUI(/*bNotifyServerConsolidate=*/false);
		return;
	}

	CancelPendingSelfEndDismiss();
	PendingSelfEndTargetNPC = CurrentDialogueNPC;
	bHasPendingSelfEndDismiss = true;
	World->GetTimerManager().SetTimer(
		PendingSelfEndDismissTimerHandle,
		this,
		&UCB_EGAPlayerSessionComponent::HandlePendingSelfEndDismissTimerElapsed,
		FMath::Clamp(BubbleHoldSeconds, 0.5f, 8.0f),
		false);
}

void UCB_EGAPlayerSessionComponent::UpdateLocalKnockedOutHUD(bool bKnockedOut, float RemainingSeconds)
{
	if (AC_TownShowcasePlayerController* ShowcasePC = Cast<AC_TownShowcasePlayerController>(GetOwner()))
	{
		ShowcasePC->UpdateKnockedOutCountdownOverlay(bKnockedOut, RemainingSeconds);
	}
}

void UCB_EGAPlayerSessionComponent::ShowUnconsciousWakeUpLossToast(
	const TArray<FString>& LossSummaries,
	bool bEmergencyCottageTeleport)
{
	UpdateLocalKnockedOutHUD(false, 0.0f);

	FString ToastStr;
	if (!LossSummaries.IsEmpty())
	{
		const FString Joined = FString::Join(LossSummaries, TEXT("；"));
		ToastStr = FString::Printf(TEXT("昏迷苏醒！失物追责：%s"), *Joined);
	}
	else
	{
		ToastStr = bEmergencyCottageTeleport
			? TEXT("你已紧急脱离并在小屋苏醒，生命值已恢复部分。")
			: TEXT("你在原地缓缓苏醒，附近敌对锁定已解除。");
	}

	LastWakeUpLossReportSummary = ToastStr;

	if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(GetOwner()))
	{
		BridgePC->ReceiveBridgeInfoMessage(FText::FromString(ToastStr));
	}
	if (bDialogueUIOpen)
	{
		AppendTranscriptRichLine(FString::Printf(TEXT("<Info>[系统] %s</>"), *EscapeRichTextContent(ToastStr)));
	}
}

void UCB_EGAPlayerSessionComponent::NotifyServerDialogueSessionStarted(AActor* TargetNPC)
{
	if (!HasDialogueAuthority()) return;
	if (ServerActiveDialogueNPC.IsValid() && ServerActiveDialogueNPC.Get() != TargetNPC)
	{
		ReleaseServerActiveDialogueSession();
	}
	ServerActiveDialogueNPC = TargetNPC;
}

void UCB_EGAPlayerSessionComponent::ReleaseServerActiveDialogueSession()
{
	if (!HasDialogueAuthority()) return;

	AActor* ActiveNPC = ServerActiveDialogueNPC.Get();
	ServerActiveDialogueNPC.Reset();
	if (!IsValid(ActiveNPC)) return;

	AActor* InitiatorActor = ResolveInitiatorPawnOrActor();
	if (UEGA_AgentComponent* AgentComp = ActiveNPC->FindComponentByClass<UEGA_AgentComponent>())
	{
		AgentComp->EndServerPlayerDialogue(ResolveCanonicalServerSubjectKey(), InitiatorActor, nullptr);
		if (AgentComp->IsInActiveDialogue())
		{
			AActor* ActivePartner = AgentComp->GetDialogueInterlocutorActor();
			if (!IsValid(ActivePartner) || ActivePartner == InitiatorActor || ActivePartner == GetOwner())
			{
				AgentComp->ClearActiveDialogueSession(nullptr);
			}
		}
	}
	ClearDialogueOccupancyOnNPC(ActiveNPC, InitiatorActor);
}

void UCB_EGAPlayerSessionComponent::Server_EndDialogueWithNPC_Implementation(AActor* TargetNPC)
{
	AActor* ResolvedTarget = IsValid(TargetNPC) ? TargetNPC : ServerActiveDialogueNPC.Get();
	AActor* InitiatorActor = ResolveInitiatorPawnOrActor();

	Super::Server_EndDialogueWithNPC_Implementation(ResolvedTarget);

	if (!HasDialogueAuthority()) return;

	if (IsValid(ResolvedTarget))
	{
		if (UEGA_AgentComponent* AgentComp = ResolvedTarget->FindComponentByClass<UEGA_AgentComponent>())
		{
			if (AgentComp->IsInActiveDialogue())
			{
				AActor* ActivePartner = AgentComp->GetDialogueInterlocutorActor();
				if (!IsValid(ActivePartner) || ActivePartner == InitiatorActor || ActivePartner == GetOwner())
				{
					AgentComp->ClearActiveDialogueSession(nullptr);
				}
			}
			if (!AgentComp->IsInActiveDialogue())
			{
				ClearDialogueOccupancyOnNPC(ResolvedTarget, InitiatorActor);
			}
		}
		else
		{
			ClearDialogueOccupancyOnNPC(ResolvedTarget, InitiatorActor);
		}

		if (ResolvedTarget == ServerActiveDialogueNPC.Get()) ServerActiveDialogueNPC.Reset();
	}
	else
	{
		ServerActiveDialogueNPC.Reset();
	}
}

void UCB_EGAPlayerSessionComponent::Client_OpenDialogueWithNPC_Implementation(AActor* TargetNPC)
{
	OpenDialogueUI(TargetNPC);
}

void UCB_EGAPlayerSessionComponent::Client_OpenNonBlockingDialogueWithNPC_Implementation(
	AActor* TargetNPC,
	const FString& OptionalOpeningLine,
	bool bIsSeriousWarningOrDebt)
{
	OpenNonBlockingDialogueUI(TargetNPC, OptionalOpeningLine, bIsSeriousWarningOrDebt);
}

void UCB_EGAPlayerSessionComponent::Client_UpgradeDialogueToBlockingModal_Implementation(
	AActor* TargetNPC,
	FName ReasonTag)
{
	if (bDialogueUIOpen && (!IsValid(TargetNPC) || CurrentDialogueNPC.Get() == TargetNPC))
	{
		UpgradeDialogueToBlockingModal(ReasonTag);
		return;
	}
	if (IsValid(TargetNPC))
	{
		OpenDialogueUI(TargetNPC);
	}
}

void UCB_EGAPlayerSessionComponent::Client_ShowNonBlockingFeedbackLine_Implementation(
	AActor* TargetNPC,
	const FString& LineText)
{
	if (LineText.IsEmpty()) return;

	if (bDialogueUIOpen
		&& (IsValid(ActiveDialogueWidget) || GIsAutomationTesting)
		&& (!IsValid(TargetNPC) || CurrentDialogueNPC.Get() == TargetNPC))
	{
		if (LineText.StartsWith(TEXT("[系统]")))
		{
			if (LineText.Contains(TEXT("余额")))
			{
				SnapshotObservedPlayerGoldBaseline(this, /*bOnlyIfMissingOrIncreased=*/false);
			}
			AppendTranscriptRichLine(FString::Printf(TEXT("<Info>%s</>"), *EscapeRichTextContent(LineText)));
			if (IsValid(ActiveDialogueWidget) && !HasPendingShopOpen())
			{
				ActiveDialogueWidget->SetExternalFooterFeedback(
					FText::FromString(LineText),
					FLinearColor(0.56f, 0.90f, 0.72f, 0.96f));
			}
			RefreshTelemetryFromAgent();
			return;
		}

		FText NPCName;
		FText NPCRole;
		FLinearColor AccentColor;
		ResolveNPCPresentationMeta(IsValid(TargetNPC) ? TargetNPC : CurrentDialogueNPC.Get(), NPCName, NPCRole, AccentColor);

		const FString RichLine = FString::Printf(
			TEXT("<Speaker>%s：</> %s"),
			*EscapeRichTextContent(NPCName.ToString()),
			*EscapeRichTextContent(LineText));
		AppendTranscriptRichLine(RichLine);
		if (IsValid(ActiveDialogueWidget))
		{
			ActiveDialogueWidget->SetExternalFooterFeedback(
				FText::FromString(LineText),
				FLinearColor(0.95f, 0.80f, 0.44f, 1.0f));
		}
		RefreshTelemetryFromAgent();

		if (IsNonBlockingDialogueOpen())
		{
			AActor* ActiveNPC = IsValid(TargetNPC) ? TargetNPC : CurrentDialogueNPC.Get();
			if (LineText.Contains(TEXT("投降已接受")))
			{
				bCurrentSessionIsSeriousWarning = false;
			}
			else if (const UCB_EGACombatEscalationComponent* CombatComp =
				IsValid(ActiveNPC) ? ActiveNPC->FindComponentByClass<UCB_EGACombatEscalationComponent>() : nullptr)
			{
				const EEGA_CombatEscalationLevel Level = CombatComp->GetCombatEscalationLevel(ActiveNPC);
				if (!IsActiveConflictEscalationLevel(Level)) bCurrentSessionIsSeriousWarning = false;
			}
			RebuildDynamicQuickReplyOptions(ActiveNPC);
			RenderActiveQuickReplyOptions();
		}
		return;
	}

	if (AC_PlayerController* CookerPC = Cast<AC_PlayerController>(GetOwner()))
	{
		CookerPC->ReceiveBridgeInfoMessage(FText::FromString(LineText));
	}
}

void UCB_EGAPlayerSessionComponent::Client_CloseDialogue_Implementation()
{
	CloseDialogueUI(false);
}

void UCB_EGAPlayerSessionComponent::Server_SubmitSurrenderPlea_Implementation(AActor* TargetNPC)
{
	if (!HasDialogueAuthority()) return;

	AActor* ResolvedTarget = IsValid(TargetNPC) ? TargetNPC : ServerActiveDialogueNPC.Get();
	if (!IsValid(ResolvedTarget)) return;

	AActor* PlayerActor = ResolveInitiatorPawnOrActor();
	UCB_EGACombatEscalationComponent* CombatEscalationComp =
		ResolvedTarget->FindComponentByClass<UCB_EGACombatEscalationComponent>();

	FString OutcomeSummary;
	bool bSurrenderAccepted = false;
	const EEGA_CombatEscalationLevel OldLevel = IsValid(CombatEscalationComp)
		? CombatEscalationComp->GetCombatEscalationLevel(ResolvedTarget)
		: EEGA_CombatEscalationLevel::Peaceful;
	const int32 FineBefore = IsValid(CombatEscalationComp) ? CombatEscalationComp->DemandedFineCoins : 0;
	if (IsValid(CombatEscalationComp))
	{
		bSurrenderAccepted = CombatEscalationComp->HandlePlayerSurrenderPlea(
			ResolvedTarget,
			PlayerActor,
			OutcomeSummary);
	}
	const EEGA_CombatEscalationLevel NewLevel = IsValid(CombatEscalationComp)
		? CombatEscalationComp->GetCombatEscalationLevel(ResolvedTarget)
		: EEGA_CombatEscalationLevel::Peaceful;

	if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
	{
		Telemetry->EmitGameplayCrimeEscalation(
			ResolveTargetNPCIdForTelemetry(ResolvedTarget),
			ResolveCanonicalServerSubjectKey(),
			EscalationLevelToTelemetryString(OldLevel),
			EscalationLevelToTelemetryString(NewLevel),
			bSurrenderAccepted ? TEXT("Option1SurrenderAccepted") : TEXT("Option1SurrenderNoActiveConflict"),
			FineBefore,
			/*bCalloutUIOpened=*/true,
			/*bOption1Available=*/true,
			ResolveActorDistanceCm(PlayerActor, ResolvedTarget));
	}

	if (OutcomeSummary.IsEmpty())
	{
		OutcomeSummary = bSurrenderAccepted
			? TEXT("投降已接受，双方停战恢复和平对话。")
			: TEXT("对方当前并未处于冲突状态，无需投降。");
	}

	if (bSurrenderAccepted)
	{
		if (ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(ResolvedTarget))
		{
			TownNPC->TriggerAmbientBark(OutcomeSummary, EEGA_FaceEmotion::Neutral, EEGA_GestureIntent::WaveHand);
		}
	}

	bCurrentSessionIsSeriousWarning = false;
	Client_ShowNonBlockingFeedbackLine(ResolvedTarget, OutcomeSummary);
}

void UCB_EGAPlayerSessionComponent::Server_NotifyWalkedOutOfNonBlockingDialogue_Implementation(
	AActor* TargetNPC,
	bool bWasSeriousWarningOrDebt)
{
	if (!HasDialogueAuthority()) return;

	AActor* ResolvedTarget = IsValid(TargetNPC) ? TargetNPC : ServerActiveDialogueNPC.Get();
	AActor* PlayerActor = ResolveInitiatorPawnOrActor();

	if (IsValid(ResolvedTarget))
	{
		UCB_EGACombatEscalationComponent* CombatEscalationComp =
			ResolvedTarget->FindComponentByClass<UCB_EGACombatEscalationComponent>();
		const bool bInVerbalWarning = IsValid(CombatEscalationComp)
			&& CombatEscalationComp->GetCombatEscalationLevel(ResolvedTarget) == EEGA_CombatEscalationLevel::L1_VerbalWarning;

		if (IsValid(CombatEscalationComp) && (bWasSeriousWarningOrDebt || bInVerbalWarning))
		{
			const EEGA_CombatEscalationLevel OldLevel = CombatEscalationComp->GetCombatEscalationLevel(ResolvedTarget);
			const int32 FineBefore = CombatEscalationComp->DemandedFineCoins;
			CombatEscalationComp->NotifyTargetWalkedAwayDuringWarning(PlayerActor);
			const EEGA_CombatEscalationLevel NewLevel = CombatEscalationComp->GetCombatEscalationLevel(ResolvedTarget);
			if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
			{
				Telemetry->EmitGameplayCrimeEscalation(
					ResolveTargetNPCIdForTelemetry(ResolvedTarget),
					ResolveCanonicalServerSubjectKey(),
					EscalationLevelToTelemetryString(OldLevel),
					EscalationLevelToTelemetryString(NewLevel),
					TEXT("WalkedAwayDuringWarning"),
					FineBefore,
					/*bCalloutUIOpened=*/false,
					/*bOption1Available=*/false,
					ResolveActorDistanceCm(PlayerActor, ResolvedTarget));
			}

			if (UEGA_AgentComponent* AgentComp = ResolvedTarget->FindComponentByClass<UEGA_AgentComponent>())
			{
				if (AgentComp->IsInActiveDialogue())
				{
					AActor* ActivePartner = AgentComp->GetDialogueInterlocutorActor();
					if (!IsValid(ActivePartner) || ActivePartner == PlayerActor || ActivePartner == GetOwner())
					{
						AgentComp->ClearActiveDialogueSession(nullptr);
					}
				}
			}
			ClearDialogueOccupancyOnNPC(ResolvedTarget, PlayerActor);
			if (ResolvedTarget == ServerActiveDialogueNPC.Get()) ServerActiveDialogueNPC.Reset();
			return;
		}
	}

	Server_EndDialogueWithNPC_Implementation(ResolvedTarget);
}

void UCB_EGAPlayerSessionComponent::Server_ProvokeEscalateConflict_Implementation(AActor* TargetNPC)
{
	if (!HasDialogueAuthority()) return;

	AActor* ResolvedTarget = IsValid(TargetNPC) ? TargetNPC : ServerActiveDialogueNPC.Get();
	if (!IsValid(ResolvedTarget)) return;

	AActor* PlayerActor = ResolveInitiatorPawnOrActor();
	UCB_EGACombatEscalationComponent* CombatEscalationComp =
		ResolvedTarget->FindComponentByClass<UCB_EGACombatEscalationComponent>();
	if (!IsValid(CombatEscalationComp)) return;

	const EEGA_CombatEscalationLevel CurrentLevel = CombatEscalationComp->GetCombatEscalationLevel(ResolvedTarget);
	EEGA_CombatEscalationLevel DesiredLevel = EEGA_CombatEscalationLevel::L2_UnarmedBrawl;
	if (CombatEscalationComp->bIsTownGuard
		|| (CombatEscalationComp->bCanFightLethally
			&& (CurrentLevel == EEGA_CombatEscalationLevel::L2_UnarmedBrawl
				|| CurrentLevel == EEGA_CombatEscalationLevel::L3_LethalArmed)))
	{
		DesiredLevel = EEGA_CombatEscalationLevel::L3_LethalArmed;
	}

	const FName OffenseReason = CombatEscalationComp->CurrentOffenseReason.IsNone()
		? FName(TEXT("ProvokedInDialogue"))
		: CombatEscalationComp->CurrentOffenseReason;

	CombatEscalationComp->RequestEscalateConflict(
		ResolvedTarget,
		PlayerActor,
		DesiredLevel,
		OffenseReason,
		CombatEscalationComp->DemandedFineCoins);

	if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
	{
		Telemetry->EmitGameplayCrimeEscalation(
			ResolveTargetNPCIdForTelemetry(ResolvedTarget),
			ResolveCanonicalServerSubjectKey(),
			EscalationLevelToTelemetryString(CurrentLevel),
			EscalationLevelToTelemetryString(CombatEscalationComp->GetCombatEscalationLevel(ResolvedTarget)),
			TEXT("Option3Provoked"),
			CombatEscalationComp->DemandedFineCoins,
			/*bCalloutUIOpened=*/true,
			/*bOption1Available=*/true,
			ResolveActorDistanceCm(PlayerActor, ResolvedTarget));
	}

	const FString ProvokedLine = (DesiredLevel == EEGA_CombatEscalationLevel::L3_LethalArmed)
		? TEXT("冥顽不灵！拔出武器，就地制裁！")
		: TEXT("敬酒不吃吃罚酒！那就用拳头讲道理！");

	if (ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(ResolvedTarget))
	{
		const EEGA_GestureIntent Gesture = (DesiredLevel == EEGA_CombatEscalationLevel::L3_LethalArmed)
			? EEGA_GestureIntent::ReachWeapon
			: EEGA_GestureIntent::PointFinger;
		TownNPC->TriggerAmbientBark(ProvokedLine, EEGA_FaceEmotion::Anger, Gesture);
	}
	Client_ShowNonBlockingFeedbackLine(ResolvedTarget, ProvokedLine);
}

void UCB_EGAPlayerSessionComponent::Server_ClaimOpenCraftOrder_Implementation(AActor* TargetNPC)
{
	if (!HasDialogueAuthority()) return;

	AActor* ResolvedTarget = IsValid(TargetNPC) ? TargetNPC : ServerActiveDialogueNPC.Get();
	if (!IsValid(ResolvedTarget)) return;

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC)) return;

	UCB_EGATownDirectorWorldSubsystem* Director = UCB_EGATownDirectorWorldSubsystem::Get(this);
	if (!IsValid(Director)) return;

	const FName PromisorId = ResolveTargetNPCIdForTelemetry(ResolvedTarget);
	FEGA_CommitmentRow OpenOrder;
	if (!Director->FindOpenCraftOrderForPlayer(PromisorId, PC, OpenOrder))
	{
		Client_ShowNonBlockingFeedbackLine(ResolvedTarget, TEXT("目前没有可领取的预定订单。"));
		return;
	}

	if (OpenOrder.Status != EEGA_CommitmentStatus::ReadyToClaim)
	{
		Client_ShowNonBlockingFeedbackLine(
			ResolvedTarget,
			FString::Printf(TEXT("你预定的 %s 还在锻造中，请稍后再来取货。"), *OpenOrder.ItemId.ToString()));
		return;
	}

	FString OutcomeMessage;
	if (Director->TryFulfillPlayerCommitment(OpenOrder.CommitmentId, PC, OutcomeMessage))
	{
		const FString SuccessLine = FString::Printf(
			TEXT("锻造完工！已交付 %s（结算 %d 金币），收好你的新装备！"),
			*OpenOrder.ItemId.ToString(),
			OpenOrder.AgreedPrice);
		if (ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(ResolvedTarget))
		{
			TownNPC->TriggerAmbientBark(SuccessLine, EEGA_FaceEmotion::Joy, EEGA_GestureIntent::WaveHand);
		}
		Client_ShowNonBlockingFeedbackLine(ResolvedTarget, SuccessLine);
	}
	else if (OutcomeMessage == TEXT("InsufficientPlayerCoins"))
	{
		Client_ShowNonBlockingFeedbackLine(
			ResolvedTarget,
			FString::Printf(TEXT("金币不够支付 %d 金币的尾款，凑够再来取货吧。"), OpenOrder.AgreedPrice));
	}
	else
	{
		Client_ShowNonBlockingFeedbackLine(
			ResolvedTarget,
			FString::Printf(TEXT("暂时无法交付订单：%s"), *OutcomeMessage));
	}
}

void UCB_EGAPlayerSessionComponent::Server_RespondToCommitmentProposal_Implementation(
	FGuid ProposalId,
	bool bAccept,
	const FString& Note)
{
	if (!HasDialogueAuthority() || !ProposalId.IsValid()) return;

	UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(GetWorld());
	if (!IsValid(Harness)) return;

	FName ResponderId = ResolveCanonicalServerSubjectKey();
	if (ResponderId.IsNone())
	{
		if (const APlayerController* OwnerPC = Cast<APlayerController>(GetOwner()))
		{
			if (const APlayerState* PS = OwnerPC->PlayerState; IsValid(PS) && PS->GetPlayerId() > 0)
			{
				ResponderId = FName(*FString::Printf(TEXT("Player_%d"), PS->GetPlayerId()));
			}
		}
	}
	if (ResponderId.IsNone()) ResponderId = FName(TEXT("Player_Default"));

	const EEGA_ProposalStatus Decision = bAccept
		? EEGA_ProposalStatus::Accepted
		: EEGA_ProposalStatus::Rejected;

	FGuid GrantedAuthId;
	FString ErrorCode;
	const bool bOk = Harness->RespondToCommitmentProposal(
		ProposalId, ResponderId, Decision, Note, GrantedAuthId, ErrorCode);

	const FString FeedbackMsg = bOk
		? (bAccept
			? (GrantedAuthId.IsValid()
				? TEXT("已签字同意该契约提议，对应设施/交易授权已生效。")
				: TEXT("已签字同意该契约提议。"))
			: TEXT("已拒绝该契约提议。"))
		: FString::Printf(TEXT("契约签字未生效（%s）。"), ErrorCode.IsEmpty() ? TEXT("Unknown") : *ErrorCode);

	if (APlayerController* PC = Cast<APlayerController>(GetOwner()))
	{
		if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
		{
			BridgePC->ReceiveBridgeInfoMessage(FText::FromString(FeedbackMsg));
		}
	}
	if (AActor* ActiveNPC = ServerActiveDialogueNPC.Get(); IsValid(ActiveNPC))
	{
		Client_ShowNonBlockingFeedbackLine(ActiveNPC, FeedbackMsg);
	}
}

void UCB_EGAPlayerSessionComponent::Client_SchedulePendingShopOpen_Implementation(
	AActor* ShopOwnerActor,
	float DelaySeconds,
	const FString& ActionHint)
{
	if (!IsValid(ShopOwnerActor)) return;

	CancelPendingShopOpen();

	const float ClampedDelay = FMath::Max(0.0f, DelaySeconds);
	if (ClampedDelay <= 0.01f)
	{
		Server_ExecuteScheduledShopOpen(ShopOwnerActor);
		return;
	}

	PendingShopOwnerActor = ShopOwnerActor;
	PendingShopActionHint = ActionHint.TrimStartAndEnd();
	bHasPendingShopOpen = true;

	UWorld* World = GetWorld();
	PendingShopTriggerWorldSeconds = World ? (World->GetTimeSeconds() + static_cast<double>(ClampedDelay)) : static_cast<double>(ClampedDelay);

	const FString HintPrefix = PendingShopActionHint.IsEmpty()
		? FString()
		: FString::Printf(TEXT("%s；"), *PendingShopActionHint);
	const FString CountdownMessage = FString::Printf(
		TEXT("[系统] %s%.1f秒后打开商店（按 Shift+1 立即打开）"),
		*HintPrefix,
		ClampedDelay);
	const FString RichCountdownLine = FString::Printf(
		TEXT("<Muted>%s</>"),
		*EscapeRichTextContent(CountdownMessage));

	// Persist hint line into this NPC's transcript cache even when headless/modal without active widget
	const FName ShopNPCId = ResolveTargetNPCIdForTelemetry(ShopOwnerActor);
	if (!ShopNPCId.IsNone())
	{
		TArray<FString>& Persisted = PersistentTranscriptByNPC.FindOrAdd(ShopNPCId);
		Persisted.Add(RichCountdownLine);
		if (Persisted.Num() > MaxTranscriptHistoryLines)
		{
			Persisted.RemoveAt(0, Persisted.Num() - MaxTranscriptHistoryLines);
		}
	}

	if (bDialogueUIOpen && IsValid(ActiveDialogueWidget))
	{
		AppendTranscriptRichLine(RichCountdownLine);
		ActiveDialogueWidget->SetExternalFooterFeedback(
			FText::FromString(CountdownMessage),
			FLinearColor(0.95f, 0.84f, 0.45f, 0.98f));

		if (IsNonBlockingDialogueOpen() && IsValid(CurrentDialogueNPC.Get()))
		{
			RebuildDynamicQuickReplyOptions(CurrentDialogueNPC.Get());
			RenderActiveQuickReplyOptions();
		}
	}

	if (IsValid(World))
	{
		World->GetTimerManager().SetTimer(
			PendingShopOpenTimerHandle,
			this,
			&UCB_EGAPlayerSessionComponent::HandlePendingShopOpenTimerElapsed,
			ClampedDelay,
			false);
	}
}

void UCB_EGAPlayerSessionComponent::Server_ExecuteScheduledShopOpen_Implementation(AActor* ShopOwnerActor)
{
	if (!HasDialogueAuthority() || !IsValid(ShopOwnerActor)) return;

	UNI_InventoryBaseComponent* ShopInv = nullptr;
	if (ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(ShopOwnerActor))
	{
		ShopInv = TownNPC->GetNPCInventoryComponent();
	}
	if (!IsValid(ShopInv))
	{
		ShopInv = ShopOwnerActor->FindComponentByClass<UNI_InventoryBaseComponent>();
	}
	if (!IsValid(ShopInv) || !ShopInv->IsShopInventory()) return;

	AActor* CustomerActor = Cast<AActor>(GetOwner());
	if (!IsValid(CustomerActor)) return;

	ShopInv->OpenOrRefreshShopForCustomer(CustomerActor);
}

bool UCB_EGAPlayerSessionComponent::TriggerPendingShopOpenNow()
{
	if (!bHasPendingShopOpen) return false;

	AActor* TargetShopOwner = PendingShopOwnerActor.Get();
	CancelPendingShopOpen();
	if (!IsValid(TargetShopOwner)) return false;

	SyncCurrentTranscriptToPersistentCache();
	Server_ExecuteScheduledShopOpen(TargetShopOwner);
	return true;
}

void UCB_EGAPlayerSessionComponent::CancelPendingShopOpen()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingShopOpenTimerHandle);
	}
	PendingShopOpenTimerHandle.Invalidate();
	PendingShopOwnerActor.Reset();
	PendingShopActionHint.Reset();
	PendingShopTriggerWorldSeconds = 0.0;
	bHasPendingShopOpen = false;
}

float UCB_EGAPlayerSessionComponent::GetPendingShopRemainingSeconds() const
{
	if (!HasPendingShopOpen()) return 0.0f;
	const UWorld* World = GetWorld();
	if (!World) return 0.0f;
	return FMath::Max(0.0f, static_cast<float>(PendingShopTriggerWorldSeconds - World->GetTimeSeconds()));
}

void UCB_EGAPlayerSessionComponent::HandlePendingShopOpenTimerElapsed()
{
	TriggerPendingShopOpenNow();
}

int32 UCB_EGAPlayerSessionComponent::GetPersistentTranscriptLineCount(FName NPCId) const
{
	if (NPCId.IsNone()) return 0;
	const TArray<FString>* Found = PersistentTranscriptByNPC.Find(NPCId);
	return Found ? Found->Num() : 0;
}

TArray<FString> UCB_EGAPlayerSessionComponent::GetPersistentTranscriptLines(FName NPCId) const
{
	if (NPCId.IsNone()) return TArray<FString>();
	const TArray<FString>* Found = PersistentTranscriptByNPC.Find(NPCId);
	return Found ? *Found : TArray<FString>();
}

void UCB_EGAPlayerSessionComponent::ClearPersistentTranscriptForNPC(FName NPCId)
{
	if (NPCId.IsNone()) return;
	PersistentTranscriptByNPC.Remove(NPCId);
}

void UCB_EGAPlayerSessionComponent::SyncCurrentTranscriptToPersistentCache()
{
	AActor* ActiveNPC = CurrentDialogueNPC.Get();
	if (!IsValid(ActiveNPC) || TranscriptRichLines.IsEmpty()) return;

	const FName NPCId = ResolveTargetNPCIdForTelemetry(ActiveNPC);
	if (NPCId.IsNone()) return;

	TArray<FString>& Persisted = PersistentTranscriptByNPC.FindOrAdd(NPCId);
	Persisted = TranscriptRichLines;
	if (Persisted.Num() > MaxTranscriptHistoryLines)
	{
		Persisted.RemoveAt(0, Persisted.Num() - MaxTranscriptHistoryLines);
	}
}

void UCB_EGAPlayerSessionComponent::RestorePersistentTranscriptForNPC(AActor* TargetNPC)
{
	TranscriptRichLines.Reset();
	LastSpeechTurnSequence = 0;
	LastSpeechTranscriptLineIndex = INDEX_NONE;
	LastSpeechAccumulatedText.Reset();

	if (!IsValid(TargetNPC)) return;
	const FName NPCId = ResolveTargetNPCIdForTelemetry(TargetNPC);
	if (NPCId.IsNone()) return;

	if (const TArray<FString>* Persisted = PersistentTranscriptByNPC.Find(NPCId))
	{
		TranscriptRichLines = *Persisted;
		if (TranscriptRichLines.Num() > MaxTranscriptHistoryLines)
		{
			TranscriptRichLines.RemoveAt(0, TranscriptRichLines.Num() - MaxTranscriptHistoryLines);
		}
	}
}

void UCB_EGAPlayerSessionComponent::OpenDialogueUI(AActor* TargetNPC)
{
	if (!IsValid(TargetNPC)) return;

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC) || !PC->IsLocalController()) return;

	if (bDialogueUIOpen) CloseDialogueUI(CurrentDialogueNPC.Get() != TargetNPC);
	CancelPendingSelfEndDismiss();

	TSubclassOf<USDQ_DialogueWidget> ResolvedClass = DialogueWidgetClass.LoadSynchronous();
	if (!ResolvedClass) ResolvedClass = USDQ_DialogueWidget::StaticClass();

	USDQ_DialogueWidget* Widget = CreateWidget<USDQ_DialogueWidget>(PC, ResolvedClass);
	if (!IsValid(Widget)) return;

	CurrentDialogueNPC = TargetNPC;
	ActiveDialogueWidget = Widget;
	ActivePresentationMode = EEGA_DialoguePresentationMode::BlockingModal;
	bCurrentSessionIsSeriousWarning = false;
	StopBreakDistanceCheckTimer();
	CloseInlineFreeTextBar(false);
	BindTargetNPCDelegates(TargetNPC);

	ConfigureBlockingModalWidget(Widget, TargetNPC, /*bPreserveExistingTranscript=*/false, NAME_None);

	bDialogueUIOpen = true;
	SnapshotObservedPlayerGoldBaseline(this, /*bOnlyIfMissingOrIncreased=*/false);
	ApplyDialogueInputMode(true);
	Widget->FocusExternalFreeTextInput();
}

void UCB_EGAPlayerSessionComponent::OpenNonBlockingDialogueUI(
	AActor* TargetNPC,
	const FString& OpeningLine,
	bool bIsSeriousWarningOrDebt)
{
	if (!IsValid(TargetNPC)) return;

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC)) return;
	const bool bHeadlessAutomationNoLocalPlayer = GIsAutomationTesting && !PC->IsLocalController();
	if (!PC->IsLocalController() && !bHeadlessAutomationNoLocalPlayer) return;
	CancelPendingSelfEndDismiss();

	auto UpdateSeriousWarningBreakDistanceAndGrace = [&]()
	{
		if (!bCurrentSessionIsSeriousWarning) return;
		if (const UWorld* World = GetWorld())
		{
			NonBlockingSessionOpenedWorldSeconds = World->GetTimeSeconds();
		}
		const AActor* PlayerActor = IsValid(PC->GetPawn()) ? Cast<AActor>(PC->GetPawn()) : Cast<AActor>(PC);
		const float InitialDistCm = IsValid(PlayerActor)
			? FVector::Dist(PlayerActor->GetActorLocation(), TargetNPC->GetActorLocation())
			: 0.0f;
		const float MinBreakCm = FMath::Max(150.0f, NonBlockingBreakDistanceCm);
		const float SafeWarningBreakCm = FMath::Clamp(InitialDistCm + 450.0f, MinBreakCm, 2200.0f);
		ActiveSessionBreakDistanceOverrideCm = FMath::Max(ActiveSessionBreakDistanceOverrideCm, SafeWarningBreakCm);
	};

	auto EmitNonBlockingOpenTelemetry = [&](bool bUpdatedInPlace)
	{
		if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			const AActor* PlayerActor = IsValid(PC->GetPawn()) ? Cast<AActor>(PC->GetPawn()) : Cast<AActor>(PC);
			const float DistCm = ResolveActorDistanceCm(PlayerActor, TargetNPC);
			const float EffectiveBreakCm = (ActiveSessionBreakDistanceOverrideCm >= 150.0f)
				? ActiveSessionBreakDistanceOverrideCm
				: FMath::Max(150.0f, NonBlockingBreakDistanceCm);
			const bool bOption1Available = ActiveQuickReplyOptions.Num() > 0
				&& (ActiveQuickReplyOptions[0].bIsEmergencyOption || ActiveQuickReplyOptions[0].OptionId == TEXT("Surrender"));
			const UCB_EGACombatEscalationComponent* CombatComp =
				TargetNPC->FindComponentByClass<UCB_EGACombatEscalationComponent>();
			const EEGA_CombatEscalationLevel EscalationLevel = IsValid(CombatComp)
				? CombatComp->GetCombatEscalationLevel(TargetNPC)
				: EEGA_CombatEscalationLevel::Peaceful;
			const int32 FineGold = IsValid(CombatComp) ? CombatComp->DemandedFineCoins : 0;
			const FName TargetNPCId = ResolveTargetNPCIdForTelemetry(TargetNPC);

			TMap<FString, FString> Extra;
			Extra.Add(TEXT("sdq_option1_available"), bOption1Available ? TEXT("1") : TEXT("0"));
			Extra.Add(TEXT("option1_id"), ActiveQuickReplyOptions.Num() > 0 ? ActiveQuickReplyOptions[0].OptionId.ToString() : TEXT("None"));
			Extra.Add(TEXT("option_count"), FString::FromInt(ActiveQuickReplyOptions.Num()));
			Extra.Add(TEXT("distance_cm"), FString::Printf(TEXT("%.1f"), DistCm));
			Extra.Add(TEXT("break_override_cm"), FString::Printf(TEXT("%.1f"), EffectiveBreakCm));
			Extra.Add(TEXT("is_serious_warning"), bCurrentSessionIsSeriousWarning ? TEXT("1") : TEXT("0"));
			Extra.Add(TEXT("escalation_level"), EscalationLevelToTelemetryString(EscalationLevel));
			Extra.Add(TEXT("updated_in_place"), bUpdatedInPlace ? TEXT("1") : TEXT("0"));
			Telemetry->EmitGameplayDecisionEvent(
				TargetNPCId,
				TEXT("nonblocking_dialogue_ui"),
				bCurrentSessionIsSeriousWarning ? TEXT("open_warning_dialogue") : TEXT("open_walk_and_talk"),
				TargetNPCId.ToString(),
				FString::Printf(TEXT("sdq_option1_available=%d dist=%.0fcm break=%.0fcm"), bOption1Available ? 1 : 0, DistCm, EffectiveBreakCm),
				Extra);

			if (bCurrentSessionIsSeriousWarning)
			{
				const FString LevelStr = EscalationLevelToTelemetryString(EscalationLevel);
				Telemetry->EmitGameplayCrimeEscalation(
					TargetNPCId,
					ResolveCanonicalServerSubjectKey(),
					LevelStr,
					LevelStr,
					TEXT("NonBlockingWarningUIOpened"),
					FineGold,
					/*bCalloutUIOpened=*/true,
					/*bOption1Available=*/bOption1Available,
					DistCm);
			}
		}
	};

	// If already in NonBlocking walk-and-talk with the same NPC, update in-place without rebuilding widget
	if (bDialogueUIOpen
		&& ActivePresentationMode == EEGA_DialoguePresentationMode::NonBlocking
		&& CurrentDialogueNPC.Get() == TargetNPC
		&& (IsValid(ActiveDialogueWidget) || bHeadlessAutomationNoLocalPlayer))
	{
		bCurrentSessionIsSeriousWarning = bCurrentSessionIsSeriousWarning || bIsSeriousWarningOrDebt;
		UpdateSeriousWarningBreakDistanceAndGrace();
		if (!OpeningLine.IsEmpty())
		{
			FText NPCName;
			FText NPCRole;
			FLinearColor AccentColor;
			ResolveNPCPresentationMeta(TargetNPC, NPCName, NPCRole, AccentColor);
			AppendTranscriptRichLine(FString::Printf(
				TEXT("<Speaker>%s：</> %s"),
				*EscapeRichTextContent(NPCName.ToString()),
				*EscapeRichTextContent(OpeningLine)));
		}
		RebuildDynamicQuickReplyOptions(TargetNPC);
		RenderActiveQuickReplyOptions();
		RefreshTelemetryFromAgent();
		StartBreakDistanceCheckTimer();
		EmitNonBlockingOpenTelemetry(/*bUpdatedInPlace=*/true);
		return;
	}

	if (bDialogueUIOpen) CloseDialogueUI(CurrentDialogueNPC.Get() != TargetNPC);

	USDQ_DialogueWidget* Widget = nullptr;
	if (!bHeadlessAutomationNoLocalPlayer)
	{
		TSubclassOf<USDQ_DialogueWidget> ResolvedClass = NonBlockingDialogueWidgetClass.LoadSynchronous();
		if (!ResolvedClass) ResolvedClass = DialogueWidgetClass.LoadSynchronous();
		if (!ResolvedClass) ResolvedClass = USDQ_DialogueWidget::StaticClass();

		Widget = CreateWidget<USDQ_DialogueWidget>(PC, ResolvedClass);
		if (!IsValid(Widget)) return;
	}

	CurrentDialogueNPC = TargetNPC;
	ActiveDialogueWidget = Widget;
	ActivePresentationMode = EEGA_DialoguePresentationMode::NonBlocking;
	bCurrentSessionIsSeriousWarning = bIsSeriousWarningOrDebt;
	ActiveSessionBreakDistanceOverrideCm = 0.0f;
	NonBlockingSessionOpenedWorldSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	if (const UCB_EGACombatEscalationComponent* CombatComp =
		TargetNPC->FindComponentByClass<UCB_EGACombatEscalationComponent>())
	{
		if (IsActiveConflictEscalationLevel(CombatComp->GetCombatEscalationLevel(TargetNPC)))
		{
			bCurrentSessionIsSeriousWarning = true;
		}
	}
	UpdateSeriousWarningBreakDistanceAndGrace();

	BindTargetNPCDelegates(TargetNPC);

	FText NPCName;
	FText NPCRole;
	FLinearColor AccentColor;
	ResolveNPCPresentationMeta(TargetNPC, NPCName, NPCRole, AccentColor);

	if (IsValid(Widget))
	{
		Widget->AddToViewport(55);
		Widget->BeginExternalDialogueSession(NPCName, NPCRole, /*bEnableFreeTextInput=*/false);
		Widget->SetExternalHeaderInfo(NPCName, NPCRole, AccentColor);

		ExternalOptionSelectedHandle = Widget->OnExternalOptionSelected.AddUObject(
			this, &UCB_EGAPlayerSessionComponent::HandleExternalOptionSelected);
		ExternalFreeTextSubmittedHandle = Widget->OnExternalFreeTextSubmitted.AddUObject(
			this, &UCB_EGAPlayerSessionComponent::HandleExternalFreeTextSubmitted);
		ExternalCloseRequestedHandle = Widget->OnExternalCloseRequested.AddUObject(
			this, &UCB_EGAPlayerSessionComponent::HandleExternalCloseRequested);
	}

	RestorePersistentTranscriptForNPC(TargetNPC);
	if (!OpeningLine.IsEmpty())
	{
		const FString OpeningRich = FString::Printf(
			TEXT("<Speaker>%s：</> %s"),
			*EscapeRichTextContent(NPCName.ToString()),
			*EscapeRichTextContent(OpeningLine));
		if (TranscriptRichLines.IsEmpty() || TranscriptRichLines.Last() != OpeningRich)
		{
			AppendTranscriptRichLine(OpeningRich);
		}
		else if (IsValid(Widget))
		{
			const FString Combined = BuildDisplayedTranscriptText(TranscriptRichLines, /*bIsNonBlocking=*/true);
			Widget->PresentExternalDialogueText(FText::FromString(Combined), false);
		}
	}
	else if (TranscriptRichLines.IsEmpty())
	{
		AppendTranscriptRichLine(FString::Printf(
			TEXT("<Muted>[边走边聊] 已靠近 %s，可保持移动：Shift+滚轮 翻看 | Shift+Enter 发言 | Shift+1~3 选项。</>"),
			*EscapeRichTextContent(NPCName.ToString())));
	}
	else if (IsValid(Widget))
	{
		const FString Combined = BuildDisplayedTranscriptText(TranscriptRichLines, /*bIsNonBlocking=*/true);
		Widget->PresentExternalDialogueText(FText::FromString(Combined), false);
	}

	RebuildDynamicQuickReplyOptions(TargetNPC);
	RenderActiveQuickReplyOptions();
	RefreshTelemetryFromAgent();
	EmitNonBlockingOpenTelemetry(/*bUpdatedInPlace=*/false);

	bDialogueUIOpen = true;
	SnapshotObservedPlayerGoldBaseline(this, /*bOnlyIfMissingOrIncreased=*/false);
	// Never lock WASD or camera during Non-Blocking walk-and-talk
	ApplyDialogueInputMode(false);
	StartBreakDistanceCheckTimer();
}

void UCB_EGAPlayerSessionComponent::UpgradeDialogueToBlockingModal(FName ReasonTag)
{
	if (!bDialogueUIOpen) return;
	if (ActivePresentationMode == EEGA_DialoguePresentationMode::BlockingModal) return;

	AActor* TargetNPC = CurrentDialogueNPC.Get();
	if (!IsValid(TargetNPC)) return;

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC) || !PC->IsLocalController()) return;

	StopBreakDistanceCheckTimer();
	CloseInlineFreeTextBar(false);

	TArray<FString> PreservedTranscript = TranscriptRichLines;

	UnbindDialogueWidgetDelegates();
	if (IsValid(ActiveDialogueWidget))
	{
		ActiveDialogueWidget->EndExternalDialogueSession();
		ActiveDialogueWidget->RemoveFromParent();
		ActiveDialogueWidget = nullptr;
	}

	TSubclassOf<USDQ_DialogueWidget> ResolvedClass = DialogueWidgetClass.LoadSynchronous();
	if (!ResolvedClass) ResolvedClass = USDQ_DialogueWidget::StaticClass();

	USDQ_DialogueWidget* Widget = CreateWidget<USDQ_DialogueWidget>(PC, ResolvedClass);
	if (!IsValid(Widget))
	{
		bDialogueUIOpen = false;
		ActivePresentationMode = EEGA_DialoguePresentationMode::NonBlocking;
		ApplyDialogueInputMode(false);
		return;
	}

	ActiveDialogueWidget = Widget;
	ActivePresentationMode = EEGA_DialoguePresentationMode::BlockingModal;
	TranscriptRichLines = MoveTemp(PreservedTranscript);

	ConfigureBlockingModalWidget(Widget, TargetNPC, /*bPreserveExistingTranscript=*/true, ReasonTag);

	bDialogueUIOpen = true;
	SnapshotObservedPlayerGoldBaseline(this, /*bOnlyIfMissingOrIncreased=*/true);
	ApplyDialogueInputMode(true);
	Widget->FocusExternalFreeTextInput();
}

void UCB_EGAPlayerSessionComponent::CloseDialogueUI(bool bNotifyServerConsolidate)
{
	CloseDialogueUIInternal(bNotifyServerConsolidate, /*bRestoreGameInputMode=*/true);
}

void UCB_EGAPlayerSessionComponent::CloseDialogueUIForModalHandoff(bool bNotifyServerConsolidate)
{
	CloseDialogueUIInternal(bNotifyServerConsolidate, /*bRestoreGameInputMode=*/false);
}

void UCB_EGAPlayerSessionComponent::CloseDialogueUIInternal(
	bool bNotifyServerConsolidate,
	bool bRestoreGameInputMode)
{
	AActor* ClosingNPC = CurrentDialogueNPC.Get();
	SyncCurrentTranscriptToPersistentCache();
	CancelPendingShopOpen();
	CancelPendingSelfEndDismiss();
	StopBreakDistanceCheckTimer();
	CloseInlineFreeTextBar(false);
	UnbindTargetNPCDelegates();
	UnbindDialogueWidgetDelegates();

	if (IsValid(ActiveDialogueWidget))
	{
		ActiveDialogueWidget->EndExternalDialogueSession();
		ActiveDialogueWidget->RemoveFromParent();
		ActiveDialogueWidget = nullptr;
	}

	ActiveQuickReplyOptions.Reset();
	PinnedStructuredQuickOptions.Reset();
	PinnedStructuredOptionsNPC.Reset();
	CachedQuickPrompts.Reset();
	TranscriptRichLines.Reset();
	LastSpeechTurnSequence = 0;
	LastSpeechTranscriptLineIndex = INDEX_NONE;
	LastSpeechAccumulatedText.Reset();
	ActiveReActThinkingCue.Reset();
	ClearObservedPlayerGoldBaseline(this);
	CurrentDialogueNPC.Reset();
	bCurrentSessionIsSeriousWarning = false;
	ActiveSessionBreakDistanceOverrideCm = 0.0f;
	NonBlockingSessionOpenedWorldSeconds = -100.0;
	ActivePresentationMode = EEGA_DialoguePresentationMode::NonBlocking;
	LastRenderedEscalationLevel = EEGA_CombatEscalationLevel::Peaceful;
	ActiveDialogueOptionPromptHint.Reset();
	LastInjectedRuntimeOptions.Reset();
	bDialogueSessionPaused = false;
	bForcedInterrogationActive = false;

	if (bDialogueUIOpen)
	{
		bDialogueUIOpen = false;
		if (bRestoreGameInputMode)
		{
			ApplyDialogueInputMode(false);
		}
		else if (APlayerController* PC = Cast<APlayerController>(GetOwner()); IsValid(PC) && PC->IsLocalController())
		{
			if (UCB_InteractionPromptCoordinatorComponent* PromptCoord = PC->FindComponentByClass<UCB_InteractionPromptCoordinatorComponent>())
			{
				PromptCoord->SetSuppressionByTag(CookerBridgeTags::Interaction_Suppression_Dialogue, false);
			}
			if (AC_PlayerController* CookerPC = Cast<AC_PlayerController>(PC))
			{
				CookerPC->SetExternalBlockingUIInputActive(OakhavenEGADialogueBlockingSourceName, false);
			}
		}
	}

	if (bNotifyServerConsolidate && IsValid(ClosingNPC))
	{
		RequestEndDialogueWithNPC(ClosingNPC);
	}
}

bool UCB_EGAPlayerSessionComponent::HandleNonBlockingQuickOptionKey(int32 ZeroBasedIndex)
{
	const bool bSupportsQuickOptions = IsNonBlockingDialogueOpen()
		|| (IsBlockingModalDialogueOpen() && !ActiveQuickReplyOptions.IsEmpty());
	if (!bSupportsQuickOptions || bInlineFreeTextOpen) return false;
	if (!ActiveQuickReplyOptions.IsValidIndex(ZeroBasedIndex)) return false;

	AActor* TargetNPC = CurrentDialogueNPC.Get();
	if (!IsValid(TargetNPC)) return false;

	const FEGA_QuickReplyOption Option = ActiveQuickReplyOptions[ZeroBasedIndex];

	if (Option.bIsEmergencyOption || Option.OptionId == TEXT("Surrender"))
	{
		if (!Option.SpokenText.IsEmpty())
		{
			AppendTranscriptRichLine(FString::Printf(
				TEXT("<Info>%s：</> %s"),
				*EscapeRichTextContent(NSLOCTEXT("OakhavenTown", "Speaker_Player", "你").ToString()),
				*EscapeRichTextContent(Option.SpokenText)));
		}
		Server_SubmitSurrenderPlea(TargetNPC);
		return true;
	}

	if (Option.OptionId == TEXT("Provoke")
		|| Option.OptionId == TEXT("Refuse")
		|| Option.OptionId == TEXT("Defy"))
	{
		if (!Option.SpokenText.IsEmpty())
		{
			AppendTranscriptRichLine(FString::Printf(
				TEXT("<Info>%s：</> %s"),
				*EscapeRichTextContent(NSLOCTEXT("OakhavenTown", "Speaker_Player", "你").ToString()),
				*EscapeRichTextContent(Option.SpokenText)));
		}
		Server_ProvokeEscalateConflict(TargetNPC);
		return true;
	}

	if (Option.OptionId == TEXT("OpenPendingShopNow"))
	{
		TriggerPendingShopOpenNow();
		return true;
	}

	if (Option.OptionId == TEXT("ClaimCraftOrder"))
	{
		if (!Option.SpokenText.IsEmpty())
		{
			AppendTranscriptRichLine(FString::Printf(
				TEXT("<Info>%s：</> %s"),
				*EscapeRichTextContent(NSLOCTEXT("OakhavenTown", "Speaker_Player", "你").ToString()),
				*EscapeRichTextContent(Option.SpokenText)));
		}
		Server_ClaimOpenCraftOrder(TargetNPC);
		return true;
	}

	const FString OptionIdStr = Option.OptionId.ToString();
	if (OptionIdStr.StartsWith(TEXT("SDQ_AcceptQuest:"), ESearchCase::IgnoreCase)
		|| OptionIdStr.StartsWith(TEXT("SDQ_DeclineQuest:"), ESearchCase::IgnoreCase))
	{
		const bool bIsAccept = OptionIdStr.StartsWith(TEXT("SDQ_AcceptQuest:"), ESearchCase::IgnoreCase);
		const FString GuidToken = OptionIdStr.Mid(bIsAccept ? 16 : 17).TrimStartAndEnd();
		PinnedStructuredQuickOptions.Reset();
		PinnedStructuredOptionsNPC.Reset();
		FGuid QuestGuid;
		if (FGuid::Parse(GuidToken, QuestGuid) && QuestGuid.IsValid())
		{
			USDQ_PlayerQuestComponent* PlayerQuestComp = nullptr;
			if (APlayerController* PC = Cast<APlayerController>(GetOwner()))
			{
				if (IsValid(PC->PlayerState))
				{
					PlayerQuestComp = PC->PlayerState->FindComponentByClass<USDQ_PlayerQuestComponent>();
				}
				if (!IsValid(PlayerQuestComp)) PlayerQuestComp = PC->FindComponentByClass<USDQ_PlayerQuestComponent>();
			}
			if (IsValid(PlayerQuestComp))
			{
				if (bIsAccept)
				{
					PlayerQuestComp->RequestAcceptDynamicQuest(QuestGuid);
				}
				else
				{
					PlayerQuestComp->RequestCancelOrAbandonDynamicQuest(QuestGuid, TEXT("PlayerDeclinedDirectOffer"));
				}
			}
		}

		const FString SpokenReply = Option.SpokenText.IsEmpty() ? Option.Label.ToString() : Option.SpokenText;
		if (!SpokenReply.IsEmpty())
		{
			if (IsValid(ActiveDialogueWidget))
			{
				HandleSubmittedUserMessage(SpokenReply);
			}
			else
			{
				SubmitDialogueMessage(SpokenReply);
			}
		}
		return true;
	}

	if (OptionIdStr.StartsWith(TEXT("EGA_AcceptProposal:"), ESearchCase::IgnoreCase)
		|| OptionIdStr.StartsWith(TEXT("EGA_RejectProposal:"), ESearchCase::IgnoreCase)
		|| OptionIdStr.StartsWith(TEXT("EGA_CounterProposal:"), ESearchCase::IgnoreCase))
	{
		const bool bIsAccept = OptionIdStr.StartsWith(TEXT("EGA_AcceptProposal:"), ESearchCase::IgnoreCase);
		const bool bIsCounter = OptionIdStr.StartsWith(TEXT("EGA_CounterProposal:"), ESearchCase::IgnoreCase);
		const int32 ColonIdx = OptionIdStr.Find(TEXT(":"));
		const FString GuidToken = (ColonIdx != INDEX_NONE) ? OptionIdStr.Mid(ColonIdx + 1).TrimStartAndEnd() : FString();
		PinnedStructuredQuickOptions.Reset();
		PinnedStructuredOptionsNPC.Reset();

		if (bIsCounter)
		{
			if (!bInlineFreeTextOpen) ToggleInlineFreeTextBar();
			return true;
		}

		const FString SpokenReply = Option.SpokenText.IsEmpty() ? Option.Label.ToString() : Option.SpokenText;
		FGuid ProposalGuid;
		if (FGuid::Parse(GuidToken, ProposalGuid) && ProposalGuid.IsValid())
		{
			Server_RespondToCommitmentProposal(ProposalGuid, bIsAccept, SpokenReply);
		}
		if (!SpokenReply.IsEmpty())
		{
			if (IsValid(ActiveDialogueWidget))
			{
				HandleSubmittedUserMessage(SpokenReply);
			}
			else
			{
				SubmitDialogueMessage(SpokenReply);
			}
		}
		return true;
	}

	if (Option.OptionId == TEXT("Farewell"))
	{
		CloseDialogueUI(/*bNotifyServerConsolidate=*/true);
		return true;
	}

	if (Option.bUpgradesToModal)
	{
		UpgradeDialogueToBlockingModal(Option.OptionId);
		if (!Option.SpokenText.IsEmpty()) HandleSubmittedUserMessage(Option.SpokenText);
		return true;
	}

	const FString MessageToSend = Option.SpokenText.IsEmpty() ? Option.Label.ToString() : Option.SpokenText;
	if (!MessageToSend.IsEmpty()) HandleSubmittedUserMessage(MessageToSend);
	return true;
}

void UCB_EGAPlayerSessionComponent::ToggleInlineFreeTextBar()
{
	if (bInlineFreeTextOpen)
	{
		CloseInlineFreeTextBar(true);
		return;
	}
	if (!IsNonBlockingDialogueOpen()) return;
	if (LastInlineFreeTextCloseTimeSeconds > 0.0
		&& (FPlatformTime::Seconds() - LastInlineFreeTextCloseTimeSeconds) < 0.08)
	{
		return;
	}

	OpenInlineFreeTextBar();
}

void UCB_EGAPlayerSessionComponent::CloseInlineFreeTextBar(bool bRestoreGameInputMode)
{
	const bool bWasOpen = bInlineFreeTextOpen;
	bInlineFreeTextOpen = false;
	if (bWasOpen) LastInlineFreeTextCloseTimeSeconds = FPlatformTime::Seconds();

	if (InlineFreeTextWrapper.IsValid())
	{
		if (UGameViewportClient* ViewportClient = GEngine ? GEngine->GameViewport : nullptr)
		{
			ViewportClient->RemoveViewportWidgetContent(InlineFreeTextWrapper.ToSharedRef());
		}
	}
	InlineFreeTextBox.Reset();
	InlineFreeTextWrapper.Reset();

	if (!bWasOpen || !bRestoreGameInputMode) return;

	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}

	if (APlayerController* PC = Cast<APlayerController>(GetOwner());
		IsValid(PC) && PC->IsLocalController() && !IsBlockingModalDialogueOpen())
	{
		FInputModeGameOnly GameOnlyMode;
		PC->SetInputMode(GameOnlyMode);
		PC->SetShowMouseCursor(false);
	}
}

bool UCB_EGAPlayerSessionComponent::SubmitDialogueMessage(const FString& MessageText)
{
	AActor* TargetNPC = CurrentDialogueNPC.Get();
	if (!IsValid(TargetNPC)) return false;
	SnapshotObservedPlayerGoldBaseline(this, /*bOnlyIfMissingOrIncreased=*/true);
	return RequestSendDialogueToNPC(TargetNPC, MessageText);
}

void UCB_EGAPlayerSessionComponent::BindTargetNPCDelegates(AActor* TargetNPC)
{
	UnbindTargetNPCDelegates();
	if (!IsValid(TargetNPC)) return;

	if (UEGA_AgentComponent* AgentComp = TargetNPC->FindComponentByClass<UEGA_AgentComponent>())
	{
		BoundTargetAgent = AgentComp;
		TargetSpeechHandle = AgentComp->OnSpeechSentenceReceived.AddUObject(
			this, &UCB_EGAPlayerSessionComponent::HandleTargetSpeechSentence);
		TargetEmbodimentHandle = AgentComp->OnEmbodimentUpdated.AddUObject(
			this, &UCB_EGAPlayerSessionComponent::HandleTargetEmbodimentUpdated);
		TargetSuggestedOptionsHandle = AgentComp->OnSuggestedPlayerOptionsUpdated.AddUObject(
			this, &UCB_EGAPlayerSessionComponent::HandleTargetSuggestedOptionsUpdated);
		TargetDialogueSelfEndedHandle = AgentComp->OnDialogueSelfEnded.AddUObject(
			this, &UCB_EGAPlayerSessionComponent::HandleTargetDialogueSelfEnded);
		ConversationReleaseRequestedHandle = AgentComp->OnConversationReleaseRequested.AddUObject(
			this, &UCB_EGAPlayerSessionComponent::HandleConversationReleaseRequested);
	}

	LocalSessionHandle = OnPrivateSessionUpdated.AddUObject(
		this, &UCB_EGAPlayerSessionComponent::HandleSessionStateUpdated);

	if (UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(GetWorld()); IsValid(HarnessSub))
	{
		BoundHarnessForReActProgress = HarnessSub;
		ReActStepProgressHandle = HarnessSub->OnReActStepProgress.AddUObject(
			this, &UCB_EGAPlayerSessionComponent::HandleReActStepProgress);
	}

	EnsureHarnessAndDomainDelegatesBound();
}

void UCB_EGAPlayerSessionComponent::UnbindTargetNPCDelegates()
{
	if (UEGA_AgentComponent* AgentComp = BoundTargetAgent.Get())
	{
		if (TargetSpeechHandle.IsValid()) AgentComp->OnSpeechSentenceReceived.Remove(TargetSpeechHandle);
		if (TargetEmbodimentHandle.IsValid()) AgentComp->OnEmbodimentUpdated.Remove(TargetEmbodimentHandle);
		if (TargetSuggestedOptionsHandle.IsValid()) AgentComp->OnSuggestedPlayerOptionsUpdated.Remove(TargetSuggestedOptionsHandle);
		if (TargetDialogueSelfEndedHandle.IsValid()) AgentComp->OnDialogueSelfEnded.Remove(TargetDialogueSelfEndedHandle);
		if (ConversationReleaseRequestedHandle.IsValid()) AgentComp->OnConversationReleaseRequested.Remove(ConversationReleaseRequestedHandle);
	}
	if (UEGA_HarnessWorldSubsystem* HarnessSub = BoundHarnessForReActProgress.Get(); IsValid(HarnessSub))
	{
		if (ReActStepProgressHandle.IsValid()) HarnessSub->OnReActStepProgress.Remove(ReActStepProgressHandle);
	}
	if (LocalSessionHandle.IsValid()) OnPrivateSessionUpdated.Remove(LocalSessionHandle);

	TargetSpeechHandle.Reset();
	TargetEmbodimentHandle.Reset();
	TargetSuggestedOptionsHandle.Reset();
	TargetDialogueSelfEndedHandle.Reset();
	ConversationReleaseRequestedHandle.Reset();
	ReActStepProgressHandle.Reset();
	LocalSessionHandle.Reset();
	BoundTargetAgent.Reset();
	BoundHarnessForReActProgress.Reset();
}

void UCB_EGAPlayerSessionComponent::UnbindDialogueWidgetDelegates()
{
	if (IsValid(ActiveDialogueWidget))
	{
		if (ExternalOptionSelectedHandle.IsValid()) ActiveDialogueWidget->OnExternalOptionSelected.Remove(ExternalOptionSelectedHandle);
		if (ExternalFreeTextSubmittedHandle.IsValid()) ActiveDialogueWidget->OnExternalFreeTextSubmitted.Remove(ExternalFreeTextSubmittedHandle);
		if (ExternalCloseRequestedHandle.IsValid()) ActiveDialogueWidget->OnExternalCloseRequested.Remove(ExternalCloseRequestedHandle);
	}

	ExternalOptionSelectedHandle.Reset();
	ExternalFreeTextSubmittedHandle.Reset();
	ExternalCloseRequestedHandle.Reset();
}

void UCB_EGAPlayerSessionComponent::HandleTargetSpeechSentence(
	const FString& SentenceText,
	EEGA_FaceEmotion Emotion,
	uint32 TurnSequence)
{
	if (!IsValid(ActiveDialogueWidget) && !CurrentDialogueNPC.IsValid()) return;
	const FString CleanChunk = SentenceText.TrimStartAndEnd();
	if (CleanChunk.IsEmpty()) return;

	// Final or streaming speech arrived: clear any intermediate ReAct verifying/thinking cue cleanly.
	ActiveReActThinkingCue.Reset();

	FText SpeakerName = NSLOCTEXT("OakhavenTown", "DefaultSpeakerNPC", "居民");
	if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(CurrentDialogueNPC.Get()))
	{
		SpeakerName = TownNPC->GetEffectiveDisplayTitle();
	}

	// If ReceiveGoldPayment / AcceptBribeContract deducted player gold before final speech, emit clear confirmation first.
	int32 PaidCoins = 0;
	int32 RemainingCoins = 0;
	if (ConsumeObservedPlayerGoldPayment(this, PaidCoins, RemainingCoins))
	{
		const FString SystemPaymentText = FString::Printf(
			TEXT("[系统] 已支付 %d 金币给 %s（当前余额：%dg）"),
			PaidCoins,
			*SpeakerName.ToString(),
			RemainingCoins);
		AppendTranscriptRichLine(FString::Printf(TEXT("<Info>%s</>"), *EscapeRichTextContent(SystemPaymentText)));
	}

	// Coalesce chunks sharing the same TurnSequence into ONE unified NPC speech bubble/paragraph
	const bool bCanCoalesceSameTurn = (TurnSequence != 0)
		&& (TurnSequence == LastSpeechTurnSequence)
		&& TranscriptRichLines.IsValidIndex(LastSpeechTranscriptLineIndex);
	if (bCanCoalesceSameTurn)
	{
		if (CleanChunk.StartsWith(LastSpeechAccumulatedText))
		{
			LastSpeechAccumulatedText = CleanChunk;
		}
		else if (!LastSpeechAccumulatedText.EndsWith(CleanChunk))
		{
			const bool bNeedsAsciiSpace = !LastSpeechAccumulatedText.IsEmpty()
				&& FChar::IsAlnum(LastSpeechAccumulatedText[LastSpeechAccumulatedText.Len() - 1])
				&& FChar::IsAlnum(CleanChunk[0]);
			if (bNeedsAsciiSpace) LastSpeechAccumulatedText.AppendChar(TEXT(' '));
			LastSpeechAccumulatedText += CleanChunk;
		}
		TranscriptRichLines[LastSpeechTranscriptLineIndex] = FString::Printf(
			TEXT("<Speaker>%s：</> %s"),
			*EscapeRichTextContent(SpeakerName.ToString()),
			*EscapeRichTextContent(LastSpeechAccumulatedText));
		SyncCurrentTranscriptToPersistentCache();
		if (IsValid(ActiveDialogueWidget))
		{
			const FString Combined = BuildDisplayedTranscriptText(TranscriptRichLines, IsNonBlockingDialogueOpen());
			ActiveDialogueWidget->PresentExternalDialogueText(FText::FromString(Combined), false);
		}
	}
	else
	{
		const FString RichLine = FString::Printf(
			TEXT("<Speaker>%s：</> %s"),
			*EscapeRichTextContent(SpeakerName.ToString()),
			*EscapeRichTextContent(CleanChunk));
		LastSpeechTurnSequence = TurnSequence;
		LastSpeechAccumulatedText = CleanChunk;
		if (!TranscriptRichLines.IsEmpty() && TranscriptRichLines.Last() == RichLine)
		{
			LastSpeechTranscriptLineIndex = TranscriptRichLines.Num() - 1;
		}
		else
		{
			AppendTranscriptRichLine(RichLine);
			LastSpeechTranscriptLineIndex = TranscriptRichLines.Num() - 1;
		}
	}
	if (!IsValid(ActiveDialogueWidget)) return;
	RefreshTelemetryFromAgent();

	if (IsNonBlockingDialogueOpen())
	{
		if (AActor* ActiveNPC = CurrentDialogueNPC.Get(); IsValid(ActiveNPC))
		{
			RebuildDynamicQuickReplyOptions(ActiveNPC);
			RenderActiveQuickReplyOptions();
		}
		if (!HasPendingShopOpen())
		{
			const bool bHasEmergency = bCurrentSessionIsSeriousWarning
				|| (ActiveQuickReplyOptions.Num() > 0 && ActiveQuickReplyOptions[0].bIsEmergencyOption);
			ActiveDialogueWidget->SetExternalFooterFeedback(
				NSLOCTEXT("OakhavenTown", "NonBlockingFooterHint", "Shift+滚轮 翻看 | Shift+Enter 发言 | Shift+1~3 选项 | 走开自动结束"),
				bHasEmergency
					? FLinearColor(0.98f, 0.62f, 0.30f, 0.98f)
					: FLinearColor(0.74f, 0.80f, 0.88f, 0.95f));
		}
		return;
	}

	ActiveDialogueWidget->SetExternalFooterFeedback(
		FText::Format(
			NSLOCTEXT("OakhavenTown", "StreamingTurnDeliveredFormat", "已送达第 {0} 轮回应（当前情绪：{1}）。"),
			FText::AsNumber(TurnSequence),
			FormatEmotionLabel(Emotion)),
		ResolveEmotionColor(Emotion));
}

void UCB_EGAPlayerSessionComponent::HandleTargetEmbodimentUpdated(const FEGA_ReplicatedEmbodimentState& EmbodimentState)
{
	RefreshTelemetryFromAgent();
}

void UCB_EGAPlayerSessionComponent::HandleTargetSuggestedOptionsUpdated(
	FName NPCId,
	const TArray<FString>& SuggestedOptions)
{
	(void)NPCId;
	(void)SuggestedOptions;
	if (!IsNonBlockingDialogueOpen()) return;
	AActor* ActiveNPC = CurrentDialogueNPC.Get();
	if (!IsValid(ActiveNPC)) return;

	RebuildDynamicQuickReplyOptions(ActiveNPC);
	RenderActiveQuickReplyOptions();
}

void UCB_EGAPlayerSessionComponent::HandleTargetDialogueSelfEnded(
	FName NPCId,
	AActor* InitiatorActor,
	bool bImmediateUrgent,
	const FString& Reason)
{
	AActor* LocalInitiator = ResolveInitiatorPawnOrActor();
	if (IsValid(InitiatorActor) && InitiatorActor != LocalInitiator && InitiatorActor != GetOwner()) return;

	if (HasDialogueAuthority() && ServerActiveDialogueNPC.IsValid())
	{
		const UEGA_AgentComponent* ServerAgent = ServerActiveDialogueNPC->FindComponentByClass<UEGA_AgentComponent>();
		if (!IsValid(ServerAgent) || ServerAgent->ResolveEffectiveNPCId() == NPCId)
		{
			ServerActiveDialogueNPC.Reset();
		}
	}

	if (!bDialogueUIOpen && !IsValid(ActiveDialogueWidget)) return;

	SyncCurrentTranscriptToPersistentCache();

	if (bImmediateUrgent)
	{
		CancelPendingSelfEndDismiss();
		CloseDialogueUI(/*bNotifyServerConsolidate=*/false);
		return;
	}

	// Preserve scheduled shop handoff if one is already pending.
	if (HasPendingShopOpen()) return;

	CloseInlineFreeTextBar(false);

	if (IsValid(ActiveDialogueWidget))
	{
		const bool bIsRetreatOrFlee = Reason.Contains(TEXT("retreat"), ESearchCase::IgnoreCase)
			|| Reason.Contains(TEXT("flee"), ESearchCase::IgnoreCase)
			|| Reason.Contains(TEXT("MoveTo"), ESearchCase::IgnoreCase);
		ActiveDialogueWidget->SetExternalFooterFeedback(
			bIsRetreatOrFlee
				? NSLOCTEXT("OakhavenTown", "DialogueSelfEndRetreatHint", "对方已结束对话并转身离开（即将自动关闭）...")
				: NSLOCTEXT("OakhavenTown", "DialogueSelfEndPoliteHint", "对方已结束对话（即将自动关闭）..."),
			FLinearColor(0.96f, 0.78f, 0.36f, 0.98f));
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		CloseDialogueUI(/*bNotifyServerConsolidate=*/false);
		return;
	}

	CancelPendingSelfEndDismiss();
	PendingSelfEndTargetNPC = CurrentDialogueNPC;
	bHasPendingSelfEndDismiss = true;
	constexpr float GracefulFarewellBeatSeconds = 1.5f;
	World->GetTimerManager().SetTimer(
		PendingSelfEndDismissTimerHandle,
		this,
		&UCB_EGAPlayerSessionComponent::HandlePendingSelfEndDismissTimerElapsed,
		GracefulFarewellBeatSeconds,
		false);
}

void UCB_EGAPlayerSessionComponent::HandlePendingSelfEndDismissTimerElapsed()
{
	bHasPendingSelfEndDismiss = false;
	AActor* ExpectedNPC = PendingSelfEndTargetNPC.Get();
	PendingSelfEndTargetNPC.Reset();

	if (!bDialogueUIOpen) return;
	if (IsValid(ExpectedNPC) && CurrentDialogueNPC.Get() != ExpectedNPC) return;

	CloseDialogueUI(/*bNotifyServerConsolidate=*/false);
}

void UCB_EGAPlayerSessionComponent::CancelPendingSelfEndDismiss()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingSelfEndDismissTimerHandle);
	}
	PendingSelfEndTargetNPC.Reset();
	bHasPendingSelfEndDismiss = false;
}

void UCB_EGAPlayerSessionComponent::HandleConversationReleaseRequested(
	AActor* SpeakerActor,
	AActor* InterlocutorActor,
	const FString& FinalSpeechText,
	float BubbleHoldSeconds)
{
	if (!IsValid(SpeakerActor)) return;
	if (IsValid(InterlocutorActor) && !DoesActorMatchSessionPlayer(this, InterlocutorActor)) return;
	ReleaseConversationLockKeepBubble(SpeakerActor, InterlocutorActor, FinalSpeechText, BubbleHoldSeconds);
}

void UCB_EGAPlayerSessionComponent::HandleReActStepProgress(
	FName NPCId,
	FGuid ConversationId,
	int32 StepIndex,
	const FString& StatusLabel)
{
	(void)ConversationId;
	if (!bDialogueUIOpen || !CurrentDialogueNPC.IsValid()) return;
	if (!NPCId.IsNone() && ResolveTargetNPCIdForTelemetry(CurrentDialogueNPC.Get()) != NPCId) return;

	int32 PaidCoins = 0;
	int32 RemainingCoins = 0;
	if (ConsumeObservedPlayerGoldPayment(this, PaidCoins, RemainingCoins))
	{
		FText SpeakerName = NSLOCTEXT("OakhavenTown", "DefaultSpeakerNPC", "居民");
		if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(CurrentDialogueNPC.Get()))
		{
			SpeakerName = TownNPC->GetEffectiveDisplayTitle();
		}
		const FString SystemPaymentText = FString::Printf(
			TEXT("[系统] 已支付 %d 金币给 %s（当前余额：%dg）"),
			PaidCoins,
			*SpeakerName.ToString(),
			RemainingCoins);
		AppendTranscriptRichLine(FString::Printf(TEXT("<Info>%s</>"), *EscapeRichTextContent(SystemPaymentText)));
	}

	const FString FriendlyLabel = FormatFriendlyReActStepLabel(StatusLabel);
	ActiveReActThinkingCue = FriendlyLabel.IsEmpty()
		? FString::Printf(TEXT("核实/思索中（第 %d 步）..."), FMath::Max(1, StepIndex))
		: FString::Printf(TEXT("核实/思索中（第 %d 步：%s）..."), FMath::Max(1, StepIndex), *FriendlyLabel);

	// Subtle non-duplicating footer status cue (NEVER pushed into TranscriptRichLines; replaced when final speech arrives).
	if (IsValid(ActiveDialogueWidget) && !HasPendingShopOpen())
	{
		ActiveDialogueWidget->SetExternalFooterFeedback(
			FText::FromString(ActiveReActThinkingCue),
			FLinearColor(0.56f, 0.86f, 0.98f, 0.96f));
	}
}

void UCB_EGAPlayerSessionComponent::HandleSessionStateUpdated(const FEGA_PrivateDialogueSessionState& SessionState)
{
	if (bDialogueUIOpen && CurrentDialogueNPC.IsValid())
	{
		int32 PaidCoins = 0;
		int32 RemainingCoins = 0;
		if (ConsumeObservedPlayerGoldPayment(this, PaidCoins, RemainingCoins))
		{
			FText SpeakerName = NSLOCTEXT("OakhavenTown", "DefaultSpeakerNPC", "居民");
			if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(CurrentDialogueNPC.Get()))
			{
				SpeakerName = TownNPC->GetEffectiveDisplayTitle();
			}
			const FString SystemPaymentText = FString::Printf(
				TEXT("[系统] 已支付 %d 金币给 %s（当前余额：%dg）"),
				PaidCoins,
				*SpeakerName.ToString(),
				RemainingCoins);
			AppendTranscriptRichLine(FString::Printf(TEXT("<Info>%s</>"), *EscapeRichTextContent(SystemPaymentText)));
		}
	}

	if (!IsValid(ActiveDialogueWidget)) return;

	RefreshTelemetryFromAgent();
	if (!SessionState.LastRejectionOrStatusMessage.IsEmpty())
	{
		const FLinearColor Color = SessionState.bIsQuarantinedByActiveNPC
			? FLinearColor(0.95f, 0.38f, 0.34f, 1.0f)
			: FLinearColor(0.76f, 0.84f, 0.94f, 1.0f);
		ActiveDialogueWidget->SetExternalFooterFeedback(
			FText::FromString(SessionState.LastRejectionOrStatusMessage), Color);
	}
}

void UCB_EGAPlayerSessionComponent::HandleExternalOptionSelected(int32 OptionIndex)
{
	if (IsNonBlockingDialogueOpen() || !ActiveQuickReplyOptions.IsEmpty())
	{
		if (HandleNonBlockingQuickOptionKey(OptionIndex)) return;
	}
	if (!CachedQuickPrompts.IsValidIndex(OptionIndex)) return;
	HandleSubmittedUserMessage(CachedQuickPrompts[OptionIndex]);
}

void UCB_EGAPlayerSessionComponent::HandleExternalFreeTextSubmitted(const FString& SubmittedText)
{
	HandleSubmittedUserMessage(SubmittedText);
}

void UCB_EGAPlayerSessionComponent::HandleExternalCloseRequested()
{
	CloseDialogueUI(true);
}

void UCB_EGAPlayerSessionComponent::HandleSubmittedUserMessage(const FString& RawText)
{
	if (!IsValid(ActiveDialogueWidget)) return;

	const FString Trimmed = RawText.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return;

	if (SubmitDialogueMessage(Trimmed))
	{
		PinnedStructuredQuickOptions.Reset();
		PinnedStructuredOptionsNPC.Reset();
		LastSpeechTurnSequence = 0;
		LastSpeechTranscriptLineIndex = INDEX_NONE;
		LastSpeechAccumulatedText.Reset();
		const FString PlayerLine = FString::Printf(
			TEXT("<Info>%s：</> %s"),
			*EscapeRichTextContent(NSLOCTEXT("OakhavenTown", "Speaker_Player", "你").ToString()),
			*EscapeRichTextContent(Trimmed));
		AppendTranscriptRichLine(PlayerLine);
		ActiveDialogueWidget->SetExternalFooterFeedback(
			NSLOCTEXT("OakhavenTown", "Status_NPCThinking", "对方正在思考并回应……"),
			FLinearColor(0.94f, 0.80f, 0.46f, 1.0f));
	}
	else
	{
		const FString Warn = GetLastLocalPreCheckWarning();
		ActiveDialogueWidget->SetExternalFooterFeedback(
			Warn.IsEmpty()
				? NSLOCTEXT("OakhavenTown", "Status_PreCheckRejected", "输入未通过预检，请换一种说法再试。")
				: FText::FromString(Warn),
			FLinearColor(0.95f, 0.42f, 0.36f, 1.0f));
	}
}

void UCB_EGAPlayerSessionComponent::AppendTranscriptRichLine(const FString& RichLine)
{
	if (RichLine.IsEmpty()) return;

	// Deduplicate consecutive identical lines (e.g. L1 warning speech + callout double delivery or repeated theft warning).
	if (!TranscriptRichLines.IsEmpty() && TranscriptRichLines.Last() == RichLine)
	{
		if (IsValid(ActiveDialogueWidget))
		{
			const FString Combined = BuildDisplayedTranscriptText(TranscriptRichLines, IsNonBlockingDialogueOpen());
			ActiveDialogueWidget->PresentExternalDialogueText(FText::FromString(Combined), false);
		}
		return;
	}

	TranscriptRichLines.Add(RichLine);
	if (TranscriptRichLines.Num() > MaxTranscriptHistoryLines)
	{
		const int32 Excess = TranscriptRichLines.Num() - MaxTranscriptHistoryLines;
		TranscriptRichLines.RemoveAt(0, Excess);
		if (LastSpeechTranscriptLineIndex != INDEX_NONE)
		{
			LastSpeechTranscriptLineIndex -= Excess;
			if (LastSpeechTranscriptLineIndex < 0) LastSpeechTranscriptLineIndex = INDEX_NONE;
		}
	}

	SyncCurrentTranscriptToPersistentCache();
	if (IsValid(ActiveDialogueWidget))
	{
		const FString Combined = BuildDisplayedTranscriptText(TranscriptRichLines, IsNonBlockingDialogueOpen());
		ActiveDialogueWidget->PresentExternalDialogueText(FText::FromString(Combined), false);
	}
}

void UCB_EGAPlayerSessionComponent::RefreshTelemetryFromAgent()
{
	if (!IsValid(ActiveDialogueWidget)) return;

	AActor* NPC = CurrentDialogueNPC.Get();
	const UEGA_AgentComponent* AgentComp = IsValid(NPC) ? NPC->FindComponentByClass<UEGA_AgentComponent>() : nullptr;
	if (!IsValid(AgentComp)) return;

	const FEGA_ReplicatedEmbodimentState& Emb = AgentComp->GetReplicatedEmbodiment();
	const FEGA_ReplicatedAttitudeSnapshot& Att = AgentComp->GetReplicatedAttitudeSnapshot();
	const FString StateName = AgentComp->GetActiveStateTreeStateDebugString();
	const FText StatusLine = FText::Format(
		NSLOCTEXT("OakhavenTown", "TelemetryStatusFormat", "情绪：{0} | {1} | 状态：{2} | 敬重 {3} · 恐惧 {4} · 厌恶 {5}"),
		FormatEmotionLabel(Emb.FaceEmotion),
		FormatCognitiveLODLabel(AgentComp->CognitiveLOD),
		FText::FromString(StateName.IsEmpty() ? TEXT("ActiveDialogue") : StateName),
		FText::AsNumber(FMath::RoundToInt(Att.RespectScore)),
		FText::AsNumber(FMath::RoundToInt(Att.FearScore)),
		FText::AsNumber(FMath::RoundToInt(Att.DisgustScore)));

	ActiveDialogueWidget->SetExternalStatusLine(StatusLine, ResolveEmotionColor(Emb.FaceEmotion));

	// Keep conflict Option #1 (Emergency Surrender) dynamically synced in Non-Blocking mode
	if (IsNonBlockingDialogueOpen())
	{
		EEGA_CombatEscalationLevel CurrentLevel = EEGA_CombatEscalationLevel::Peaceful;
		if (const UCB_EGACombatEscalationComponent* CombatComp =
			NPC->FindComponentByClass<UCB_EGACombatEscalationComponent>())
		{
			CurrentLevel = CombatComp->GetCombatEscalationLevel(NPC);
		}
		if (CurrentLevel != LastRenderedEscalationLevel)
		{
			if (IsActiveConflictEscalationLevel(CurrentLevel))
			{
				bCurrentSessionIsSeriousWarning = true;
			}
			else if (IsActiveConflictEscalationLevel(LastRenderedEscalationLevel))
			{
				bCurrentSessionIsSeriousWarning = false;
			}
			RebuildDynamicQuickReplyOptions(NPC);
			RenderActiveQuickReplyOptions();
		}
	}
}

void UCB_EGAPlayerSessionComponent::ApplyDialogueInputMode(bool bOpen)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC) || !PC->IsLocalController()) return;

	if (UCB_InteractionPromptCoordinatorComponent* PromptCoord = PC->FindComponentByClass<UCB_InteractionPromptCoordinatorComponent>())
	{
		PromptCoord->SetSuppressionByTag(CookerBridgeTags::Interaction_Suppression_Dialogue, bOpen);
	}

	if (AC_PlayerController* CookerPC = Cast<AC_PlayerController>(PC))
	{
		CookerPC->SetExternalBlockingUIInputActive(OakhavenEGADialogueBlockingSourceName, bOpen);
		return;
	}

	if (bOpen)
	{
		FInputModeGameAndUI Mode;
		if (IsValid(ActiveDialogueWidget)) Mode.SetWidgetToFocus(ActiveDialogueWidget->TakeWidget());
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
		PC->SetShowMouseCursor(true);
	}
	else
	{
		FInputModeGameOnly Mode;
		PC->SetInputMode(Mode);
		PC->SetShowMouseCursor(false);
	}
}

void UCB_EGAPlayerSessionComponent::ClearDialogueOccupancyOnNPC(AActor* TargetNPC, AActor* ExpectedInterlocutor) const
{
	if (!IsValid(TargetNPC) || !TargetNPC->HasAuthority()) return;
	UCB_EGADialogueInteractableComponent* DialogueInteractable =
		TargetNPC->FindComponentByClass<UCB_EGADialogueInteractableComponent>();
	if (!IsValid(DialogueInteractable)) return;

	AActor* CurrentOccupant = DialogueInteractable->GetReplicatedDialogueInterlocutor();
	if (!IsValid(CurrentOccupant) || CurrentOccupant == ExpectedInterlocutor || CurrentOccupant == GetOwner())
	{
		DialogueInteractable->SetDialogueOccupancyAuthority(false, nullptr);
	}
}

void UCB_EGAPlayerSessionComponent::RebuildDynamicQuickReplyOptions(
	AActor* TargetNPC,
	const TArray<FEGA_QuickReplyOption>* ExplicitOverrideOptions)
{
	ActiveQuickReplyOptions.Reset();

	EEGA_CombatEscalationLevel EscalationLevel = EEGA_CombatEscalationLevel::Peaceful;
	const UCB_EGACombatEscalationComponent* CombatEscalationComp =
		IsValid(TargetNPC) ? TargetNPC->FindComponentByClass<UCB_EGACombatEscalationComponent>() : nullptr;
	if (IsValid(CombatEscalationComp))
	{
		EscalationLevel = CombatEscalationComp->GetCombatEscalationLevel(TargetNPC);
	}
	LastRenderedEscalationLevel = EscalationLevel;

	// Honor bCurrentSessionIsSeriousWarning too so Option #1 Emergency Surrender renders immediately even before EscalationLevel replicates.
	const bool bInActiveConflict = IsActiveConflictEscalationLevel(EscalationLevel) || bCurrentSessionIsSeriousWarning;

	if (bInActiveConflict)
	{
		if (IsValid(CombatEscalationComp))
		{
			CombatEscalationComp->BuildConflictQuickReplyOptions(ActiveQuickReplyOptions);
		}
		if (ActiveQuickReplyOptions.IsEmpty())
		{
			FEGA_QuickReplyOption SurrenderOpt;
			SurrenderOpt.OptionId = FName(TEXT("Surrender"));
			SurrenderOpt.Label = NSLOCTEXT("OakhavenTown", "QuickReply_EmergencySurrender", "[紧急] 投降求饶 / 认罚停手");
			SurrenderOpt.SpokenText = TEXT("我投降！别打了，我愿意认罚停手！");
			SurrenderOpt.bIsEmergencyOption = true;
			SurrenderOpt.bUpgradesToModal = false;
			ActiveQuickReplyOptions.Add(MoveTemp(SurrenderOpt));

			FEGA_QuickReplyOption ExplainOpt;
			ExplainOpt.OptionId = FName(TEXT("Apologize"));
			ExplainOpt.Label = NSLOCTEXT("OakhavenTown", "QuickReply_CalmExplain", "冷静解释");
			ExplainOpt.SpokenText = TEXT("先冷静一下，听我把事情解释清楚！");
			ActiveQuickReplyOptions.Add(MoveTemp(ExplainOpt));

			FEGA_QuickReplyOption ProvokeOpt;
			ProvokeOpt.OptionId = FName(TEXT("Provoke"));
			ProvokeOpt.Label = NSLOCTEXT("OakhavenTown", "QuickReply_RefuseProvoke", "拒绝配合 / 迎战");
			ProvokeOpt.SpokenText = TEXT("休想让我低头，要打就来吧！");
			ActiveQuickReplyOptions.Add(MoveTemp(ProvokeOpt));
		}
		return;
	}

	if (ExplicitOverrideOptions != nullptr && ExplicitOverrideOptions->Num() > 0)
	{
		ActiveQuickReplyOptions = *ExplicitOverrideOptions;
		if (ActiveQuickReplyOptions.Num() > 3) ActiveQuickReplyOptions.SetNum(3);
		return;
	}

	// Pending deferred shop open: expose [Shift+1] instant-open shortcut while speech remains readable
	if (HasPendingShopOpen())
	{
		FEGA_QuickReplyOption OpenShopOpt;
		OpenShopOpt.OptionId = FName(TEXT("OpenPendingShopNow"));
		OpenShopOpt.Label = NSLOCTEXT("OakhavenTown", "QuickReply_OpenPendingShopNow", "立即打开商店");
		OpenShopOpt.SpokenText = FString();
		OpenShopOpt.bIsEmergencyOption = false;
		OpenShopOpt.bUpgradesToModal = false;
		ActiveQuickReplyOptions.Add(MoveTemp(OpenShopOpt));

		FEGA_QuickReplyOption FormalOpt;
		FormalOpt.OptionId = FName(TEXT("FormalTradeOrContract"));
		FormalOpt.Label = NSLOCTEXT("OakhavenTown", "QuickReply_FormalTradeOrContract", "自由交涉 / 买卖 / 委托");
		FormalOpt.SpokenText = FString();
		FormalOpt.bIsEmergencyOption = false;
		FormalOpt.bUpgradesToModal = true;
		ActiveQuickReplyOptions.Add(MoveTemp(FormalOpt));

		FEGA_QuickReplyOption FarewellOpt;
		FarewellOpt.OptionId = FName(TEXT("Farewell"));
		FarewellOpt.Label = NSLOCTEXT("OakhavenTown", "QuickReply_Farewell", "先告辞了");
		FarewellOpt.SpokenText = TEXT("我还有事，先告辞了。");
		FarewellOpt.bIsEmergencyOption = false;
		FarewellOpt.bUpgradesToModal = false;
		ActiveQuickReplyOptions.Add(MoveTemp(FarewellOpt));
		return;
	}

	// Preserve pinned structured quick-reply options (e.g. DirectOffer `SDQ_AcceptQuest:<Guid>` / `SDQ_DeclineQuest:<Guid>`)
	// across Step 2 speech/suggestion arrival until the Player consumes them or submits a new message.
	if (!PinnedStructuredQuickOptions.IsEmpty()
		&& (!PinnedStructuredOptionsNPC.IsValid() || PinnedStructuredOptionsNPC.Get() == TargetNPC))
	{
		ActiveQuickReplyOptions = PinnedStructuredQuickOptions;
		if (ActiveQuickReplyOptions.Num() > 3) ActiveQuickReplyOptions.SetNum(3);
		return;
	}

	// Gather dynamic LLM suggested follow-up options from TargetNPC (Priority 3)
	TArray<FString> DynamicLLMSuggestions;
	if (const UEGA_AgentComponent* TargetAgent = IsValid(TargetNPC) ? TargetNPC->FindComponentByClass<UEGA_AgentComponent>() : nullptr)
	{
		for (const FString& RawSuggestion : TargetAgent->GetLastSuggestedPlayerOptions())
		{
			const FString Trimmed = RawSuggestion.TrimStartAndEnd();
			if (!Trimmed.IsEmpty() && !DynamicLLMSuggestions.Contains(Trimmed))
			{
				DynamicLLMSuggestions.Add(Trimmed);
			}
		}
	}

	// Priority 2: Live CraftOrder commitment with TargetNPC (e.g., Blacksmith Orin)
	FEGA_CommitmentRow OpenCraftOrder;
	bool bHasOpenCraftOrder = false;
	if (IsValid(TargetNPC))
	{
		if (const UCB_EGATownDirectorWorldSubsystem* Director = UCB_EGATownDirectorWorldSubsystem::Get(this))
		{
			const FName PromisorId = ResolveTargetNPCIdForTelemetry(TargetNPC);
			bHasOpenCraftOrder = Director->FindOpenCraftOrderForPlayer(PromisorId, GetOwner(), OpenCraftOrder);
		}
	}

	int32 NextSuggestionIdx = 0;

	// Slot #1 ([Shift+1]): CraftOrder status/claim > LLM dynamic suggestion #1 > Ask about Oakhaven Town news
	if (bHasOpenCraftOrder)
	{
		FEGA_QuickReplyOption OrderOpt;
		if (OpenCraftOrder.Status == EEGA_CommitmentStatus::ReadyToClaim)
		{
			OrderOpt.OptionId = FName(TEXT("ClaimCraftOrder"));
			OrderOpt.Label = FText::FromString(FString::Printf(
				TEXT("询问预定武器情况（已完工·付 %d 金币取货）"),
				OpenCraftOrder.AgreedPrice));
			OrderOpt.SpokenText = FString::Printf(
				TEXT("我来取之前预定的%s，钱已经带够了！"),
				*OpenCraftOrder.ItemId.ToString());
		}
		else
		{
			OrderOpt.OptionId = FName(TEXT("AskCraftOrderStatus"));
			OrderOpt.Label = NSLOCTEXT("OakhavenTown", "QuickReply_AskCraftOrderInProgress", "询问预定武器情况（锻造进行中）");
			OrderOpt.SpokenText = FString::Printf(
				TEXT("我之前预定的%s锻造得怎么样了？什么时候可以取货？"),
				*OpenCraftOrder.ItemId.ToString());
		}
		OrderOpt.bIsEmergencyOption = false;
		OrderOpt.bUpgradesToModal = false;
		ActiveQuickReplyOptions.Add(MoveTemp(OrderOpt));
	}
	else if (DynamicLLMSuggestions.IsValidIndex(NextSuggestionIdx))
	{
		const FString SuggestedText = DynamicLLMSuggestions[NextSuggestionIdx++];
		FEGA_QuickReplyOption DynOpt;
		DynOpt.OptionId = FName(TEXT("DynamicSuggestion_1"));
		DynOpt.Label = FText::FromString(SuggestedText);
		DynOpt.SpokenText = SuggestedText;
		DynOpt.bIsEmergencyOption = false;
		DynOpt.bUpgradesToModal = false;
		ActiveQuickReplyOptions.Add(MoveTemp(DynOpt));
	}
	else
	{
		FEGA_QuickReplyOption NewsOpt;
		NewsOpt.OptionId = FName(TEXT("AskNews"));
		NewsOpt.Label = NSLOCTEXT("OakhavenTown", "QuickReply_AskNews", "问问近况与镇上消息");
		NewsOpt.SpokenText = TEXT("你好，最近橡木镇发生什么新鲜事了吗？");
		NewsOpt.bIsEmergencyOption = false;
		NewsOpt.bUpgradesToModal = false;
		ActiveQuickReplyOptions.Add(MoveTemp(NewsOpt));
	}

	// Slot #2 ([Shift+2]): Always opens the clean pure free-text negotiation modal (zero static buttons, no boilerplate send)
	FEGA_QuickReplyOption FormalOpt;
	FormalOpt.OptionId = FName(TEXT("FormalTradeOrContract"));
	FormalOpt.Label = NSLOCTEXT("OakhavenTown", "QuickReply_FormalTradeOrContract", "自由交涉 / 买卖 / 委托");
	FormalOpt.SpokenText = FString();
	FormalOpt.bIsEmergencyOption = false;
	FormalOpt.bUpgradesToModal = true;
	ActiveQuickReplyOptions.Add(MoveTemp(FormalOpt));

	// Slot #3 ([Shift+3]): Next LLM dynamic suggestion (if any) or Farewell
	if (DynamicLLMSuggestions.IsValidIndex(NextSuggestionIdx))
	{
		const FString SuggestedText = DynamicLLMSuggestions[NextSuggestionIdx++];
		FEGA_QuickReplyOption DynOpt2;
		DynOpt2.OptionId = FName(TEXT("DynamicSuggestion_2"));
		DynOpt2.Label = FText::FromString(SuggestedText);
		DynOpt2.SpokenText = SuggestedText;
		DynOpt2.bIsEmergencyOption = false;
		DynOpt2.bUpgradesToModal = false;
		ActiveQuickReplyOptions.Add(MoveTemp(DynOpt2));
	}
	else
	{
		FEGA_QuickReplyOption FarewellOpt;
		FarewellOpt.OptionId = FName(TEXT("Farewell"));
		FarewellOpt.Label = NSLOCTEXT("OakhavenTown", "QuickReply_Farewell", "先告辞了");
		FarewellOpt.SpokenText = TEXT("我还有事，先告辞了。");
		FarewellOpt.bIsEmergencyOption = false;
		FarewellOpt.bUpgradesToModal = false;
		ActiveQuickReplyOptions.Add(MoveTemp(FarewellOpt));
	}
}

void UCB_EGAPlayerSessionComponent::RenderActiveQuickReplyOptions()
{
	if (!IsValid(ActiveDialogueWidget)) return;

	TArray<FText> OptionLabels;
	OptionLabels.Reserve(ActiveQuickReplyOptions.Num());
	for (int32 Index = 0; Index < ActiveQuickReplyOptions.Num(); ++Index)
	{
		OptionLabels.Add(FText::FromString(FString::Printf(
			TEXT("[Shift+%d] %s"),
			Index + 1,
			*ActiveQuickReplyOptions[Index].Label.ToString())));
	}
	ActiveDialogueWidget->SetExternalOptions(OptionLabels);

	if (HasPendingShopOpen())
	{
		ActiveDialogueWidget->SetExternalFooterFeedback(
			FText::FromString(FString::Printf(
				TEXT("[Shift+1] 立即打开商店（%.1f秒后自动打开）  |  [Shift+Enter] 自由输入  |  走开自动结束"),
				GetPendingShopRemainingSeconds())),
			FLinearColor(0.95f, 0.84f, 0.45f, 0.98f));
		return;
	}

	if (!ActiveDialogueOptionPromptHint.IsEmpty())
	{
		ActiveDialogueWidget->SetExternalFooterFeedback(
			FText::FromString(ActiveDialogueOptionPromptHint),
			bForcedInterrogationActive
				? FLinearColor(0.98f, 0.56f, 0.30f, 0.98f)
				: FLinearColor(0.76f, 0.86f, 0.96f, 0.96f));
		return;
	}

	const bool bHasEmergency = ActiveQuickReplyOptions.Num() > 0 && ActiveQuickReplyOptions[0].bIsEmergencyOption;
	ActiveDialogueWidget->SetExternalFooterFeedback(
		NSLOCTEXT("OakhavenTown", "NonBlockingFooterHint", "Shift+滚轮 翻看 | Shift+Enter 发言 | Shift+1~3 选项 | 走开自动结束"),
		bHasEmergency
			? FLinearColor(0.98f, 0.62f, 0.30f, 0.98f)
			: FLinearColor(0.74f, 0.80f, 0.88f, 0.95f));
}

void UCB_EGAPlayerSessionComponent::StartBreakDistanceCheckTimer()
{
	UWorld* World = GetWorld();
	if (!IsValid(World)) return;

	World->GetTimerManager().SetTimer(
		BreakDistanceCheckTimerHandle,
		this,
		&UCB_EGAPlayerSessionComponent::HandleBreakDistanceCheckTick,
		BreakDistanceCheckIntervalSeconds,
		true);
}

void UCB_EGAPlayerSessionComponent::StopBreakDistanceCheckTimer()
{
	UWorld* World = GetWorld();
	if (!IsValid(World)) return;

	World->GetTimerManager().ClearTimer(BreakDistanceCheckTimerHandle);
}

void UCB_EGAPlayerSessionComponent::HandleBreakDistanceCheckTick()
{
	if (!IsNonBlockingDialogueOpen())
	{
		StopBreakDistanceCheckTimer();
		return;
	}

	AActor* TargetNPC = CurrentDialogueNPC.Get();
	if (!IsValid(TargetNPC))
	{
		CloseDialogueUI(false);
		return;
	}

	// Emit immediate visual confirmation if a replicated gold payment occurred during dialogue (supports multiplayer OnRep_Money).
	int32 PaidCoins = 0;
	int32 RemainingCoins = 0;
	if (ConsumeObservedPlayerGoldPayment(this, PaidCoins, RemainingCoins))
	{
		FText SpeakerName = NSLOCTEXT("OakhavenTown", "DefaultSpeakerNPC", "居民");
		if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(TargetNPC))
		{
			SpeakerName = TownNPC->GetEffectiveDisplayTitle();
		}
		const FString SystemPaymentText = FString::Printf(
			TEXT("[系统] 已支付 %d 金币给 %s（当前余额：%dg）"),
			PaidCoins,
			*SpeakerName.ToString(),
			RemainingCoins);
		AppendTranscriptRichLine(FString::Printf(TEXT("<Info>%s</>"), *EscapeRichTextContent(SystemPaymentText)));
	}

	// Sync dynamic conflict options if escalation level replicated while walking
	if (const UCB_EGACombatEscalationComponent* CombatComp =
		TargetNPC->FindComponentByClass<UCB_EGACombatEscalationComponent>())
	{
		const EEGA_CombatEscalationLevel CurrentLevel = CombatComp->GetCombatEscalationLevel(TargetNPC);
		if (CurrentLevel != LastRenderedEscalationLevel)
		{
			if (IsActiveConflictEscalationLevel(CurrentLevel))
			{
				bCurrentSessionIsSeriousWarning = true;
			}
			else if (IsActiveConflictEscalationLevel(LastRenderedEscalationLevel))
			{
				bCurrentSessionIsSeriousWarning = false;
			}
			RebuildDynamicQuickReplyOptions(TargetNPC);
			RenderActiveQuickReplyOptions();
		}
	}

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	AActor* PlayerActor = IsValid(PC)
		? (IsValid(PC->GetPawn()) ? Cast<AActor>(PC->GetPawn()) : Cast<AActor>(PC))
		: nullptr;
	if (!IsValid(PlayerActor)) return;

	const UWorld* World = GetWorld();
	if (bCurrentSessionIsSeriousWarning && World && (World->GetTimeSeconds() - NonBlockingSessionOpenedWorldSeconds) < 1.5) return;

	const float DistanceCm = FVector::Dist(PlayerActor->GetActorLocation(), TargetNPC->GetActorLocation());
	const float EffectiveBreakDistCm = (ActiveSessionBreakDistanceOverrideCm >= 150.0f)
		? ActiveSessionBreakDistanceOverrideCm
		: FMath::Max(150.0f, NonBlockingBreakDistanceCm);
	if (DistanceCm <= EffectiveBreakDistCm) return;

	bool bWasSerious = bCurrentSessionIsSeriousWarning;
	if (!bWasSerious)
	{
		if (const UCB_EGACombatEscalationComponent* CombatComp =
			TargetNPC->FindComponentByClass<UCB_EGACombatEscalationComponent>())
		{
			bWasSerious = (CombatComp->GetCombatEscalationLevel(TargetNPC) == EEGA_CombatEscalationLevel::L1_VerbalWarning);
		}
	}

	CloseDialogueUI(/*bNotifyServerConsolidate=*/false);
	Server_NotifyWalkedOutOfNonBlockingDialogue(TargetNPC, bWasSerious);
}

void UCB_EGAPlayerSessionComponent::OpenInlineFreeTextBar()
{
	if (bInlineFreeTextOpen || !IsNonBlockingDialogueOpen()) return;

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC) || !PC->IsLocalController()) return;

	UGameViewportClient* ViewportClient = GEngine ? GEngine->GameViewport : nullptr;
	if (!ViewportClient) return;

	TWeakObjectPtr<UCB_EGAPlayerSessionComponent> WeakThis(this);
	TSharedRef<SWidget> InlineBarOverlay =
		SNew(SOverlay)
		.Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Bottom)
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 44.0f))
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.05f, 0.07f, 0.11f, 0.94f))
			.Padding(FMargin(14.0f, 10.0f))
			[
				SNew(SBox)
				.MinDesiredWidth(560.0f)
				.MaxDesiredWidth(720.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 10.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(NSLOCTEXT("OakhavenTown", "InlineFreeTextPrefix", "自由发言:"))
						.ColorAndOpacity(FLinearColor(0.95f, 0.80f, 0.44f, 1.0f))
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SAssignNew(InlineFreeTextBox, SEditableTextBox)
						.HintText(NSLOCTEXT("OakhavenTown", "InlineFreeTextHint", "输入你想对居民说的话（Enter 发送，空输入或 Esc 返回移动）..."))
						.ClearKeyboardFocusOnCommit(true)
						.RevertTextOnEscape(true)
						.OnTextCommitted_Lambda([WeakThis](const FText& CommittedText, ETextCommit::Type CommitMethod)
						{
							if (UCB_EGAPlayerSessionComponent* StrongThis = WeakThis.Get())
							{
								StrongThis->HandleInlineFreeTextCommitted(CommittedText, CommitMethod);
							}
						})
						.OnKeyDownHandler_Lambda([WeakThis](const FGeometry&, const FKeyEvent& InKeyEvent) -> FReply
						{
							if (InKeyEvent.GetKey() == EKeys::Escape)
							{
								if (UCB_EGAPlayerSessionComponent* StrongThis = WeakThis.Get())
								{
									StrongThis->CloseInlineFreeTextBar(true);
								}
								return FReply::Handled();
							}
							return FReply::Unhandled();
						})
					]
				]
			]
		];

	InlineFreeTextWrapper = InlineBarOverlay;
	ViewportClient->AddViewportWidgetContent(InlineFreeTextWrapper.ToSharedRef(), 120);
	bInlineFreeTextOpen = true;

	FInputModeGameAndUI Mode;
	if (InlineFreeTextBox.IsValid()) Mode.SetWidgetToFocus(InlineFreeTextBox);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	Mode.SetHideCursorDuringCapture(false);
	PC->SetInputMode(Mode);

	if (FSlateApplication::IsInitialized() && InlineFreeTextBox.IsValid())
	{
		FSlateApplication::Get().SetKeyboardFocus(InlineFreeTextBox, EFocusCause::SetDirectly);
	}
}

void UCB_EGAPlayerSessionComponent::HandleInlineFreeTextCommitted(
	const FText& SubmittedText,
	ETextCommit::Type CommitMethod)
{
	if (!bInlineFreeTextOpen) return;

	if (CommitMethod == ETextCommit::OnEnter)
	{
		const FString Trimmed = SubmittedText.ToString().TrimStartAndEnd();
		CloseInlineFreeTextBar(/*bRestoreGameInputMode=*/true);
		if (!Trimmed.IsEmpty()) HandleSubmittedUserMessage(Trimmed);
		return;
	}

	if (CommitMethod == ETextCommit::OnCleared || CommitMethod == ETextCommit::OnUserMovedFocus)
	{
		CloseInlineFreeTextBar(/*bRestoreGameInputMode=*/true);
	}
}

void UCB_EGAPlayerSessionComponent::ConfigureBlockingModalWidget(
	USDQ_DialogueWidget* Widget,
	AActor* TargetNPC,
	bool bPreserveExistingTranscript,
	FName UpgradeReasonTag)
{
	if (!IsValid(Widget) || !IsValid(TargetNPC)) return;

	FText NPCName;
	FText NPCRole;
	FLinearColor AccentColor;
	ResolveNPCPresentationMeta(TargetNPC, NPCName, NPCRole, AccentColor);

	CachedQuickPrompts.Reset();

	Widget->AddToViewport(60);
	Widget->BeginExternalDialogueSession(NPCName, NPCRole, /*bEnableFreeTextInput=*/true);
	Widget->SetExternalHeaderInfo(NPCName, NPCRole, AccentColor);
	Widget->SetExternalFreeTextHint(
		NSLOCTEXT("OakhavenTown", "InputHint", "直接输入你想对居民说的话（回车发送，Esc 结束对话）..."));

	// Option #2 modal is a pure free-text dialog with zero static option buttons
	Widget->SetExternalOptions(TArray<FText>());

	ExternalOptionSelectedHandle = Widget->OnExternalOptionSelected.AddUObject(
		this, &UCB_EGAPlayerSessionComponent::HandleExternalOptionSelected);
	ExternalFreeTextSubmittedHandle = Widget->OnExternalFreeTextSubmitted.AddUObject(
		this, &UCB_EGAPlayerSessionComponent::HandleExternalFreeTextSubmitted);
	ExternalCloseRequestedHandle = Widget->OnExternalCloseRequested.AddUObject(
		this, &UCB_EGAPlayerSessionComponent::HandleExternalCloseRequested);

	if (bPreserveExistingTranscript)
	{
		if (!UpgradeReasonTag.IsNone())
		{
			AppendTranscriptRichLine(FString::Printf(
				TEXT("<Muted>[系统] 已切换至纯净自由交涉模式（%s），直接输入即可与 %s 交谈。</>"),
				*EscapeRichTextContent(UpgradeReasonTag.ToString()),
				*EscapeRichTextContent(NPCName.ToString())));
		}
		else if (!TranscriptRichLines.IsEmpty())
		{
			const FString Combined = BuildDisplayedTranscriptText(TranscriptRichLines, /*bIsNonBlocking=*/false);
			Widget->PresentExternalDialogueText(FText::FromString(Combined), false);
		}
	}
	else
	{
		RestorePersistentTranscriptForNPC(TargetNPC);
		if (TranscriptRichLines.IsEmpty())
		{
			const FString IntroLine = FString::Printf(
				TEXT("<Muted>[系统] 已接入与 %s 的自由对话通道，请在下方直接输入内容（Esc 关闭）。</>"),
				*EscapeRichTextContent(NPCName.ToString()));
			AppendTranscriptRichLine(IntroLine);
		}
		else
		{
			const FString Combined = BuildDisplayedTranscriptText(TranscriptRichLines, /*bIsNonBlocking=*/false);
			Widget->PresentExternalDialogueText(FText::FromString(Combined), false);
		}
	}

	RefreshTelemetryFromAgent();
	Widget->SetExternalFooterFeedback(
		NSLOCTEXT("OakhavenTown", "DefaultFooter", "支持流式对话与 Hippocampus 离场记忆固化（Esc 关闭）"),
		FLinearColor(0.68f, 0.72f, 0.78f, 0.95f));
}

UCB_EGAPlayerSessionComponent* UCB_EGAPlayerSessionComponent::ResolveTargetPlayerSessionComponent(AActor* TargetPlayer)
{
	if (!IsValid(TargetPlayer)) return this;
	if (TargetPlayer == GetOwner()) return this;

	if (APlayerController* OwnerPC = Cast<APlayerController>(GetOwner()))
	{
		if (OwnerPC->GetPawn() == TargetPlayer) return this;
	}

	if (APlayerController* TargetPC = Cast<APlayerController>(TargetPlayer))
	{
		return TargetPC->FindComponentByClass<UCB_EGAPlayerSessionComponent>();
	}

	if (APawn* TargetPawn = Cast<APawn>(TargetPlayer))
	{
		if (APlayerController* TargetPC = Cast<APlayerController>(TargetPawn->GetController()))
		{
			return TargetPC->FindComponentByClass<UCB_EGAPlayerSessionComponent>();
		}
	}

	return nullptr;
}
