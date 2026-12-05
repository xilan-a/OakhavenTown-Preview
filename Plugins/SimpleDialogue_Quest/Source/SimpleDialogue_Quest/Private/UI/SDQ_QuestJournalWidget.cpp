// Copyright @Xilan

#include "UI/SDQ_QuestJournalWidget.h"
#include "Components/Button.h"
#include "Components/ListView.h"
#include "Components/RichTextBlock.h"
#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "UI/SDQ_QuestListObject.h"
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

void USDQ_QuestJournalWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (Btn_ActiveQuests)
	{
		Btn_ActiveQuests->OnClicked.RemoveDynamic(this, &USDQ_QuestJournalWidget::OnActiveQuestsClicked);
		Btn_ActiveQuests->OnClicked.AddDynamic(this, &USDQ_QuestJournalWidget::OnActiveQuestsClicked);
	}

	if (Btn_CompletedQuests)
	{
		Btn_CompletedQuests->OnClicked.RemoveDynamic(this, &USDQ_QuestJournalWidget::OnCompletedQuestsClicked);
		Btn_CompletedQuests->OnClicked.AddDynamic(this, &USDQ_QuestJournalWidget::OnCompletedQuestsClicked);
	}

	if (Btn_TrackQuest)
	{
		Btn_TrackQuest->OnClicked.RemoveDynamic(this, &USDQ_QuestJournalWidget::OnTrackQuestClicked);
		Btn_TrackQuest->OnClicked.AddDynamic(this, &USDQ_QuestJournalWidget::OnTrackQuestClicked);
	}

	if (ListView_Quests)
	{
		ListView_Quests->OnItemSelectionChanged().RemoveAll(this);
		ListView_Quests->OnItemSelectionChanged().AddUObject(this, &USDQ_QuestJournalWidget::OnQuestSelected);
	}

	bJournalInitialized = false;
	TryBindToPlayerQuestComponent();
	TryBindToWorldQuestComponent();
	bJournalInitialized = true;

	// Single initial list population
	OnActiveQuestsClicked();
}

void USDQ_QuestJournalWidget::NativeDestruct()
{
	bJournalInitialized = false;

	if (Btn_ActiveQuests)
	{
		Btn_ActiveQuests->OnClicked.RemoveDynamic(this, &USDQ_QuestJournalWidget::OnActiveQuestsClicked);
	}

	if (Btn_CompletedQuests)
	{
		Btn_CompletedQuests->OnClicked.RemoveDynamic(this, &USDQ_QuestJournalWidget::OnCompletedQuestsClicked);
	}

	if (Btn_TrackQuest)
	{
		Btn_TrackQuest->OnClicked.RemoveDynamic(this, &USDQ_QuestJournalWidget::OnTrackQuestClicked);
	}

	if (ListView_Quests)
	{
		ListView_Quests->OnItemSelectionChanged().RemoveAll(this);
	}

	UnbindFromPlayerQuestComponent();
	UnbindFromWorldQuestComponent();

	if (UWorld* World = GetWorld())
	{
		FTimerManager& TimerManager = World->GetTimerManager();
		TimerManager.ClearTimer(PQCBindRetryTimerHandle);
		TimerManager.ClearTimer(WQCBindRetryTimerHandle);
	}

	Super::NativeDestruct();
}

