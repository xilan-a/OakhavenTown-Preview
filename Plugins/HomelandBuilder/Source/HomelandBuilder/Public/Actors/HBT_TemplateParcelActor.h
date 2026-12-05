// Copyright @Xilan

#pragma once

#include "Types/HB_ParcelTypes.h"
#include "GameFramework/Actor.h"
#include "Ports/IHB_InteractionAdapter.h"
#include "HBT_TemplateParcelActor.generated.h"

class UBoxComponent;
class USceneComponent;
class UHBT_BuildAreaComponent;
class UHBT_OrderReplicationComponent;
class UActorComponent;
class UUserWidget;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHBT_OnTemplateParcelInteractBP, APlayerController*, PC);

/**
 * Lightweight parcel actor for HBT template construction.
 *
 * Implements IHB_InteractableTarget for core interaction decoupling,
 * allowing bridge modules or Blueprint subclasses to attach specialized interaction components.
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDER_API AHBT_TemplateParcelActor : public AActor, public IHB_InteractableTarget
{
	GENERATED_BODY()

public:
	AHBT_TemplateParcelActor();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnRep_ParcelDefinition();

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;
#endif

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template")
	void SetParcelDefinition(const FParcelDefinition& InParcelDefinition);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template")
	FParcelDefinition GetParcelDefinition() const { return ParcelDefinition; }

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template")
	void RefreshParcelVisualization();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template")
	void SetParcelBlockerEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template")
	bool IsParcelBlockerEnabled() const { return bParcelBlockerEnabled; }

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template")
	void SetFallbackParcelBoxExtent(const FVector& InExtent) { FallbackParcelBoxExtent = InExtent; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template")
	FVector GetFallbackParcelBoxExtent() const { return FallbackParcelBoxExtent; }

	FBox GetParcelWorldBounds() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template")
	UBoxComponent* GetParcelBoxComponent() const { return ParcelBoxComponent; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template")
	UHBT_OrderReplicationComponent* GetTemplateOrderReplicationComponent() const { return TemplateOrderReplicationComponent; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template")
	UHBT_BuildAreaComponent* GetBuildAreaComponent() const { return BuildAreaComponent; }

	//~ Begin IHB_InteractableTarget
	virtual bool CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const override;
	virtual void ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag) override;
	//~ End IHB_InteractableTarget

	UPROPERTY(BlueprintAssignable, Category="HomelandBuilder|Template")
	FHBT_OnTemplateParcelInteractBP OnTemplateParcelInteracted;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template")
	UActorComponent* GetTemplateInteractableComponent() const { return TemplateInteractableComponent; }

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Template")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Template")
	TObjectPtr<UBoxComponent> ParcelBoxComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Template")
	TObjectPtr<UHBT_OrderReplicationComponent> TemplateOrderReplicationComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Template")
	TObjectPtr<UHBT_BuildAreaComponent> BuildAreaComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Template")
	TObjectPtr<UActorComponent> TemplateInteractableComponent;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing=OnRep_ParcelDefinition, Category="HomelandBuilder|Template",
		meta=(ToolTip="HBT 地皮定义：Id、显示名、Owner、允许模板类型/Tag 和边界。"))
	FParcelDefinition ParcelDefinition;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Template|ParcelBox",
		meta=(ToolTip="没有配置 ParcelDefinition.Boundary 时使用的兜底半径。"))
	FVector FallbackParcelBoxExtent = FVector(500.f, 500.f, 300.f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Template|ParcelBox",
		meta=(ToolTip="没有配置 ParcelDefinition.Boundary 时使用的兜底本地位置。"))
	FVector FallbackParcelBoxRelativeLocation = FVector(0.f, 0.f, 300.f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Template|ParcelBox",
		meta=(ToolTip="运行时是否显示合并后的地皮/空气墙 Box。用于调试 HBT 地皮范围。"))
	bool bShowParcelBoxInGame = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Template|ParcelBox",
		meta=(ToolTip="合并后的地皮/空气墙 Box 调试颜色。"))
	FColor ParcelBoxColor = FColor(160, 64, 255);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Template|ParcelBox",
		meta=(ToolTip="None/Building 阶段是否用 ParcelBox 阻挡 Pawn。Completed 阶段由 BuildArea 自动关闭。"))
	bool bUseParcelBoxAsAirWall = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template|UI",
		meta=(ToolTip="模板交互弹出的 UI 面板类。若未配置，默认使用 WBP_HBT_TemplatePanel。"))
	TSoftClassPtr<UUserWidget> TemplatePanelClass;

private:
	void UpdateParcelBoxComponent();
	void RegisterWithTemplateRegistry();
	void UnregisterFromTemplateRegistry();

	bool bParcelBlockerEnabled = true;
	FParcelId LastRegisteredParcelId;

	UPROPERTY(Transient)
	TWeakObjectPtr<UUserWidget> ActivePanelWidget;
};
