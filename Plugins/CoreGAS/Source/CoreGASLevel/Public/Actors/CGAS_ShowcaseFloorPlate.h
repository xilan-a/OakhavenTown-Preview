// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CGAS_ShowcaseFloorPlate.generated.h"

class UStaticMeshComponent;
class USceneComponent;

/**
 * 物理实体发光地面与展区地台
 * 采用 CreateDefaultSubobject 原生组件构造，确保在 .umap 关卡序列化、离线视口打开、以及 PIE 中 100% 永久可见且具备完整物理碰撞。
 */
UCLASS()
class COREGASLEVEL_API ACGAS_ShowcaseFloorPlate : public AActor
{
	GENERATED_BODY()

public:
	ACGAS_ShowcaseFloorPlate();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Floor")
	FLinearColor FloorColor = FLinearColor(0.04f, 0.08f, 0.14f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Floor")
	FLinearColor RimColor = FLinearColor(0.0f, 0.85f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Floor")
	bool bHasRimGlow = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Floor")
	FVector FloorScale = FVector(10.f, 10.f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Floor")
	FVector RimScaleDelta = FVector(0.35f, 0.35f, 0.04f);

	/** 动态配置地面尺寸、颜色与霓虹光环 */
	void ConfigurePlate(
		const FVector& InScale,
		const FLinearColor& InFloorColor,
		bool bInHasRimGlow = true,
		const FLinearColor& InRimColor = FLinearColor(0.0f, 0.85f, 1.0f));

	void RefreshAppearance();

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> FloorMeshComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> RimGlowComp;

private:
	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> CachedFloorMID;

	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> CachedRimMID;
};
