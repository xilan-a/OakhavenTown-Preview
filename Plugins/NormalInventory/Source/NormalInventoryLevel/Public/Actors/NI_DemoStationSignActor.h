// Copyright @Cooker Dev / NormalInventory

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Blueprint/UserWidget.h"
#include "Components/WidgetComponent.h"
#include "NI_DemoStationSignActor.generated.h"

class UStaticMeshComponent;
class UWidgetComponent;
class UTextBlock;
class UBorder;

/**
 * 展台 3D 浮动看板控件 C++ 基类。
 * 派生蓝图 WBP_NI_Demo_Signboard 仅需布局组件，无需任何蓝图图表逻辑。
 */
UCLASS()
class NORMALINVENTORYLEVEL_API UNI_DemoSignboardWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_ZoneTitle;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_PlayerSteps;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_ExpectedResult;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_QACheckpoint;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> Border_Accent;

	void SetSignboardData(
		const FText& InTitle,
		const FText& InSteps,
		const FText& InExpected,
		const FText& InCheckpoint,
		const FLinearColor& InAccentColor);
};

/**
 * 展区指示立牌 Actor。
 * 承载每个展区的测试步骤、预期结果与 QA 检查点，并在运行时或编辑器中驱动 3D 看板。
 */
UCLASS()
class NORMALINVENTORYLEVEL_API ANI_DemoStationSignActor : public AActor
{
	GENERATED_BODY()

public:
	ANI_DemoStationSignActor();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BaseMeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BackingBoardMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UWidgetComponent> SignWidgetComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UWidgetComponent> BackSignWidgetComponent;

	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "Signboard")
	FText ZoneTitle;

	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "Signboard", meta = (MultiLine = true))
	FText PlayerStepsText;

	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "Signboard", meta = (MultiLine = true))
	FText ExpectedResultText;

	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "Signboard", meta = (MultiLine = true))
	FText QACheckpointText;

	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "Signboard")
	FLinearColor AccentColor = FLinearColor::White;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Signboard")
	FVector2D WidgetDrawSize = FVector2D(1760.f, 1480.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Signboard")
	EWidgetSpace WidgetSpace = EWidgetSpace::World;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Signboard")
	TSoftClassPtr<UNI_DemoSignboardWidget> DefaultSignboardWidgetClass;

	UFUNCTION(BlueprintCallable, Category = "Signboard")
	void UpdateSignboardWidget();

	void SetupSignboardData(
		const FText& InTitle,
		const FText& InSteps,
		const FText& InExpected,
		const FText& InCheckpoint,
		const FLinearColor& InAccentColor = FLinearColor::White);

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
};
