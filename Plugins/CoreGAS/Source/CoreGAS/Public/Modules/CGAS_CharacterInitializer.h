// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "AttributeSet.h"
#include "GameplayTagContainer.h"
#include "Types/SGAS_StatTypes.h"
#include "Modules/CGAS_BackendProfile.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "CGAS_CharacterInitializer.generated.h"

class AActor;
class APawn;
class AController;
class UAbilitySystemComponent;
class UCGAS_AbilitySystemComponent;
class UCGAS_CharacterClassInfo;
class UCGAS_FullProfile;
class UCGAS_SimProfile;
class USGAS_NPCComponent;
class ACGAS_PlayerState;
class ACGAS_PlayerCharacter;

/**
 * 角色资产确定性求值快照 (兼容 ConcreteCharacter 与基于 FRandomStream(Seed) 的 RandomTemplate)
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_ResolvedCharacterData
{
	GENERATED_BODY()

	/** 实际使用的确定性随机种子 (0 表示具体角色固定值) */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	int32 Seed = 0;

	/** 解析后的骨骼网格体 */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	TSoftObjectPtr<USkeletalMesh> SkeletalMesh;

	/** 解析后的动画蓝图类 */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	TSoftClassPtr<UAnimInstance> AnimClass;

	/** 解析后的预览动画资产 */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	TSoftObjectPtr<UAnimationAsset> PreviewAnimation;

	/** 网格体基础相对变换 (已融合 UniformScale) */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	FTransform MeshRelativeTransform = FTransform::Identity;

	/** 随机抽取的均匀体型缩放倍率 */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	float UniformScale = 1.0f;

	/** 解析后的材质槽覆盖 */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	TMap<int32, TSoftObjectPtr<UMaterialInterface>> MaterialOverrides;

	/** 解析后的插槽附加挂件列表 (必带挂件 + 随机命中挂件) */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	TArray<FCGAS_SocketAttachmentEntry> SocketAttachments;

	/** 碰撞半径 */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	float CollisionRadius = 40.f;

	/** 碰撞半高 */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	float CollisionHalfHeight = 88.f;

	/** 碰撞预设名 */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	FName CollisionProfileName = NAME_None;

	/** 最大移动速度 */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	float MaxMoveSpeed = 400.f;

	/** 移动加速度 */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	float MoveAcceleration = 2000.f;

	/** 移动减速度 */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	float MoveDeceleration = 4000.f;

	/** 转向助力系数 */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	float TurningBoost = 8.f;

	/** FullGAS 解析后的初始属性覆盖 (Max* 优先顺序在施加时保证) */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	TMap<FGameplayAttribute, float> ResolvedFullAttributes;

	/** FullGAS 解析后的授予能力列表 (必带 + 随机抽中) */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	TArray<FCGAS_GrantedAbility> ResolvedAbilities;

	/** SimGAS 解析后的初始属性值 (固定覆盖 + 随机区间抽样) */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved")
	TMap<FSGAS_StatId, uint8> ResolvedSimStats;

	/** SimGAS 解析后的初始标签 (必带标签 + 随机抽中性格标签) */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved", meta = (Categories = "Sim"))
	FGameplayTagContainer ResolvedSimTags;

	/** 解析后的完整显示姓名 (结合 PersonaConfig 固定姓名或随机姓名库抽取) */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved|Persona")
	FText ResolvedDisplayName;

	/** 解析后的性别 */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved|Persona")
	ECGAS_CharacterGender ResolvedGender = ECGAS_CharacterGender::Unknown;

	/** 解析后的年龄 (岁) */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved|Persona")
	int32 ResolvedAge = 25;

	/** 解析后的身高 (cm) */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved|Persona")
	float ResolvedHeightCm = 175.0f;

	/** 解析后的体重 (kg) */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved|Persona")
	float ResolvedWeightKg = 68.0f;

	/** 解析后的性格与人物特质标签集合 (固定性格标签 + 随机抽取性格标签) */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Resolved|Persona", meta = (Categories = "Character,Characters,Persona,Sim"))
	FGameplayTagContainer ResolvedPersonalityTags;
};

