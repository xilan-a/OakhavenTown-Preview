// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Ports/CCB_PortVersions.h"
#include "Ports/CCB_PortB_Damage.h"
#include "TimerManager.h"
#include "CCB_CombatDummy.generated.h"

class UCCB_CombatComponent;
class UCCB_CombatStatusWidget;
class UCCB_HitReactionComponent;
class UCCB_LagCompensationComponent;
class UCCB_StateTagsComponent;
class UCCB_SuppressionComponent;
class UPointLightComponent;
class UStaticMeshComponent;
class UWidgetComponent;
class UTextRenderComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FCCB_OnCombatDummyHitDelegate, ACCB_CombatDummy*, Dummy, float, DamageDealt, bool, bHeadshot, bool, bWasKilled);

/** Standalone replicated combat test target implementing Port B (ICCB_DamageReceiver) with zero GAS coupling. */
UCLASS(Blueprintable)
class CORECOMBAT_API ACCB_CombatDummy : public ACharacter, public ICCB_DamageReceiver
{
	GENERATED_BODY()

public:
	explicit ACCB_CombatDummy(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** 假人受击及淘汰委托广播（供靶场管理器与 UI 统计绑定） */
	UPROPERTY(BlueprintAssignable, Category="CoreCombat|Dummy")
	FCCB_OnCombatDummyHitDelegate OnDummyHit;

	// ICCB_DamageReceiver (Port B)
	virtual int32 GetPortVersion() const override { return CCB_Ports::PortB_Damage_Version; }
	virtual FCCB_DamageResult ReceiveDamage(const FCCB_DamagePacket& Packet) override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser) override;

	UFUNCTION(BlueprintPure, Category="CoreCombat|Dummy")
	UCCB_CombatComponent* GetCombatComponent() const { return CombatComponent; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Dummy")
	UCCB_HitReactionComponent* GetHitReactionComponent() const { return HitReactionComponent; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Dummy")
	UCCB_StateTagsComponent* GetStateTagsComponent() const { return StateTagsComponent; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Dummy")
	UStaticMeshComponent* GetTestVisualMeshComponent() const { return TestVisualMeshComponent; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Dummy")
	UWidgetComponent* GetStatusWidgetComponent() const { return StatusWidgetComponent; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Dummy")
	UTextRenderComponent* GetHeadupStatusText() const { return HeadupStatusText; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Dummy")
	UPointLightComponent* GetHitFlashLightComponent() const { return HitFlashLightComponent; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Dummy")
	float GetCurrentHealth() const { return CurrentHealth; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Dummy")
	float GetMaxHealth() const { return MaxHealth; }

	/** Restores health/poise and clears death state. Server only. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="CoreCombat|Dummy")
	virtual void ResetCombatTestDummy();

	bool IsAutoResetAfterDeathEnabled() const { return bAutoResetAfterDeath; }
	float GetAutoResetDelay() const { return AutoResetDelay; }
	float GetDamageNumberDuration() const { return DamageNumberDuration; }
	float GetHitFlashDuration() const { return HitFlashDuration; }
	float GetHitFlashIntensity() const { return HitFlashIntensity; }
	float GetHitPulseScale() const { return HitPulseScale; }
	const TSoftClassPtr<UCCB_CombatStatusWidget>& GetFeedbackWidgetClass() const { return FeedbackWidgetClass; }

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	virtual void OnRep_CurrentHealth();

	UFUNCTION()
	virtual void OnRep_MaxHealth();

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayHitFeedback(float Damage, bool bCritical, const FVector& ImpactPoint, float AuthoritativeCurrentHealth = -1.0f, float AuthoritativeMaxHealth = -1.0f);

	virtual void RefreshStatusWidget();

	float CachedLastDamage = 0.0f;
	bool bCachedLastCritical = false;
	FTimerHandle DamageNumberTimerHandle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_MaxHealth, Category = "CoreCombat|Dummy|Health")
	float MaxHealth = 100.0f;

	UPROPERTY(ReplicatedUsing=OnRep_CurrentHealth, VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy|Health")
	float CurrentHealth = 100.0f;

	FTimerHandle AutoResetTimerHandle;

private:
	void HideDamageNumber();
	void RestoreHitVisual();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UCCB_CombatComponent> CombatComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UCCB_HitReactionComponent> HitReactionComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UCCB_LagCompensationComponent> LagCompensationComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UCCB_StateTagsComponent> StateTagsComponent;

	/** 近失压制组件（受害者侧） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UCCB_SuppressionComponent> SuppressionComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy|Feedback", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UStaticMeshComponent> TestVisualMeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy|Feedback", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UWidgetComponent> StatusWidgetComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy|Feedback", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UTextRenderComponent> HeadupStatusText;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy|Feedback", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UPointLightComponent> HitFlashLightComponent;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Dummy|Feedback", meta=(AllowPrivateAccess="true"))
	TSoftClassPtr<UCCB_CombatStatusWidget> FeedbackWidgetClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy|Reset", meta=(AllowPrivateAccess="true"))
	bool bAutoResetAfterDeath = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy|Reset", meta=(AllowPrivateAccess="true", ClampMin="0.1", UIMin="0.1"))
	float AutoResetDelay = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy|Feedback", meta=(AllowPrivateAccess="true", ClampMin="0.05", UIMin="0.05"))
	float DamageNumberDuration = 0.75f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy|Feedback", meta=(AllowPrivateAccess="true", ClampMin="0.02", UIMin="0.02"))
	float HitFlashDuration = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy|Feedback", meta=(AllowPrivateAccess="true", ClampMin="0.0", UIMin="0.0"))
	float HitFlashIntensity = 5000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Dummy|Feedback", meta=(AllowPrivateAccess="true", ClampMin="1.0", UIMin="1.0"))
	float HitPulseScale = 1.08f;

	UPROPERTY(Transient)
	TObjectPtr<UCCB_CombatStatusWidget> StatusWidget;

	FTimerHandle HitFlashTimerHandle;
	FVector DefaultVisualScale = FVector::OneVector;
};
