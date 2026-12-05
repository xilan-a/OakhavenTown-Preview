// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Types/MGC_SDTypes.h"
#include "MGC_SDCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
class UActorComponent;
class UInputAction;
class UInputMappingContext;
class AMGC_SDPlayerController;
class AMGC_SDPlayerState;
struct FInputActionValue;

/**
 * 《社交推理》角色：越肩第三人称占位圆柱（照《射击对决》角色灰盒风，项目 BP 可整体替换 PawnClass）。
 *
 * 输入：代码构建 EnhancedInput 上下文（复用 UMGC_InputLibrary::BuildShooterContext，
 * 只取移动/视角/开火/跳跃四槽，开镜/换弹槽传占位动作不绑定）。
 * 开火键 = 内鬼击杀意图：本机身份为内鬼且非幽灵时经 PC->Server_SDTryKill 上报 ——
 * 身份读 COND_OwnerOnly 的 SecretRole，非内鬼端在本地即被拦截（服务端仍会二次校验）。
 *
 * 幽灵态：bGhost 在 PlayerState 公开复制，两端各自驱动表现 ——
 * 胶囊无碰撞（穿墙）+ 飞行移动；可见性规则（纯本地表现：组件级 SetVisibility 不进复制通道，
 * 严禁写 bHidden——它是复制属性，服务端写入会向全员复制覆盖幽灵端"看得见同伙幽灵"的本地判定）：
 * 本机玩家是幽灵才能看见其他幽灵。刷新为事件驱动（PS OnRep_Ghost / 新角色 BeginPlay，经本世界注册表）。
 * 移速两端同构（照 AMGC_ShooterCharacter::ApplyPhaseSpeed）：读本端 GS 复制阶段 + 本机 PS bGhost
 * 本地写入 MaxWalkSpeed（非复制属性），触发点 BeginPlay / GS 阶段与移速委托 / OnRep_Ghost；
 * GameMode 的服务端 SetSeatedMaxWalkSpeed 仅作兜底。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_SDCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AMGC_SDCharacter();

	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void UnPossessed() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

protected:
	virtual void OnRep_PlayerState() override;

public:
	// ---------------- 幽灵态 ----------------

	/** 幽灵态表现（两端执行；本地 PS bGhost 变化驱动）：无碰撞穿墙 + 飞行 */
	void ApplyGhostVisuals(bool bInGhost);

	/**
	 * 单个角色的幽灵可见性判定（每端本地执行）：
	 * 对方是幽灵且本机玩家不是幽灵 → 隐藏本体网格（组件级 SetVisibility，非复制属性）；
	 * 本机玩家是幽灵 → 所有幽灵可见。
	 */
	void RefreshGhostVisibilityFor(AMGC_SDCharacter* Other);

	/** 全场幽灵可见性刷新（事件驱动：任一角色幽灵态变化 / 新角色入场时调用一次，经本世界注册表遍历） */
	void RefreshAllGhostVisibility();

	/**
	 * 阶段移速（两端同构，照 AMGC_ShooterCharacter::ApplyPhaseSpeed）：
	 * 读本端 GS 的复制阶段 + 本机 PS bGhost（变化时经 HandleGhostChanged 触发重算）——
	 * Meeting/Voting/Ejection 锁 0；FreeRoam/Finished 用 GS 下发的配置移速。
	 * MaxWalkSpeed 非复制属性，各端本地写入与服务器兜底一致，消除客户端橡皮筋。
	 */
	void ApplyPhaseSpeed();

	/** GameMode 下发移速（服务端兜底路径保留；主链路为 ApplyPhaseSpeed 两端同构） */
	void SetMaxWalkSpeed(float InSpeed);

	/** 是否幽灵（读 PlayerState 的公开 bGhost） */
	UFUNCTION(BlueprintPure, Category = "MGC|SD")
	bool IsSDGhost() const;

	/** 本机玩家是否幽灵（无本地玩家/专用服务器时 false） */
	bool LocalPlayerIsGhost() const;

	UFUNCTION(BlueprintPure, Category = "MGC|SD")
	UActorComponent* GetInteractor() const { return Interactor; }

	/** 本地长按交互进度 [0..1]（供 HUD 绘制读条；0 表示当前无长按） */
	float GetInteractionHoldProgress() const;

	/** 本地长按交互说明文本 */
	const FString& GetInteractionHoldLabel() const { return ActiveHoldLabel; }

