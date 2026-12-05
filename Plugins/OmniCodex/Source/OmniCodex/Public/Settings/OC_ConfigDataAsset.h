// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "OC_ConfigDataAsset.generated.h"

/**
 * 01. 图鉴注册表索引、分类查询与解锁规则全局配置
 */
USTRUCT(BlueprintType)
struct OMNICODEX_API FOC_RegistryAndUnlockFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用 OmniCodex 图鉴系统总开关（关闭时拒绝一切新解锁且分类查询返回空列表） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_RegistryAndUnlock")
	bool bEnableCodexSystem = true;

	/** 启动构建注册表缓存时是否优先使用零加载 AssetRegistry 元数据索引（关闭时同步加载 UOC_CodexEntryData 资产） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_RegistryAndUnlock")
	bool bEnableMetadataOnlyIndexing = true;

	/** 解锁与校验时是否强制要求 EntryTag 已在 UOC_CodexSubsystem 注册表中登记 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_RegistryAndUnlock")
	bool bEnableStrictRegisteredTagCheck = true;

	/** 是否启用玩家与实现 IOC_CodexDisplayableInterface 的世界 Actor 交互时自动解锁图鉴 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_RegistryAndUnlock")
	bool bEnableInteractionUnlock = true;

	/** 是否启用首次获得关联物品（RelatedItemTag）时自动解锁图鉴 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_RegistryAndUnlock")
	bool bEnableFirstAcquisitionUnlock = true;

	/** 单个玩家允许解锁的最大图鉴条目数上限 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_RegistryAndUnlock", meta = (ClampMin = "1", ClampMax = "65535"))
	int32 MaxUnlockedEntriesLimit = 4096;
};

/**
 * 02. 多人网络同步、初始上报与反作弊校验全局配置
 */
USTRUCT(BlueprintType)
struct OMNICODEX_API FOC_NetworkAndAntiCheatFeatureConfig
{
	GENERATED_BODY()

	/** 是否允许客户端调用 Server_SyncInitialUnlockedEntries 上报初始解锁列表 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_NetworkAndAntiCheat")
	bool bEnableClientInitialSync = true;

	/** 是否在 Server_SyncInitialUnlockedEntries 中对未注册/非法 Tag 执行严格反作弊校验 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_NetworkAndAntiCheat")
	bool bEnableStrictClientSyncValidation = true;

	/** Server_SyncInitialUnlockedEntries 单次 RPC 允许客户端上报的最大 Tag 数量上限（默认与 MaxUnlockedEntriesLimit 对齐） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_NetworkAndAntiCheat", meta = (ClampMin = "1", ClampMax = "65535"))
	int32 MaxClientSyncBatchSize = 4096;

	/** 客户端或本地收到 ReplaceUnlockedEntriesFromServer 时是否剔除未在本地注册表登记的 Tag */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_NetworkAndAntiCheat")
	bool bPruneUnregisteredTagsOnServerReplace = true;
};

/**
 * 03. 本地磁盘存档与防抖自动保存全局配置
 */
USTRUCT(BlueprintType)
struct OMNICODEX_API FOC_PersistenceFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用本地磁盘存档读写（LoadCodexFromDisk / SaveCodexToDisk） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_Persistence")
	bool bEnableDiskPersistence = true;

	/** UOC_CodexSubsystem::Initialize 时是否自动从默认存档槽位加载本地解锁记录 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_Persistence", meta = (EditCondition = "bEnableDiskPersistence"))
	bool bAutoLoadOnInitialize = true;

	/** 解锁或权威同步后是否启用防抖延迟自动保存（关闭时立即同步写入磁盘） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_Persistence", meta = (EditCondition = "bEnableDiskPersistence"))
	bool bEnableDebouncedAutoSave = true;

	/** 防抖自动保存延迟秒数（当 <= 0.0 时立即保存） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_Persistence", meta = (EditCondition = "bEnableDiskPersistence && bEnableDebouncedAutoSave", ClampMin = "0.0", ClampMax = "60.0", Units = "s"))
	float AutoSaveDebounceSeconds = 1.0f;

	/** 默认存档槽位名称 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_Persistence", meta = (EditCondition = "bEnableDiskPersistence"))
	FString DefaultSaveSlotName = TEXT("OmniCodexSaveSlot");

	/** 默认存档 UserIndex */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_Persistence", meta = (EditCondition = "bEnableDiskPersistence", ClampMin = "0", ClampMax = "16"))
	int32 DefaultSaveUserIndex = 0;
};

/**
 * 04. 3D 展台（AOC_CodexPreviewStage）渲染、相机构图与三点布光全局配置
 */
