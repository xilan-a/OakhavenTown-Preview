// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "MGC_MinigameSettingSection.generated.h"

/**
 * 小游戏设置分区抽象基类（每个子游戏派生一个 Section）。
 * 挂在 UMGC_MinigameSettings::Sections（EditInlineNew + Instanced），
 * 由专用编辑器「小游戏设置」以左侧游戏列表 + 右侧分区 Details 的形式统一维护。
 */
UCLASS(Abstract, BlueprintType, EditInlineNew, DefaultToInstanced)
class MINIGAMECOLLECTION_API UMGC_MinigameSettingSection : public UObject
{
	GENERATED_BODY()

public:
	/** 分区唯一标识（如 "Floor" / "Shooter" / "Chess" / "DouDiZhu" / "Blackjack"） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Section")
	FName GameId;

	/** 编辑器左栏展示名 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Section")
	FText DisplayName;

	/** 分区简述（显示在编辑器顶部横幅） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Section")
	FText Description;

	virtual FText GetSectionDescription() const { return Description; }
	virtual FText GetSectionSummary() const { return FText::GetEmpty(); }
};