/**
 * 统一角色初始化结果状态
 */
UENUM(BlueprintType)
enum class ECGAS_InitResult : uint8
{
	Success UMETA(DisplayName = "成功"),
	AlreadyInitialized UMETA(DisplayName = "已就绪(幂等跳过)"),
	Failed_NullActor UMETA(DisplayName = "失败: 目标Actor为空"),
	Failed_NullClassInfo UMETA(DisplayName = "失败: ClassInfo为空"),
	Failed_MissingProfile UMETA(DisplayName = "失败: 缺少Profile"),
	Failed_MissingASC UMETA(DisplayName = "失败: 缺少ASC")
};

/**
 * 角色模块化特征装配器接口 (供外部插件如 NormalInventory、StateTree、Appearance 等注册)
 */
class COREGAS_API ICGAS_CharacterFeatureInstaller
{
public:
	virtual ~ICGAS_CharacterFeatureInstaller() = default;

	/** 装配器唯一名称 */
	virtual FName GetInstallerName() const = 0;

	/** 优先级 (越小越先执行，例如 Appearance=10 -> Inventory=20 -> AI/StateTree=50) */
	virtual int32 GetExecutionOrder() const { return 100; }

	/** 当角色完成核心 GAS/SimGAS 初始化后调用 (Stage_Finalize 阶段) */
	virtual void OnCharacterInitialized(AActor* TargetActor, const UCGAS_CharacterClassInfo* ClassInfo, bool bIsServer) = 0;

	/** 当轻量 NPC 动态晋升为 FullGAS 时调用 */
	virtual void OnCharacterPromotedToFull(AActor* TargetActor, const UCGAS_CharacterClassInfo* ClassInfo) {}

	/** 当 FullGAS NPC 降级回轻量 SimGAS 时调用 */
	virtual void OnCharacterDemotedToSim(AActor* TargetActor, const UCGAS_CharacterClassInfo* ClassInfo) {}
};

DECLARE_MULTICAST_DELEGATE_ThreeParams(FCGAS_OnCharacterInitializedNative, AActor* /*TargetActor*/, const UCGAS_CharacterClassInfo* /*ClassInfo*/, bool /*bIsServer*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FCGAS_OnCharacterPromotedNative, AActor* /*TargetActor*/, const UCGAS_CharacterClassInfo* /*ClassInfo*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FCGAS_OnCharacterDemotedNative, AActor* /*TargetActor*/, const UCGAS_CharacterClassInfo* /*ClassInfo*/);

/**
 * CoreGAS 统一角色初始化管线 (WP2.4 / WP6.3)
 *
 * 职责：
 * 1. 作为角色模块(CM)面向 FullGAS 与 SimGAS 双后端的唯一统一初始化入口；
 * 2. 分四阶段执行：ResolveAssets -> Grant -> ApplyDefaults -> Finalize；
 * 3. 严格实现幂等性保护(Idempotency Guard)，在玩家死亡重生、重连时绝不重复授予 AttributeSet 与 Ability；
 * 4. 为 NPC 提供换职业/换数据资产的运行时动态重初始化入口(ReinitializeNPC)；
 * 5. 驱动外部插件注册的 ICGAS_CharacterFeatureInstaller，实现星型解耦自动装配。
 */