void USDQ_QuestJournalWidget::PopulateQuestList(bool bActiveTab, USDQ_QuestAsset* PreferredSelection, const FGuid& PreferredDynamicSelection)
{
	bShowingActiveQuests = bActiveTab;
	if (!ListView_Quests) return;
	ListView_Quests->ClearListItems();

	APlayerController* PC = GetOwningPlayer();
	if (!PC) return;

	UWorld* World = GetWorld();
	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(PC);
	USDQ_WorldQuestComponent* WQC = World ? USDQ_WorldQuestComponent::Get(World) : nullptr;
	FText LocalPlayerDisplayName;
	const FName LocalPlayerEntityId = (WQC && PC->PlayerState) ? WQC->ResolvePlayerEntityId(PC->PlayerState, LocalPlayerDisplayName) : NAME_None;

	auto AppendDynamicEntry = [this](const FSDQ_DynamicQuestEntry& Entry)
	{
		USDQ_QuestListObject* ListObj = NewObject<USDQ_QuestListObject>(this);
		ListObj->bIsDynamicQuest = true;
		ListObj->DynamicQuestId = Entry.DynamicQuestId;
		ListObj->DynamicQuestData = Entry;
		ListObj->FormattedQuestName = Entry.GetFormattedBadgeAndTitle();
		ListObj->bIsCompleted = Entry.IsTerminalStatus();
		ListObj->State = (Entry.Status == ESDQ_DynamicQuestStatus::Completed)
			? ESDQ_QuestState::Succeeded
			: (Entry.IsTerminalStatus() ? ESDQ_QuestState::Failed : ESDQ_QuestState::Active);

		const bool bIsBounty = (Entry.Category == ESDQ_DynamicQuestCategory::BountyWanted || Entry.bIsOfficialTownBounty);
		ListObj->MapTrackingColor = bIsBounty
			? FLinearColor(0.95f, 0.30f, 0.25f, 1.0f)
			: FLinearColor(0.96f, 0.80f, 0.36f, 1.0f);
		ListObj->MapTrackingNumber = Entry.IsActiveStatus() ? 1 : 0;

		if (Entry.IsActiveStatus())
		{
			ListObj->ProgressString = FString::Printf(TEXT("[%s] 赏金 %dG"), *Entry.GetProgressSummaryString(), Entry.PromisedRewardGold);
		}
		else if (Entry.Status == ESDQ_DynamicQuestStatus::Completed)
		{
			ListObj->ProgressString = TEXT("已完成");
		}
		else if (Entry.Status == ESDQ_DynamicQuestStatus::Cancelled)
		{
			ListObj->ProgressString = TEXT("已取消");
		}
		else if (Entry.Status == ESDQ_DynamicQuestStatus::Expired)
		{
			ListObj->ProgressString = TEXT("已过期");
		}
		else
		{
			ListObj->ProgressString = TEXT("已失败");
		}

		ListView_Quests->AddItem(ListObj);
	};

	if (bActiveTab)
	{
		auto AppendActiveEntry = [this, PC, World](const FSDQ_QuestStateEntry& Entry)
		{
			USDQ_QuestAsset* ResolvedAsset = Entry.GetQuestAsset();
			if (!ResolvedAsset) return;

			USDQ_QuestListObject* ListObj = NewObject<USDQ_QuestListObject>(this);
			ListObj->QuestAsset = ResolvedAsset;
			ListObj->FormattedQuestName = SDQ::FormatNarrativeTokens(ResolvedAsset->QuestName, PC);
			ListObj->CurrentStageTag = Entry.CurrentStageTag;
			ListObj->CompletedStages = Entry.CompletedStages;
			ListObj->State = ESDQ_QuestState::Active;
			ListObj->bIsCompleted = false;

			ListObj->MapTrackingColor = SDQ::QuestMapBridge::GetQuestTrackingColor(ResolvedAsset->QuestTag, World);
			ListObj->MapTrackingNumber = Entry.CompletedStages.Num() + 1;

			if (const FSDQ_QuestStageDef* StageDef = ResolvedAsset->Stages.Find(Entry.CurrentStageTag))
			{
				const FText FormattedDirective = SDQ::FormatNarrativeTokens(StageDef->ShortDirective, PC);
				FString FullProgress = FormattedDirective.ToString();
				for (const USDQ_QuestObjective* Obj : Entry.ActiveObjectives)
				{
					if (!Obj || Obj->IsHidden()) continue;
					const FText Desc = SDQ::FormatNarrativeTokens(Obj->GetObjectiveDescription(), PC);
					const FString DescStr = Desc.IsEmpty() ? TEXT("目标") : Desc.ToString();
					FullProgress += FString::Printf(TEXT("\n• %s [%d/%d]"), *DescStr, Obj->GetProgress(), Obj->GetMaxProgress());
				}
				ListObj->ProgressString = FullProgress;
			}

			ListView_Quests->AddItem(ListObj);
		};

		// Global Active Quests
		if (WQC)
		{
			for (const FSDQ_QuestStateEntry& Entry : WQC->ActiveQuests.Items)
			{
				AppendActiveEntry(Entry);
			}
		}

		// Personal Active Quests
		if (PQC)
		{
			for (const FSDQ_QuestStateEntry& Entry : PQC->GetActivePersonalQuests())
			{
				AppendActiveEntry(Entry);
			}
		}

		// Runtime Dynamic Quests (accepted or issued by this player)
		if (WQC)
		{
			for (const FSDQ_DynamicQuestEntry& Entry : WQC->GetAllDynamicQuests())
			{
				if (!Entry.IsActiveStatus()) continue;
				const bool bRelevant = LocalPlayerEntityId.IsNone()
					|| Entry.AssigneeEntityId == LocalPlayerEntityId
					|| Entry.IssuerEntityId == LocalPlayerEntityId
					|| Entry.DirectOfferTargetEntityId == LocalPlayerEntityId;
				if (!bRelevant) continue;
				AppendDynamicEntry(Entry);
			}
		}
	}
	else
	{
		auto AppendCompletedEntry = [this, PC](const FSDQ_CompletedQuest& Entry)
		{
			USDQ_QuestAsset* ResolvedAsset = Entry.GetQuestAsset();
			if (!ResolvedAsset) return;

			USDQ_QuestListObject* ListObj = NewObject<USDQ_QuestListObject>(this);
			ListObj->QuestAsset = ResolvedAsset;
			ListObj->FormattedQuestName = SDQ::FormatNarrativeTokens(ResolvedAsset->QuestName, PC);
			ListObj->State = Entry.State;
			ListObj->CompletedStages = Entry.CompletedStages;
			ListObj->bIsCompleted = true;
			ListObj->ProgressString = (Entry.State == ESDQ_QuestState::Succeeded) ? TEXT("已完成") : TEXT("已失败");
			ListView_Quests->AddItem(ListObj);
		};

		// Global Completed Quests
		if (WQC)
		{
			for (const FSDQ_CompletedQuest& Entry : WQC->CompletedQuests)
			{
				AppendCompletedEntry(Entry);
			}
		}

		// Personal Completed Quests
		if (PQC)
		{
			for (const FSDQ_CompletedQuest& Entry : PQC->CompletedPersonalQuests)
			{
				AppendCompletedEntry(Entry);
			}
		}

		// Completed / Terminal Dynamic Quests
		if (WQC)
		{
			for (const FSDQ_DynamicQuestEntry& Entry : WQC->GetAllDynamicQuests())
			{
				if (!Entry.IsTerminalStatus()) continue;
				const bool bRelevant = LocalPlayerEntityId.IsNone()
					|| Entry.AssigneeEntityId == LocalPlayerEntityId
					|| Entry.IssuerEntityId == LocalPlayerEntityId;
				if (!bRelevant) continue;
				AppendDynamicEntry(Entry);
			}
		}
	}

	if (ListView_Quests->GetNumItems() > 0)
	{
		USDQ_QuestAsset* DesiredAsset = PreferredSelection;
		FGuid DesiredDynamicId = PreferredDynamicSelection;
		if (!DesiredAsset && !DesiredDynamicId.IsValid() && bActiveTab && PQC)
		{
			DesiredDynamicId = PQC->GetTrackedDynamicQuestGuid();
			if (!DesiredDynamicId.IsValid()) DesiredAsset = PQC->TrackedQuest;
		}

		UObject* ItemToSelect = ListView_Quests->GetItemAt(0);
		if (DesiredDynamicId.IsValid() || DesiredAsset)
		{
			for (UObject* Item : ListView_Quests->GetListItems())
			{
				if (USDQ_QuestListObject* ListObj = Cast<USDQ_QuestListObject>(Item))
				{
					if (DesiredDynamicId.IsValid() && ListObj->bIsDynamicQuest && ListObj->DynamicQuestId == DesiredDynamicId)
					{
						ItemToSelect = Item;
						break;
					}
					if (DesiredAsset && !ListObj->bIsDynamicQuest && ListObj->QuestAsset == DesiredAsset)
					{
						ItemToSelect = Item;
						break;
					}
				}
			}
		}

		ListView_Quests->SetSelectedItem(ItemToSelect);
		if (CurrentSelectedQuest != ItemToSelect) OnQuestSelected(ItemToSelect);
	}
	else
	{
		OnQuestSelected(nullptr);
	}
}

