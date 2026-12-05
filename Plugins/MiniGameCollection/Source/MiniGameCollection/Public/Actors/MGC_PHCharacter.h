// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Types/MGC_PHTypes.h"
#include "MGC_PHCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
class UInputAction;
class UInputMappingContext;
class USoundBase;
class AMGC_PHPlayerController;
class AMGC_PHPlayerState;
struct FInputActionValue;

/**
 * 《物品躲猫猫》角色（插件自带的独立可玩实现，纯引擎资产，零项目依赖）。
 *
 * - 占位身体照 Shooter（胶囊 42/96 + 圆柱/球 + 越肩相机）；变身时 BodyVisual/HeadVisual
 *   隐藏、DisguiseMesh 换目标网格（服务端预计算的缩放/Z 偏移，两端只管摆放）
 * - CurrentDisguise / bPropLocked 为复制属性：服务端 GameMode 写入，各端 OnRep 应用表现
 * - 锁定（定格）：DisableMovement（MOVE_None 彻底冻结，含跳跃/重力）+ Velocity 清零 + 停跟控制器 Yaw
 *   （胶囊含伪装网格不再旋转，相机仍自由观察）；解锁恢复 MOVE_Walking
 * - 输入照 Shooter：代码构建 EnhancedInput 上下文（Reload/Ads 为占位不绑定）；
 *   左键 = 伪装者本地射线选道具（距离读 GS 配置 MorphRangeCm）→ Server_PHMorph / 猎人 → Server_PHFire；
 *   右键 = 伪装者切换锁定；跳跃在锁定时本地门控
 * - 口哨表现：订阅 GS OnWhistleNative，自身席位被点名的端头顶亮出小球 + W 金字
 *   （本地显隐 0.8s 内 3 次缩放脉冲 + 3D 口哨音），抬升至掩体上方
 * - 打磨波（本地表现，零新增复制通道）：变身入场缩放演出 0.3→1（0.2s）+ "MORPHED" 青字；
 *   定格锁定时本机头顶 "LOCKED" 黄色常驻小字（仅本机可见）；猎人开火即时 "HIT"/"MISS" 预测反馈
 *   （与服务器同参射线本地预测，服务端裁决不变）
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_PHCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AMGC_PHCharacter();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void UnPossessed() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---------------- 服务端写入（GameMode 裁决后调用） ----------------

	/** 服务端：写入伪装并立即本端应用（客户端经 OnRep_DisguiseInfo 应用） */
	void ServerSetDisguise(const FMGC_PHDisguiseInfo& Info)
	{
		CurrentDisguise = Info;
		ApplyDisguise();
	}

	/** 服务端：写入定格状态并立即本端应用（客户端经 OnRep_PropLocked 应用） */
	void ServerSetPropLocked(bool bLocked)
	{
		bPropLocked = bLocked;
		ApplyLockState();
	}

	// ---------------- 各端读取 ----------------

	UFUNCTION(BlueprintPure, Category = "MGC|PropHunt")
	const FMGC_PHDisguiseInfo& GetDisguise() const { return CurrentDisguise; }

	UFUNCTION(BlueprintPure, Category = "MGC|PropHunt")
	bool IsPropLocked() const { return bPropLocked; }

	// ---------------- 变身拒绝反馈（本地端） ----------------

	/** 本地头顶提示（服务端拒绝变身回执触发），短暂显示后自隐 */
	void ShowMorphHint();
	void HideMorphHint();

