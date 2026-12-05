// Copyright @Xilan

#include "UI/SDQ_QuestTrackerWidget.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Components/TextBlock.h"
#include "Data/SDQ_QuestAsset.h"
#include "Modules/SDQ_QuestObjective.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Solvers/SDQ_QuestMapBridge.h"
#include "Types/SDQ_NarrativeTypes.h"
#include "TimerManager.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"

void USDQ_QuestTrackerWidget::NativeConstruct()
{
	Super::NativeConstruct();
	ClearTracker();

	if (bAutoAnchorInViewport)
	{
		SetAnchorsInViewport(FAnchors(1.f, 0.f));
		SetAlignmentInViewport(FVector2D(1.f, 0.f));

		if (WidgetTree && WidgetTree->RootWidget)
		{
			if (UCanvasPanel* RootCanvas = Cast<UCanvasPanel>(WidgetTree->RootWidget))
			{
				for (UWidget* Child : RootCanvas->GetAllChildren())
				{
					if (!Child) continue;
					if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Child->Slot))
					{
						const FAnchors Anchors = CanvasSlot->GetAnchors();
						if (Anchors.Minimum.X <= 0.05f && Anchors.Maximum.X >= 0.95f &&
							Anchors.Minimum.Y <= 0.05f && Anchors.Maximum.Y >= 0.95f)
						{
							CanvasSlot->SetAnchors(FAnchors(1.f, 0.f));
							CanvasSlot->SetAlignment(FVector2D(1.f, 0.f));
							CanvasSlot->SetPosition(FVector2D(-28.f, 28.f));
							CanvasSlot->SetAutoSize(true);
						}
					}
				}
			}
		}
	}

	TryBindToPlayerQuestComponent();
	TryBindToWorldQuestComponent();
}

void USDQ_QuestTrackerWidget::NativeDestruct()
{
	UnbindFromPlayerQuestComponent();
	UnbindFromWorldQuestComponent();

	if (UWorld* World = GetWorld())
	{
		FTimerManager& TimerManager = World->GetTimerManager();
		TimerManager.ClearTimer(PQCBindRetryTimerHandle);
		TimerManager.ClearTimer(WQCBindRetryTimerHandle);
		TimerManager.ClearTimer(TrackerCountdownTimerHandle);
	}

	Super::NativeDestruct();
}

void USDQ_QuestTrackerWidget::TryBindToPlayerQuestComponent()
{
	APlayerController* PC = GetOwningPlayer();
	USDQ_PlayerQuestComponent* PQC = PC ? SDQ_DialogueResolvers::ResolvePlayerQuestComponent(PC) : nullptr;
	if (PQC)
	{
		if (BoundPQC.Get() == PQC) return;

		UnbindFromPlayerQuestComponent();

		PQC->OnTrackedQuestChanged.RemoveDynamic(this, &USDQ_QuestTrackerWidget::HandleTrackedQuestChanged);
		PQC->OnTrackedQuestChanged.AddDynamic(this, &USDQ_QuestTrackerWidget::HandleTrackedQuestChanged);
		PQC->OnTrackedDynamicQuestChanged.RemoveDynamic(this, &USDQ_QuestTrackerWidget::HandleTrackedDynamicQuestChanged);
		PQC->OnTrackedDynamicQuestChanged.AddDynamic(this, &USDQ_QuestTrackerWidget::HandleTrackedDynamicQuestChanged);
		PQC->OnQuestUpdated.RemoveDynamic(this, &USDQ_QuestTrackerWidget::HandleQuestUpdated);
		PQC->OnQuestUpdated.AddDynamic(this, &USDQ_QuestTrackerWidget::HandleQuestUpdated);
		BoundPQC = PQC;

		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(PQCBindRetryTimerHandle);

		RefreshTrackerDisplay();
		return;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			PQCBindRetryTimerHandle, this,
			&USDQ_QuestTrackerWidget::TryBindToPlayerQuestComponent,
			0.5f, false);
	}
}

