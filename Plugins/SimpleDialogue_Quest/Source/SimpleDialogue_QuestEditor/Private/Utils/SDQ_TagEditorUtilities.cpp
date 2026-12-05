// Copyright @Xilan

#include "Utils/SDQ_TagEditorUtilities.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_QuestAsset.h"
#include "Framework/Notifications/NotificationManager.h"
#include "GameplayTagsEditorModule.h"
#include "GameplayTagsManager.h"
#include "Modules/ModuleManager.h"
#include "ScopedTransaction.h"
#include "Types/SDQ_Tags.h"
#include "Widgets/Notifications/SNotificationList.h"

namespace SDQTagEditorUtilitiesPrivate
{
	void ShowTagNotification(const FText& Message, bool bSuccess, float Duration = 4.0f)
	{
		FNotificationInfo Info(Message);
		Info.ExpireDuration = Duration;
		Info.bUseLargeFont = false;
		Info.bFireAndForget = true;
		Info.bUseSuccessFailIcons = true;
		if (TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info))
		{
			Item->SetCompletionState(bSuccess ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
		}
	}

	bool DoesAssetDataTagMatch(const FString& ExportedTagStr, const FGameplayTag& TargetTag)
	{
		if (ExportedTagStr.IsEmpty() || !TargetTag.IsValid()) return false;

		FGameplayTag ParsedTag;
		ParsedTag.FromExportString(ExportedTagStr);
		if (ParsedTag.IsValid()) return ParsedTag == TargetTag;

		const FString TargetStr = TargetTag.ToString();
		return ExportedTagStr == TargetStr || ExportedTagStr == FString::Printf(TEXT("(TagName=\"%s\")"), *TargetStr);
	}
}

int32 FSDQ_TagEditorUtilities::RegisterTagsToProjectIni(const TArray<FString>& TagsToRegister, const FString& DefaultComment)
{
	if (TagsToRegister.IsEmpty()) return 0;

	if (!IGameplayTagsEditorModule::IsAvailable())
	{
		FModuleManager::Get().LoadModule(TEXT("GameplayTagsEditor"));
	}
	if (!IGameplayTagsEditorModule::IsAvailable()) return 0;

	IGameplayTagsEditorModule& EditorModule = IGameplayTagsEditorModule::Get();
	UGameplayTagsManager& Manager = UGameplayTagsManager::Get();

	TArray<FString> PendingTags;
	TSet<FString> SeenTags;
	PendingTags.Reserve(TagsToRegister.Num());
	for (const FString& RawTagStr : TagsToRegister)
	{
		const FString TrimmedTag = RawTagStr.TrimStartAndEnd();
		if (TrimmedTag.IsEmpty() || SeenTags.Contains(TrimmedTag)) continue;
		SeenTags.Add(TrimmedTag);

		FText ValidationError;
		if (!Manager.IsValidGameplayTagString(TrimmedTag, &ValidationError)) continue;

		const FGameplayTag ExistingTag = Manager.RequestGameplayTag(FName(*TrimmedTag), false);
		if (ExistingTag.IsValid()) continue;

		PendingTags.Add(TrimmedTag);
	}
	if (PendingTags.IsEmpty()) return 0;

	const FGuid SuspendToken = FGuid::NewGuid();
	Manager.SuspendEditorRefreshGameplayTagTree(SuspendToken);

	int32 AddedCount = 0;
	for (const FString& TrimmedTag : PendingTags)
	{
		TArray<FText> AddErrors;
		if (EditorModule.AddNewGameplayTagToINI(TrimmedTag, DefaultComment, NAME_None, false, true, &AddErrors))
		{
			++AddedCount;
		}
	}

	Manager.ResumeEditorRefreshGameplayTagTree(SuspendToken);
	return AddedCount;
}

