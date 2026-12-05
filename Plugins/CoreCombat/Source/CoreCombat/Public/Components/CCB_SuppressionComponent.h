// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Types/CCB_SuppressionTypes.h"
#include "CCB_SuppressionComponent.generated.h"

class UCCB_StateTagsComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FCCB_OnSuppressionChanged,
	float, SuppressionAlpha, bool, bSuppressed);

/**
 * 近失压制组件 (WP6.2 落地)：
 * - 服务器端由 UCCB_CombatComponent 在每发弹道解算后调用 ApplyNearMiss（近失判定由
 *   UCCB_SuppressionSolver 纯函数完成）；
 * - 服务器镜像值供 AI/规则直接读取，同时打 CCB.State.UnderSuppression 状态 Tag（经
 *   StateTagsComponent 复制，远端观察者可见）；
 * - 受害者玩家客户端经不可靠 Client RPC 收事件，本地独立累积/衰减并广播
 *   OnSuppressionChanged 供 HUD/相机/后处理消费（丢包只损失一次表现采样，不影响权威值）。
 */
UCLASS(ClassGroup=(CoreCombat), meta=(BlueprintSpawnableComponent))
class CORECOMBAT_API UCCB_SuppressionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCCB_SuppressionComponent();

	/** 服务器权威入口：累积一次近失压制并转发给受害者客户端。 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="CoreCombat|Suppression")
	void ApplyNearMiss(const FCCB_SuppressionEvent& Event, float RulesetScale = 1.0f);

	UFUNCTION(BlueprintPure, Category="CoreCombat|Suppression")
	float GetSuppressionAlpha() const { return CurrentSuppression; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Suppression")
	bool IsSuppressed() const { return CurrentSuppression >= SuppressedThreshold; }

	/** 本地（或服务器镜像）压制强度变化；bSuppressed 为是否越过被压制阈值。 */
	UPROPERTY(BlueprintAssignable, Category="CoreCombat|Suppression")
	FCCB_OnSuppressionChanged OnSuppressionChanged;

	const FCCB_SuppressionConfig& GetSuppressionConfig() const { return Config; }

	/** 纯累积函数（头部无世界单测与运行时共用同一套数学）。 */
	static float AccumulateSuppression(float CurrentSuppression,
		const FCCB_SuppressionEvent& Event,
		const FCCB_SuppressionConfig& Config, float RulesetScale);

	/** 纯衰减函数：最近一次施加后超过宽限期才开始线性衰减。 */
	static float DecaySuppression(float CurrentSuppression, float DeltaSeconds,
		float DecayRatePerSecond, float SecondsSinceLastApply, float DecayGraceSeconds);

	/** 返回指定世界内已注册的压制组件列表（避免热路径 TActorIterator<APawn> 全世界扫描）。 */
	static void GetRegisteredComponentsInWorld(UWorld* World, TArray<UCCB_SuppressionComponent*>& OutComponents);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

	/** 仅发给受害者客户端的不可靠近失事件。 */
	UFUNCTION(Client, Unreliable)
	void ClientReceiveNearMiss(const FCCB_SuppressionEvent& Event, float RulesetScale);

private:
	void SetSuppression(float NewValue);
	void UpdateSuppressedStateTag();

	/** 压制判定与强度参数（默认值 = UCCB_SuppressionSolver::MakeDefaultSuppressionConfig）。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Suppression",
		meta=(AllowPrivateAccess="true"))
	FCCB_SuppressionConfig Config;

	/** 越过该阈值视为"被压制"并打状态 Tag。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Suppression",
		meta=(AllowPrivateAccess="true", ClampMin="0.01", ClampMax="1.0"))
	float SuppressedThreshold = 0.3f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Suppression",
		meta=(AllowPrivateAccess="true", ClampMin="0.01"))
	float DecayRatePerSecond = 0.35f;

	/** 最近一次近失后的衰减宽限时长（维持压制手感）。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Suppression",
		meta=(AllowPrivateAccess="true", ClampMin="0.0"))
	float DecayGraceSeconds = 0.3f;

	/** 服务器镜像 = 权威值；受害者客户端 = 本地估计值（RPC 驱动）。 */
	float CurrentSuppression = 0.0f;

	double LastApplyTimeSeconds = -100.0;

	TWeakObjectPtr<UCCB_StateTagsComponent> CachedStateTags;
};
