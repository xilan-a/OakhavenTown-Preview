// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "AbilitySystemComponent.h"
#include "GameplayEffectTypes.h"
#include "GameplayTagContainer.h"
#include "ScalableFloat.h"
#include "Types/SGAS_StatTypes.h"
#include "CGAS_BackendProfile.generated.h"

class UGameplayAbility;
class UGameplayEffect;
class USGAS_StatRegistry;
class USGAS_StatThresholdRuleSet;

/** Which runtime path consumes this character definition. */
UENUM(BlueprintType)
enum class ECGAS_CharacterRuntimeMode : uint8
{
	FullGAS UMETA(DisplayName = "完整 GAS（玩家 / 战斗 NPC）"),
	SimulatedNPC UMETA(DisplayName = "轻量 SimGAS NPC"),
};

/** 角色资产顶层构建模式：具体角色 vs 随机生成模板 */
UENUM(BlueprintType)
enum class ECGAS_CharacterArchetypeMode : uint8
{
	/** 具体角色：确定性配置，直接对应游戏内特定角色实例 */
	ConcreteCharacter UMETA(DisplayName = "具体角色 (Concrete Character)"),
	/** 随机角色模板：配置外观池、数值浮动区间与词缀池，通过随机种子生成不同 NPC/小怪 */
	RandomTemplate UMETA(DisplayName = "随机角色模板 (Random Template)"),
};

/**
 * Designer-authored base-value override applied after DefaultAttributes.
 * The AttributeSet must already be registered on the target ASC by C++.
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_InitialAttributeOverride
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Attributes",
		meta = (DisplayName = "属性", ToolTip = "选择已经由程序挂到该角色 ASC 的属性。这里不会动态创建新的 AttributeSet。"))
	FGameplayAttribute Attribute;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Attributes",
		meta = (DisplayName = "初始值 (或随机下限)", ToolTip = "在基础初始化 GE 之后覆盖该属性的 Base Value；若开启区间随机则作为随机下限。"))
	FScalableFloat InitialValue = FScalableFloat(100.f);

	/** 在随机角色模板模式下，是否在 [InitialValue, MaxRandomValue] 之间随机取值 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Attributes",
		meta = (DisplayName = "启用区间随机 (Random Range)"))
	bool bRandomizeInRange = false;

	/** 随机取值上限（仅在启用区间随机时生效） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Attributes",
		meta = (DisplayName = "随机上限值 (MaxValue)", EditCondition = "bRandomizeInRange", EditConditionHides))
	FScalableFloat MaxRandomValue = FScalableFloat(120.f);
};

/**
 * Entry describing an ability granted on initialization, optionally bound to an input tag
 * so the ASC's AbilityInputTagPressed/Released routing can activate it.
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_GrantedAbility
{
	GENERATED_BODY()

	/** Ability class to grant (软引用). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Abilities")
	TSoftClassPtr<UGameplayAbility> AbilityClass;

	/** Optional input tag (e.g. "Input.LMB"). If set, the ability can be activated via UCGAS_AbilitySystemComponent::AbilityInputTagPressed. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Abilities", meta = (Categories = "Input"))
	FGameplayTag InputTag;

	/** Ability level used in FGameplayAbilitySpec. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Abilities", meta = (ClampMin = "1"))
	int32 AbilityLevel = 1;

	FCGAS_GrantedAbility() = default;
	FCGAS_GrantedAbility(const TSoftClassPtr<UGameplayAbility>& InAbilityClass, const FGameplayTag& InInputTag = FGameplayTag(), int32 InLevel = 1)
		: AbilityClass(InAbilityClass), InputTag(InInputTag), AbilityLevel(InLevel) {}

	/** 非阻塞读取当前已加载在内存中的 AbilityClass（不会触发同步磁盘加载） */
	UClass* GetLoadedAbilityClass() const { return AbilityClass.Get(); }

	/** 同步加载或读取已加载的 Class（警告：若资产尚未预加载，此调用会阻塞主线程执行 LoadSynchronous） */
	UClass* GetAbilityClass() const { return AbilityClass.LoadSynchronous(); }

	/** 显式转换为 TSubclassOf（避免隐式转换在无意间触发 LoadSynchronous 同步加载） */
	explicit operator TSubclassOf<UGameplayAbility>() const
	{
		return AbilityClass.LoadSynchronous();
	}
};