UCLASS()
class COREGAS_API UCGAS_CharacterInitializer : public UObject
{
	GENERATED_BODY()

public:
	/**
	 * 通用角色初始化入口 (支持 Player 与 NPC)
	 * @param TargetActor 目标角色或持有者 (ACGAS_CharacterBase 或其派生类)
	 * @param ClassInfo 角色资产定义
	 * @param bIsServer 是否处于服务端权威端 (若未指定则从 TargetActor->HasAuthority 推导)
	 * @return 初始化结果
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Init")
	static ECGAS_InitResult InitializeCharacter(AActor* TargetActor, UCGAS_CharacterClassInfo* ClassInfo, bool bIsServer = true);

	/**
	 * 带确定性随机种子的角色初始化入口 (支持具体角色与随机角色模板)
	 * @param TargetActor 目标角色或持有者 (ASGAS_NPCPawn / ACGAS_CharacterBase 或其派生类)
	 * @param ClassInfo 角色资产定义
	 * @param Seed 随机种子 (若为 0 且 ClassInfo 为 RandomTemplate，服务端将自动生成非零种子并同步至客户端)
	 * @param bIsServer 是否处于服务端权威端
	 * @return 初始化结果
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Init")
	static ECGAS_InitResult InitializeCharacterWithSeed(AActor* TargetActor, UCGAS_CharacterClassInfo* ClassInfo, int32 Seed = 0, bool bIsServer = true);

	/**
	 * 根据 ClassInfo 中的 PawnConfig.PawnClass (默认 ASGAS_NPCPawn) 生成并完成全链路初始化
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Init", meta = (WorldContext = "WorldContextObject"))
	static APawn* SpawnAndInitializePawn(UObject* WorldContextObject, UCGAS_CharacterClassInfo* ClassInfo, const FTransform& SpawnTransform, int32 Seed = 0);

	/**
	 * 纯函数：基于 (ClassInfo, Seed) 确定性求值出外观、体型缩放、移动参数、GAS 属性/能力与 SimGAS 属性/标签快照
	 * 服务端、客户端与编辑器 3D Viewport 共享同一套 FRandomStream(Seed) 逻辑，保证 100% 一致
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Init")
	static bool EvaluateCharacterTemplate(const UCGAS_CharacterClassInfo* ClassInfo, int32 Seed, FCGAS_ResolvedCharacterData& OutResolved, int32 CharacterLevel = 1);

	/**
	 * 将求值后的 Pawn 外观 (Mesh/AnimClass/Transform/Scale/Materials/Attachments) 与轻量碰撞移动参数装配到目标 Actor
	 * 通用适配 ASGAS_NPCPawn (APawn + USphereComponent + UFloatingPawnMovement) 与 ACharacter
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Init")
	static void ApplyPawnPresentationAndMovement(AActor* TargetActor, const UCGAS_CharacterClassInfo* ClassInfo, const FCGAS_ResolvedCharacterData& ResolvedData, bool bIsServer = true);

	/**
	 * 专门针对玩家的初始化入口 (处理 PlayerState 与 Pawn 的关联及重生幂等)
	 * @param Controller 拥有的 PlayerController
	 * @param PS 目标 PlayerState (持有 ASC)
	 * @param Pawn 控制的 PlayerCharacter Pawn (AvatarActor)
	 * @param ClassInfo 角色资产定义
	 * @param bIsServer 是否处于服务端权威端
	 * @return 初始化结果
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Init")
	static ECGAS_InitResult InitializePlayer(AController* Controller, ACGAS_PlayerState* PS, ACGAS_PlayerCharacter* Pawn, UCGAS_CharacterClassInfo* ClassInfo, bool bIsServer = true);

	/**
	 * 对 NPC 提供动态换装/换职能的重新初始化能力 (SimGAS / FullGAS)
	 * @param TargetActor NPC 角色
	 * @param NewClassInfo 新角色资产定义
	 * @return 初始化结果
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Init")
	static ECGAS_InitResult ReinitializeNPC(AActor* TargetActor, UCGAS_CharacterClassInfo* NewClassInfo);

	/**
	 * 将 NPC 动态从轻量 SimGAS 模式晋升为重量级 FullGAS 模式 (WP5.4 / WP6.3)
	 * 挂载 ASC, 授予 AttributeSets 与 Abilities, 迁移 64 位 Tag 掩码, 暂停 Sim 模拟
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Init")
	static ECGAS_InitResult PromoteSimToFull(AActor* TargetActor, UCGAS_CharacterClassInfo* ClassInfo, const UCGAS_FullProfile* FullProfileOverride = nullptr);

	/**
	 * 将 NPC 动态从 FullGAS 降级回轻量 SimGAS 模式 (WP5.4 / WP6.3)
	 * 回写状态 Tag, 卸载 Ability, 恢复 Sim 模拟并释放重量级资源
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Init")
	static ECGAS_InitResult DemoteFullToSim(AActor* TargetActor, UCGAS_CharacterClassInfo* ClassInfo, const UCGAS_SimProfile* SimProfileOverride = nullptr);

	// ---- 外部特征装配器注册与通知机制 ----

	/** 注册特征装配器 */
	static void RegisterFeatureInstaller(const TSharedRef<ICGAS_CharacterFeatureInstaller>& Installer);

