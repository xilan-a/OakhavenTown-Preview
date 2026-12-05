// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Data/HB_AssetDefinitions.h"
#include "Engine/EngineTypes.h"
#include "Modules/HB_BuildCommands.h"
#include "Types/HB_LayoutTypes.h"
#include "InputCoreTypes.h"
#include "Solvers/HB_PlacementValidation.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "UObject/SoftObjectPtr.h"
#include "Tickable.h"
#include "HB_BuildModeSubsystem.generated.h"

class APlayerController;
class AParcelRuntimeActor;
class AHB_BuildCameraActor;
class AHB_GhostPreviewActor;
class UEnhancedInputComponent;
class UHB_BuildRequestComponent;
class UHB_BuildReplicationComponent;
class UInputAction;
class UInputMappingContext;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UStaticMesh;
class UStaticMeshComponent;
struct FInputActionValue;
struct FPlacedObjectItem;

/** 建造会话状态变化广播：true=进入会话，false=退出。游戏层（PlayerController）订阅以同步刷新 IMC 栈。 */
DECLARE_MULTICAST_DELEGATE_OneParam(FHB_OnBuildSessionStateChanged, bool /*bSessionActive*/);

/**
 * HUD 提示请求广播：HB 失败时通过此委托把 InfoMessage tag 抛给上层（HUDWidget）显示。
 * Tag 在 HB_InfoMessageTags.h 中声明（Build.Failure.*），由主项目 HUDWidget 的 InfoMessageConfig
 * DataAsset 翻译成本地化 FText 后展示。这样 HB 不依赖 Cooker 主模块，遵守模块边界。
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHB_OnInfoMessageRequestedBP, FGameplayTag, MessageTag);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHB_OnBuildFeedbackTextBP, FText, FeedbackMessage);

USTRUCT(BlueprintType)
struct FHB_PickupChildRecord
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Edit")
	FPlacedObjectRecord Record;

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Edit")
	FTransform RelativeTransform = FTransform::Identity;
};

UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHB_BuildModeSubsystem : public ULocalPlayerSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	UHB_BuildModeSubsystem();

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	void StartBuildMode(UBuildingAssetDefinition* InAssetDefinition);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	void StopBuildMode();

	/**
	 * 进入建造会话：切到俯视相机 + 冻结角色输入 + 显示鼠标 + 压入会话 IMC + 打开建造 UI 栈。
	 * 会话与 ActiveAsset 解耦：进入会话后 ActiveAsset 默认为空，玩家通过底部 UI 选中资产再放置。
	 * 不复制：每个本地玩家独立持有会话状态。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildSession")
	void StartBuildSession(AParcelRuntimeActor* InParcel);

	/** 退出建造会话：还原 ViewTarget / 输入模式 / 鼠标 / 角色输入冻结 / IMC 栈。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildSession")
	void EndBuildSession();

	/** Immediately terminates any active or blending-out build session synchronously without relying on world timers. */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildSession")
	void ForceEndBuildSessionImmediate();

	/** Adds or removes a named external block reason preventing build sessions from starting. */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildSession")
	void SetBuildModeBlockedReason(FName Reason, bool bBlocked);

	/** Returns true if any external block reason currently disallows starting a build session. */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildSession")
	bool IsBuildModeBlocked() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildSession")
	bool IsBuildSessionActive() const { return bBuildSessionActive; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildSession")
	AHB_BuildCameraActor* GetBuildCameraActor() const { return SessionCameraActor; }

	/** 是否处于"拾起式编辑"中（点击已放置物体后、再点放下之前）。供 UI 显示"放下/取消"提示。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildSession")
	bool IsEditPickupActive() const { return bEditPickupActive; }

	/** 状态变化广播。PlayerController 订阅以重建 IMC 栈（屏蔽/恢复 Gameplay+UI 输入）。 */
	FHB_OnBuildSessionStateChanged OnBuildSessionStateChanged;

	/**
	 * HUD 提示请求广播。HUDWidget 应订阅此委托，从 InfoMessageConfig DataAsset 取出对应
	 * 本地化文本后调 ShowInfoMessage 显示。HB 内部失败路径通过 RequestInfoMessage 触发。
	 */
	UPROPERTY(BlueprintAssignable, Category="HomelandBuilder|HUD")
	FHB_OnInfoMessageRequestedBP OnInfoMessageRequested;

	/** 建造操作即时文本反馈（例如变体切换名称、单变体提示等）。 */
	UPROPERTY(BlueprintAssignable, Category="HomelandBuilder|HUD")
	FHB_OnBuildFeedbackTextBP OnBuildFeedbackMessage;

	/**
	 * 触发一次 HUD 提示。MessageTag 必须是 HB_InfoMessageTags 中声明的某个 Build.* tag。
	 * 空 tag / 无效 tag 静默丢弃。仅广播给本地 HUDWidget（Subsystem 是 LocalPlayerSubsystem，按玩家隔离）。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|HUD")
	void RequestInfoMessage(FGameplayTag MessageTag);

	/**
	 * 把放置失败的枚举原因映射到 HB_InfoMessageTags 中的对应 tag。
	 * 纯函数，便于单测；返回空 tag 表示该枚举值不应弹 UI（如 Valid）。
	 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|HUD")
	static FGameplayTag MapValidationResultToInfoMessageTag(EBuildValidationResult Result);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	void SetParcelContext(const FParcelDefinition& InParcelDefinition, const FParcelRuntimeState& InRuntimeState);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	void SetParcelActorContext(AParcelRuntimeActor* InParcelActor);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	void SetActiveAssetDefinition(UBuildingAssetDefinition* InAssetDefinition);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	void SetPreviewVariantBits(int32 InVariantBits);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	bool IsBuildModeActive() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	FBuildPlacementValidationResult GetCurrentValidation() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	FTransform GetCurrentPreviewTransform() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	FBuildLayoutState GetPredictedLayoutState() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	FBuildAuthorityPlacementRequest GetLastAuthorityPlacementRequest() const;

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	void BindBuildModeInput(UEnhancedInputComponent* InputComponent);

	/**
	 * 由 PlayerController::ApplyInputMappingContexts 在每次重建 IMC 栈后调用。
	 * 确保 BuildIMC 在 PC 强制刷新后得到重新同步（bBuildModeActive=true 时重新 Add）。
	 */
	void RefreshBuildModeMappingContext();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	void ForcePreviewUpdate();

	/** Rotates the in-progress placement preview around the world Z axis by the given delta. UI buttons should call this. */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	void RotatePreviewYaw(float DeltaYawDegrees);

	/** Returns the configured rotation step (degrees) used by the rotate input action and UI button. */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	float GetPreviewYawStepDegrees() const { return PreviewYawStepDegrees; }

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	UPlaceObjectBuildCommand* CreatePlaceObjectCommand() const;

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	URemoveObjectBuildCommand* CreateRemoveObjectCommand(
		const FPlacedObjectId& InObjectId,
		const FPrimaryAssetId& InAssetId,
		const FBuildTransform& InPreviousTransform,
		int32 InPreviousVariantBits) const;

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	UChangeVariantBuildCommand* CreateChangeVariantCommand(
		const FPlacedObjectId& InObjectId,
		const FPrimaryAssetId& InAssetId,
		const FBuildTransform& InObjectTransform,
		int32 InPreviousVariantBits,
		int32 InNewVariantBits) const;

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	bool SubmitCommand(UBuildCommandBase* Command);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	bool UndoLastCommand();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	bool RedoLastCommand();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	void ToggleDemolishMode();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	void SetDemolishModeActive(bool bInActive);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	bool IsDemolishModeActive() const { return bDemolishModeActive; }

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Cutaway")
	void ToggleCutaway();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Cutaway")
	void SetCutawayEnabled(bool bInEnabled);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Cutaway")
	bool IsCutawayEnabled() const { return bCutawayEnabled; }

	/**
	 * 在当前光标位置（World 命中点）查找最近的已放置物体并提交 RemoveObjectBuildCommand。
	 * 行为：
	 *  - 仅在 BuildMode 激活、且 PredictedLayoutState 中至少有一个物体时才生效；
	 *  - 通过和 UpdatePreviewFromCursor 一致的鼠标射线在世界中拾取目标点；
	 *  - 在 PredictedLayoutState.PlacedObjects 中按 XY 平面距离物体中心的最近原则选中目标；
	 *  - 若 DemolishMaxDistance > 0，则距离超过该阈值的物体不会被选中。
	 * 返回 true 表示成功提交了 RemoveObjectBuildCommand（仍需等待权威端确认）。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	bool DemolishUnderCursor();

	/**
	 * 与 DemolishUnderCursor 相同的选取规则，但允许传入显式查询点（无需鼠标），
	 * 一般用于自动化测试和 UI 二次确认逻辑。返回是否找到目标。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildMode")
	bool FindClosestPlacedObjectAtLocation(const FVector& InQueryLocationWorld, FPlacedObjectId& OutObjectId) const;

	/**
	 * 纯函数版本：在给定的布局状态中按 XY 距离选最近的已放置物体。
	 * MaxDistanceXY <= 0 表示不限制最大距离。
	 * 用于测试 / 不依赖 Subsystem 实例的 UI 预筛逻辑。
	 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	static bool FindClosestPlacedObjectInLayout(const FBuildLayoutState& InLayout, const FVector& InQueryLocationWorld, float InMaxDistanceXY, FPlacedObjectId& OutObjectId);

	/** Returns the number of submitted commands awaiting an authority response. */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	int32 GetPendingCommandCount() const;

	/** Number of commands in the undo stack. */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	int32 GetUndoStackSize() const { return CommandHistory.Num(); }

	/** Number of commands in the redo stack. */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	int32 GetRedoStackSize() const { return RedoHistory.Num(); }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	bool CanUndo() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	bool CanRedo() const;

	/** Currently active asset definition (may be null when idle). */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	UBuildingAssetDefinition* GetActiveAssetDefinition() const { return ActiveAssetDefinition.Get(); }

	/** Currently bound runtime parcel actor (may be null in headless tests). */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	AParcelRuntimeActor* GetParcelActorContext() const { return ParcelActorContext.Get(); }

	/** Current preview VariantBits. */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	int32 GetPreviewVariantBits() const { return CurrentPlacementRequest.VariantBits; }

	/** Currently hovered placed object id in edit mode. */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	FPlacedObjectId GetEditHoveredObjectId() const { return EditHoveredObjectId; }

	/** Live definition of the currently bound parcel (delegates to ParcelActorContext when valid). */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	const FParcelDefinition& GetParcelDefinition() const;

	/** Live runtime state of the currently bound parcel (delegates to ParcelActorContext when valid). */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildMode")
	const FParcelRuntimeState& GetParcelRuntimeState() const;

	// ======== UI 键位提示用：IA 软引用访问器 ========
	// UI（HB_BuildPanelWidgetBase）通过这些 getter 拿到 IA，再走 EnhancedInputSubsystem
	// 解析当前实际绑定的物理键，渲染到按钮下方提示文本，避免硬编码。
	// 实现放在 .cpp 中，避免头文件需要 UInputAction 的完整类型 (TSoftObjectPtr::LoadSynchronous 需要)。
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	UInputAction* GetConfirmBuildInputAction() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	UInputAction* GetCancelBuildInputAction() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	UInputAction* GetUndoInputAction() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	UInputAction* GetRedoInputAction() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	UInputAction* GetRotatePreviewInputAction() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	UInputAction* GetExitBuildSessionInputAction() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	UInputAction* GetDemolishInputAction() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	UInputAction* GetCycleVariantInputAction() const;

	// 会话级相机控制 IA 访问器（供 UI 顶部右侧的相机操作提示使用）。
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	UInputAction* GetMoveCameraInputAction() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	UInputAction* GetRotateCameraCWInputAction() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	UInputAction* GetRotateCameraCCWInputAction() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	UInputAction* GetBeginDragRotateCameraInputAction() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	UInputAction* GetZoomCameraInputAction() const;

	/**
	 * 给定 PC + InputAction，查询当前 EnhancedInputSubsystem 中已应用的 IMC 把哪个物理键映射到该 IA，
	 * 返回该键的 DisplayName（FText，已本地化），未命中返回 EmptyText。仅取第一个映射键，多个时取首个。
	 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	static FText QueryActionFirstKeyDisplayName(APlayerController* PC, const UInputAction* Action);

	/**
	 * 查询当前 EnhancedInputSubsystem 中映射到指定 IA 的所有物理键，并压缩成玩家可读提示。
	 * 例如 WASD 方向键会显示为 "WASD"，鼠标滚轮轴会显示为"鼠标滚轮"。
	 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Input")
	static FText QueryActionKeysDisplayName(APlayerController* PC, const UInputAction* Action);

	/** 把一组 FKey 转为玩家可读的键位提示；供 UI 与自动化测试复用。 */
	static FText FormatActionKeysDisplayNameForHint(const TArray<FKey>& Keys);

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Input", meta=(ToolTip="进入建造模式时压入的 InputMappingContext。建造结束会自动移除。"))
	TSoftObjectPtr<UInputMappingContext> BuildModeMappingContext;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Input", meta=(ToolTip="BuildIMC 的优先级，数值越大越靠前。需保证大于普通玩法 IMC，避免按键被屏蔽。"))
	int32 BuildModeMappingPriority = 10;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Input", meta=(ToolTip="确认放置的输入动作（一般绑定鼠标左键）。"))
	TSoftObjectPtr<UInputAction> ConfirmBuildAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Input", meta=(ToolTip="取消并退出建造模式的输入动作（一般绑定鼠标右键或 ESC）。"))
	TSoftObjectPtr<UInputAction> CancelBuildAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Input", meta=(ToolTip="按一次旋转 Ghost 预览（绕 Z 轴）的输入动作。每次旋转 PreviewYawStepDegrees 度。"))
	TSoftObjectPtr<UInputAction> RotatePreviewAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Input", meta=(ToolTip="切换变体的输入动作（按一次切到资产 Variants 中的下一个）。"))
	TSoftObjectPtr<UInputAction> CycleVariantAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Input", meta=(ToolTip="撤销最近一次放置/移除/变体修改的输入动作（一般绑定 Z 键）。"))
	TSoftObjectPtr<UInputAction> UndoAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Input", meta=(ToolTip="重做最近一次被撤销的命令的输入动作（一般绑定 Y 键）。"))
	TSoftObjectPtr<UInputAction> RedoAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Input", meta=(ToolTip="切换拆除模式的输入动作（一般绑定 X 键）。拆除模式下左键会拆除当前高亮目标。"))
	TSoftObjectPtr<UInputAction> DemolishAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Input", meta=(ToolTip="切换天花板与外墙剖切显隐的输入动作（一般绑定 H 键）。"))
	TSoftObjectPtr<UInputAction> ToggleCutawayAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> RuntimeToggleCutawayAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> RuntimeFallbackMappingContext;

	UInputAction* EnsureToggleCutawayAction();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="生成半透明 Ghost 预览体使用的 Actor 类。一般用 BP_TestGhostPreviewActor 或自定义子类。"))
	TSubclassOf<AHB_GhostPreviewActor> GhostPreviewActorClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="鼠标射线的最大检测距离（厘米）。默认 100000（约 1 公里），适合开放世界场景。"))
	float PreviewTraceDistance = 100000.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="一次旋转的角度步进（度）。常用 15 / 45 / 90，按需调整。"))
	float PreviewYawStepDegrees = 90.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="是否启用网格吸附（光标位置按 GridSnapSize 取整）。开启后玩家更容易对齐摆放。"))
	bool bEnableGridSnapping = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="网格吸附步长（厘米）。仅在 bEnableGridSnapping 为 true 时生效。"))
	float GridSnapSize = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Cutaway", meta=(ToolTip="是否启用天花板与前景墙自动剖切。关闭后可在拆除模式或检视模式下完整显示并选中天花板和外墙。"))
	bool bCutawayEnabled = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Demolish", meta=(ClampMin="0.0", ToolTip="Demolish 时光标命中点距离已放置物体中心（XY 平面）的最大允许距离（厘米）。默认 50cm 容差。"))
	float DemolishMaxDistance = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Demolish", meta=(ToolTip="拆除模式鼠标悬停目标时使用的 Overlay 描边材质。"))
	TObjectPtr<UMaterialInterface> DemolishHighlightOverlayMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Demolish", meta=(ToolTip="拆除模式鼠标悬停目标时传给 Overlay 材质 OutlineColor 参数的颜色。"))
	FLinearColor DemolishHighlightColor = FLinearColor::Red;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Demolish", meta=(ToolTip="拆除高亮 Overlay 材质中用于设置颜色的参数名。"))
	FName DemolishHighlightColorParameterName = FName(TEXT("OutlineColor"));

	// ======== Edit Hover（无资产时的拾起式编辑）配置 ========
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Edit", meta=(ToolTip="编辑悬停高亮使用的 Overlay 材质。一般复用 DemolishHighlightOverlayMaterial。"))
	TObjectPtr<UMaterialInterface> EditHighlightOverlayMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Edit", meta=(ToolTip="编辑悬停描边颜色（与拆除红色区分；默认蓝色）。"))
	FLinearColor EditHighlightColor = FLinearColor(0.15f, 0.50f, 0.95f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Edit", meta=(ClampMin="0.0", ToolTip="编辑悬停时光标命中点距离已放置物体中心（XY 平面）的最大允许距离（厘米）。默认 50cm 容差。"))
	float EditHoverMaxDistance = 50.f;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Edit")
	TObjectPtr<UStaticMeshComponent> EditHighlightComponent;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Edit")
	TObjectPtr<UMaterialInstanceDynamic> EditHighlightMID;

	/** 拾起期间缓存的原始物体记录（用于 ESC/RMB 取消时通过 Undo 还原）。bEditPickupActive=true 时该字段有效。 */
	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Edit")
	FPlacedObjectRecord PickupOriginalRecord;

	/** 拾起期间级联携带的子附着物记录列表 */
	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Edit")
	TArray<FHB_PickupChildRecord> PickupAttachedChildren;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="当前 Subsystem 缓存的地皮静态定义。一般通过 SetParcelContext / SetParcelActorContext 同步，调试时可手填。"))
	FParcelDefinition ParcelDefinition;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="当前 Subsystem 缓存的地皮运行时状态。"))
	FParcelRuntimeState ParcelRuntimeState;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Preview", meta=(ToolTip="当前选中的资产定义（玩家正在尝试放置的家具/装饰）。null 表示未选中任何资产。"))
	TObjectPtr<UBuildingAssetDefinition> ActiveAssetDefinition = nullptr;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Preview")
	TObjectPtr<AHB_GhostPreviewActor> GhostPreviewActor;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Demolish")
	TObjectPtr<UStaticMeshComponent> DemolishHighlightComponent;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Demolish")
	TObjectPtr<UMaterialInstanceDynamic> DemolishHighlightMID;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Preview")
	FBuildPlacementRequest CurrentPlacementRequest;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Preview")
	FBuildPlacementContext CurrentPlacementContext;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Preview")
	FBuildPlacementValidationResult CurrentValidation;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Preview")
	TObjectPtr<AParcelRuntimeActor> ParcelActorContext;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Commands")
	FBuildLayoutState PredictedLayoutState;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Commands")
	FBuildAuthorityPlacementRequest LastAuthorityPlacementRequest;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Commands")
	TArray<TObjectPtr<UBuildCommandBase>> CommandHistory;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Commands")
	TArray<TObjectPtr<UBuildCommandBase>> RedoHistory;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Preview")
	float PreviewYawDegrees = 0.f;

	// ======== Build Session 配置（来自 UHB_BuildModeSettings，Initialize 时填充） ========
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session", meta=(ToolTip="建造会话压入的 IMC（相机平移/旋转/缩放/退出会话）。"))
	TSoftObjectPtr<UInputMappingContext> BuildSessionMappingContext;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	int32 BuildSessionMappingPriority = 11;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	TSoftObjectPtr<UInputAction> MoveCameraAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	TSoftObjectPtr<UInputAction> RotateCameraCWAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	TSoftObjectPtr<UInputAction> RotateCameraCCWAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	TSoftObjectPtr<UInputAction> BeginDragRotateCameraAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	TSoftObjectPtr<UInputAction> DragRotateAxisAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	TSoftObjectPtr<UInputAction> ZoomCameraAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	TSoftObjectPtr<UInputAction> ExitBuildSessionAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	TSoftClassPtr<AHB_BuildCameraActor> BuildCameraActorClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	float CameraMoveSpeed = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	float CameraDragRotateSensitivity = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	float CameraSnapInterpSpeedDegPerSec = 720.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	float CameraArmLengthDefault = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	float CameraArmLengthMin = 600.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	float CameraArmLengthMax = 4000.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	float CameraZoomStep = 200.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	float CameraPitchDegrees = -60.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	float CameraXYPadding = 500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	float CameraZMin = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	float CameraZMax = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	float CameraInitialZ = 200.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Session")
	float ViewTargetBlendTime = 0.3f;

	// ======== Build Session 运行时状态 ========
	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Session")
	TObjectPtr<AHB_BuildCameraActor> SessionCameraActor;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> PreviousViewTarget;

	UPROPERTY(Transient)
	float SessionCurrentYaw = 0.f;

	UPROPERTY(Transient)
	float SessionTargetYaw = 0.f;

	UPROPERTY(Transient)
	FVector SessionPivotLocation = FVector::ZeroVector;

	UPROPERTY(Transient)
	float SessionArmLength = 1500.f;

