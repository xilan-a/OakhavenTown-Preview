// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Actors/CCB_CombatDummy.h"
#include "Ports/CCB_PortD_Gating.h"
#include "CCB_ParryAttackBot.generated.h"

class UPointLightComponent;
class UTextRenderComponent;
class UCCB_AttackDefinition;
class UCCB_DirectDamageEffectModule;

UENUM(BlueprintType)
enum class ECCB_ParryBotPhase : uint8
{
	Idle,
	Windup,
	Attacking,
	Staggered
};

/**
 * 近战招架、破防与微步长防穿透陪练机器人 (擂台 5-2)
 */
UCLASS(Blueprintable)
class CORECOMBATLEVEL_API ACCB_ParryAttackBot : public ACCB_CombatDummy, public ICCB_HitReactionReceiver
{
	GENERATED_BODY()

public:
	ACCB_ParryAttackBot(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 攻击间隔周期 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ParryBot")
	float AttackIntervalSeconds = 2.5f;

	/** 前摇预警时长 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ParryBot")
	float WindupSeconds = 0.6f;

	/** 单次挥砍伤害与削韧 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ParryBot")
	float BotAttackDamage = 40.0f;

	/** 是否处于被玩家完美招架反震出的硬直状态 */
	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category = "ParryBot")
	bool bIsStaggeredByParry = false;

	UPROPERTY(ReplicatedUsing=OnRep_BotPhase, VisibleAnywhere, BlueprintReadOnly, Category = "ParryBot")
	ECCB_ParryBotPhase CurrentPhase = ECCB_ParryBotPhase::Idle;

	/** 前摇结束的服务端世界时间戳（用于客户端同步渲染倒计时与预警圆环） */
	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category = "ParryBot")
	double WindupEndTime = 0.0;

	UFUNCTION()
	void OnRep_BotPhase();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "ParryBot")
	TObjectPtr<UPointLightComponent> WarningLight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "ParryBot")
	TObjectPtr<UTextRenderComponent> StateText;

	virtual void Tick(float DeltaSeconds) override;

	// ICCB_HitReactionReceiver (Port D)
	virtual int32 GetPortVersion() const override { return CCB_Ports::PortD_Gating_Version; }
	virtual bool RequestHitReaction(const FCCB_HitReactionRequest& Request) override;

	virtual void ResetCombatTestDummy() override;

	UFUNCTION(BlueprintCallable, Category = "ParryBot")
	void ResetBotState();

protected:
	virtual void BeginPlay() override;

private:
	float PhaseTimer = 0.0f;

	UPROPERTY(Transient)
	TObjectPtr<UCCB_AttackDefinition> CachedSwingAttackDef = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCCB_DirectDamageEffectModule> CachedDamageModule = nullptr;

	APawn* FindTargetPlayerPawn(float MaxDistance) const;
	void ExecuteAttackSwing();
	void SetLightState(const FColor& Color, float Intensity);
	void UpdateVisualPresentation();
	double GetBotServerTimeSeconds() const;
};
