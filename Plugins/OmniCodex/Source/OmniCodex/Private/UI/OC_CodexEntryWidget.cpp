// Copyright Cooker Project. All Rights Reserved.

#include "UI/OC_CodexEntryWidget.h"

#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Data/OC_CodexEntryData.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "Engine/StreamableManager.h"
#include "Engine/Texture2D.h"
#include "OmniCodex.h"
#include "Settings/OC_DeveloperSettings.h"
#include "Subsystems/OC_CodexSubsystem.h"
#include "UI/OC_CodexListObject.h"

#define LOCTEXT_NAMESPACE "OmniCodex"

UOC_CodexEntryWidget::~UOC_CodexEntryWidget() = default;

bool UOC_CodexEntryWidget::IsListItemSelectable() const
{
	const UOC_CodexListObject* ListObject = CurrentListObject.Get();
	if (!ListObject || !ListObject->CodexEntryData) return false;
	if (!ListObject->bIsUnlocked && !UOC_DeveloperSettings::GetActiveConfig().UIPresentation.bShowLockedEntriesInUI) return false;
	return IUserListEntry::IsListItemSelectable();
}

TArray<UOC_CodexListObject*> UOC_CodexEntryWidget::FilterVisibleListObjects(const TArray<UOC_CodexListObject*>& InListObjects)
{
	const bool bShowLocked = UOC_DeveloperSettings::GetActiveConfig().UIPresentation.bShowLockedEntriesInUI;

	TArray<UOC_CodexListObject*> FilteredObjects;
	FilteredObjects.Reserve(InListObjects.Num());
	for (UOC_CodexListObject* ListObject : InListObjects)
	{
		if (!IsValid(ListObject) || !ListObject->CodexEntryData) continue;
		if (!bShowLocked && !ListObject->bIsUnlocked) continue;
		FilteredObjects.Add(ListObject);
	}
	return FilteredObjects;
}

void UOC_CodexEntryWidget::NativeConstruct()
{
	Super::NativeConstruct();

	const ESlateVisibility CurrentVisibility = GetVisibility();
	if (!bHasCachedUnlockedVisibility && CurrentVisibility != ESlateVisibility::Collapsed)
	{
		CachedUnlockedVisibility = CurrentVisibility;
		bHasCachedUnlockedVisibility = true;
	}
}

void UOC_CodexEntryWidget::NativeOnEntryReleased()
{
	ResetVisualState();
	IUserListEntry::NativeOnEntryReleased();
}

void UOC_CodexEntryWidget::NativeDestruct()
{
	ResetVisualState();
	Super::NativeDestruct();
}

void UOC_CodexEntryWidget::CancelIconStreaming()
{
	++IconRequestId;
	if (ImageStreamingHandle.IsValid())
	{
		if (ImageStreamingHandle->IsActive())
		{
			ImageStreamingHandle->CancelHandle();
		}
		ImageStreamingHandle.Reset();
	}
	PendingIconPath.Reset();
}

void UOC_CodexEntryWidget::BindCodexSubsystemEvents()
{
	UGameInstance* GameInstance = GetGameInstance();
	if (!GameInstance) return;
	UOC_CodexSubsystem* Subsystem = GameInstance->GetSubsystem<UOC_CodexSubsystem>();
	if (!Subsystem) return;
	if (BoundCodexSubsystem.Get() == Subsystem) return;

	UnbindCodexSubsystemEvents();
	Subsystem->OnCodexEntryStateUpdated.AddUniqueDynamic(this, &UOC_CodexEntryWidget::HandleCodexEntryStateUpdated);
	Subsystem->OnCodexStateReset.AddUniqueDynamic(this, &UOC_CodexEntryWidget::HandleCodexStateReset);
	BoundCodexSubsystem = Subsystem;
}

