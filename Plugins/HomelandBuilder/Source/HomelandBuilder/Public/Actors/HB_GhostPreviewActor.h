// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Data/HB_AssetDefinitions.h"
#include "GameFramework/Actor.h"
#include "Solvers/HB_PlacementValidation.h"
#include "HB_GhostPreviewActor.generated.h"

class UMaterialInterface;
class UMaterialInstanceDynamic;
class UBoxComponent;
class USceneComponent;
class UStaticMeshComponent;

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_GhostChildPreviewEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Preview")
	TObjectPtr<UBuildingAssetDefinition> AssetDefinition = nullptr;

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Preview")
	FTransform RelativeTransform = FTransform::Identity;

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Preview")
	int32 VariantBits = 0;
};

UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDER_API AHB_GhostPreviewActor : public AActor
{
	GENERATED_BODY()

public:
	AHB_GhostPreviewActor();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder")
	void SetPreviewAsset(UBuildingAssetDefinition* InAssetDefinition);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder")
	void SetPreviewVariantBits(int32 InVariantBits);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder")
	void SetPreviewTransform(const FTransform& InTransform);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder")
	void ApplyValidationState(const FBuildPlacementValidationResult& InValidationState);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder")
	void SetAttachedChildrenPreview(const TArray<FHB_GhostChildPreviewEntry>& InChildren);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder")
	void ClearAttachedChildrenPreview();

	/** 获取当前随动预览子构件数量，供 Subsystem 在 Tick 中避免重复构建。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	int32 GetAttachedChildCount() const { return CachedAttachedChildren.Num(); }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	FBuildPlacementValidationResult GetValidationState() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	UBuildingAssetDefinition* GetPreviewAsset() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	FVector GetResolvedFootprintSize() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	FVector GetFootprintPreviewExtent() const;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder")
	TObjectPtr<UStaticMeshComponent> PreviewMeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview")
	TObjectPtr<UBoxComponent> FootprintPreviewComponent;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="放置合法时使用的预览材质（一般是半透明绿色）。留空则只用 LegalTint。"))
	TObjectPtr<UMaterialInterface> LegalPreviewMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="放置非法时使用的预览材质（一般是半透明红色）。留空则只用 IllegalTint。"))
	TObjectPtr<UMaterialInterface> IllegalPreviewMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="合法预览的染色（含 Alpha）。会传给材质参数 Tint。"))
	FLinearColor LegalTint = FLinearColor(0.15f, 0.85f, 0.25f, 0.75f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="非法预览的染色（含 Alpha）。会传给材质参数 Tint。"))
	FLinearColor IllegalTint = FLinearColor(0.9f, 0.15f, 0.15f, 0.75f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="是否显示 FootprintSize 占地指示框。"))
	bool bShowFootprintPreview = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ClampMin="0.0", ToolTip="FootprintSize 占地指示框的显示高度。仅用于可视化，不影响校验。"))
	float FootprintPreviewHeight = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="放置合法时 FootprintSize 指示框颜色。"))
	FColor LegalFootprintColor = FColor(38, 217, 64, 255);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="放置非法时 FootprintSize 指示框颜色。"))
	FColor IllegalFootprintColor = FColor(230, 38, 38, 255);

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Preview")
	TObjectPtr<UBuildingAssetDefinition> PreviewAssetDefinition;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Preview")
	int32 PreviewVariantBits = 0;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Preview")
	FBuildPlacementValidationResult ValidationState;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> AttachedChildMeshComponents;

	UPROPERTY(Transient)
	TArray<FHB_GhostChildPreviewEntry> CachedAttachedChildren;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> VariantTintPreviewMID;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> AttachedChildVariantTintMIDs;

private:
	const FBuildVariantDefinition* ResolvePreviewVariant() const;
	void RefreshMesh();
	void RefreshMaterialState();
	void RefreshFootprintPreview();

	bool bAttemptedLegalMaterialLoad = false;
	bool bAttemptedIllegalMaterialLoad = false;
};
