// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Ports/MGC_ShooterCombatant.h"
#include "MGC_ShooterCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class USceneComponent;
class UMaterialInstanceDynamic;
class UInputAction;
class UInputMappingContext;
class AMGC_ShooterPlayerController;
struct FInputActionValue;

/**
 * 《射击对决》默认角色（插件自带的独立可玩实现，纯引擎资产，零项目依赖）。
 *
 * 解耦说明：本类是实现 UMGC_ShooterCombatant 接口的"参考实现"。项目侧用 GASP 角色 BP
 * 实现同一接口后，把 GameMode 预设的 PawnClass 指向它即可整体替换本类 ——
 * MGC 规则层只通过接口与角色对话，不依赖本类的具体形态。
 *
 * 输入：代码构建 EnhancedInput 上下文（UMGC_InputLibrary），不依赖任何项目 IMC/IA 资产。
 * 阶段锁速：Freeze/RoundEnd/MatchEnd 锁定移动（读 GameState 复制阶段）。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_ShooterCharacter : public ACharacter, public IMGC_ShooterCombatant
{
	GENERATED_BODY()

public:
	AMGC_ShooterCharacter();

	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void UnPossessed() override;
	virtual void OnRep_PlayerState() override;
	virtual void PossessedBy(AController* NewController) override;

	// ---------------- IMGC_ShooterCombatant（接口桥；项目 BP 可在蓝图里覆写） ----------------

	virtual bool MGC_IsAliveCombatant_Implementation() const override;
	virtual void MGC_OnDamaged_Implementation(const FMGC_ShooterDamageFeedback& Feedback) override;
	virtual void MGC_OnKilled_Implementation(const FMGC_ShooterDamageFeedback& Feedback) override;
	virtual void MGC_OnRoundRespawned_Implementation() override;

	/** 枪口世界位置（弹道起点基准） */
	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	FVector GetMuzzleLocation() const;

protected:
	// ---------------- 输入（本地端） ----------------

	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void OnFireStarted();
	void OnFireStopped();
	void OnAdsStarted();
	void OnAdsStopped();
	void OnReload();

	/** 组装开火命令并上报（按下沿/按住/松开共用） */
	void SendFireCommand(bool bTriggerDown, bool bTriggerHeld);

	/** Auto 武器按住期间的命令保活（低频重发，防丢包卡射） */
	void FireKeepaliveTick();

	/** 阶段/武器推导移动速度（服务器与本地端各自执行） */
	void ApplyPhaseSpeed();

	/** 队伍配色（占位表现；项目 BP 可整体替换） */
	void ApplyTeamVisual();

	// ---------------- 组件 ----------------

	/** 占位身体（圆柱）与头（球）：同时近似命中体轮廓，灰盒可读 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Shooter")
	TObjectPtr<UStaticMeshComponent> BodyVisual;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Shooter")
	TObjectPtr<UStaticMeshComponent> HeadVisual;

	/** 占位枪体 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Shooter")
	TObjectPtr<UStaticMeshComponent> GunVisual;

	/** 弹道起点 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Shooter")
	TObjectPtr<USceneComponent> Muzzle;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Shooter")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Shooter")
	TObjectPtr<UCameraComponent> FollowCamera;

	// ---------------- 状态 ----------------

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> InputContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Move;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Look;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Fire;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Ads;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Reload;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Jump;

	/** 本地端：扳机/开镜状态 */
	bool bLocalTriggerHeld = false;
	bool bLocalAds = false;
	uint16 LocalCommandSeq = 0;

	FTimerHandle FireKeepaliveTimer;

	/** 基础视场角；开镜收束 */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Shooter", meta = (ClampMin = "30.0", ClampMax = "120.0"))
	float BaseFov = 90.f;

	UPROPERTY(EditDefaultsOnly, Category = "MGC|Shooter", meta = (ClampMin = "20.0", ClampMax = "120.0"))
	float AdsFov = 60.f;

	TWeakObjectPtr<UMaterialInstanceDynamic> BodyMid;
};