void USDQ_QuestTrackerWidget::UnbindFromPlayerQuestComponent()
{
	if (USDQ_PlayerQuestComponent* PQC = BoundPQC.Get())
	{
		PQC->OnTrackedQuestChanged.RemoveDynamic(this, &USDQ_QuestTrackerWidget::HandleTrackedQuestChanged);
		PQC->OnTrackedDynamicQuestChanged.RemoveDynamic(this, &USDQ_QuestTrackerWidget::HandleTrackedDynamicQuestChanged);
		PQC->OnQuestUpdated.RemoveDynamic(this, &USDQ_QuestTrackerWidget::HandleQuestUpdated);
	}
	BoundPQC.Reset();
}

void USDQ_QuestTrackerWidget::TryBindToWorldQuestComponent()
{
	UWorld* World = GetWorld();
	if (!World) return;

	AGameStateBase* GS = World->GetGameState();
	USDQ_WorldQuestComponent* WQC = GS ? GS->FindComponentByClass<USDQ_WorldQuestComponent>() : nullptr;
	if (WQC)
	{
		if (BoundWQC.Get() == WQC) return;

		UnbindFromWorldQuestComponent();

		WQC->OnQuestUpdated.RemoveDynamic(this, &USDQ_QuestTrackerWidget::HandleQuestUpdated);
		WQC->OnQuestUpdated.AddDynamic(this, &USDQ_QuestTrackerWidget::HandleQuestUpdated);
		WQC->OnDynamicQuestsChanged.RemoveDynamic(this, &USDQ_QuestTrackerWidget::HandleDynamicQuestsChanged);
		WQC->OnDynamicQuestsChanged.AddDynamic(this, &USDQ_QuestTrackerWidget::HandleDynamicQuestsChanged);
		BoundWQC = WQC;

		World->GetTimerManager().ClearTimer(WQCBindRetryTimerHandle);
		RefreshTrackerDisplay();
		return;
	}

	World->GetTimerManager().SetTimer(
		WQCBindRetryTimerHandle, this,
		&USDQ_QuestTrackerWidget::TryBindToWorldQuestComponent,
		0.5f, false);
}

void USDQ_QuestTrackerWidget::UnbindFromWorldQuestComponent()
{
	if (USDQ_WorldQuestComponent* WQC = BoundWQC.Get())
	{
		WQC->OnQuestUpdated.RemoveDynamic(this, &USDQ_QuestTrackerWidget::HandleQuestUpdated);
		WQC->OnDynamicQuestsChanged.RemoveDynamic(this, &USDQ_QuestTrackerWidget::HandleDynamicQuestsChanged);
	}
	BoundWQC.Reset();
}

void USDQ_QuestTrackerWidget::HandleTrackedQuestChanged(USDQ_QuestAsset* QuestAsset)
{
	(void)QuestAsset;
	RefreshTrackerDisplay();
}

void USDQ_QuestTrackerWidget::HandleTrackedDynamicQuestChanged(FGuid TrackedDynamicQuestGuid)
{
	(void)TrackedDynamicQuestGuid;
	RefreshTrackerDisplay();
}

void USDQ_QuestTrackerWidget::HandleDynamicQuestsChanged(FGuid ChangedQuestId)
{
	APlayerController* PC = GetOwningPlayer();
	if (!PC) return;

	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(PC);
	if (!PQC || !PQC->GetTrackedDynamicQuestGuid().IsValid()) return;

	if (!ChangedQuestId.IsValid() || ChangedQuestId == PQC->GetTrackedDynamicQuestGuid())
	{
		RefreshTrackerDisplay();
	}
}

void USDQ_QuestTrackerWidget::HandleQuestUpdated(USDQ_QuestAsset* QuestAsset)
{
	if (!QuestAsset)
	{
		RefreshTrackerDisplay();
		return;
	}

	APlayerController* PC = GetOwningPlayer();
	if (!PC) return;

	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(PC);
	if (!PQC) return;

	if (!PQC->TrackedQuest)
	{
		if (PQC->GetTrackedQuestGuid().IsValid()) RefreshTrackerDisplay();
		return;
	}

	if (PQC->TrackedQuest == QuestAsset ||
		PQC->TrackedQuest->GetStableQuestGuid() == QuestAsset->GetStableQuestGuid())
	{
		RefreshTrackerDisplay();
	}
}