protected:
	// ---------------- 复制回调与应用 ----------------

	UFUNCTION()
	void OnRep_DisguiseInfo();

	UFUNCTION()
	void OnRep_PropLocked();

	/** 互斥外观：有效伪装隐藏身体占位并摆出目标网格；无效还原（bPlayMorphFeedback 控制变身演出） */
	void ApplyDisguise(bool bPlayMorphFeedback = true);

	/** 定格/解锁：DisableMovement 冻结（含跳跃）与 MOVE_Walking 恢复切换（相机仍自由旋转观察） */
	void ApplyLockState();

	/** 阶段/队伍速度（两端各自执行，保证客户端预测一致；锁定时恒 0） */
	void ApplyPhaseSpeed();

	// ---------------- 输入（本地端） ----------------

	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);

	/** 空格：锁定（定格）时本地门控不触发跳跃（审计 P1），其余走 ACharacter::Jump */
	void OnJumpInput();

	/** 左键：伪装者本地射线选道具 → Server_PHMorph；猎人 → Server_PHFire + 本地即时反馈预测 */
	void OnFireInput();

	/** 右键：伪装者切换定格锁定 */
	void OnLockInput();

	// ---------------- 口哨表现（各端本地） ----------------

	void HandleWhistle(const TArray<int32>& PropSeats);
	void ShowWhistleMarker();
	void HideWhistleMarker();

	/** 口哨标记显示期间的缩放脉冲（Tick 驱动：0.8s 内 3 次鼓包，审计 P3） */
	void TickWhistlePulse();

	// ---------------- 打磨波本地表现（零新增复制通道） ----------------

	/** 变身入场演出：DisguiseMesh 从 0.3 倍插值回目标缩放（0.2s，Tick 驱动） */
	void TickMorphScaleIn();

	/** 定格锁定指示显隐：bPropLocked && 本机控制才显示（仅本机可见的本地判断，Tick 每帧刷新） */
	void UpdateLockIndicator();

	/**
	 * 猎人开火即时反馈（本地预测表现，服务端裁决不变）：与服务端 SubmitFire 同参射线——
	 * 命中存活伪装者 → 命中点金 "HIT -N"；命中其他实体 → 弹着点红 "MISS -N"；空射不反馈。
	 * 门镜像服务端（猎杀期/自身存活/0.3s 射速），被服务端丢弃的意图不出假反馈。
	 */
	void PredictHunterFireFeedback(AMGC_PHPlayerController* PC, const AMGC_PHPlayerState* PS);


	// ---------------- 组件 ----------------

	/** 占位身体（圆柱）与头（球）：变身时隐藏 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TObjectPtr<UStaticMeshComponent> BodyVisual;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TObjectPtr<UStaticMeshComponent> HeadVisual;

	/** 伪装网格：NoCollision（命中走胶囊体），默认隐藏 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TObjectPtr<UStaticMeshComponent> DisguiseMesh;

	/** 口哨表现标记：头顶高亮小球 + W 金字（本地显隐，不复制；抬升至掩体上方并带缩放脉冲） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TObjectPtr<UStaticMeshComponent> WhistleBall;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TObjectPtr<UTextRenderComponent> WhistleText;

	/** 变身拒绝反馈：本地头顶提示文字（仅 Owner 端短暂显示，审计 P5） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TObjectPtr<UTextRenderComponent> MorphHintText;

	/** 定格锁定指示：本机头顶 "LOCKED" 黄色常驻小字（仅本机可见——构造即隐藏，仅本机端按 bPropLocked 展开） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TObjectPtr<UTextRenderComponent> LockHintText;

	/** 口哨提示音（引擎占位正弦 ping /Engine/EngineSounds/1kSineTonePing，各端本地 3D 播放，审计 P3） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TObjectPtr<USoundBase> WhistleSound = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TObjectPtr<UCameraComponent> FollowCamera;

	// ---------------- 状态 ----------------

	/** 当前伪装（服务端写入复制；OnRep 应用互斥外观） */
	UPROPERTY(ReplicatedUsing = OnRep_DisguiseInfo, BlueprintReadOnly, Category = "MGC|PropHunt")
	FMGC_PHDisguiseInfo CurrentDisguise;

	/** 定格锁定（服务端写入复制；OnRep + 服务端直调应用） */
	UPROPERTY(ReplicatedUsing = OnRep_PropLocked, BlueprintReadOnly, Category = "MGC|PropHunt")
	bool bPropLocked = false;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> InputContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Move;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Look;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Fire;

	/** 占位（BuildShooterContext 生成，不绑定逻辑） */
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Ads;

	/** 占位（BuildShooterContext 生成，不绑定逻辑） */
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Reload;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Jump;

	/** 锁定键（自建 IA，右键） */
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_PropLock;

	FTimerHandle WhistleTimer;

	/** 变身拒绝头顶提示的自隐定时器（本地） */
	FTimerHandle MorphHintTimer;

	/** 口哨脉冲进行中（本地；Show/Hide 维护，Tick 读取驱动缩放脉冲） */
	bool bWhistleMarkerActive = false;

	/** 口哨标记本次显示时的世界时间（脉冲相位基准） */
	double WhistleMarkerShowWorldTime = 0.0;

	/** 变身入场演出进行中（本地 Tick 驱动 0.3→1 倍缩放插值；应用/还原切换时维护） */
	bool bMorphScaleAnimActive = false;

	/** 变身入场演出开始的世界时间（插值相位基准） */
	double MorphScaleAnimStartWorldTime = 0.0;

	/** 猎人开火本地预测的上次世界时间（0.3s 射速门镜像服务端；只门反馈，不拦意图上报） */
	double LastPredictFireWorldTime = 0.0;
};
