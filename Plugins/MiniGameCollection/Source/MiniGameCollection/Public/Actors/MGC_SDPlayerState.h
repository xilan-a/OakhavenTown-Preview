// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Types/MGC_SDTypes.h"
#include "MGC_SDPlayerState.generated.h"

/** 身份下发（仅拥有端触发；服务端写入后本机立即触发） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnSDSecretRoleChanged, EMGC_SDRole, NewRole);

/** 幽灵态变化（各端触发；bGhost 为公开信息） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnSDGhostChanged, bool, bIsGhost);

/** 已完成任务数变化（各端触发；公开信息，本机增量驱动头顶 "+1 TASK" 反馈） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnSDCompletedTaskCountChanged, int32, NewCount);

/** 击杀冷却变化（仅拥有端触发；本机 KILL 跳变检测订阅） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnSDKillCdChanged, float, NewRemaining);

/**
 * 《社交推理》PlayerState：身份/幽灵/冷却/任务计数的复制载体。
 *
 * 安全铁律（最高优先级）：身份仅两条下发通路，均为 COND_OwnerOnly（只有拥有端能收到）——
 *   1) SecretRole        ：自己的身份；非拥有端恒为默认 Crewmate，读不出他人身份
 *   2) KnownImpostorSeats：仅内鬼席位被服务端填充同伙名单；船员客户端恒为空数组
 * 严禁把上述任一字段改为公开复制，也严禁在 GameState 或其他公开复制结构中新增身份字段。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_SDPlayerState : public AMGC_PlayerStateBase
{
	GENERATED_BODY()

public:
	AMGC_SDPlayerState();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---------------- 复制状态 ----------------

	/** 自己的身份（仅拥有端有效；其他端恒为 Crewmate） */
	UPROPERTY(ReplicatedUsing = OnRep_SecretRole, BlueprintReadOnly, Category = "MGC|SD")
	EMGC_SDRole SecretRole = EMGC_SDRole::Crewmate;

	/** 同伙内鬼席位（仅内鬼拥有端非空；船员客户端恒为空） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|SD")
	TArray<int32> KnownImpostorSeats;

	/** 幽灵态（公开信息，公开复制；幽灵船员仍可做任务） */
	UPROPERTY(ReplicatedUsing = OnRep_Ghost, BlueprintReadOnly, Category = "MGC|SD")
	bool bGhost = false;

	/** 击杀冷却剩余秒数（仅拥有端；内鬼 UI 用） */
	UPROPERTY(ReplicatedUsing = OnRep_KillCdRemaining, BlueprintReadOnly, Category = "MGC|SD")
	float KillCdRemaining = 0.f;

	/** 已完成任务数（公开） */
	UPROPERTY(ReplicatedUsing = OnRep_CompletedTaskCount, BlueprintReadOnly, Category = "MGC|SD")
	int32 CompletedTaskCount = 0;

	/** 本机待完成任务点编号清单（仅船员拥有端非空，COND_OwnerOnly） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|SD")
	TArray<int32> PendingTaskStations;

	// ---------------- 服务端 setter（写完本机立即触发 OnRep 效果） ----------------

	void SetSecretRole(EMGC_SDRole InRole);
	void SetKnownImpostors(const TArray<int32>& InSeats);
	void SetGhost(bool bInGhost);
	void SetKillCd(float InRemainingSeconds);
	void AddCompletedTask();
	void SetPendingTaskStations(const TArray<int32>& InStations);

	// ---------------- 事件 ----------------

	/** 身份下发（仅拥有端触发） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|SD")
	FMGC_OnSDSecretRoleChanged OnSecretRoleChanged;

	/** 幽灵态变化（各端触发） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|SD")
	FMGC_OnSDGhostChanged OnGhostChanged;

	/** 已完成任务数变化（各端触发） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|SD")
	FMGC_OnSDCompletedTaskCountChanged OnCompletedTaskCountChanged;

	/** 击杀冷却变化（仅拥有端触发） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|SD")
	FMGC_OnSDKillCdChanged OnKillCdChanged;

protected:
	UFUNCTION()
	void OnRep_SecretRole();

	UFUNCTION()
	void OnRep_Ghost();

	UFUNCTION()
	void OnRep_CompletedTaskCount();

	UFUNCTION()
	void OnRep_KillCdRemaining();
};