private:
	bool bBuildModeActive = false;
	bool bBuildSessionActive = false;
	bool bMappingContextApplied = false;
	bool bSessionMappingContextApplied = false;
	bool bDemolishModeActive = false;
	bool bEditPickupActive = false;
	FPlacedObjectId EditHoveredObjectId;
	bool bDragRotateActive = false;
	bool bEnhancedInputDragRotateActive = false;
	bool bPollDragRotateActive = false;
	bool bEnhancedDragStartedWithMouseButton = false;
	bool bReceivedEnhancedDragAxisThisFrame = false;
	bool bAppliedInputIgnoreLock = false;
	bool bSavedShowMouseCursor = false;
	bool bSavedIgnoreInputState = false;
	uint64 LastExitBuildSessionActionFrame = MAX_uint64;
	uint64 LastExitBuildSessionPollFrame = MAX_uint64;
	uint64 AuthorityDispatchSequence = 0;
	bool bLastAuthorityDispatchRejected = false;
	FVector2D PendingMoveInput = FVector2D::ZeroVector;
	FVector2D PendingDragDelta = FVector2D::ZeroVector;
	float PendingZoomDelta = 0.f;
	FPlacedObjectId DemolishHoveredObjectId;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FHB_BuildModeSubsystemUndoSendsInverseAndRollsBackWithoutAuthorityTest;
	friend class FHB_BuildModeSubsystemInfoMessageRequestBroadcastTest;
	friend class FHB_BuildModeSubsystemInfoMessageHandleAuthorityResultTest;
	friend class FHB_BuildModeSubsystemEndSessionClearsCommandHistoryTest;
	friend class FHB_BuildModeSubsystemEditPickupAllowsPendingRefundPlacementTest;
	friend class FHB_BuildModeSubsystemTableCascadeAttachmentsTest;
	friend class FHB_BuildModeSubsystemMoveCommandRollbackRestoresTransformTest;
	friend class FHB_BuildModeSubsystemUndoRedoMoveCommandTest;
	friend class FHB_BuildModeSubsystemFallbackIMCToggleCutawayKeyTest;
	friend class FHB_BuildModeSubsystemPickupPreservesRevisionTest;
	friend class FHB_BuildModeSubsystemPickupAutoCancelOnAssetSwitchTest;
	friend class FHB_BuildModeSubsystemDemolishCancelsPickupTest;
	friend class FHB_BuildModeSubsystemCascadePlaceUndoAndRevisionHealTest;