void UOC_CodexEntryWidget::UnbindCodexSubsystemEvents()
{
	if (UOC_CodexSubsystem* Subsystem = BoundCodexSubsystem.Get())
	{
		Subsystem->OnCodexEntryStateUpdated.RemoveDynamic(this, &UOC_CodexEntryWidget::HandleCodexEntryStateUpdated);
		Subsystem->OnCodexStateReset.RemoveDynamic(this, &UOC_CodexEntryWidget::HandleCodexStateReset);
	}
	BoundCodexSubsystem.Reset();
}

void UOC_CodexEntryWidget::ResetVisualState()
{
	CancelIconStreaming();
	UnbindCodexSubsystemEvents();
	CurrentListObject.Reset();

	if (Text_EntryName)
	{
		Text_EntryName->SetText(FText::GetEmpty());
	}
	if (Image_EntryIcon)
	{
		Image_EntryIcon->SetBrushFromTexture(nullptr);
		Image_EntryIcon->SetVisibility(ESlateVisibility::Hidden);
	}
}

void UOC_CodexEntryWidget::NativeOnListItemObjectSet(UObject* ListItemObject)
{
	ResetVisualState();

	if (UOC_CodexListObject* ListObject = Cast<UOC_CodexListObject>(ListItemObject))
	{
		if (ListObject->CodexEntryData)
		{
			CurrentListObject = ListObject;
			BindCodexSubsystemEvents();
			RefreshVisualState();
		}
	}

	IUserObjectListEntry::NativeOnListItemObjectSet(ListItemObject);
}