/**
 * 随机模板中的候选能力权重条目
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_WeightedAbilityEntry
{
	GENERATED_BODY()

	/** 候选授予的能力配置 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate",
		meta = (DisplayName = "候选能力"))
	FCGAS_GrantedAbility Ability;

	/** 随机抽取权重 (越大越容易被抽中) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate",
		meta = (DisplayName = "抽取权重", ClampMin = "0.01"))
	float Weight = 1.0f;
};

/**
 * SimGAS 随机初始属性区间 [MinValue, MaxValue]
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_SimStatRange
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|SimNPC|Random",
		meta = (DisplayName = "随机最小值"))
	uint8 MinValue = 50;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|SimNPC|Random",
		meta = (DisplayName = "随机最大值"))
	uint8 MaxValue = 100;
};

/**
 * SimGAS 候选随机性格/状态标签权重条目
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_WeightedSimTagEntry
{
	GENERATED_BODY()

	/** 候选 Sim 标签 (必须已在 TagRegistry 中注册) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|SimNPC|Random",
		meta = (DisplayName = "候选 Sim 标签", Categories = "Sim"))
	FGameplayTag Tag;

	/** 随机抽取权重 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|SimNPC|Random",
		meta = (DisplayName = "抽取权重", ClampMin = "0.01"))
	float Weight = 1.0f;
};

struct FAssetBundleData;

/**
 * 角色后端多态配置基类 (Abstract Profile)
 */
UCLASS(Abstract, BlueprintType, EditInlineNew, DefaultToInstanced)
class COREGAS_API UCGAS_BackendProfile : public UObject
{
	GENERATED_BODY()

public:
	static const FName Bundle_Server;
	static const FName Bundle_Client;
	static const FName Bundle_Sim;

	/** 获取该 Profile 所属的运行模式 */
	virtual ECGAS_CharacterRuntimeMode GetRuntimeMode() const PURE_VIRTUAL(UCGAS_BackendProfile::GetRuntimeMode, return ECGAS_CharacterRuntimeMode::FullGAS;);

#if WITH_EDITORONLY_DATA
	/** 向 PrimaryAsset 的 AssetBundleData 注册软引用资产 */
	virtual void UpdateAssetBundleData(FAssetBundleData& BundleData) const {}
#endif

	/** 获取指定 Bundles 对应的所有软资产路径列表 (用于运行时或流式预加载) */
	virtual void GetAssetPathsForBundles(TArray<FSoftObjectPath>& OutPaths, const TArray<FName>& Bundles) const {}
};

/**
 * 完整 GAS 运行时配置 Profile (FullGAS)
 */
UCLASS(BlueprintType, EditInlineNew, meta = (DisplayName = "完整 GAS 配置 (Full Profile)"))
class COREGAS_API UCGAS_FullProfile : public UCGAS_BackendProfile
{
	GENERATED_BODY()

public:
	virtual ECGAS_CharacterRuntimeMode GetRuntimeMode() const override { return ECGAS_CharacterRuntimeMode::FullGAS; }

#if WITH_EDITORONLY_DATA
	virtual void UpdateAssetBundleData(FAssetBundleData& BundleData) const override;
#endif

	virtual void GetAssetPathsForBundles(TArray<FSoftObjectPath>& OutPaths, const TArray<FName>& Bundles) const override;

	/** 要授予该角色的 AttributeSet 类列表 (软引用，WP1.2 拆分集) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|FullGAS",
		meta = (DisplayName = "属性集列表"))
	TArray<TSoftClassPtr<UAttributeSet>> AttributeSets;

	/** 基础属性初始化 GE (软引用) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|FullGAS",
		meta = (DisplayName = "默认属性 GE"))
	TSoftClassPtr<UGameplayEffect> DefaultAttributes;

	/** 属性初始覆盖表 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|FullGAS",
		meta = (DisplayName = "初始属性覆盖", TitleProperty = "Attribute"))
	TArray<FCGAS_InitialAttributeOverride> InitialAttributeOverrides;

	/** 默认授予的能力列表 (软引用) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|FullGAS",
		meta = (DisplayName = "默认能力列表 (必带)"))
	TArray<FCGAS_GrantedAbility> DefaultAbilities;

	/** 随机角色模板模式下：候选额外技能/词缀能力池 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|FullGAS|Random",
		meta = (DisplayName = "随机候选能力池 (RandomAbilityPool)"))
	TArray<FCGAS_WeightedAbilityEntry> RandomAbilityPool;

	/** 随机抽取额外能力的最少数量 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|FullGAS|Random",
		meta = (DisplayName = "随机抽取能力最少数量", ClampMin = "0"))
	int32 MinRandomAbilitiesToGrant = 0;

	/** 随机抽取额外能力的最多数量 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|FullGAS|Random",
		meta = (DisplayName = "随机抽取能力最多数量", ClampMin = "0"))
	int32 MaxRandomAbilitiesToGrant = 1;

	/** ASC 网络复制模式 (玩家推荐 Mixed, NPC 可选 Minimal) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|FullGAS",
		meta = (DisplayName = "网络复制模式"))
	EGameplayEffectReplicationMode ReplicationMode = EGameplayEffectReplicationMode::Mixed;
};

/**
 * 轻量 SimGAS 运行时配置 Profile (SimProfile)
 */
UCLASS(BlueprintType, EditInlineNew, meta = (DisplayName = "轻量 SimGAS 配置 (Sim Profile)"))
class COREGAS_API UCGAS_SimProfile : public UCGAS_BackendProfile
{
	GENERATED_BODY()

public:
	virtual ECGAS_CharacterRuntimeMode GetRuntimeMode() const override { return ECGAS_CharacterRuntimeMode::SimulatedNPC; }

#if WITH_EDITORONLY_DATA
	virtual void UpdateAssetBundleData(FAssetBundleData& BundleData) const override;
#endif