protected:
	// ---------------- 输入（本地端） ----------------

	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);

	/** IA_Fire(Started)：内鬼击杀意图上报（本地身份门卫后转发 PC） */
	void OnFireInput();

	/** IA_SDSabotage(Started)：内鬼触发反应堆破坏（Q 键） */
	void OnSabotageInput();

	/** IA_SDInteract(Started/Completed)：F/E 点按或长按交互（兼容 EI 交互器与无 EI 纯插件运行） */
	void OnInteractStarted();
	void OnInteractEnded();
	AActor* FindTargetInteractable() const;
	void TickInteractionHold(float DeltaSeconds);

	// ---------------- 本机表现反馈（纯本地，不复制） ----------------

	/**
	 * 身份揭示（开局高潮，镜头前大字）：内鬼经 OnRep_SecretRole 触发（红 + 同伙行）；
	 * 船员的 SecretRole 恒为默认值不产生复制事件，由任务总目标到达（HandleTaskProgressChanged）
	 * 武装兜底定时器延迟揭示 —— 内鬼 OnRep 晚到仍会覆盖展示。
	 */
	UFUNCTION()
	void HandleSecretRoleChanged(EMGC_SDRole NewRole);

	/** 身份揭示兜底（定时器到点）：读当前 SecretRole 展示，本机一次 */
	UFUNCTION()
	void HandleRevealFallback();

	/** 任务总目标首次到达（GS OnRep）→ 武装身份揭示兜底定时器（仅本机入座玩家） */
	UFUNCTION()
	void HandleTaskProgressChanged(int32 Progress, int32 Total);

	/** 本机击杀反馈：击杀意图窗口内冷却跳变（服务端重置）→ 镜头前 "KILL" */
	UFUNCTION()
	void HandleKillCdChanged(float NewRemaining);

	/** 本机任务完成反馈：已完成任务计数增长 → 头顶 "+1 TASK"（服务端确认后的计数） */
	UFUNCTION()
	void HandleCompletedTaskCountChanged(int32 NewCount);

	/** 镜头前身份揭示（IMPOSTOR 红 + WITH: Px 同伙行 / CREWMATE 绿；仅本机入座玩家） */
	void ShowRoleReveal();

	/** 头顶席位号牌刷新（Tick 缓存比对：席位/幽灵态变化才写入，避免逐帧 SetText） */
	void RefreshSeatLabel();

	// ---------------- 委托订阅（移速/幽灵可见性事件驱动） ----------------

	/** GS 阶段变化（OnRep_SDPhase 链）→ 重算移速 */
	UFUNCTION()
	void HandleSDPhaseChanged(EMGC_SDPhase NewPhase);

	/** GS 生效移速同步到达 → 重算移速 */
	UFUNCTION()
	void HandleConfiguredMoveSpeedChanged();

	/** 本机 PS bGhost 变化（OnRep_Ghost 链）→ 幽灵表现 + 移速 + 全场可见性刷新 */
	UFUNCTION()
	void HandleGhostChanged(bool bInGhost);

	/** 订阅 GS/PS 委托（GS/PS 客户端晚于 Pawn 就绪时由 Tick 兜底补订） */
	void EnsureDelegatesBound();

	/** 订阅当前 PS 的 OnGhostChanged（PS 换绑时先解旧），并补齐当前幽灵表现/移速/可见性 */
	void BindPlayerStateDelegates();

	/** 本世界存活角色注册表：BeginPlay 注册 / EndPlay 注销（幽灵可见性事件驱动遍历用） */
	void RegisterLiveCharacter();
	void UnregisterLiveCharacter();

	// ---------------- 组件 ----------------

	/** 占位身体（圆柱）：灰盒可读 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<UStaticMeshComponent> BodyVisual;

	/** 头顶席位号牌（投票可玩性根基）：P1..P8，存活白/幽灵灰；幽灵号牌仅幽灵端可见（随 BodyVisual 同规则） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<UTextRenderComponent> SeatLabel;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<UCameraComponent> FollowCamera;

	/** UEI 交互器：F 键交互链（任务长按/报告尸体/紧急按钮/修复反应堆） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<UActorComponent> Interactor;

	// ---------------- 输入状态 ----------------

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> InputContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Move;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Look;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Fire;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Jump;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> InteractContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_SDInteract;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_SDSabotage;

	TWeakObjectPtr<AActor> ActiveHoldTarget;
	float ActiveHoldElapsed = 0.f;
	float ActiveHoldDuration = 0.f;
	FString ActiveHoldLabel;

	/** 本地已应用的幽灵态（检测 PS bGhost 变化用） */
	bool bAppliedGhost = false;

	// ---------------- 本机表现状态（不复制） ----------------

	/** 身份揭示已展示（本机一次；内鬼 OnRep 晚到可覆盖船员兜底文案） */
	bool bRevealShown = false;

	/** 身份揭示兜底已武装（任务总目标首次到达） */
	bool bRevealFallbackArmed = false;

	/** 上次击杀冷却值（KILL 跳变检测基准；-1 = 未初始化） */
	float LastKillCdKnown = -1.f;

	/** 上次已完成任务数（+1 TASK 增量检测基准） */
	int32 LastTaskCountKnown = 0;

	/** 最近一次冷却就绪击杀意图的本机时间（KILL 窗口判定；远小于任何会议时长） */
	double KillAttemptWorldTime = -1e9;

	/** 号牌缓存（席位/幽灵态变化检测，Tick 内比对） */
	int32 CachedLabelSeat = INDEX_NONE;
	bool CachedLabelGhost = false;

	/** 身份揭示兜底定时器 */
	FTimerHandle RevealFallbackTimer;

	/** 已订阅 GS 委托标记（GS 就绪前避免重复绑定） */
	bool bGameStateDelegatesBound = false;

	/** 已绑幽灵委托的 PS（PS 换绑时先解旧；UPROPERTY 防 GC 悬挂） */
	UPROPERTY(Transient)
	TObjectPtr<AMGC_SDPlayerState> GhostBoundPS = nullptr;
};
