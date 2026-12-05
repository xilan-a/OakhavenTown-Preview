// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Utils/CGAS_ShowcaseTypes.h"
#include "CGAS_ShowcaseConsole.generated.h"

class UTextRenderComponent;
class UStaticMeshComponent;
class UBoxComponent;

UCLASS()
class COREGASLEVEL_API ACGAS_ShowcaseConsole : public AActor
{
	GENERATED_BODY()

public:
	ACGAS_ShowcaseConsole();

	UPROPERTY(ReplicatedUsing = OnRep_ConsoleConfig, EditAnywhere, BlueprintReadWrite, Category = "Showcase|Console")
	FText ConsoleTitle;

	UPROPERTY(ReplicatedUsing = OnRep_ConsoleConfig, EditAnywhere, BlueprintReadWrite, Category = "Showcase|Console")
	FText ConsoleSubtitle;

	/** 配置操作台标题及物理按钮列 */
	void ConfigureButtons(const FText& InTitle, const FText& InSubtitle, const TArray<FCGAS_ConsoleButtonDef>& InButtons);

	/** 当准星射线或玩家按 E 命中控制台特定按钮或台面时调用 */
	bool TriggerButtonByComponent(UPrimitiveComponent* HitComponent, FText& OutTriggeredLabel);

	/** 获取射线命中点对应的按钮索引（精确匹配按钮网格或最接近按钮） */
	int32 GetButtonIndexAtHit(const FHitResult& HitResult) const;

	/** 解析命中点对应的 Server RPC 命令 ID 与参数（多人客户端走统一 Server_ExecuteShowcaseCommand） */
	bool GetButtonCommandAtHit(const FHitResult& HitResult, FName& OutCommandId, float& OutParam, FText& OutLabel) const;

	/** 当准星射线或玩家按 E 命中控制台时根据命中信息精确触发对应按钮 */
	bool TriggerButtonByHit(const FHitResult& HitResult, FText& OutTriggeredLabel);

	/** 按按钮索引直接触发（供自动化测试与快捷键调用，仅权威端执行状态变更） */
	void TriggerButtonByIndex(int32 ButtonIndex);

	/** 获取当前按钮数量 */
	int32 GetButtonCount() const { return ButtonDefs.Num() > 0 ? ButtonDefs.Num() : ReplicatedButtons.Num(); }

	/** 获取特定按钮的说明信息 */
	bool GetButtonInfo(int32 ButtonIndex, FText& OutLabel, FText& OutTooltip) const;

	/** 更新控制台上方的 3D 液晶屏日志反馈 */
	void SetScreenOutput(const FString& InOutputText, FLinearColor TextColor = FLinearColor::White);

	/** 获取操作台交互范围碰撞组件 */
	UBoxComponent* GetInteractionZone() const { return InteractionZone; }

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UFUNCTION()
	void OnRep_ConsoleConfig();

	UFUNCTION()
	void OnRep_ScreenOutput();

	void RebuildButtonVisuals();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> DeskMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> ScreenBackboardMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> LedIndicatorMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UTextRenderComponent> TitleTextComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UTextRenderComponent> ScreenLogTextComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UBoxComponent> InteractionZone;

	UPROPERTY(ReplicatedUsing = OnRep_ConsoleConfig)
	TArray<FCGAS_ReplicatedConsoleButton> ReplicatedButtons;

	UPROPERTY(ReplicatedUsing = OnRep_ScreenOutput)
	FString ReplicatedScreenOutput;

	UPROPERTY(ReplicatedUsing = OnRep_ScreenOutput)
	FLinearColor ReplicatedScreenColor = FLinearColor::White;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> ButtonMeshes;

	UPROPERTY()
	TArray<TObjectPtr<UTextRenderComponent>> ButtonLabels;

	TArray<FCGAS_ConsoleButtonDef> ButtonDefs;
};