void USDQ_QuestJournalWidget::OnActiveQuestsClicked()
{
	PopulateQuestList(true, nullptr);
}

void USDQ_QuestJournalWidget::OnCompletedQuestsClicked()
{
	PopulateQuestList(false, nullptr);
}

void USDQ_QuestJournalWidget::OnTrackQuestClicked()
{
	if (!CurrentSelectedQuest || CurrentSelectedQuest->bIsCompleted) return;

	APlayerController* PC = GetOwningPlayer();
	if (!PC) return;

	USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(PC);
	if (!PQC) return;

	if (CurrentSelectedQuest->bIsDynamicQuest)
	{
		if (PQC->GetTrackedDynamicQuestGuid() == CurrentSelectedQuest->DynamicQuestId)
		{
			PQC->SetTrackedDynamicQuest(FGuid());
		}
		else
		{
			PQC->SetTrackedDynamicQuest(CurrentSelectedQuest->DynamicQuestId);
		}
		return;
	}

	if (!CurrentSelectedQuest->QuestAsset) return;
	if (PQC->TrackedQuest == CurrentSelectedQuest->QuestAsset)
	{
		PQC->SetTrackedQuest(nullptr);
	}
	else
	{
		PQC->SetTrackedQuest(CurrentSelectedQuest->QuestAsset);
	}
}

