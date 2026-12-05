// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Types/MGC_ShooterTypes.h"
#include "MGC_ShooterCombatant.generated.h"

/**
 * 射击小游戏战斗者接口 —— 插件与外部角色系统（GASP/CCB 等）之间的解耦桥。
 *
 * MGC 的规则层只认"席位 + 血量"（服务器权威）；本接口负责把 MGC 的判定结果
 * 通知到任意 Pawn/Actor 上做表现与外部系统联动。项目侧：
 * - 让 GASP 角色 BP 实现本接口，覆写 MGC_OnDamaged/MGC_OnKilled 桥接 CCB 受击反应/死亡表现
 * - MGC_ShooterGameMode 的 PawnClass 配置项指向该 BP 即完成接入，MGC 不引用其任何类型
 */
UINTERFACE(MinimalAPI, BlueprintType)
class UMGC_ShooterCombatant : public UInterface
{
	GENERATED_BODY()
};

class MINIGAMECOLLECTION_API IMGC_ShooterCombatant
{
	GENERATED_BODY()

public:
	/** 是否为有效战斗目标（服务端判定用；默认 true，项目可按外部存活状态覆写） */
	UFUNCTION(BlueprintNativeEvent, Category = "MGC|Shooter")
	bool MGC_IsAliveCombatant() const;

	/** 受击通知（服务器调用；各端也可用于本地反馈，项目 BP 桥接受击反应） */
	UFUNCTION(BlueprintNativeEvent, Category = "MGC|Shooter")
	void MGC_OnDamaged(const FMGC_ShooterDamageFeedback& Feedback);

	/** 死亡通知（服务器调用；项目 BP 桥接死亡表现/外部系统） */
	UFUNCTION(BlueprintNativeEvent, Category = "MGC|Shooter")
	void MGC_OnKilled(const FMGC_ShooterDamageFeedback& Feedback);

	/** 回合重生通知（传送/换弹/视觉复位后调用） */
	UFUNCTION(BlueprintNativeEvent, Category = "MGC|Shooter")
	void MGC_OnRoundRespawned();
};