	virtual void GetAssetPathsForBundles(TArray<FSoftObjectPath>& OutPaths, const TArray<FName>& Bundles) const override;

	/** 可选覆盖的全局 NPC 属性表 (软引用) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|SimNPC",
		meta = (DisplayName = "NPC 属性表覆盖"))
	TSoftObjectPtr<USGAS_StatRegistry> StatRegistryOverride;

	/** 基于 StatId 的初始属性覆盖表 (支持 FGameplayTag: Sim.Stat.*) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|SimNPC",
		meta = (DisplayName = "NPC 初始属性覆盖 (确定值)"))
	TMap<FSGAS_StatId, uint8> InitialStatOverrides;

	/** 随机角色模板模式下：NPC 初始属性随机区间 [MinValue, MaxValue] */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|SimNPC|Random",
		meta = (DisplayName = "NPC 初始属性随机区间 (RandomStatRanges)"))
	TMap<FSGAS_StatId, FCGAS_SimStatRange> RandomStatRanges;

	/** 初始状态标签 (必带) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|SimNPC",
		meta = (DisplayName = "NPC 初始标签 (必带)", Categories = "Sim"))
	FGameplayTagContainer InitialTags;

	/** 随机角色模板模式下：候选性格/特征标签权重池 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|SimNPC|Random",
		meta = (DisplayName = "NPC 随机候选标签池 (RandomSimTagPool)"))
	TArray<FCGAS_WeightedSimTagEntry> RandomSimTagPool;

	/** 随机抽取额外标签的最少数量 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|SimNPC|Random",
		meta = (DisplayName = "随机抽取标签最少数量", ClampMin = "0"))
	int32 MinRandomTagsToGrant = 0;

	/** 随机抽取额外标签的最多数量 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|SimNPC|Random",
		meta = (DisplayName = "随机抽取标签最多数量", ClampMin = "0"))
	int32 MaxRandomTagsToGrant = 1;

	/** 阈值规则集资产列表 (软引用) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|SimNPC",
		meta = (DisplayName = "NPC 阈值规则集"))
	TArray<TSoftObjectPtr<USGAS_StatThresholdRuleSet>> ThresholdRuleSets;

	/** 是否自动参与子系统模拟衰减 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|SimNPC",
		meta = (DisplayName = "自动模拟属性衰减"))
	bool bAutoSimulate = true;

	/** 是否允许该轻量 NPC 在战斗/特定交互下动态晋升为 FullGAS */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|SimNPC|Promotion",
		meta = (DisplayName = "支持动态晋升至 FullGAS"))
	bool bSupportsPromotionToFullGAS = false;

	/** 当触发 PromoteSimToFull 时使用的完整战斗配置 (内联实例) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Instanced, Category = "CoreGAS|SimNPC|Promotion",
		meta = (DisplayName = "晋升后 FullGAS 战斗配置", EditCondition = "bSupportsPromotionToFullGAS", EditConditionHides))
	TObjectPtr<UCGAS_FullProfile> PromotionFullProfile;

	/** 解析使用的属性表 (若有覆盖取覆盖，否则从 ProjectSettings 加载) */
	USGAS_StatRegistry* ResolveStatRegistry() const;
};