	/** 注销特征装配器 */
	static void UnregisterFeatureInstaller(FName InstallerName);

	/** 获取已注册的所有特征装配器 */
	static TArray<TSharedRef<ICGAS_CharacterFeatureInstaller>> GetFeatureInstallers();

	/** 原生生命周期委托广播 */
	static FCGAS_OnCharacterInitializedNative& OnCharacterInitializedNative();
	static FCGAS_OnCharacterPromotedNative& OnCharacterPromotedNative();
	static FCGAS_OnCharacterDemotedNative& OnCharacterDemotedNative();

	/** 模块卸载清理：清空静态特征装配器注册表、多播委托、降级持久 GE 缓存与编辑器 PIE 委托 */
	static void ShutdownFeatureInstallersAndDelegates();

	// ---- 分阶段管线内部方法 ----

	/** Stage 1: 解析资产软引用，确保初始化所需资源就绪 */
	static bool Stage_ResolveAssets(UCGAS_CharacterClassInfo* ClassInfo);

	/** Stage 2: 授予 AttributeSets 与 Abilities (FullGAS) 或挂载组件 (SimGAS) */
	static bool Stage_GrantFullGAS(AActor* TargetActor, UAbilitySystemComponent* ASC, const UCGAS_FullProfile* FullProfile, bool bIsServer);
	static bool Stage_GrantSimGAS(AActor* TargetActor, const UCGAS_SimProfile* SimProfile, bool bIsServer, USGAS_NPCComponent*& OutNPCComp);

	/** Stage 3: 应用默认数值 (默认属性 GE、初始覆盖表、初始状态标签) */
	static bool Stage_ApplyFullDefaults(UAbilitySystemComponent* ASC, const UCGAS_FullProfile* FullProfile, bool bIsServer);
	static bool Stage_ApplySimDefaults(USGAS_NPCComponent* NPCComp, const UCGAS_SimProfile* SimProfile, bool bIsServer);

	/** Stage 4: 触发就绪通知并标记完成，驱动所有已注册特征装配器 */
	static void Stage_Finalize(AActor* TargetActor, const UCGAS_CharacterClassInfo* ClassInfo = nullptr, bool bIsServer = true);

	/** 施加 ClassInfo 的默认属性 GE 与初始属性覆盖（Max* 上限优先，兼容 FullProfile 与旧平铺字段） */
	static void ApplyClassInfoAttributeDefaults(AActor* AvatarActor, UAbilitySystemComponent* ASC, const UCGAS_CharacterClassInfo* ClassInfo, int32 Level = 1);

	/** 授予 ClassInfo 的默认技能（幂等去重并绑定 SourceObject=ClassInfo 与 InputTag，兼容 FullProfile 与旧平铺字段） */
	static void GrantClassInfoAbilities(UAbilitySystemComponent* ASC, UCGAS_CharacterClassInfo* ClassInfo, int32 Level = 1);
};