void USDQ_QuestJournalWidget::OnQuestSelected(UObject* SelectedItem)
{
	CurrentSelectedQuest = Cast<USDQ_QuestListObject>(SelectedItem);

	if (CurrentSelectedQuest && CurrentSelectedQuest->bIsDynamicQuest)
	{
		const FSDQ_DynamicQuestEntry& Entry = CurrentSelectedQuest->DynamicQuestData;
		if (Text_DetailName) Text_DetailName->SetText(Entry.GetFormattedBadgeAndTitle());

		const bool bShowTracking = !CurrentSelectedQuest->bIsCompleted;
		if (Btn_TrackQuest) Btn_TrackQuest->SetIsEnabled(bShowTracking);

		if (Image_State)
		{
			Image_State->SetVisibility(bShowTracking ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			if (bShowTracking) Image_State->SetColorAndOpacity(CurrentSelectedQuest->MapTrackingColor);
		}
		if (Text_Stage)
		{
			Text_Stage->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (Text_DetailProgress)
		{
			Text_DetailProgress->SetText(FText::FromString(CurrentSelectedQuest->ProgressString));
		}
		if (Text_DetailDescription)
		{
			const FString IssuerStr = !Entry.IssuerDisplayName.IsEmpty() ? Entry.IssuerDisplayName.ToString() : Entry.IssuerEntityId.ToString();
			const FString AssigneeStr = !Entry.AssigneeDisplayName.IsEmpty()
				? Entry.AssigneeDisplayName.ToString()
				: (Entry.AssigneeEntityId.IsNone() ? TEXT("待接取") : Entry.AssigneeEntityId.ToString());
			FString DetailText = FString::Printf(
				TEXT("发布者: %s\n接取者: %s\n承诺赏金: %dG\n\n%s"),
				*IssuerStr,
				*AssigneeStr,
				Entry.PromisedRewardGold,
				*Entry.Description);
			if (!Entry.BountyCrimeReason.IsEmpty()) DetailText += FString::Printf(TEXT("\n\n通缉事由: %s"), *Entry.BountyCrimeReason);
			if (!Entry.ResolutionNote.IsEmpty()) DetailText += FString::Printf(TEXT("\n\n结案备注: %s"), *Entry.ResolutionNote);
			Text_DetailDescription->SetText(FText::FromString(DetailText));
		}
		return;
	}

	if (!CurrentSelectedQuest || !CurrentSelectedQuest->QuestAsset)
	{
		if (Text_DetailName) Text_DetailName->SetText(FText::GetEmpty());
		if (Text_DetailProgress) Text_DetailProgress->SetText(FText::GetEmpty());
		if (Text_DetailDescription) Text_DetailDescription->SetText(FText::GetEmpty());
		if (Image_State)
		{
			Image_State->SetColorAndOpacity(FLinearColor::Transparent);
			Image_State->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (Text_Stage)
		{
			Text_Stage->SetText(FText::GetEmpty());
			Text_Stage->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (Btn_TrackQuest) Btn_TrackQuest->SetIsEnabled(false);
		return;
	}

	// Reuse already-formatted quest name & progress string to prevent duplicate token formatting.
	if (Text_DetailName)
	{
		const FText DisplayName = !CurrentSelectedQuest->FormattedQuestName.IsEmpty()
			? CurrentSelectedQuest->FormattedQuestName
			: SDQ::FormatNarrativeTokens(CurrentSelectedQuest->QuestAsset->QuestName, GetOwningPlayer());
		Text_DetailName->SetText(DisplayName);
	}

	const bool bShowTracking = !CurrentSelectedQuest->bIsCompleted;
	if (Btn_TrackQuest) Btn_TrackQuest->SetIsEnabled(bShowTracking);

	if (Image_State)
	{
		if (bShowTracking)
		{
			Image_State->SetVisibility(ESlateVisibility::HitTestInvisible);
			Image_State->SetColorAndOpacity(CurrentSelectedQuest->MapTrackingColor);
		}
		else
		{
			Image_State->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	if (Text_Stage)
	{
		if (bShowTracking)
		{
			Text_Stage->SetVisibility(ESlateVisibility::HitTestInvisible);
			const int32 CurrentStageNum = CurrentSelectedQuest->CompletedStages.Num() + 1;
			Text_Stage->SetText(FText::AsNumber(CurrentStageNum));
		}
		else
		{
			Text_Stage->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	if (Text_DetailProgress)
	{
		Text_DetailProgress->SetText(FText::FromString(CurrentSelectedQuest->ProgressString));
	}

	if (Text_DetailDescription)
	{
		FString CombinedText = CurrentSelectedQuest->QuestAsset->BaseDescription.ToString();

		for (const FGameplayTag& StageTag : CurrentSelectedQuest->CompletedStages)
		{
			const FSDQ_QuestStageDef* StageDef = CurrentSelectedQuest->QuestAsset->Stages.Find(StageTag);
			if (!StageDef) continue;

			FString Addendum = StageDef->StageJournalAddendum.ToString();
			if (!StageDef->StageCompletedJournalAddendum.IsEmpty())
			{
				if (StageDef->bReplaceStartTextWithCompletedText)
				{
					Addendum = StageDef->StageCompletedJournalAddendum.ToString();
				}
				else
				{
					if (!Addendum.IsEmpty()) Addendum += TEXT("\n\n");
					Addendum += StageDef->StageCompletedJournalAddendum.ToString();
				}
			}

			if (!Addendum.IsEmpty())
			{
				CombinedText += TEXT("\n\n") + Addendum;
			}
		}

		if (!CurrentSelectedQuest->bIsCompleted)
		{
			if (const FSDQ_QuestStageDef* CurrentStageDef = CurrentSelectedQuest->QuestAsset->Stages.Find(CurrentSelectedQuest->CurrentStageTag))
			{
				if (!CurrentStageDef->StageJournalAddendum.IsEmpty())
				{
					CombinedText += TEXT("\n\n") + CurrentStageDef->StageJournalAddendum.ToString();
				}
			}
		}

		Text_DetailDescription->SetText(SDQ::FormatNarrativeTokens(FText::FromString(CombinedText), GetOwningPlayer()));
	}
}

void USDQ_QuestJournalWidget::TryBindToPlayerQuestComponent()
{
	APlayerController* PC = GetOwningPlayer();
	USDQ_PlayerQuestComponent* PQC = PC ? SDQ_DialogueResolvers::ResolvePlayerQuestComponent(PC) : nullptr;
	if (PQC)
	{
		if (BoundPQC.Get() == PQC) return;

		UnbindFromPlayerQuestComponent();

		PQC->OnQuestUpdated.RemoveDynamic(this, &USDQ_QuestJournalWidget::HandleQuestUpdated);
		PQC->OnQuestUpdated.AddDynamic(this, &USDQ_QuestJournalWidget::HandleQuestUpdated);
		BoundPQC = PQC;

		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(PQCBindRetryTimerHandle);

		if (bJournalInitialized)
		{
			USDQ_QuestAsset* SelectedAsset = (CurrentSelectedQuest && !CurrentSelectedQuest->bIsDynamicQuest) ? CurrentSelectedQuest->QuestAsset.Get() : nullptr;
			const FGuid SelectedDynamicId = (CurrentSelectedQuest && CurrentSelectedQuest->bIsDynamicQuest) ? CurrentSelectedQuest->DynamicQuestId : FGuid();
			PopulateQuestList(bShowingActiveQuests, SelectedAsset, SelectedDynamicId);
		}
		return;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			PQCBindRetryTimerHandle, this,
			&USDQ_QuestJournalWidget::TryBindToPlayerQuestComponent,
			0.5f, false);
	}
}

void USDQ_QuestJournalWidget::UnbindFromPlayerQuestComponent()
{
	if (USDQ_PlayerQuestComponent* PQC = BoundPQC.Get())
	{
		PQC->OnQuestUpdated.RemoveDynamic(this, &USDQ_QuestJournalWidget::HandleQuestUpdated);
	}
	BoundPQC.Reset();
}

void USDQ_QuestJournalWidget::TryBindToWorldQuestComponent()
{
	UWorld* World = GetWorld();
	if (!World) return;

	AGameStateBase* GS = World->GetGameState();
	USDQ_WorldQuestComponent* WQC = GS ? GS->FindComponentByClass<USDQ_WorldQuestComponent>() : nullptr;
	if (WQC)
	{
		if (BoundWQC.Get() == WQC) return;

		UnbindFromWorldQuestComponent();

		WQC->OnQuestUpdated.RemoveDynamic(this, &USDQ_QuestJournalWidget::HandleQuestUpdated);
		WQC->OnQuestUpdated.AddDynamic(this, &USDQ_QuestJournalWidget::HandleQuestUpdated);
		WQC->OnDynamicQuestsChanged.RemoveDynamic(this, &USDQ_QuestJournalWidget::HandleDynamicQuestsChanged);
		WQC->OnDynamicQuestsChanged.AddDynamic(this, &USDQ_QuestJournalWidget::HandleDynamicQuestsChanged);
		BoundWQC = WQC;

		World->GetTimerManager().ClearTimer(WQCBindRetryTimerHandle);

		if (bJournalInitialized)
		{
			USDQ_QuestAsset* SelectedAsset = (CurrentSelectedQuest && !CurrentSelectedQuest->bIsDynamicQuest) ? CurrentSelectedQuest->QuestAsset.Get() : nullptr;
			const FGuid SelectedDynamicId = (CurrentSelectedQuest && CurrentSelectedQuest->bIsDynamicQuest) ? CurrentSelectedQuest->DynamicQuestId : FGuid();
			PopulateQuestList(bShowingActiveQuests, SelectedAsset, SelectedDynamicId);
		}
		return;
	}

	World->GetTimerManager().SetTimer(
		WQCBindRetryTimerHandle, this,
		&USDQ_QuestJournalWidget::TryBindToWorldQuestComponent,
		0.5f, false);
}

void USDQ_QuestJournalWidget::UnbindFromWorldQuestComponent()
{
	if (USDQ_WorldQuestComponent* WQC = BoundWQC.Get())
	{
		WQC->OnQuestUpdated.RemoveDynamic(this, &USDQ_QuestJournalWidget::HandleQuestUpdated);
		WQC->OnDynamicQuestsChanged.RemoveDynamic(this, &USDQ_QuestJournalWidget::HandleDynamicQuestsChanged);
	}
	BoundWQC.Reset();
}

void USDQ_QuestJournalWidget::HandleQuestUpdated(USDQ_QuestAsset* QuestAsset)
{
	(void)QuestAsset;
	if (!ListView_Quests) return;

	USDQ_QuestAsset* SelectedAsset = (CurrentSelectedQuest && !CurrentSelectedQuest->bIsDynamicQuest) ? CurrentSelectedQuest->QuestAsset.Get() : nullptr;
	const FGuid SelectedDynamicId = (CurrentSelectedQuest && CurrentSelectedQuest->bIsDynamicQuest) ? CurrentSelectedQuest->DynamicQuestId : FGuid();
	PopulateQuestList(bShowingActiveQuests, SelectedAsset, SelectedDynamicId);
}

void USDQ_QuestJournalWidget::HandleDynamicQuestsChanged(FGuid ChangedQuestId)
{
	(void)ChangedQuestId;
	if (!ListView_Quests) return;

	USDQ_QuestAsset* SelectedAsset = (CurrentSelectedQuest && !CurrentSelectedQuest->bIsDynamicQuest) ? CurrentSelectedQuest->QuestAsset.Get() : nullptr;
	const FGuid SelectedDynamicId = (CurrentSelectedQuest && CurrentSelectedQuest->bIsDynamicQuest) ? CurrentSelectedQuest->DynamicQuestId : FGuid();
	PopulateQuestList(bShowingActiveQuests, SelectedAsset, SelectedDynamicId);
}
