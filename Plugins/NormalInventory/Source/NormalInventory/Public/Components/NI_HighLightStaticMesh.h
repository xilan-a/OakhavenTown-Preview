// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "Types/NI_GridType.h"
#include "NI_HighLightStaticMesh.generated.h"

UCLASS()
class NORMALINVENTORY_API UNI_HighLightStaticMesh : public UStaticMeshComponent
{
	GENERATED_BODY()
public:
	virtual void BeginPlay() override;

	UMaterialInterface* GetHighlightMaterial(ENI_ItemQuality ItemQuality);
private:
	UPROPERTY(EditAnywhere, Category = "Highlight",
		meta = (ToolTip = "高亮基础材质。组件会基于该材质创建动态材质实例，并按物品品质或交互类型设置高亮效果。"))
	TObjectPtr<class UMaterialInterface> HighlightBaseMaterial;

	UPROPERTY()
	TObjectPtr<class UMaterialInstanceDynamic> HighlightDynamicMaterial;
};