void FSDQ_TagEditorUtilities::SyncQuestAssetTags(USDQ_QuestAsset* QuestAsset, bool bShowNotification)
{
	if (!QuestAsset) return;

	UGameplayTagsManager& Manager = UGameplayTagsManager::Get();
	FString TargetQuestTagStr;
	if (!QuestAsset->QuestIdentifier.IsNone())
	{
		const FString TrimmedIdentifier = QuestAsset->QuestIdentifier.ToString().TrimStartAndEnd();
		if (!TrimmedIdentifier.IsEmpty())
		{
			const FString LineRoot = (QuestAsset->QuestLineType == ESDQ_QuestLineType::Main)
				? SDQ_Tags::Quest::MainRoot.GetTag().ToString()
				: SDQ_Tags::Quest::SideRoot.GetTag().ToString();
			TargetQuestTagStr = FString::Printf(TEXT("%s.%s"), *LineRoot, *TrimmedIdentifier);
		}
	}
	else if (QuestAsset->QuestTag.IsValid())
	{
		TargetQuestTagStr = QuestAsset->QuestTag.ToString();
	}

	if (TargetQuestTagStr.IsEmpty())
	{
		if (bShowNotification)
		{
			SDQTagEditorUtilitiesPrivate::ShowTagNotification(
				NSLOCTEXT("SDQ_TagUtils", "EmptyQuestIdentifier", "请先输入有效的任务标识名 (Quest Identifier) 再执行注册！"),
				false,
				5.0f);
		}
		return;
	}

	FText TagValidationError;
	if (!Manager.IsValidGameplayTagString(TargetQuestTagStr, &TagValidationError))
	{
		if (bShowNotification)
		{
			SDQTagEditorUtilitiesPrivate::ShowTagNotification(
				FText::Format(
					NSLOCTEXT("SDQ_TagUtils", "InvalidQuestTagString", "错误：任务标签 [{0}] 格式非法（{1}），已保留原标签。"),
					FText::FromString(TargetQuestTagStr),
					TagValidationError),
				false,
				5.0f);
		}
		return;
	}

	const FGameplayTag ExistingTag = Manager.RequestGameplayTag(FName(*TargetQuestTagStr), false);
	if (ExistingTag.IsValid() && QuestAsset->QuestTag != ExistingTag)
	{
		FString OccupiedAssetName;
		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<FAssetData> QuestAssetList;
		AssetRegistry.GetAssetsByClass(USDQ_QuestAsset::StaticClass()->GetClassPathName(), QuestAssetList);
		for (const FAssetData& AssetData : QuestAssetList)
		{
			if (AssetData.GetSoftObjectPath() == FSoftObjectPath(QuestAsset)) continue;

			FString TagStr;
			if (AssetData.GetTagValue(TEXT("QuestTag"), TagStr))
			{
				if (SDQTagEditorUtilitiesPrivate::DoesAssetDataTagMatch(TagStr, ExistingTag))
				{
					OccupiedAssetName = AssetData.AssetName.ToString();
					break;
				}
			}
			else if (AssetData.IsAssetLoaded())
			{
				if (const USDQ_QuestAsset* OtherQuest = Cast<USDQ_QuestAsset>(AssetData.FastGetAsset()); OtherQuest && OtherQuest->QuestTag == ExistingTag)
				{
					OccupiedAssetName = OtherQuest->GetName();
					break;
				}
			}
		}

		if (bShowNotification)
		{
			const FText ErrorMsg = !OccupiedAssetName.IsEmpty()
				? FText::Format(
					NSLOCTEXT("SDQ_TagUtils", "QuestTagOccupiedByOther", "错误：任务标签 [{0}] 已被其他任务资产 [{1}] 占用！严禁重复注册！"),
					FText::FromString(TargetQuestTagStr),
					FText::FromString(OccupiedAssetName))
				: FText::Format(
					NSLOCTEXT("SDQ_TagUtils", "QuestTagAlreadyExists", "错误：任务标签 [{0}] 已在项目中注册！无法重复注册！"),
					FText::FromString(TargetQuestTagStr));
			SDQTagEditorUtilitiesPrivate::ShowTagNotification(ErrorMsg, false, 5.0f);
		}
		return;
	}

	TArray<FString> TagsToSync;
	TagsToSync.Add(TargetQuestTagStr);
	for (const TPair<FGameplayTag, FSDQ_QuestStageDef>& Pair : QuestAsset->Stages)
	{
		if (Pair.Key.IsValid())
		{
			TagsToSync.AddUnique(Pair.Key.ToString());
		}
	}

	const FString Comment = FString::Printf(TEXT("SDQ Quest Tag: %s"), *QuestAsset->GetName());
	const int32 NewAdded = RegisterTagsToProjectIni(TagsToSync, Comment);

	const FGameplayTag RegisteredTag = Manager.RequestGameplayTag(FName(*TargetQuestTagStr), false);
	if (!RegisteredTag.IsValid())
	{
		if (bShowNotification)
		{
			SDQTagEditorUtilitiesPrivate::ShowTagNotification(
				FText::Format(
					NSLOCTEXT("SDQ_TagUtils", "QuestTagRegisterFailed", "错误：无法将任务标签 [{0}] 写入 DefaultGameplayTags.ini（请检查文件只读或版本控制权限），已保留原标签。"),
					FText::FromString(TargetQuestTagStr)),
				false,
				5.0f);
		}
		return;
	}

	if (QuestAsset->QuestTag != RegisteredTag)
	{
		const FScopedTransaction Transaction(NSLOCTEXT("SDQ_TagUtils", "SyncQuestTagTx", "Sync Quest Gameplay Tag"));
		QuestAsset->Modify();
		QuestAsset->QuestTag = RegisteredTag;
		QuestAsset->PostEditChange();
		QuestAsset->MarkPackageDirty();
	}

	if (bShowNotification)
	{
		const FText Msg = NewAdded > 0
			? FText::Format(
				NSLOCTEXT("SDQ_TagUtils", "TagsRegisteredSuccess", "已成功将 {0} 个新任务/阶段标签注册到 DefaultGameplayTags.ini！"),
				FText::AsNumber(NewAdded))
			: FText::Format(
				NSLOCTEXT("SDQ_TagUtils", "TagsAlreadyUpToDate", "当前任务的所有标签（共 {0} 个）均已在项目中注册，已是最新状态。"),
				FText::AsNumber(TagsToSync.Num()));
		SDQTagEditorUtilitiesPrivate::ShowTagNotification(Msg, true, 4.0f);
	}
}