#endif

	enum class EPendingCommandKind : uint8
	{
		NewSubmission,
		UndoSubmission,
		RedoSubmission,
	};

	struct FPendingCommandEntry
	{
		FPlacedObjectId ObjectId;
		TWeakObjectPtr<UBuildCommandBase> Command;
		TWeakObjectPtr<UBuildCommandBase> OriginalCommand;
		int32 RevisionBeforeApply = 0;
		EPendingCommandKind Kind = EPendingCommandKind::NewSubmission;
		double SubmissionTime = 0.0;
	};

	UPROPERTY(Transient)
	TArray<TObjectPtr<UBuildCommandBase>> PendingPredictedCommandRefs;

	TArray<FPendingCommandEntry> PendingCommands;

	TWeakObjectPtr<UHB_BuildRequestComponent> CachedRequestComponent;

	enum class ECachedInputAssetSlot : uint8
	{
		BuildModeIMC = 0,
		BuildSessionIMC,
		ConfirmBuild,
		CancelBuild,
		RotatePreview,
		CycleVariant,
		Undo,
		Redo,
		Demolish,
		ToggleCutaway,
		MoveCamera,
		RotateCameraCW,
		RotateCameraCCW,
		BeginDragRotateCamera,
		DragRotateAxis,
		ZoomCamera,
		ExitBuildSession,
		BuildCameraClass,
		Count
	};

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputMappingContext> CachedBuildModeMappingContext = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputMappingContext> CachedBuildSessionMappingContext = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedConfirmBuildAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedCancelBuildAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedRotatePreviewAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedCycleVariantAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedUndoAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedRedoAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedDemolishAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedToggleCutawayAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedMoveCameraAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedRotateCameraCWAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedRotateCameraCCWAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedBeginDragRotateCameraAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedDragRotateAxisAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedZoomCameraAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UInputAction> CachedExitBuildSessionAction = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UClass> CachedBuildCameraActorClass = nullptr;

	mutable FSoftObjectPath CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::Count)];

	APlayerController* GetOwningPlayerController() const;
	void CacheConfiguredInputAssets();
	UInputMappingContext* GetCachedBuildModeMappingContext() const;
	UInputMappingContext* GetCachedBuildSessionMappingContext() const;
	UInputAction* GetToggleCutawayInputAction() const;
	UInputAction* GetDragRotateAxisInputAction() const;
	TSubclassOf<AHB_BuildCameraActor> GetCachedBuildCameraActorClass() const;
	void UnbindBuildModeInput();
	void ApplyBuildModeMappingContext(bool bEnable);
	void ApplyBuildSessionMappingContext(bool bEnable);
	void EnsureSessionMappingContextDefaults(UInputMappingContext* MappingContext);
	void EnsureBuildModeMappingContextDefaults(UInputMappingContext* MappingContext);
	void RebuildRuntimeFallbackMappingContext(const UInputMappingContext* PrimaryContext);
	void ResyncPredictedLayoutFromAuthority();
	void BroadcastBuildFeedbackText(const FText& Message);
	AHB_GhostPreviewActor* EnsurePreviewActor();
	AHB_BuildCameraActor* EnsureSessionCameraActor();
	void UpdateCeilingCutaway();
	void RestoreCutawayForCurrentParcel();
	void InvalidateCutawayCache();
	bool UpdatePreviewFromCursor();
	void TickBuildCamera(float DeltaTime);
	bool ResolveBuildBounds(FBox& OutBounds) const;
	FVector ClampPivotToBounds(const FVector& InLocation) const;
	FVector ResolveDefaultPivotLocation() const;
	void HandleMoveCamera(const FInputActionValue& Value);
	void HandleRotateCameraCW();
	void HandleRotateCameraCCW();
	void HandleBeginDragRotate();
	void HandleEndDragRotate();
	void HandleDragRotateAxis(const FInputActionValue& Value);
	void HandleZoomCamera(const FInputActionValue& Value);
	void HandleExitBuildSessionInput();
	void HandleExitBuildSession();
	bool ApplyCommand(UBuildCommandBase* Command, bool bAppendToHistory);
	bool IsAuthorityContext() const;
	void HandleConfirmBuild();
	void HandleCancelBuild();
	void HandleRotatePreview();
	void HandleCycleVariant();
	void HandleUndoInput();
	void HandleRedoInput();
	void HandleDemolishInput();
	void ClearDemolishHover();
	bool UpdateDemolishHoverFromCursor();
	bool DemolishTargetObject(const FPlacedObjectId& TargetObjectId);
	UStaticMeshComponent* EnsureDemolishHighlightComponent();
	void RefreshDemolishHighlight(const FPlacedObjectRecord* TargetRecord);
	UStaticMesh* ResolvePlacedObjectStaticMesh(const FPlacedObjectRecord& TargetRecord) const;

	// ---- Edit Hover / Pickup（无资产时的拾起式编辑） ----
	void ClearEditHover();
	bool UpdateEditHoverFromCursor();
	UStaticMeshComponent* EnsureEditHighlightComponent();
	void RefreshEditHighlight(const FPlacedObjectRecord* TargetRecord);
	UBuildingAssetDefinition* ResolveAssetDefinitionFromId(const FPrimaryAssetId& InAssetId) const;
	bool TryPickupHoveredObject();
	void CancelEditPickup();
	void RestorePickedUpObjectsVisibility();
	void FindAttachmentsForObject(const FPlacedObjectRecord& ParentRecord, TArray<FPlacedObjectId>& OutAttachedChildren) const;

	UHB_BuildRequestComponent* EnsureBuildRequestComponent();
	void BindRequestComponentEvents();
	void UnbindRequestComponentEvents();

	void BindReplicationComponentEvents(UHB_BuildReplicationComponent* InComponent);
	void UnbindReplicationComponentEvents();

	void HandleReplicatedItemAdded(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item);
	void HandleReplicatedItemChanged(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item);
	void HandleReplicatedItemRemoved(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item);

	bool DispatchAuthorityRequest(UBuildCommandBase* Command, int32 InClientRevision);

	void TrackPendingCommand(
		const FPlacedObjectId& ObjectId,
		UBuildCommandBase* Command,
		int32 RevisionBeforeApply,
		EPendingCommandKind Kind,
		UBuildCommandBase* OriginalCommand);
	bool IsObjectPending(const FPlacedObjectId& ObjectId) const;

	UFUNCTION()
	void HandleAuthorityResult(const FPlacedObjectId& ObjectId, const FBuildResult& Result, int32 ServerRevision);

	void RollbackPredictedCommand(const FPendingCommandEntry& Entry);
	bool CanAffordActiveAssetPlacement(APlayerController* PC) const;

	UBuildCommandBase* MakeInverseCommand(UBuildCommandBase* Original) const;
	FTransform GetPlacedObjectVisualTransform(const FPlacedObjectRecord& TargetRecord) const;
	void UpdateSnapAttachmentForMovedObject(class UHB_SnapRegistry* SnapReg, const FPlacedObjectId& ObjectId, const FPrimaryAssetId& AssetId, const FTransform& TargetTransform);

	TWeakObjectPtr<UHB_BuildReplicationComponent> CachedReplicationComponent;
	TWeakObjectPtr<UEnhancedInputComponent> BoundInputComponent;
	TArray<uint32> BoundInputActionHandles;
	FDelegateHandle ReplicationAddedHandle;
	FDelegateHandle ReplicationChangedHandle;
	FDelegateHandle ReplicationRemovedHandle;

	FVector LastCutawayPivot = FVector(TNumericLimits<float>::Lowest());
	float LastCutawayYaw = -9999.0f;
	bool bLastCutawaySessionActive = false;
	bool bLastCutawayEnabled = true;
	bool bLastCutawayDemolishActive = false;
	TWeakObjectPtr<const UBuildingAssetDefinition> LastCutawayAssetDef = nullptr;
	FParcelId LastCutawayParcelId;
	int32 LastCutawayLayoutRevision = INDEX_NONE;
	int32 LastCutawayPlacedCount = INDEX_NONE;
	bool bActiveAssetIsCeiling = false;
	bool bActiveAssetIsWall = false;
	bool bActiveAssetIsFloor = false;
	int32 LastObservedAuthorityRevision = 0;

	TSet<FName> BuildModeBlockedReasons;
	FTimerHandle DeactivateCameraTimerHandle;
	TWeakObjectPtr<AHB_BuildCameraActor> PendingEndingCameraActor;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FHB_Audit2_MoveSocketOccupancyAndRollbackTest;
	friend class FHB_Audit2_VisualTransformMatchesRootMeshTest;
#endif
};
