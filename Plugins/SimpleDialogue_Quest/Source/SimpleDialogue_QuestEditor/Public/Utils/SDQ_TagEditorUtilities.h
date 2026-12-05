// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"

class USDQ_QuestAsset;
class USDQ_DialogueAsset;

class SIMPLEDIALOGUE_QUESTEDITOR_API FSDQ_TagEditorUtilities
{
public:
	/** 批量将 Tag 写入 DefaultGameplayTags.ini 并即时注册到引擎，返回新注册的 Tag 数量 */
	static int32 RegisterTagsToProjectIni(const TArray<FString>& TagsToRegister, const FString& DefaultComment = TEXT("SDQ Auto Generated"));

	/** 同步并注册 Quest 资产及其所有阶段的 GameplayTag */
	static void SyncQuestAssetTags(USDQ_QuestAsset* QuestAsset, bool bShowNotification = true);

	/** 同步并注册 Dialogue 资产相关的 GameplayTag */
	static void SyncDialogueAssetTags(USDQ_DialogueAsset* DialogueAsset, bool bShowNotification = true);
};
