// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Actors/SDQ_QuestLocationVolume.h"
#include "SDQ_ShowcaseLocationZone.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;
class UWidgetComponent;

/**
 * SDQ Proving Ground 可视化任务区域体积。
 * 继承自 ASDQ_QuestLocationVolume，启用网络复制与视觉配置同步，
 * 直观展示个人任务保留与世界任务 ConsumeVolume() 触发销毁。
 */
UCLASS()
class SIMPLEDIALOGUE_QUESTLEVEL_API ASDQ_ShowcaseLocationZone : public ASDQ_QuestLocationVolume
{
	GENERATED_BODY()

public:
	ASDQ_ShowcaseLocationZone();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 权威配置区域身份、外观与销毁规则，并触发客户端复制刷新 */
	void ConfigureZone(FGameplayTag InLocationTag, const FText& InZoneName, bool bInDestroyOnOverlap, bool bInWorldConsumable);

	void ApplyVisualConfig();
	void SetZoneColor(const FLinearColor& NewColor);
	void RefreshZoneText();

	UPROPERTY(ReplicatedUsing = OnRep_ZoneConfig, EditAnywhere, BlueprintReadWrite, Category = "LocationZone")
	FText ZoneName;

	UPROPERTY(ReplicatedUsing = OnRep_ZoneConfig, EditAnywhere, BlueprintReadWrite, Category = "LocationZone")
	bool bIsWorldConsumable = false;

protected:
	UFUNCTION()
	void OnRep_ZoneConfig();

	UPROPERTY(ReplicatedUsing = OnRep_ZoneConfig, VisibleAnywhere, BlueprintReadOnly, Category = "LocationZone", meta = (Categories = "Quest.Location"))
	FGameplayTag ReplicatedLocationTag;

	UPROPERTY(ReplicatedUsing = OnRep_ZoneConfig, VisibleAnywhere, BlueprintReadOnly, Category = "LocationZone")
	bool bReplicatedDestroyOnOverlap = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visual")
	TObjectPtr<UStaticMeshComponent> FloorMarkerMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visual")
	TObjectPtr<UStaticMeshComponent> Pillar0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visual")
	TObjectPtr<UStaticMeshComponent> Pillar1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visual")
	TObjectPtr<UStaticMeshComponent> Pillar2;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visual")
	TObjectPtr<UStaticMeshComponent> Pillar3;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visual")
	TObjectPtr<UTextRenderComponent> ZoneTitleText;

	UPROPERTY(Transient)
	TObjectPtr<UWidgetComponent> ZoneWidgetComp;
};