void USDQ_QuestTrackerWidget::RefreshTrackerDisplay()
{
	APlayerController* PC = GetOwningPlayer();
	if (!PC) return;

	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(PC);
	if (!PQC)
	{
		ClearTracker();
		return;
	}

	if (PQC->GetTrackedDynamicQuestGuid().IsValid())
	{
		if (USDQ_WorldQuestComponent* DynamicWQC = USDQ_WorldQuestComponent::Get(GetWorld()))
		{
			FSDQ_DynamicQuestEntry DynamicEntry;
			if (DynamicWQC->FindDynamicQuest(PQC->GetTrackedDynamicQuestGuid(), DynamicEntry) && DynamicEntry.IsActiveStatus())
			{
				if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(TrackerCountdownTimerHandle);

				const FString ObjectiveSummary = !DynamicEntry.Description.IsEmpty()
					? DynamicEntry.Description.Left(96)
					: (DynamicEntry.Category == ESDQ_DynamicQuestCategory::BountyWanted ? DynamicEntry.BountyCrimeReason : DynamicEntry.Title);
				const FString DirectiveLine = FString::Printf(
					TEXT("%s\n• 进度 [%s] | 赏金: %dG"),
					*ObjectiveSummary,
					*DynamicEntry.GetProgressSummaryString(),
					DynamicEntry.PromisedRewardGold);

				const FText BadgeTitle = DynamicEntry.GetFormattedBadgeAndTitle();
				const FText FinalDirective = FText::FromString(DirectiveLine);
				UpdateTracker(BadgeTitle, FinalDirective);
				OnTrackerRefreshed(nullptr, FinalDirective, 0.0f);

				if (Text_QuestName)
				{
					const FLinearColor AccentColor = (DynamicEntry.Category == ESDQ_DynamicQuestCategory::BountyWanted || DynamicEntry.bIsOfficialTownBounty)
						? FLinearColor(0.95f, 0.30f, 0.25f, 1.0f)
						: FLinearColor(0.96f, 0.80f, 0.36f, 1.0f);
					Text_QuestName->SetColorAndOpacity(FSlateColor(AccentColor));
				}
				return;
			}
		}
	}

	USDQ_QuestAsset* EffectiveTracked = PQC->TrackedQuest;
	if (!EffectiveTracked && PQC->GetTrackedQuestGuid().IsValid())
	{
		PQC->ResolveTrackedQuestFromGuid();
		EffectiveTracked = PQC->TrackedQuest;
	}

	// Never mutate PQC->SetTrackedQuest from UI refresh: respect explicit untrack.
	if (!EffectiveTracked)
	{
		ClearTracker();
		return;
	}

	USDQ_QuestAsset* Tracked = EffectiveTracked;
	FGameplayTag CurrentStage;
	FSDQ_QuestStateEntry* ActiveEntry = nullptr;
	USDQ_WorldQuestComponent* WQC = nullptr;
	bool bFound = false;

	if (FSDQ_QuestStateEntry* Entry = PQC->GetActiveQuestEntry(Tracked))
	{
		CurrentStage = Entry->CurrentStageTag;
		ActiveEntry = Entry;
		bFound = true;
	}
	else
	{
		for (const FSDQ_QuestStateEntry& ActiveQ : PQC->GetActivePersonalQuests())
		{
			if (ActiveQ.QuestGuid.IsValid() &&
				(ActiveQ.QuestGuid == PQC->GetTrackedQuestGuid() || ActiveQ.QuestGuid == Tracked->GetStableQuestGuid()))
			{
				CurrentStage = ActiveQ.CurrentStageTag;
				ActiveEntry = const_cast<FSDQ_QuestStateEntry*>(&ActiveQ);
				bFound = true;
				break;
			}
		}
	}

	UWorld* World = GetWorld();
	if (!bFound && World)
	{
		if (AGameStateBase* GS = World->GetGameState())
		{
			if (USDQ_WorldQuestComponent* FoundWQC = GS->FindComponentByClass<USDQ_WorldQuestComponent>())
			{
				if (FSDQ_QuestStateEntry* WorldEntry = FoundWQC->GetActiveQuestEntry(Tracked))
				{
					CurrentStage = WorldEntry->CurrentStageTag;
					ActiveEntry = WorldEntry;
					bFound = true;
					WQC = FoundWQC;
				}
			}
		}
	}

	if (!bFound)
	{
		ClearTracker();
		return;
	}

	FText DirectiveText;
	if (const FSDQ_QuestStageDef* StageDef = Tracked->Stages.Find(CurrentStage))
	{
		DirectiveText = SDQ::FormatNarrativeTokens(StageDef->ShortDirective, PC);
	}

	FString FormattedDirective = DirectiveText.ToString();
	if (ActiveEntry && ActiveEntry->ActiveObjectives.Num() > 0)
	{
		for (const USDQ_QuestObjective* Obj : ActiveEntry->ActiveObjectives)
		{
			if (!Obj || Obj->IsHidden()) continue;
			const FText Desc = SDQ::FormatNarrativeTokens(Obj->GetObjectiveDescription(), PC);
			const FString DescStr = Desc.IsEmpty() ? TEXT("目标") : Desc.ToString();
			FormattedDirective += FString::Printf(TEXT("\n• %s [%d/%d]"), *DescStr, Obj->GetProgress(), Obj->GetMaxProgress());
		}
	}

	float RemainingTime = WQC ? WQC->GetRemainingStageTimeSeconds(Tracked) : PQC->GetRemainingStageTimeSeconds(Tracked);
	if (RemainingTime <= 0.0f && ActiveEntry && ActiveEntry->StageDeadlineServerTime > 0.0)
	{
		RemainingTime = SDQ_ComputeQuestRemainingTimeSeconds(ActiveEntry->StageDeadlineServerTime, PQC->GetServerQuestTimeSeconds());
	}
	if (RemainingTime > 0.0f)
	{
		const int32 Minutes = FMath::FloorToInt(RemainingTime / 60.0f);
		const int32 Seconds = FMath::FloorToInt(FMath::Fmod(RemainingTime, 60.0f));
		FormattedDirective += FString::Printf(TEXT("\n⏳ %02d:%02d"), Minutes, Seconds);

		if (World)
		{
			const float RefreshInterval = FMath::Max(0.1f, USDQ_DeveloperSettings::GetActiveConfig().QuestTrackerCountdownRefreshInterval);
			World->GetTimerManager().SetTimer(
				TrackerCountdownTimerHandle,
				this,
				&USDQ_QuestTrackerWidget::RefreshTrackerDisplay,
				RefreshInterval,
				false);
		}
	}
	else if (World)
	{
		World->GetTimerManager().ClearTimer(TrackerCountdownTimerHandle);
	}

	const FLinearColor TrackingColor = SDQ::QuestMapBridge::GetQuestTrackingColor(Tracked->QuestTag, World);
	const FText FinalDirective = FText::FromString(FormattedDirective);
	const FText FormattedQuestName = SDQ::FormatNarrativeTokens(Tracked->QuestName, PC);

	UpdateTracker(FormattedQuestName, FinalDirective);
	OnTrackerRefreshed(Tracked, FinalDirective, RemainingTime);

	if (Text_QuestName) Text_QuestName->SetColorAndOpacity(FSlateColor(TrackingColor));
}

void USDQ_QuestTrackerWidget::UpdateTracker(const FText& QuestName, const FText& Directive)
{
	if (Text_QuestName) Text_QuestName->SetText(QuestName);
	if (Text_Directive) Text_Directive->SetText(Directive);

	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

void USDQ_QuestTrackerWidget::ClearTracker()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(TrackerCountdownTimerHandle);
	SetVisibility(ESlateVisibility::Collapsed);
}