void FSDQ_TagEditorUtilities::SyncDialogueAssetTags(USDQ_DialogueAsset* DialogueAsset, bool bShowNotification)
{
	if (!DialogueAsset) return;

	const FString TrimmedIdentifier = DialogueAsset->DialogueIdentifier.IsNone()
		? FString()
		: DialogueAsset->DialogueIdentifier.ToString().TrimStartAndEnd();
	if (TrimmedIdentifier.IsEmpty())
	{
		if (bShowNotification)
		{
			SDQTagEditorUtilitiesPrivate::ShowTagNotification(
				NSLOCTEXT("SDQ_TagUtils", "EmptyDialogueIdentifier", "请先在 '对话标识名 (Dialogue Identifier)' 输入框中输入想要的标识名（例如 OrderFood 或 ShopWeapon）！"),
				false,
				4.0f);
		}
		return;
	}

	// 写死固定前缀 "Dialogue.<Type>."，策划仅需编辑标识名部分
	const FString Prefix = DialogueAsset->GetDialogueTypePrefix();
	const FString FullTagStr = FString::Printf(TEXT("%s.%s"), *Prefix, *TrimmedIdentifier);

	UGameplayTagsManager& Manager = UGameplayTagsManager::Get();
	FText TagValidationError;
	if (!Manager.IsValidGameplayTagString(FullTagStr, &TagValidationError))
	{
		if (bShowNotification)
		{
			SDQTagEditorUtilitiesPrivate::ShowTagNotification(
				FText::Format(
					NSLOCTEXT("SDQ_TagUtils", "InvalidDialogueTagString", "错误：对话标签 [{0}] 格式非法（{1}），已保留原标签。"),
					FText::FromString(FullTagStr),
					TagValidationError),
				false,
				5.0f);
		}
		return;
	}

	const FGameplayTag ExistingTag = Manager.RequestGameplayTag(FName(*FullTagStr), false);

	// 1. 如果当前对话资产自身已经绑定了该标签，提示无需重复注册
	if (ExistingTag.IsValid() && DialogueAsset->DialogueTag == ExistingTag)
	{
		if (bShowNotification)
		{
			SDQTagEditorUtilitiesPrivate::ShowTagNotification(
				FText::Format(
					NSLOCTEXT("SDQ_TagUtils", "DialogueTagsAlreadyBound", "提示：当前对话资产已经绑定标签 [{0}]，无需重复注册。"),
					FText::FromString(FullTagStr)),
				true,
				4.0f);
		}
		return;
	}

	// 2. 如果标签已在项目中存在（或属于其他对话），严禁重复注册，执行报错拦截
	if (ExistingTag.IsValid())
	{
		FString OccupiedAssetName;
		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<FAssetData> DialogueAssetList;
		AssetRegistry.GetAssetsByClass(USDQ_DialogueAsset::StaticClass()->GetClassPathName(), DialogueAssetList);
		for (const FAssetData& AssetData : DialogueAssetList)
		{
			if (AssetData.GetSoftObjectPath() == FSoftObjectPath(DialogueAsset)) continue;

			FString TagStr;
			if (AssetData.GetTagValue(TEXT("DialogueTag"), TagStr))
			{
				if (SDQTagEditorUtilitiesPrivate::DoesAssetDataTagMatch(TagStr, ExistingTag))
				{
					OccupiedAssetName = AssetData.AssetName.ToString();
					break;
				}
			}
			else if (AssetData.IsAssetLoaded())
			{
				if (const USDQ_DialogueAsset* OtherDialogue = Cast<USDQ_DialogueAsset>(AssetData.FastGetAsset()); OtherDialogue && OtherDialogue->DialogueTag == ExistingTag)
				{
					OccupiedAssetName = OtherDialogue->GetName();
					break;
				}
			}
		}

		if (bShowNotification)
		{
			const FText ErrorMsg = !OccupiedAssetName.IsEmpty()
				? FText::Format(
					NSLOCTEXT("SDQ_TagUtils", "DialogueTagOccupiedByOther", "错误：对话标签 [{0}] 已被其他对话资产 [{1}] 占用！严禁重复注册，请修改标识名！"),
					FText::FromString(FullTagStr),
					FText::FromString(OccupiedAssetName))
				: FText::Format(
					NSLOCTEXT("SDQ_TagUtils", "DialogueTagAlreadyExists", "错误：对话标签 [{0}] 已在项目中注册！无法重复注册，请修改标识名！"),
					FText::FromString(FullTagStr));
			SDQTagEditorUtilitiesPrivate::ShowTagNotification(ErrorMsg, false, 5.0f);
		}
		return;
	}

	// 3. 标签尚未存在，安全执行全新注册写入 DefaultGameplayTags.ini
	const FString Comment = FString::Printf(TEXT("SDQ Dialogue Tag: %s"), *DialogueAsset->GetName());
	RegisterTagsToProjectIni({ FullTagStr }, Comment);

	const FGameplayTag RegisteredTag = Manager.RequestGameplayTag(FName(*FullTagStr), false);
	if (!RegisteredTag.IsValid())
	{
		if (bShowNotification)
		{
			SDQTagEditorUtilitiesPrivate::ShowTagNotification(
				FText::Format(
					NSLOCTEXT("SDQ_TagUtils", "DialogueTagRegisterFailed", "错误：无法将对话标签 [{0}] 写入 DefaultGameplayTags.ini（请检查文件只读或版本控制权限），已保留原标签。"),
					FText::FromString(FullTagStr)),
				false,
				5.0f);
		}
		return;
	}

	{
		const FScopedTransaction Transaction(NSLOCTEXT("SDQ_TagUtils", "SyncDialogueTagTx", "Sync Dialogue Gameplay Tag"));
		DialogueAsset->Modify();
		DialogueAsset->DialogueTag = RegisteredTag;
		DialogueAsset->PostEditChange();
		DialogueAsset->MarkPackageDirty();
	}

	if (bShowNotification)
	{
		SDQTagEditorUtilitiesPrivate::ShowTagNotification(
			FText::Format(
				NSLOCTEXT("SDQ_TagUtils", "DialogueTagsRegisteredSuccess", "已成功注册并应用新对话标签 [{0}] 到 DefaultGameplayTags.ini！"),
				FText::FromString(FullTagStr)),
			true,
			4.0f);
	}
}
