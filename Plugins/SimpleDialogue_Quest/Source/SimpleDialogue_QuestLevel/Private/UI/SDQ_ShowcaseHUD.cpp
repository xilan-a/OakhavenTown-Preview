// Copyright @Xilan

#include "UI/SDQ_ShowcaseHUD.h"
#include "Actors/SDQ_ShowcaseNPC.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/SDQ_ShowcaseCharacter.h"
#include "Framework/SDQ_ShowcasePlayerController.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"
#include "Utils/SDQ_ShowcaseFontUtils.h"

ASDQ_ShowcaseHUD::ASDQ_ShowcaseHUD()
{
}

void ASDQ_ShowcaseHUD::AddShowcaseMessage(const FString& Message, const FLinearColor& Color, float Duration)
{
	if (Message.IsEmpty()) return;

	FSDQ_ShowcaseHUDMessage Entry;
	Entry.Text = Message;
	Entry.Color = Color;
	Entry.RemainingTime = FMath::Max(0.5f, Duration);
	ActiveMessages.Add(MoveTemp(Entry));

	constexpr int32 MaxMessages = 6;
	if (ActiveMessages.Num() > MaxMessages)
	{
		ActiveMessages.RemoveAt(0, ActiveMessages.Num() - MaxMessages);
	}
}

void ASDQ_ShowcaseHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas) return;

	DrawCrosshair();
	DrawInteractionPrompt();
	DrawControlsGuide();
	DrawShowcaseMessages();
	if (bShowTelemetry) DrawTelemetryPanel();
}

void ASDQ_ShowcaseHUD::DrawHUDText(const FString& Text, FLinearColor TextColor, float ScreenX, float ScreenY, float Scale)
{
	UFont* ChineseFont = FSDQ_ShowcaseFontUtils::GetChineseFont();
	DrawText(Text, TextColor, ScreenX, ScreenY, ChineseFont, Scale);
}

void ASDQ_ShowcaseHUD::DrawCrosshair()
{
	const float CenterX = Canvas->SizeX * 0.5f;
	const float CenterY = Canvas->SizeY * 0.5f;
	const FLinearColor CrossColor(1.f, 1.f, 1.f, 0.7f);

	DrawLine(CenterX - 6.f, CenterY, CenterX + 6.f, CenterY, CrossColor, 1.5f);
	DrawLine(CenterX, CenterY - 6.f, CenterX, CenterY + 6.f, CrossColor, 1.5f);
}

void ASDQ_ShowcaseHUD::DrawInteractionPrompt()
{
	ASDQ_ShowcasePlayerController* PC = Cast<ASDQ_ShowcasePlayerController>(GetOwningPlayerController());
	if (!PC || PC->IsInteractionPromptSuppressed()) return;

	ASDQ_ShowcaseCharacter* Char = Cast<ASDQ_ShowcaseCharacter>(PC->GetPawn());
	if (!Char || !Char->HasInteractableTarget()) return;

	const FString PromptStr = Char->GetInteractableHint().ToString();
	UFont* ChineseFont = FSDQ_ShowcaseFontUtils::GetChineseFont();
	const float TextScale = 1.15f;
	float TextW = 0.f;
	float TextH = 0.f;
	GetTextSize(PromptStr, TextW, TextH, ChineseFont, TextScale);

	const float BoxW = FMath::Max(200.f, TextW + 44.f);
	const float BoxH = FMath::Max(30.f, TextH + 12.f);
	const float CenterX = Canvas->SizeX * 0.5f;
	const float PosY = Canvas->SizeY * 0.62f;

	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.68f), CenterX - BoxW * 0.5f, PosY - 6.f, BoxW, BoxH);
	DrawHUDText(PromptStr, FLinearColor::Yellow, CenterX - TextW * 0.5f, PosY, TextScale);
}