void UOC_CodexEntryWidget::RefreshVisualState()
{
	CancelIconStreaming();

	UOC_CodexListObject* ListObject = CurrentListObject.Get();
	if (!ListObject || !ListObject->CodexEntryData) return;

	const ESlateVisibility CurrentVisibility = GetVisibility();
	if (!bHasCachedUnlockedVisibility && CurrentVisibility != ESlateVisibility::Collapsed)
	{
		CachedUnlockedVisibility = CurrentVisibility;
		bHasCachedUnlockedVisibility = true;
	}

	const FOC_UIPresentationFeatureConfig UIConfig = UOC_DeveloperSettings::GetActiveConfig().UIPresentation;

	if (!ListObject->bIsUnlocked)
	{
		if (!UIConfig.bShowLockedEntriesInUI)
		{
			SetVisibility(ESlateVisibility::Collapsed);
			return;
		}

		if (GetVisibility() == ESlateVisibility::Collapsed)
		{
			SetVisibility(CachedUnlockedVisibility);
		}
		if (Text_EntryName)
		{
			const FText PlaceholderText = UIConfig.LockedEntryPlaceholderText.IsEmpty()
				? LOCTEXT("CodexLockedEntry", "???")
				: UIConfig.LockedEntryPlaceholderText;
			Text_EntryName->SetText(PlaceholderText);
		}
		if (Image_EntryIcon)
		{
			Image_EntryIcon->SetBrushFromTexture(nullptr);
			Image_EntryIcon->SetVisibility(ESlateVisibility::Hidden);
		}
		return;
	}

	if (GetVisibility() == ESlateVisibility::Collapsed)
	{
		SetVisibility(CachedUnlockedVisibility);
	}

	if (Text_EntryName)
	{
		Text_EntryName->SetText(ListObject->CodexEntryData->DisplayName);
	}

	const TSoftObjectPtr<UTexture2D>& SoftIcon = ListObject->CodexEntryData->IconThumbnail;

	if (SoftIcon.IsValid())
	{
		if (Image_EntryIcon)
		{
			Image_EntryIcon->SetBrushFromTexture(SoftIcon.Get());
			Image_EntryIcon->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
	}
	else if (!SoftIcon.IsNull())
	{
		if (!UIConfig.bEnableAsyncIconStreaming || !UAssetManager::IsInitialized())
		{
			if (UIConfig.bEnableAsyncIconStreaming && !UAssetManager::IsInitialized())
			{
				UE_LOG(LogOmniCodex, Warning, TEXT("UOC_CodexEntryWidget: UAssetManager is not initialized; falling back to synchronous icon load for '%s'."), *SoftIcon.ToSoftObjectPath().ToString());
			}
			UTexture2D* SyncLoadedTexture = SoftIcon.LoadSynchronous();
			if (Image_EntryIcon)
			{
				Image_EntryIcon->SetBrushFromTexture(SyncLoadedTexture);
				Image_EntryIcon->SetVisibility(SyncLoadedTexture ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Hidden);
			}
			return;
		}

		if (Image_EntryIcon)
		{
			Image_EntryIcon->SetBrushFromTexture(nullptr);
			Image_EntryIcon->SetVisibility(ESlateVisibility::Hidden);
		}

		const uint64 RequestId = ++IconRequestId;
		const FSoftObjectPath TargetPath = SoftIcon.ToSoftObjectPath();
		PendingIconPath = TargetPath;

		FStreamableManager& StreamableManager = UAssetManager::GetStreamableManager();
		TSharedPtr<FStreamableHandle> NewHandle = StreamableManager.RequestAsyncLoad(
			TargetPath,
			FStreamableDelegate::CreateUObject(this, &UOC_CodexEntryWidget::OnIconLoadCompleted, RequestId, TargetPath));

		// 若异步请求在返回前已同步完成，则不再保存句柄以免钉死贴图内存
		if (IconRequestId == RequestId && NewHandle.IsValid() && !NewHandle->HasLoadCompleted())
		{
			ImageStreamingHandle = MoveTemp(NewHandle);
		}
	}
	else
	{
		if (Image_EntryIcon)
		{
			Image_EntryIcon->SetBrushFromTexture(nullptr);
			Image_EntryIcon->SetVisibility(ESlateVisibility::Hidden);
		}
	}
}

void UOC_CodexEntryWidget::OnIconLoadCompleted(const uint64 RequestId, const FSoftObjectPath ExpectedIconPath)
{
	if (RequestId != IconRequestId) return;

	ImageStreamingHandle.Reset();
	PendingIconPath.Reset();

	UOC_CodexListObject* ListObject = CurrentListObject.Get();
	if (!ListObject || !ListObject->bIsUnlocked || !ListObject->CodexEntryData) return;
	if (ListObject->CodexEntryData->IconThumbnail.ToSoftObjectPath() != ExpectedIconPath) return;

	UTexture2D* LoadedTexture = ListObject->CodexEntryData->IconThumbnail.Get();
	if (!LoadedTexture)
	{
		LoadedTexture = Cast<UTexture2D>(ExpectedIconPath.ResolveObject());
	}

	if (LoadedTexture && Image_EntryIcon)
	{
		Image_EntryIcon->SetBrushFromTexture(LoadedTexture);
		Image_EntryIcon->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
}

void UOC_CodexEntryWidget::HandleCodexEntryStateUpdated(const FGameplayTag EntryTag, const bool bIsUnlocked)
{
	UOC_CodexListObject* ListObject = CurrentListObject.Get();
	if (!ListObject || !ListObject->CodexEntryData) return;
	if (ListObject->CodexEntryData->EntryTag != EntryTag) return;
	if (ListObject->bIsUnlocked == bIsUnlocked) return;

	ListObject->bIsUnlocked = bIsUnlocked;
	RefreshVisualState();
}

void UOC_CodexEntryWidget::HandleCodexStateReset()
{
	UOC_CodexListObject* ListObject = CurrentListObject.Get();
	if (!ListObject || !ListObject->CodexEntryData) return;
	UOC_CodexSubsystem* Subsystem = BoundCodexSubsystem.Get();
	if (!Subsystem) return;

	const bool bNowUnlocked = Subsystem->IsEntryUnlocked(ListObject->CodexEntryData->EntryTag);
	if (ListObject->bIsUnlocked == bNowUnlocked) return;

	ListObject->bIsUnlocked = bNowUnlocked;
	RefreshVisualState();
}

void UOC_CodexEntryWidget::NativeOnItemSelectionChanged(bool bIsSelected)
{
	IUserListEntry::NativeOnItemSelectionChanged(bIsSelected);
}

#undef LOCTEXT_NAMESPACE
