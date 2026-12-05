// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "Actors/CGAS_NPCCharacter.h"
#include "Types/SGAS_StatTypes.h"
#include "Utils/CGAS_ShowcaseTypes.h"
#include "CGAS_ShowcaseDummy.generated.h"

class UTextRenderComponent;
class UWidgetComponent;
class UStaticMeshComponent;
class USGAS_NPCComponent;
class UAssetTagsGameplayEffectComponent;
class UCGAS_VitalSet;
class UCGAS_MetaSet;
class UCGAS_CombatSet;
class UCGAS_MovementSet;
class UCGAS_ResourceSet;
class UCGAS_AttributeSet;

/** 原生可复制破甲 GE（通过 SetByCaller 注入负护甲值，杜绝 Transient GE 同名覆写与不可复制缺陷 [P1-46]） */
UCLASS()
class COREGASLEVEL_API UCGAS_ShowcaseArmorShredEffect : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UCGAS_ShowcaseArmorShredEffect();
	virtual void PostInitProperties() override;
};

/** 原生可复制临时生命 Buff GE（通过 SetByCaller 注入数值，用于 Zone 6 存档防 Buff 烘焙演示 [P1-46]） */
UCLASS()
class COREGASLEVEL_API UCGAS_ShowcaseTempHealthBuffEffect : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UCGAS_ShowcaseTempHealthBuffEffect();
	virtual void PostInitProperties() override;
};

/** 原生可复制临时生命上限 Buff GE（通过 SetByCaller 注入数值，用于 Zone 1 防烘焙验证 [P1-45]） */
UCLASS()
class COREGASLEVEL_API UCGAS_ShowcaseTempMaxHealthBuffEffect : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UCGAS_ShowcaseTempMaxHealthBuffEffect();
	virtual void PostInitProperties() override;
};

/** 原生可复制持久化测试 GE（带 CoreGAS.Persistence.SaveEffect 资产标签与堆叠策略，用于 QA-21 实测） */
UCLASS()
class COREGASLEVEL_API UCGAS_ShowcasePersistentBuffEffect : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UCGAS_ShowcasePersistentBuffEffect();
	virtual void PostInitProperties() override;

private:
	UPROPERTY()
	TObjectPtr<UAssetTagsGameplayEffectComponent> AssetTagsComp;
};

/** 原生可复制持续冷却测试 GE（DurationPolicy=HasDuration，用于 QA-11 冷却去重实测） */
UCLASS()
class COREGASLEVEL_API UCGAS_ShowcaseCooldownEffect : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UCGAS_ShowcaseCooldownEffect();
};

UCLASS()
class COREGASLEVEL_API ACGAS_ShowcaseDummy : public ACGAS_NPCCharacter
{
	GENERATED_BODY()

public:
	ACGAS_ShowcaseDummy(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category = "Showcase|Config")
	FText DummyDisplayName;

	/** 用大白话向玩家解释这个假人是干什么用的、应该观察它的什么变化 */
	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category = "Showcase|Config")
	FText RoleDescription;

	UPROPERTY(ReplicatedUsing = OnRep_DummyPreset, EditAnywhere, BlueprintReadWrite, Category = "Showcase|Config")
	ECGAS_DummyPreset DummyPreset = ECGAS_DummyPreset::Full_VitalAndMeta;

	UPROPERTY(ReplicatedUsing = OnRep_DummyZoneTag, EditAnywhere, BlueprintReadWrite, Category = "Showcase|Config")
	FName DummyZoneTag = NAME_None;

	UFUNCTION()
	void OnRep_DummyPreset();

	UFUNCTION()
	void OnRep_DummyZoneTag();

	bool HasZoneTag(const FName& Tag) const { return DummyZoneTag == Tag || ActorHasTag(Tag); }

	void BindDeterministicRegistries();
	void RefreshVisualMaterials();
	static void GetPresetColors(ECGAS_DummyPreset Preset, FLinearColor& OutDummyColor, FLinearColor& OutVisorColor);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Config")
	float InitialHealth = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Config")
	float InitialMaxHealth = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Config")
	float InitialShield = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Config")
	float InitialMaxShield = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Config")
	float InitialArmor = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Config")
	float InitialMoveSpeed = 600.0f;

	/** 重置假人到初始配置状态（权威端生效） */
	UFUNCTION(CallInEditor, Category = "Showcase|Actions")
	void ResetDummyState();

	/** 根据预设配置属性集与组件 */
	void ApplyPresetConfig();

	UFUNCTION()
	void HandleSimTagChanged(FGameplayTag Tag, bool bAdded);

	/** 构造头顶 3D 悬浮遥测文本 */
	FString BuildTelemetryString() const;

	// QA 自动化与实机断言统计计数器
	int32 OutOfHealthBroadcastCount = 0;
	int32 HealthChangedBroadcastCount = 0;
	int32 SimTagFlipCount = 0;
	float LastDamageUnmitigated = 0.0f;
	UPROPERTY(Replicated)
	float LastDamageMitigated = 0.0f;
	UPROPERTY(Replicated)
	float LastShieldAbsorbedInContext = 0.0f;
	float LastContextOldHealth = 0.0f;
	float LastContextNewHealth = 0.0f;
	bool bLastHitWasCrit = false;

	UPROPERTY(Replicated)
	ESGAS_SimLOD CurrentLOD = ESGAS_SimLOD::LOD0_Near;

	USGAS_NPCComponent* GetShowcaseNPCComponent() const { return ShowcaseNPCComp; }

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> PedestalMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> VisualBodyMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> VisualHeadMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> VisualVisorMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UTextRenderComponent> OverheadTelemetryText;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<USGAS_NPCComponent> ShowcaseNPCComp;

private:
	void UpdateTelemetryDisplay();
	float TelemetryUpdateTimer = 0.0f;

	UPROPERTY(Transient)
	TWeakObjectPtr<UWidgetComponent> Cached3DWidgetComp;
};