USTRUCT(BlueprintType)
struct OMNICODEX_API FOC_PreviewStageFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用 3D 模型展台预览与 SceneCapture2D 捕获（关闭时清空展台并跳过捕获以节省渲染开销） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_PreviewStage")
	bool bEnable3DPreviewStage = true;

	/** 3D 展台预览骨骼网格体时是否播放 IdleAnimation 待机动画 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_PreviewStage", meta = (EditCondition = "bEnable3DPreviewStage"))
	bool bEnablePreviewIdleAnimation = true;

	/** 3D 展台预览网格体是否投射阴影 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_PreviewStage", meta = (EditCondition = "bEnable3DPreviewStage"))
	bool bEnablePreviewShadows = true;

	/** 3D 展台自动构图相机距离全局缩放倍率（1.0 = 标准构图距离） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_PreviewStage", meta = (EditCondition = "bEnable3DPreviewStage", ClampMin = "0.1", ClampMax = "10.0"))
	float GlobalCameraDistanceScale = 1.0f;

	/** 3D 展台 RotatePreview 旋转灵敏度全局缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_PreviewStage", meta = (EditCondition = "bEnable3DPreviewStage", ClampMin = "0.0", ClampMax = "10.0"))
	float GlobalRotationSpeedScale = 1.0f;

	/** 3D 展台 ZoomPreview 缩放步长全局缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_PreviewStage", meta = (EditCondition = "bEnable3DPreviewStage", ClampMin = "0.0", ClampMax = "10.0"))
	float GlobalZoomSpeedScale = 1.0f;

	/** 3D 展台三点布光（Key/Fill/Rim）强度全局缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_PreviewStage", meta = (EditCondition = "bEnable3DPreviewStage", ClampMin = "0.0", ClampMax = "10.0"))
	float GlobalLightIntensityScale = 1.0f;
};

/**
 * 05. 图鉴列表 UI（UOC_CodexEntryWidget）表现与图标流式加载全局配置
 */
USTRUCT(BlueprintType)
struct OMNICODEX_API FOC_UIPresentationFeatureConfig
{
	GENERATED_BODY()

	/** 未解锁条目在列表 UI 中是否显示占位内容（关闭时将未解锁条目 Widget 设为 Collapsed 或由数据源过滤） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_UIPresentation")
	bool bShowLockedEntriesInUI = true;

	/** 未解锁条目在列表 UI 中显示的占位文本 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_UIPresentation", meta = (EditCondition = "bShowLockedEntriesInUI"))
	FText LockedEntryPlaceholderText = NSLOCTEXT("OmniCodex", "CodexLockedEntry", "???");

	/** 列表条目缩略图是否启用 FStreamableManager 异步流式加载（关闭时使用同步加载） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_UIPresentation")
	bool bEnableAsyncIconStreaming = true;
};

/**
 * OmniCodex 全局功能开关与调节参数总结构体（由 UOC_DeveloperSettings 与 UOC_ConfigDataAsset 共享）
 */
USTRUCT(BlueprintType)
struct OMNICODEX_API FOC_FeatureConfig
{
	GENERATED_BODY()

	/** 01. 图鉴注册表索引、分类查询与解锁规则 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_RegistryAndUnlock")
	FOC_RegistryAndUnlockFeatureConfig RegistryAndUnlock;

	/** 02. 多人网络同步、初始上报与反作弊校验 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_NetworkAndAntiCheat")
	FOC_NetworkAndAntiCheatFeatureConfig NetworkAndAntiCheat;

	/** 03. 本地磁盘存档与防抖自动保存 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_Persistence")
	FOC_PersistenceFeatureConfig Persistence;

	/** 04. 3D 展台渲染、相机构图与三点布光 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_PreviewStage")
	FOC_PreviewStageFeatureConfig PreviewStage;

	/** 05. 图鉴列表 UI 表现与图标流式加载 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_UIPresentation")
	FOC_UIPresentationFeatureConfig UIPresentation;

	/** 运行期参数夹紧与非法浮点/空槽位兜底清洗 */
	void Sanitize();
};

/**
 * OmniCodex 预设配置数据资产 (UPrimaryDataAsset)
 * 支持保存多套图鉴系统预设（如写实标准预设、街机快速预设、极简性能预设）并在编译期或运行时动态切换。
 */
UCLASS(BlueprintType, meta = (DisplayName = "OmniCodex Config Data Asset"))
class OMNICODEX_API UOC_ConfigDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	static const FPrimaryAssetType PrimaryAssetType;

	/** 预设展示名称 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Preset")
	FText PresetDisplayName;

	/** 完整功能开关与全局倍率配置 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (ShowOnlyInnerProperties))
	FOC_FeatureConfig Config;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	/** 构建写实标准预设（全功能开启、高清 3D 展台阴影与待机动画、严格服务端反作弊、1.0s 防抖存档） */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Settings")
	static UOC_ConfigDataAsset* MakeRealisticPreset(UObject* Outer = nullptr);

	/** 构建街机快速预设（快速相机旋转/缩放 1.5x、高频自动保存 0.25s、放宽原型标签校验） */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Settings")
	static UOC_ConfigDataAsset* MakeArcadePreset(UObject* Outer = nullptr);

	/** 构建极简性能预设（保留 3D 展台核心预览与未解锁占位显示，关闭阴影与待机动画、拉长自动存档防抖至 5.0s 以最小化运行时开销） */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Settings")
	static UOC_ConfigDataAsset* MakeMinimalPerformancePreset(UObject* Outer = nullptr);
};