void ASDQ_ShowcaseHUD::DrawControlsGuide()
{
	const float PosX = 20.f;
	const float PosY = 20.f;

	DrawRect(FLinearColor(0.02f, 0.05f, 0.1f, 0.65f), PosX - 8.f, PosY - 8.f, 320.f, 180.f);

	DrawHUDText(TEXT("【SDQ Proving Ground 操作指南】"), FLinearColor(0.2f, 0.8f, 1.f), PosX, PosY, 1.1f);
	DrawHUDText(TEXT("• WASD / 空格 / 鼠标 : 角色移动与视角"), FLinearColor::White, PosX, PosY + 24.f);
	DrawHUDText(TEXT("• [E] : 常规交互 (320cm 内射线)"), FLinearColor::White, PosX, PosY + 44.f);
	DrawHUDText(TEXT("• [G] : QA 超远交互 (1000cm 测 500cm 拦截)"), FLinearColor(1.f, 0.8f, 0.2f), PosX, PosY + 64.f);
	DrawHUDText(TEXT("• [1]~[4] : 非阻塞随行分支快捷选项"), FLinearColor::White, PosX, PosY + 84.f);
	DrawHUDText(TEXT("• [J] : 开启/关闭任务日志面板"), FLinearColor::White, PosX, PosY + 104.f);
	DrawHUDText(TEXT("• [F5] : 快速保存 | [F9] : 快速读取"), FLinearColor::White, PosX, PosY + 124.f);
	DrawHUDText(TEXT("• [Tab] : 折叠/展开右侧 QA 遥测看板"), FLinearColor(0.7f, 1.f, 0.7f), PosX, PosY + 144.f);
}

void ASDQ_ShowcaseHUD::DrawShowcaseMessages()
{
	if (ActiveMessages.IsEmpty()) return;

	const float Delta = FMath::Max(0.f, RenderDelta);
	for (int32 i = ActiveMessages.Num() - 1; i >= 0; --i)
	{
		ActiveMessages[i].RemainingTime -= Delta;
		if (ActiveMessages[i].RemainingTime <= 0.f)
		{
			ActiveMessages.RemoveAt(i);
		}
	}
	if (ActiveMessages.IsEmpty()) return;

	UFont* ChineseFont = FSDQ_ShowcaseFontUtils::GetChineseFont();
	const float Scale = 1.05f;
	const float CenterX = Canvas->SizeX * 0.5f;
	float CurrentY = 20.f;

	for (const FSDQ_ShowcaseHUDMessage& Msg : ActiveMessages)
	{
		float TextW = 0.f;
		float TextH = 0.f;
		GetTextSize(Msg.Text, TextW, TextH, ChineseFont, Scale);

		const float BoxW = FMath::Max(260.f, TextW + 32.f);
		const float BoxH = FMath::Max(26.f, TextH + 10.f);
		const float Alpha = FMath::Clamp(Msg.RemainingTime / 0.6f, 0.15f, 1.0f);

		DrawRect(FLinearColor(0.01f, 0.02f, 0.05f, 0.78f * Alpha), CenterX - BoxW * 0.5f, CurrentY - 4.f, BoxW, BoxH);
		FLinearColor DrawCol = Msg.Color;
		DrawCol.A *= Alpha;
		DrawHUDText(Msg.Text, DrawCol, CenterX - TextW * 0.5f, CurrentY, Scale);
		CurrentY += BoxH + 6.f;
	}
}

USDQ_DialogueComponent* ASDQ_ShowcaseHUD::ResolveActiveDialogueComponentForHUD(USDQ_PlayerQuestComponent* PQC) const
{
	if (PQC)
	{
		if (USDQ_DialogueComponent* AuthComp = PQC->GetActiveDialogueComponent()) return AuthComp;
	}

	// NM_Client 上服务端 ActiveDialogueSession 不复制，回退查询本地活跃 DialogueComponent
	if (ASDQ_ShowcasePlayerController* ShowcasePC = Cast<ASDQ_ShowcasePlayerController>(GetOwningPlayerController()))
	{
		if (USDQ_DialogueComponent* NonBlockingComp = ShowcasePC->GetActiveNonBlockingDialogueComponent())
		{
			if (NonBlockingComp->HasActiveDialogue()) return NonBlockingComp;
		}
	}

	UWorld* World = GetWorld();
	if (!World) return nullptr;

	for (TActorIterator<ASDQ_ShowcaseNPC> It(World); It; ++It)
	{
		USDQ_DialogueComponent* DC = It->GetDialogueComponent();
		if (IsValid(DC) && DC->HasActiveDialogue()) return DC;
	}
	return nullptr;
}

