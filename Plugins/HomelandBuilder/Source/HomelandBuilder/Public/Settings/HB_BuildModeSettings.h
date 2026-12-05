// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPtr.h"
#include "HB_BuildModeSettings.generated.h"

class AHB_BuildCameraActor;
class AHB_GhostPreviewActor;
class UInputAction;
class UInputMappingContext;
class UMaterialInterface;
class UBuildingAssetDefinition;

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="HB Build Mode"))
class HOMELANDBUILDER_API UHB_BuildModeSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UHB_BuildModeSettings();

	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	virtual FName GetSectionName() const override { return TEXT("HB Build Mode"); }

	static const UHB_BuildModeSettings* Get() { return GetDefault<UHB_BuildModeSettings>(); }

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Input", meta=(ToolTip="进入建造模式时压入的 InputMappingContext。建造结束会自动移除。"))
	TSoftObjectPtr<UInputMappingContext> BuildModeMappingContext;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Input", meta=(ToolTip="BuildIMC 的优先级，数值越大越靠前。需保证大于普通玩法 IMC，避免按键被屏蔽。"))
	int32 BuildModeMappingPriority = 10;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Input", meta=(ToolTip="确认放置的输入动作（一般绑定鼠标左键）。"))
	TSoftObjectPtr<UInputAction> ConfirmBuildAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Input", meta=(ToolTip="取消并退出建造模式的输入动作（一般绑定鼠标右键或 ESC）。"))
	TSoftObjectPtr<UInputAction> CancelBuildAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Input", meta=(ToolTip="按一次旋转 Ghost 预览（绕 Z 轴）的输入动作。每次旋转 PreviewYawStepDegrees 度。"))
	TSoftObjectPtr<UInputAction> RotatePreviewAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Input", meta=(ToolTip="切换变体的输入动作（按一次切到资产 Variants 中的下一个）。"))
	TSoftObjectPtr<UInputAction> CycleVariantAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Input", meta=(ToolTip="撤销最近一次放置/移除/变体修改的输入动作（一般绑定 Z 键）。"))
	TSoftObjectPtr<UInputAction> UndoAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Input", meta=(ToolTip="重做最近一次被撤销的命令的输入动作（一般绑定 Y 键）。"))
	TSoftObjectPtr<UInputAction> RedoAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Input", meta=(ToolTip="切换拆除模式的输入动作（一般绑定 X 键）。拆除模式下左键会拆除当前高亮目标。"))
	TSoftObjectPtr<UInputAction> DemolishAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Input", meta=(ToolTip="切换天花板与外墙剖切显隐的输入动作（一般绑定 H 键）。"))
	TSoftObjectPtr<UInputAction> ToggleCutawayAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Preview", meta=(ToolTip="生成半透明 Ghost 预览体使用的 Actor 类。一般用 BP_TestGhostPreviewActor 或自定义子类。"))
	TSoftClassPtr<AHB_GhostPreviewActor> GhostPreviewActorClass;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Preview", meta=(ToolTip="鼠标射线的最大检测距离（厘米）。默认 100000（约 1 公里），适合开放世界场景。"))
	float PreviewTraceDistance = 100000.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Preview", meta=(ToolTip="一次旋转的角度步进（度）。常用 15 / 45 / 90，按需调整。"))
	float PreviewYawStepDegrees = 90.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Preview", meta=(ToolTip="是否启用网格吸附（光标位置按 GridSnapSize 取整）。开启后玩家更容易对齐摆放。"))
	bool bEnableGridSnapping = false;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Preview", meta=(ToolTip="网格吸附步长（厘米）。仅在 bEnableGridSnapping 为 true 时生效。"))
	float GridSnapSize = 100.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Demolish", meta=(ClampMin="0.0", ToolTip="Demolish 时光标命中点距离已放置物体中心（XY 平面）的最大允许距离（厘米）。默认 50cm 容差。"))
	float DemolishMaxDistance = 50.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Demolish", meta=(ToolTip="拆除模式鼠标悬停目标时使用的 Overlay 描边材质。"))
	TSoftObjectPtr<UMaterialInterface> DemolishHighlightOverlayMaterial;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Demolish", meta=(ToolTip="拆除模式鼠标悬停目标时传给 Overlay 材质颜色参数的颜色。"))
	FLinearColor DemolishHighlightColor = FLinearColor::Red;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Demolish", meta=(ToolTip="拆除高亮 Overlay 材质中用于设置颜色的参数名（默认 OutlineColor）。"))
	FName DemolishHighlightColorParameterName = FName(TEXT("OutlineColor"));

	// ======== Edit Hover（无资产空闲时的拾起式编辑）==================================================
	// 进入会话且未选中任何资产、未处于拆除模式时，鼠标会自动追踪场景中已放置的物体并描边，
	// 单击=拾起（对象本地预测移除 + Ghost 跟随鼠标，可移动旋转换变体）；再次单击=放下到新位置；
	// 取消（RMB / ESC）则通过 Undo 还原。

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Edit", meta=(ToolTip="编辑悬停高亮使用的 Overlay 材质。一般复用 DemolishHighlightOverlayMaterial 即可（同一描边材质，颜色不同）。"))
	TSoftObjectPtr<UMaterialInterface> EditHighlightOverlayMaterial;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Edit", meta=(ToolTip="编辑悬停描边颜色（与拆除红色区分；默认蓝色）。"))
	FLinearColor EditHighlightColor = FLinearColor(0.15f, 0.50f, 0.95f, 1.f);

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Edit", meta=(ClampMin="0.0", ToolTip="编辑悬停时光标命中点距离已放置物体中心（XY 平面）的最大允许距离（厘米）。默认 50cm 容差。"))
	float EditHoverMaxDistance = 50.f;

	/** When true the authority service rejects placements whose Instigator does not match the parcel OwnerId. */
	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Authority", meta=(ToolTip="勾选后，服务器只接受发起者与地皮 OwnerId 匹配的放置请求。多人合建场景可关掉。"))
	bool bRequireOwnershipMatch = true;

	/** Soft cap of in-flight client commands that have not been confirmed/rejected yet. Only triggers a warning. */
	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Authority", meta=(ClampMin=1, ToolTip="客户端尚未收到服务器回执的命令上限。仅触发警告日志，不会真正拒绝。"))
	int32 MaxInFlightCommands = 32;

	/**
	 * 服务端真正的限流：单个玩家每秒最多允许处理多少条建造请求。超出的请求会被直接拒绝
	 * （返回 Invalid 结果），不会进入放置规则校验 / 资产同步加载。
	 *
	 * 与 MaxInFlightCommands 的区别：那个是客户端自查的软上限，作弊客户端可以无视；
	 * 这个跑在服务端，是唯一真正拦得住请求洪水的闸门。0 表示不限流（不建议联机开服使用）。
	 */
	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Authority",
		meta=(ClampMin=0, ToolTip="服务端每个玩家每秒允许处理的建造请求数上限。0=不限流。这是真正的防洪闸门。"))
	int32 MaxServerRequestsPerSecond = 20;

	/** Optional cost spent against ParcelRuntimeState.BudgetRemaining for each accepted placement. 0 disables the budget rule. */
	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Authority", meta=(ClampMin=0, ToolTip="每次成功放置扣减的预算成本。0 表示不启用预算检查。"))
	int32 PlacementBudgetCost = 0;

	// ======== Build Session（俯视相机会话） ============================================================
	// 会话是 BuildMode 之上的更大概念：进入会话后角色冻结、鼠标可见、UI 面板出现、相机切到俯视；
	// 会话激活期间玩家可以选/换资产、放置、拆除、撤销，退出会话才彻底回到玩法。

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Input", meta=(ToolTip="建造会话压入的 InputMappingContext（包含相机平移/旋转/缩放/退出会话）。会话退出时自动移除。"))
	TSoftObjectPtr<UInputMappingContext> BuildSessionMappingContext;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Input", meta=(ToolTip="BuildSessionIMC 的优先级。建议略大于 BuildModeMappingPriority，避免会话级输入被同模块的 Build IMC 抢。"))
	int32 BuildSessionMappingPriority = 11;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Input", meta=(ToolTip="WASD 平移相机。Vector2D：X=右(D)/左(A)，Y=前(W)/后(S)，相对相机当前 Yaw。"))
	TSoftObjectPtr<UInputAction> MoveCameraAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Input", meta=(ToolTip="顺时针 90° 吸附旋转相机（一般绑 E）。从任意角度按下后吸附到下一个 90° 倍数。"))
	TSoftObjectPtr<UInputAction> RotateCameraCWAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Input", meta=(ToolTip="逆时针 90° 吸附旋转相机（一般绑 Q）。"))
	TSoftObjectPtr<UInputAction> RotateCameraCCWAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Input", meta=(ToolTip="按住开始自由旋转相机（一般绑鼠标中键）。Started=进入拖拽，Completed=退出。"))
	TSoftObjectPtr<UInputAction> BeginDragRotateCameraAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Input", meta=(ToolTip="拖拽期间提供的鼠标 XY 增量（Vector2D）。仅在拖拽激活期间应用。"))
	TSoftObjectPtr<UInputAction> DragRotateAxisAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Input", meta=(ToolTip="鼠标滚轮缩放（Axis Float，正值拉近，负值拉远）。"))
	TSoftObjectPtr<UInputAction> ZoomCameraAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Input", meta=(ToolTip="退出建造会话（一般绑 ESC 或 B）。"))
	TSoftObjectPtr<UInputAction> ExitBuildSessionAction;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Camera", meta=(ToolTip="建造会话使用的相机 Actor 类。建议蓝图子类化以便美术调材质 / 后处理。"))
	TSoftClassPtr<AHB_BuildCameraActor> BuildCameraActorClass;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Camera", meta=(ClampMin=1.f, ToolTip="WASD 平移速度（cm/s）。在 Pivot 局部 XY 平面内移动，相对相机当前 Yaw。"))
	float CameraMoveSpeed = 1500.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Camera", meta=(ClampMin=0.f, ToolTip="中键拖拽旋转灵敏度（度/像素）。0.2 ~ 0.5 比较舒适。"))
	float CameraDragRotateSensitivity = 0.3f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Camera", meta=(ClampMin=0.f, ToolTip="Q/E 90° 吸附时的角速度（度/秒）。0 表示瞬切；600 ~ 1080 较平滑。"))
	float CameraSnapInterpSpeedDegPerSec = 720.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Camera", meta=(ClampMin=1.f, ToolTip="SpringArm 默认臂长（cm）。"))
	float CameraArmLengthDefault = 1500.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Camera", meta=(ClampMin=1.f, ToolTip="SpringArm 最近臂长（cm）。鼠标滚轮拉近的下限。"))
	float CameraArmLengthMin = 600.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Camera", meta=(ClampMin=1.f, ToolTip="SpringArm 最远臂长（cm）。鼠标滚轮拉远的上限。"))
	float CameraArmLengthMax = 4000.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Camera", meta=(ClampMin=1.f, ToolTip="鼠标滚轮单次缩放步长（cm）。"))
	float CameraZoomStep = 200.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Camera", meta=(ClampMin=-89.f, ClampMax=-5.f, ToolTip="俯视角度（SpringArm 的 Pitch，单位度，负值表示朝下）。-60 是经典 RTS 视角。"))
	float CameraPitchDegrees = -60.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Bounds", meta=(ClampMin=0.f, ToolTip="允许相机 Pivot 在 Parcel XY 边界外延伸的距离（cm），便于看清边角。"))
	float CameraXYPadding = 500.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Bounds", meta=(ToolTip="相机 Pivot Z 高度下限（绝对世界 Z，cm）。低于此值会被 Clamp。"))
	float CameraZMin = 0.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Bounds", meta=(ToolTip="相机 Pivot Z 高度上限（绝对世界 Z，cm）。"))
	float CameraZMax = 1500.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Bounds", meta=(ToolTip="进入会话时相机 Pivot 的初始 Z（绝对世界 Z，cm）。"))
	float CameraInitialZ = 200.f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Session|Camera", meta=(ClampMin=0.f, ToolTip="进入/退出会话时 ViewTarget 切换的混合时间（秒）。"))
	float ViewTargetBlendTime = 0.3f;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Authoring", meta=(ToolTip="新生成建筑资产的默认存放目录。"))
	FString DefaultBuildingFolder = TEXT("/Game/HomelandBuilder/Buildings/Definitions");

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Authoring", meta=(ToolTip="新生成模板资产的默认存放目录。"))
	FString DefaultTemplateFolder = TEXT("/Game/HomelandBuilder/Buildings/Templates");

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Catalog", meta=(ToolTip="默认加载的建筑资产列表（若配置，优先载入该列表作为目录兜底）。"))
	TArray<TSoftObjectPtr<UBuildingAssetDefinition>> DefaultBuildingAssets;
};
