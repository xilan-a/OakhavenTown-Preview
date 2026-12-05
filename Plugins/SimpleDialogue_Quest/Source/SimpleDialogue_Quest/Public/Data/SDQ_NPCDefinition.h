// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/Texture2D.h"
#include "GameplayTagContainer.h"
#include "UObject/SoftObjectPtr.h"
#include "SDQ_NPCDefinition.generated.h"

/**
 * NPC 资产定义（前置占位标准，供 SDQ 与未来的 NPC/角色开发工作台统一使用）。
 * 策划在对话和任务中直接选择此 DataAsset，底层自动映射并绑定 NPCTag。
 */
UCLASS(BlueprintType)
class SIMPLEDIALOGUE_QUEST_API USDQ_NPCDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** NPC 主标签，用于底层网络同步、黑板索引与好感度关联 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Identity", meta = (Categories = "NPC"))
	FGameplayTag NPCTag;

	/** NPC 在界面与对话框中展示的本地化名称 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Identity")
	FText DisplayName;

	/** NPC 简要设定或策划备注 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Identity")
	FText Description;

	/** NPC 专属小图标/头像（用于在节点图表胶囊与资产选择器中直观识别） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual")
	TSoftObjectPtr<UTexture2D> Icon;

	/** NPC 对话立绘或半身像 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual")
	TSoftObjectPtr<UTexture2D> Portrait;

	/** 获取已加载的贴图（绝不触发同步加载；优先 Icon，若 Icon 未配置或未加载则回退 Portrait） */
	UFUNCTION(BlueprintPure, Category = "Visual")
	UTexture2D* GetLoadedIcon() const
	{
		if (!Icon.IsNull())
		{
			if (UTexture2D* LoadedIcon = Icon.Get()) return LoadedIcon;
		}
		if (!Portrait.IsNull())
		{
			if (UTexture2D* LoadedPortrait = Portrait.Get()) return LoadedPortrait;
		}
		return nullptr;
	}

	/** 获取图标软引用（供异步加载；优先使用 Icon，若未配置则回退使用 Portrait） */
	UFUNCTION(BlueprintPure, Category = "Visual")
	TSoftObjectPtr<UTexture2D> GetResolvedIconSoftPtr() const
	{
		if (!Icon.IsNull()) return Icon;
		return Portrait;
	}

	/** 获取解析后的有效贴图（严格优先使用 Icon，若 Icon 未配置或加载失败再回退使用 Portrait） */
	UTexture2D* GetResolvedIcon() const
	{
		if (!Icon.IsNull())
		{
			if (UTexture2D* LoadedIcon = Icon.LoadSynchronous()) return LoadedIcon;
		}
		if (!Portrait.IsNull())
		{
			if (UTexture2D* LoadedPortrait = Portrait.LoadSynchronous()) return LoadedPortrait;
		}
		return nullptr;
	}

	TSoftObjectPtr<UTexture2D> GetIconSoftPtr() const
	{
		return GetResolvedIconSoftPtr();
	}

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("SDQ_NPCDefinition"), GetFName());
	}
};