void ASDQ_ShowcaseHUD::DrawTelemetryPanel()
{
	APlayerController* PC = GetOwningPlayerController();
	if (!PC) return;

	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(PC);
	ASDQ_ShowcaseCharacter* Char = Cast<ASDQ_ShowcaseCharacter>(PC->GetPawn());
	UWorld* World = GetWorld();
	USDQ_WorldQuestComponent* WQC = nullptr;
	if (World && World->GetGameState())
	{
		WQC = World->GetGameState()->FindComponentByClass<USDQ_WorldQuestComponent>();
	}

	const float PanelWidth = 460.f;
	const float PanelHeight = 560.f;
	const float PosX = Canvas->SizeX - PanelWidth - 20.f;
	const float PosY = 20.f;

	DrawRect(FLinearColor(0.01f, 0.02f, 0.04f, 0.82f), PosX - 10.f, PosY - 10.f, PanelWidth + 20.f, PanelHeight + 20.f);

	float CurrentY = PosY;
	DrawHUDText(TEXT("=== [QA 实时状态监控面板 (Telemetry)] ==="), FLinearColor(0.f, 1.f, 0.8f), PosX, CurrentY, 1.15f);
	CurrentY += 26.f;

	// 1. 会话与对话状态
	if (PQC || (World && World->GetNetMode() == NM_Client))
	{
		USDQ_DialogueComponent* Comp = ResolveActiveDialogueComponentForHUD(PQC);
		const FString SessionGuidStr = Comp ? Comp->GetCurrentDialogueSessionGuid().ToString(EGuidFormats::Short) : TEXT("无会话");
		const FString DialogueName = (Comp && Comp->GetCurrentDialogue()) ? Comp->GetCurrentDialogue()->GetName() : TEXT("None");
		const FString NodeID = Comp ? Comp->GetCurrentNodeID().ToString() : TEXT("None");
		const bool bPaused = Comp ? Comp->IsDialoguePaused() : false;

		float NPCDistance = 0.f;
		AActor* Speaker = PQC ? PQC->GetActiveDialogueSpeaker() : nullptr;
		if (!Speaker && Comp) Speaker = Comp->GetOwner();
		if (Speaker && Char) NPCDistance = FVector::Dist(Char->GetActorLocation(), Speaker->GetActorLocation());

		DrawHUDText(TEXT("1. 当前会话 (Dialogue Session):"), FLinearColor(1.f, 0.85f, 0.3f), PosX, CurrentY);
		CurrentY += 18.f;
		DrawHUDText(FString::Printf(TEXT("   会话: %s | 对话资产: %s"), *SessionGuidStr, *DialogueName), FLinearColor::White, PosX, CurrentY);
		CurrentY += 16.f;
		DrawHUDText(FString::Printf(TEXT("   当前节点: %s | 暂停: %s | 距NPC: %.1f cm"), *NodeID, bPaused ? TEXT("TRUE") : TEXT("False"), NPCDistance), FLinearColor::White, PosX, CurrentY);
		CurrentY += 22.f;
	}

	// 2. 玩家经济与背包
	if (Char)
	{
		DrawHUDText(TEXT("2. 玩家经济与背包 (Economy & Inventory):"), FLinearColor(1.f, 0.85f, 0.3f), PosX, CurrentY);
		CurrentY += 18.f;
		DrawHUDText(FString::Printf(TEXT("   金币: %lld | 满背包锁定模拟: [%s]"), Char->GetCurrentMoney(), Char->IsSimulateInventoryFull() ? TEXT("ON (拦截发放)") : TEXT("OFF")), FLinearColor::White, PosX, CurrentY);
		CurrentY += 16.f;

		FString ItemsStr = TEXT("   持有物品: ");
		const auto& Items = Char->GetInventoryItems();
		if (Items.IsEmpty()) ItemsStr += TEXT("无");
		else
		{
			for (const auto& Entry : Items)
			{
				ItemsStr += FString::Printf(TEXT("[%s x%d] "), *Entry.ItemTag.ToString(), Entry.Quantity);
			}
		}
		DrawHUDText(ItemsStr, FLinearColor(0.8f, 0.9f, 1.f), PosX, CurrentY);
		CurrentY += 22.f;
	}

	// 3. 好感度
	if (PQC)
	{
		DrawHUDText(TEXT("3. NPC 好感度 (NPCRelationships):"), FLinearColor(1.f, 0.85f, 0.3f), PosX, CurrentY);
		CurrentY += 18.f;

		FString RelStr = TEXT("   ");
		const TMap<FGameplayTag, int32> Relationships = PQC->GetAllRelationships();
		if (Relationships.IsEmpty()) RelStr += TEXT("暂无好感记录");
		else
		{
			for (const auto& Pair : Relationships)
			{
				RelStr += FString::Printf(TEXT("%s: %d | "), *Pair.Key.ToString(), Pair.Value);
			}
		}
		DrawHUDText(RelStr, FLinearColor::White, PosX, CurrentY);
		CurrentY += 22.f;
	}

	// 4. 叙事黑板
	if (PQC)
	{
		DrawHUDText(TEXT("4. 叙事黑板 (Narrative Blackboard):"), FLinearColor(1.f, 0.85f, 0.3f), PosX, CurrentY);
		CurrentY += 18.f;

		FString PFlags = TEXT("   [个人Flags]: ");
		for (const FGameplayTag& F : PQC->GetNarrativeFlags()) PFlags += FString::Printf(TEXT("%s "), *F.ToString());
		DrawHUDText(PFlags, FLinearColor(0.7f, 1.f, 0.7f), PosX, CurrentY);
		CurrentY += 16.f;

		FString PInts = TEXT("   [个人Ints]: ");
		for (const FSDQ_NarrativeIntEntry& I : PQC->GetNarrativeInts()) PInts += FString::Printf(TEXT("%s=%d "), *I.IntTag.ToString(), I.Value);
		DrawHUDText(PInts, FLinearColor(0.7f, 1.f, 0.7f), PosX, CurrentY);
		CurrentY += 16.f;

		if (WQC)
		{
			FString WFlags = TEXT("   [世界Flags]: ");
			for (const FGameplayTag& F : WQC->GetNarrativeFlags()) WFlags += FString::Printf(TEXT("%s "), *F.ToString());
			DrawHUDText(WFlags, FLinearColor(1.f, 0.7f, 0.5f), PosX, CurrentY);
			CurrentY += 16.f;

			FString WInts = TEXT("   [世界Ints]: ");
			for (const FSDQ_NarrativeIntEntry& I : WQC->GetNarrativeInts()) WInts += FString::Printf(TEXT("%s=%d "), *I.IntTag.ToString(), I.Value);
			DrawHUDText(WInts, FLinearColor(1.f, 0.7f, 0.5f), PosX, CurrentY);
			CurrentY += 16.f;
		}
		CurrentY += 6.f;
	}

	// 5. 对话记忆库
	if (PQC)
	{
		DrawHUDText(TEXT("5. 对话与选项记忆库 (Played / Read Memory):"), FLinearColor(1.f, 0.85f, 0.3f), PosX, CurrentY);
		CurrentY += 18.f;
		DrawHUDText(FString::Printf(TEXT("   已读对话数量: %d | 已读选项 GUID 数量: %d"),
			PQC->GetPlayedDialogueGuids().Num(), PQC->GetReadOptionGuids().Num()), FLinearColor::White, PosX, CurrentY);
		CurrentY += 20.f;
	}

	// 6. 任务限时倒计时
	float RemTime = 0.0f;
	if (PQC)
	{
		if (PQC->TrackedQuest)
		{
			RemTime = PQC->GetRemainingStageTimeSeconds(PQC->TrackedQuest);
		}
		if (RemTime <= 0.0f)
		{
			for (const FSDQ_QuestStateEntry& Entry : PQC->GetActiveQuests())
			{
				if (Entry.StageDeadlineServerTime > 0.0)
				{
					RemTime = SDQ_ComputeQuestRemainingTimeSeconds(
						Entry.StageDeadlineServerTime,
						PQC->GetServerQuestTimeSeconds());
					if (RemTime > 0.0f) break;
				}
				const float Time = PQC->GetRemainingStageTimeSeconds(Entry.GetQuestAsset());
				if (Time > 0.0f)
				{
					RemTime = Time;
					break;
				}
			}
		}
		if (RemTime <= 0.0f)
		{
			RemTime = PQC->GetRemainingStageTimeSeconds(nullptr);
		}
	}
	if (RemTime <= 0.0f && WQC)
	{
		RemTime = WQC->GetRemainingStageTimeSeconds(nullptr);
	}
	if (RemTime > 0.f)
	{
		DrawHUDText(FString::Printf(TEXT("⏳ 追踪任务阶段剩余时间: %.1f 秒"), RemTime), FLinearColor(1.f, 0.3f, 0.3f), PosX, CurrentY, 1.1f);
	}
}
