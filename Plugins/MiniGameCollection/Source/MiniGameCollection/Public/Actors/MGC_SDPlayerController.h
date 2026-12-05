// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_PlayerControllerBase.h"
#include "Types/MGC_SDTypes.h"
#include "MGC_SDPlayerController.generated.h"

class UInputAction;
class UInputMappingContext;
class AMGC_SDGameState;
struct FInputActionValue;

/**
 * 《社交推理》玩家控制器：投票键路由 + 击杀意图转发 + 本机阶段/破坏演出。
 *
 * 投票键：SetupInputComponent 自建小上下文（照 UMGC_InputLibrary 内部做法：
 * NewObject<UInputAction> + NewObject<UInputMappingContext> + MapKey）——
 * 数字键 One..Eight = 投席位 0..7，P = 弃票（INDEX_NONE）；仅本地控制器挂上下文。
 * 击杀键走角色的 IA_Fire（左键），M 键不设。
 * 服务端权威：投票/击杀全部转发 GameMode 的 Submit*（规则层校验阶段/存活/冷却/票权）。
 *
 * 本机演出（纯本地，不复制；GS 委托驱动）：
 * - Meeting 开始 → 镜头前 "MEETING!"（红大字）
 * - Ejection → 镜头前 "P%d EJECTED" / "NO ONE EJECTED"（身份后缀仅本机合法可知时附加）
 * - 破坏进行中 → PlayerCameraManager 手动淡变红色屏幕警示，解除即恢复
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_SDPlayerController : public AMGC_PlayerControllerBase
{
	GENERATED_BODY()

public:
	AMGC_SDPlayerController();

	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupInputComponent() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ---------------- 客户端入口 ----------------

	/** 请求击杀（角色的开火键调用；本地身份门卫已在角色侧） */
	UFUNCTION(BlueprintCallable, Category = "MGC|SD")
	void RequestTryKill() { Server_SDTryKill(); }

	/** 投票（TargetSeat = INDEX_NONE 弃票） */
	UFUNCTION(BlueprintCallable, Category = "MGC|SD")
	void RequestVote(int32 TargetSeat) { Server_SDVote(TargetSeat); }

	// ---------------- 服务端 RPC ----------------

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SDTryKill();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SDVote(int32 TargetSeat);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SDSabotage();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SDInteractActor(AActor* TargetActor);

protected:
	/** 本机席位（未入座返回 INDEX_NONE） */
	int32 ResolveSeat() const;

	// ---------------- 本机阶段/破坏演出（纯本地；GS 就绪前由 Tick 兜底补订） ----------------

	/** 订阅 GS 状态委托（客户端 GS 晚于 PC 就绪时由 Tick 兜底补订；晚绑补齐当前破坏状态） */
	void EnsureGameStateDelegatesBound();

	/** 阶段变化 → 镜头前大字（MEETING! 红 / 放逐结果白） */
	UFUNCTION()
	void HandleSDPhaseChanged(EMGC_SDPhase NewPhase);

	/** 破坏状态变化 → 本机 PlayerCameraManager 红色屏幕警示（0.35），解除即恢复 */
	UFUNCTION()
	void HandleSabotageChanged(bool bActive);

	/**
	 * 本机是否合法可知"被放逐者是内鬼"（身份铁律：GS 无任何身份字段，公开揭示通道不存在）——
	 * 仅两种 OwnerOnly 来源：自己是被放逐的内鬼（自己的 SecretRole）/ 同伙内鬼被放逐（KnownImpostorSeats）。
	 */
	bool LocalKnowsEjectedImpostor(const AMGC_SDGameState* GS, int32 EjectedSeat) const;

	// ---------------- 投票键处理 ----------------

	void HandleVote(int32 TargetSeat);

	UFUNCTION()
	void HandleVoteSeat0();

	UFUNCTION()
	void HandleVoteSeat1();

	UFUNCTION()
	void HandleVoteSeat2();

	UFUNCTION()
	void HandleVoteSeat3();

	UFUNCTION()
	void HandleVoteSeat4();

	UFUNCTION()
	void HandleVoteSeat5();

	UFUNCTION()
	void HandleVoteSeat6();

	UFUNCTION()
	void HandleVoteSeat7();

	UFUNCTION()
	void HandleVoteSkip();

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> InputContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Vote0;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Vote1;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Vote2;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Vote3;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Vote4;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Vote5;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Vote6;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Vote7;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_VoteSkip;

	/** 已订阅 GS 委托标记（GS 就绪前避免重复绑定） */
	bool bGameStateDelegatesBound = false;
};
