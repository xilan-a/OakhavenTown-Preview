// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "Modules/MGC_MinigameSettingSection.h"
#include "Types/MGC_ShooterTypes.h"
#include "MGC_ShooterSettingSection.generated.h"

class UMGC_ShooterWeaponDef;

/**
 * 《射击对决》设置分区：规则/缩圈/血量/移速/FOV + 武器目录 + 角色替换 + 表现注入。
 * 出现在 UMGC_MinigameSettings 合集的 Sections 工作台里，策划按段配置。
 */
UCLASS(EditInlineNew, BlueprintType)
class MINIGAMECOLLECTION_API UMGC_ShooterSettingSection : public UMGC_MinigameSettingSection
{
	GENERATED_BODY()

public:
	UMGC_ShooterSettingSection()
	{
		GameId = TEXT("Shooter");
		DisplayName = FText::AsCultureInvariant(TEXT("2v2 射击对决"));
	}

	virtual FText GetSectionDescription() const override
	{
		return FText::AsCultureInvariant(TEXT("回合流程、缩圈、血量、移速与 FOV；武器目录（加枪零代码）；角色整体替换与表现注入。"));
	}

	virtual FText GetSectionSummary() const override
	{
		return FText::AsCultureInvariant(FString::Printf(TEXT("武器 %d 把 · 先赢 %d 回合"), WeaponCatalog.Num(), Config.RoundsToWin));
	}

	/** 比赛规则配置（回合/缩圈/血量/队伍） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter")
	FMGC_ShooterConfig Config;

	/**
	 * 武器目录（加枪零代码：新建 UMGC_ShooterWeaponDef 资产拖进来；
	 * 空目录时 GameMode 回退内置 6 把默认枪，开箱可玩）。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter")
	TArray<TObjectPtr<UMGC_ShooterWeaponDef>> WeaponCatalog;

	/**
	 * 角色 Pawn 类（解耦点①）。空 = 插件自带 AMGC_ShooterCharacter；
	 * 指向项目 BP（GASP 角色实现 UMGC_ShooterCombatant 接口）即完成角色接入。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter")
	TSubclassOf<APawn> PawnClass;

	/** 曳光弹表现体（解耦点②，可选）：射击事件在各端本地生成一次 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Visual")
	TSubclassOf<AActor> TracerClass;

	/** 爆炸表现体（可选） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Visual")
	TSubclassOf<AActor> ExplosionFxClass;

	/** 弹着点表现体（可选） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Visual")
	TSubclassOf<AActor> ImpactFxClass;

	// ---------------- 查询与作者化 ----------------

	/** 目录 → 数值数组（规则层初始化用） */
	void BuildCatalogStats(TArray<FMGC_ShooterWeaponStats>& OutStats) const;

	/** 内置默认武器目录数值（无配置时的开箱回退；与文档 §3.1 一致，米 → 厘米 ×100） */
	static TArray<FMGC_ShooterWeaponStats> MakeDefaultCatalogStats();

#if WITH_EDITOR
	/** 编辑器作者化：默认分区（Outer=合集；缺武器资产时在 SettingsDir 下自动创建 DA_MGC_Shooter_*） */
	static UMGC_ShooterSettingSection* MakeDefaultForEditor(UObject* Outer, const FString& SettingsDir);
#endif
};
