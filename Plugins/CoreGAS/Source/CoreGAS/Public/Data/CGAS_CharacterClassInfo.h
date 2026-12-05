// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "Types/SGAS_StatTypes.h"
#include "Modules/CGAS_BackendProfile.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "ScalableFloat.h"
#include "Engine/EngineTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "CGAS_CharacterClassInfo.generated.h"

class APawn;
class AController;
class USkeletalMesh;
class UStaticMesh;
class UMaterialInterface;
class UAnimInstance;
class UAnimationAsset;
class UAnimMontage;
class UGameplayAbility;
class UGameplayEffect;
class USGAS_StatRegistry;
class USGAS_StatThresholdRuleSet;

/**
 * 关联 DataAsset 的运行时作用域控制
 */
UENUM(BlueprintType)
enum class ECGAS_AssociatedAssetScope : uint8
{
	/** 无论 FullGAS 还是 SimulatedNPC 均生效并随角色预加载 */
	Always UMETA(DisplayName = "始终生效 (Always)"),
	/** 仅在 FullGAS 模式（或 SimNPC 晋升为 FullGAS 时）加载并生效 */
	FullGASOnly UMETA(DisplayName = "仅完整 GAS / 晋升战斗时 (FullGAS Only)"),
	/** 仅在轻量 SimulatedNPC 模式下生效 */
	SimNPCOnly UMETA(DisplayName = "仅轻量模拟时 (SimNPC Only)")
};

/**
 * 角色关联的外部插件 DataAsset 条目 (解耦星型中枢)
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_AssociatedDataAssetEntry
{
	GENERATED_BODY()

	/** 关联的数据资产基类/具体类 (作为唯一键，同一角色每种业务 DA 关联一个实例) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Extensions")
	TSubclassOf<UDataAsset> AssetClass;

	/** 关联的具体 DataAsset 软引用 (自动纳入 AssetBundleData 流式加载) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Extensions")
	TSoftObjectPtr<UDataAsset> AssociatedAsset;

	/** 该资产在多模式下的生效范围 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Extensions")
	ECGAS_AssociatedAssetScope Scope = ECGAS_AssociatedAssetScope::Always;

	/** 流式加载 Bundle 归属 (默认同时加入 Server 与 Client；纯 AI/掉落可设为 Server) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Extensions")
	FName BundleGroup = TEXT("Default");
};

/**
 * 轻量级内联角色片段基类 (用于无需单独新建 .uasset 的小型扩展配置)
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_CharacterFragment
{
	GENERATED_BODY()
	virtual ~FCGAS_CharacterFragment() = default;
};

/**
 * 通用头顶名牌与气泡偏移片段 (内联片段示例)
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_NameplateOffsetFragment : public FCGAS_CharacterFragment
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Fragment",
		meta = (DisplayName = "名牌与UI世界空间偏移"))
	FVector Offset = FVector::ZeroVector;
};

/**
 * 骨骼插槽附加挂件条目 (支持 StaticMesh 或 SkeletalMesh)
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_SocketAttachmentEntry
{
	GENERATED_BODY()

	/** 挂载的目标骨骼插槽名称 (例如 hand_r, headSocket) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Visuals",
		meta = (DisplayName = "插槽名称 (SocketName)"))
	FName SocketName = NAME_None;

	/** 静态网格体挂件 (与 SkeletalMesh 二选一) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Visuals",
		meta = (DisplayName = "静态网格体挂件 (StaticMesh)"))
	TSoftObjectPtr<UStaticMesh> StaticMesh;

	/** 骨骼网格体挂件 (与 StaticMesh 二选一) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Visuals",
		meta = (DisplayName = "骨骼网格体挂件 (SkeletalMesh)"))
	TSoftObjectPtr<USkeletalMesh> SkeletalMesh;

	/** 相对于插槽的局部变换 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Visuals",
		meta = (DisplayName = "插槽相对变换 (RelativeTransform)"))
	FTransform RelativeTransform = FTransform::Identity;
};

/**
 * 随机角色模板中的候选骨骼网格体权重条目
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_WeightedMeshEntry
{
	GENERATED_BODY()

	/** 候选骨骼网格体 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate",
		meta = (DisplayName = "候选骨骼网格体"))
	TSoftObjectPtr<USkeletalMesh> SkeletalMesh;

	/** 配套可选动画蓝图覆盖 (若为空则使用 PawnConfig.AnimClass) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate",
		meta = (DisplayName = "配套动画蓝图覆盖"))
	TSoftClassPtr<UAnimInstance> AnimClassOverride;

	/** 配套可选材质槽覆盖 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate",
		meta = (DisplayName = "配套材质槽覆盖"))
	TMap<int32, TSoftObjectPtr<UMaterialInterface>> MaterialOverrides;

	/** 随机抽取权重 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate",
		meta = (DisplayName = "抽取权重", ClampMin = "0.01"))
	float Weight = 1.0f;
};

/**
 * RPG 角色生理性别枚举
 */
UENUM(BlueprintType)
enum class ECGAS_CharacterGender : uint8
{
	Unknown    UMETA(DisplayName = "未指定 (Unknown)"),
	Male       UMETA(DisplayName = "男性 (Male)"),
	Female     UMETA(DisplayName = "女性 (Female)"),
	NonBinary  UMETA(DisplayName = "其他/无性别 (NonBinary)")
};

/**
 * 随机角色模板中的候选性格/特质标签权重条目
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_WeightedPersonalityTagEntry
{
	GENERATED_BODY()

	/** 候选性格或人物特质标签 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "性格/特质标签 (PersonalityTag)", Categories = "Character,Characters,Persona,Sim"))
	FGameplayTag PersonalityTag;

	/** 随机抽取权重 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "抽取权重 (Weight)", ClampMin = "0.01"))
	float Weight = 1.0f;
};

/**
 * RPG 角色人设、生理特征与人物背景档案配置 (适用于具体角色固定设定及随机模板默认兜底值)
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_CharacterPersonaConfig
{
	GENERATED_BODY()

	// ---- 1. 姓名与称谓 ----

	/** 姓氏 (Surname / Family Name) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Name",
		meta = (DisplayName = "姓氏 (Surname)"))
	FText Surname;

	/** 名字 (Given Name / First Name) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Name",
		meta = (DisplayName = "名字 (GivenName)"))
	FText GivenName;

	/** 完整姓名覆盖 (若非空则优先使用，否则自动拼接 姓氏+名字，或回退到 CharacterDisplayName) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Name",
		meta = (DisplayName = "完整姓名覆盖 (FullNameOverride)"))
	FText FullNameOverride;

	/** 姓氏与名字拼接时是否在中间插入空格 (西式姓名可勾选，中式姓名默认不加空格) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Name",
		meta = (DisplayName = "姓与名之间插入空格 (bSpaceBetweenNameParts)"))
	bool bSpaceBetweenNameParts = false;

	/** 绰号/外号/尊称 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Name",
		meta = (DisplayName = "绰号/外号 (Nickname)"))
	FText Nickname;

	// ---- 2. 生理特征与体型联动 ----

	/** 角色性别 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Physical",
		meta = (DisplayName = "性别 (Gender)"))
	ECGAS_CharacterGender Gender = ECGAS_CharacterGender::Unknown;

	/** 角色年龄 (岁) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Physical",
		meta = (DisplayName = "年龄 (Age)", ClampMin = "0", ClampMax = "999"))
	int32 Age = 25;

	/** 角色身高 (cm) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Physical",
		meta = (DisplayName = "身高 cm (HeightCm)", ClampMin = "30.0", ClampMax = "500.0"))
	float HeightCm = 175.0f;

	/** 标准 1.0 倍模型基准身高 (cm)，用于按 身高/基准身高 自动折算 3D 网格体缩放 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Physical",
		meta = (DisplayName = "模型基准身高 cm (ReferenceHeightCm)", ClampMin = "30.0", ClampMax = "500.0"))
	float ReferenceHeightCm = 175.0f;

	/** 是否将身高 (HeightCm / 随机身高区间) 自动折算联动至 Pawn 3D 网格体缩放 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Physical",
		meta = (DisplayName = "身高联动 3D 体型缩放 (bLinkHeightToMeshScale)"))
	bool bLinkHeightToMeshScale = true;

	/** 角色体重 (kg) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Physical",
		meta = (DisplayName = "体重 kg (WeightKg)", ClampMin = "1.0", ClampMax = "1000.0"))
	float WeightKg = 68.0f;

	// ---- 3. RPG 身份、性格与背景传记 ----

	/** 角色职业或社会身份 (如 "铁匠学徒"、"王城巡逻兵"、"流浪商人") */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Biography",
		meta = (DisplayName = "职业/社会身份 (Occupation)"))
	FText Occupation;

	/** 出身地/籍贯 (如 "晨风镇"、"北境雪原") */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Biography",
		meta = (DisplayName = "出身地/籍贯 (OriginPlace)"))
	FText OriginPlace;

	/** 固定性格与人物特质标签集合 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Biography",
		meta = (DisplayName = "性格与特质标签 (PersonalityTags)", Categories = "Character,Characters,Persona,Sim"))
	FGameplayTagContainer PersonalityTags;

	/** 声线/语调风格标签 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Biography",
		meta = (DisplayName = "声线风格标签 (VoiceStyleTag)", Categories = "Audio,Voice,Character,Persona"))
	FGameplayTag VoiceStyleTag;

	/** 角色生平传记与背景设定描述 (支持多行文本) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona|Biography",
		meta = (DisplayName = "人物生平传记 (Biography)", MultiLine = "true"))
	FText Biography;

	/** 解析固定模式下的完整姓名 (优先 FullNameOverride -> 姓+名 -> FallbackDisplayName) */
	FText ResolveConcreteFullName(const FText& FallbackDisplayName = FText::GetEmpty()) const;
};

/**
 * 轻量级 Pawn / Character 本体 Details 常用属性聚合配置
 * 适配 ASGAS_NPCPawn (APawn + USphereComponent + USkeletalMeshComponent + UFloatingPawnMovement) 与 ACharacter
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_PawnConfig
{
	GENERATED_BODY()

	FCGAS_PawnConfig();

	// ---- 1. Pawn 与 AI 基础 ----

	/** 生成时使用的 Pawn 类 (默认指向轻量级 ASGAS_NPCPawn) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Class",
		meta = (DisplayName = "生成 Pawn 类 (PawnClass)"))
	TSoftClassPtr<APawn> PawnClass;

	/** AI 控制器类覆盖 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Class",
		meta = (DisplayName = "AI 控制器类 (AIControllerClass)"))
	TSoftClassPtr<AController> AIControllerClass;

	/** 自动被 AI 接管策略 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Class",
		meta = (DisplayName = "自动 AI 接管策略 (AutoPossessAI)"))
	EAutoPossessAI AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	/** 头顶名牌或交互提示的世界空间偏移 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Class",
		meta = (DisplayName = "头顶名牌偏移 (NameplateOffset)"))
	FVector NameplateWorldOffset = FVector(0.f, 0.f, 110.f);

	// ---- 2. 骨骼网格体与外观挂件 ----

	/** 角色主骨骼网格体 (SkeletalMesh) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Mesh",
		meta = (DisplayName = "骨骼网格体 (SkeletalMesh)"))
	TSoftObjectPtr<USkeletalMesh> SkeletalMesh;

	/** 网格体相对于碰撞根组件的变换 (默认 Yaw=-90, Z=-40 对齐球体底部) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Mesh",
		meta = (DisplayName = "网格体相对变换 (MeshRelativeTransform)"))
	FTransform MeshRelativeTransform = FTransform(FRotator(0.f, -90.f, 0.f), FVector(0.f, 0.f, -40.f), FVector::OneVector);

	/** 按材质槽索引覆盖材质 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Mesh",
		meta = (DisplayName = "材质槽覆盖 (MaterialOverrides)"))
	TMap<int32, TSoftObjectPtr<UMaterialInterface>> MaterialOverrides;

	/** 骨骼插槽附加挂件列表 (如武器、工具、配饰) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Mesh",
		meta = (DisplayName = "插槽挂件列表 (SocketAttachments)", TitleProperty = "SocketName"))
	TArray<FCGAS_SocketAttachmentEntry> SocketAttachments;

	// ---- 3. 动画配置 ----

	/** 运行时动画蓝图类 (AnimClass) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Animation",
		meta = (DisplayName = "动画蓝图类 (AnimClass)"))
	TSoftClassPtr<UAnimInstance> AnimClass;

	/** 工作台 3D 视口预览播放的默认动画资产 (AnimSequence / BlendSpace / AnimMontage) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Animation",
		meta = (DisplayName = "工作台 3D 预览动画 (PreviewAnimation)"))
	TSoftObjectPtr<UAnimationAsset> PreviewAnimation;

	/** 常用语义动作蒙太奇映射 (如 Event.Montage.HitReact / Event.Montage.Death) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|Animation",
		meta = (DisplayName = "常用动作蒙太奇映射 (ActionMontages)", Categories = "Event,Ability,Sim"))
	TMap<FGameplayTag, TSoftObjectPtr<UAnimMontage>> ActionMontages;

	// ---- 4. 轻量级碰撞与移动 (适配 USphereComponent / UCapsuleComponent + UFloatingPawnMovement / CMC) ----

	/** 根碰撞体半径 (ASGAS_NPCPawn 默认 40.0) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|MovementAndCollision",
		meta = (DisplayName = "碰撞半径 (CollisionRadius)", ClampMin = "1.0"))
	float CollisionRadius = 40.f;

	/** 胶囊体半高 (若目标为 ACharacter 或带胶囊体组件时生效) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|MovementAndCollision",
		meta = (DisplayName = "碰撞半高 (CollisionHalfHeight)", ClampMin = "1.0"))
	float CollisionHalfHeight = 88.f;

	/** 可选碰撞预设名 (留空则保持 Pawn 原有防推挤配置) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|MovementAndCollision",
		meta = (DisplayName = "碰撞预设覆盖 (CollisionProfileName)"))
	FName CollisionProfileName = NAME_None;

	/** 最大移动速度 (FloatingPawnMovement::MaxSpeed / CMC::MaxWalkSpeed) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|MovementAndCollision",
		meta = (DisplayName = "最大移动速度 (MaxMoveSpeed)", ClampMin = "0.0"))
	float MaxMoveSpeed = 400.f;

	/** 移动加速度 (FloatingPawnMovement::Acceleration / CMC::MaxAcceleration) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|MovementAndCollision",
		meta = (DisplayName = "移动加速度 (MoveAcceleration)", ClampMin = "0.0"))
	float MoveAcceleration = 2000.f;

	/** 移动减速度 (FloatingPawnMovement::Deceleration / CMC::BrakingDecelerationWalking) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|MovementAndCollision",
		meta = (DisplayName = "移动减速度 (MoveDeceleration)", ClampMin = "0.0"))
	float MoveDeceleration = 4000.f;

	/** 转向助力系数 (FloatingPawnMovement::TurningBoost) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn|MovementAndCollision",
		meta = (DisplayName = "转向助力系数 (TurningBoost)", ClampMin = "0.0"))
	float TurningBoost = 8.f;
};

/**
 * 随机角色模板 3D 网格体体型缩放来源模式 (CGAS-P2-22)
 */
UENUM(BlueprintType)
enum class ECGAS_MeshScaleMode : uint8
{
	/** 自动兼容模式：若启用身高联动且 ScaleRange 为默认 (0.95, 1.05) 则按身高折算，否则使用 ScaleRange */
	Auto UMETA(DisplayName = "自动兼容 (Auto)"),
	/** 严格按随机缩放区间 ScaleRange 决定体型缩放（忽略身高联动） */
	UseScaleRange UMETA(DisplayName = "按随机缩放区间 (ScaleRange)"),
	/** 严格按身高 / ReferenceHeightCm 折算体型缩放（忽略 ScaleRange） */
	LinkFromHeight UMETA(DisplayName = "按身高折算 (LinkFromHeight)"),
	/** 固定不缩放（始终 1.0x，仅使用 PawnConfig.MeshRelativeTransform） */
	Fixed UMETA(DisplayName = "固定不缩放 (Fixed)")
};

/**
 * 随机角色模板生成规则配置 (仅在 ArchetypeMode == RandomTemplate 时激活)
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_RandomGenerationConfig
{
	GENERATED_BODY()

	/** 候选骨骼网格体权重池 (若非空则按权重随机抽取一项覆盖 PawnConfig.SkeletalMesh) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate",
		meta = (DisplayName = "候选骨骼网格体权重池 (WeightedMeshPool)"))
	TArray<FCGAS_WeightedMeshEntry> WeightedMeshPool;

	/** 随机模板 3D 体型缩放来源策略（消除 ScaleRange 与身高联动的隐式魔数冲突） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate",
		meta = (DisplayName = "体型缩放来源模式 (MeshScaleMode)"))
	ECGAS_MeshScaleMode MeshScaleMode = ECGAS_MeshScaleMode::Auto;

	/** 随机均匀体型缩放区间 [MinScale, MaxScale] */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate",
		meta = (DisplayName = "随机体型缩放区间 (ScaleRange)"))
	FVector2D ScaleRange = FVector2D(0.95f, 1.05f);

	/** 随机可选挂件池 (例如随机戴帽子/背篓/武器) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate",
		meta = (DisplayName = "随机可选挂件池 (OptionalAttachmentPool)", TitleProperty = "SocketName"))
	TArray<FCGAS_SocketAttachmentEntry> OptionalAttachmentPool;

	/** 每项随机可选挂件的生成概率 [0.0 ~ 1.0] */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate",
		meta = (DisplayName = "随机挂件生成概率", ClampMin = "0.0", ClampMax = "1.0"))
	float AttachmentSpawnChance = 0.5f;

	// ---- 随机 RPG 人设与生理特征池 (Persona Random Pool) ----

	/** 是否启用随机姓名生成 (从姓氏库+名字库或完整姓名库中抽取) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "启用随机姓名生成 (bRandomizeName)"))
	bool bRandomizeName = true;

	/** 是否优先采用「随机姓氏 + 随机名字」组合模式 (若为 false 或姓氏/名字池为空，则从 RandomFullNamePool 抽取) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "组合姓氏与名字 (bCombineSurnameAndGivenName)", EditCondition = "bRandomizeName"))
	bool bCombineSurnameAndGivenName = true;

	/** 随机姓氏与名字组合时是否在中间插入空格 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "随机姓名之间插入空格 (bSpaceBetweenNameParts)", EditCondition = "bRandomizeName && bCombineSurnameAndGivenName"))
	bool bSpaceBetweenNameParts = false;

	/** 随机候选姓氏池 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "随机姓氏池 (RandomSurnamePool)", EditCondition = "bRandomizeName"))
	TArray<FText> RandomSurnamePool;

	/** 随机候选男性名字池 (当抽取性别为 Male 或通用时使用) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "随机男性名字池 (RandomMaleGivenNamePool)", EditCondition = "bRandomizeName"))
	TArray<FText> RandomMaleGivenNamePool;

	/** 随机候选女性名字池 (当抽取性别为 Female 时优先使用，若为空则回退到通用/男性名字池) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "随机女性名字池 (RandomFemaleGivenNamePool)", EditCondition = "bRandomizeName"))
	TArray<FText> RandomFemaleGivenNamePool;

	/** 随机候选完整姓名池 (用于不拆姓名的整体随机名称，如小怪/特殊头衔 NPC) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "随机完整姓名池 (RandomFullNamePool)", EditCondition = "bRandomizeName"))
	TArray<FText> RandomFullNamePool;

	/** 是否随机抽取性别 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "启用随机性别 (bRandomizeGender)"))
	bool bRandomizeGender = true;

	/** 随机抽取为男性 (Male) 的权重 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "男性抽取权重 (MaleGenderWeight)", ClampMin = "0.0", EditCondition = "bRandomizeGender"))
	float MaleGenderWeight = 1.0f;

	/** 随机抽取为女性 (Female) 的权重 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "女性抽取权重 (FemaleGenderWeight)", ClampMin = "0.0", EditCondition = "bRandomizeGender"))
	float FemaleGenderWeight = 1.0f;

	/** 是否在年龄区间内随机生成年龄 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "启用随机年龄 (bRandomizeAge)"))
	bool bRandomizeAge = true;

	/** 随机年龄区间 [MinAge, MaxAge] (岁) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "随机年龄区间 (AgeRange)", EditCondition = "bRandomizeAge"))
	FIntPoint AgeRange = FIntPoint(18, 45);

	/** 是否在身高区间内随机生成身高 (cm) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "启用随机身高 (bRandomizeHeight)"))
	bool bRandomizeHeight = true;

	/** 随机身高区间 [MinHeightCm, MaxHeightCm] (cm) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "随机身高区间 cm (HeightCmRange)", EditCondition = "bRandomizeHeight"))
	FVector2D HeightCmRange = FVector2D(160.0f, 188.0f);

	/** 是否在体重区间内随机生成体重 (kg) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "启用随机体重 (bRandomizeWeight)"))
	bool bRandomizeWeight = true;

	/** 随机体重区间 [MinWeightKg, MaxWeightKg] (kg) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "随机体重区间 kg (WeightKgRange)", EditCondition = "bRandomizeWeight"))
	FVector2D WeightKgRange = FVector2D(50.0f, 85.0f);

	/** 随机候选性格/特质标签权重池 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "随机性格特质池 (RandomPersonalityTagPool)", TitleProperty = "PersonalityTag"))
	TArray<FCGAS_WeightedPersonalityTagEntry> RandomPersonalityTagPool;

	/** 最少随机抽取的性格特质标签数量 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "最少随机性格标签数 (MinRandomPersonalityTags)", ClampMin = "0"))
	int32 MinRandomPersonalityTags = 1;

	/** 最多随机抽取的性格特质标签数量 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate|Persona",
		meta = (DisplayName = "最多随机性格标签数 (MaxRandomPersonalityTags)", ClampMin = "0"))
	int32 MaxRandomPersonalityTags = 2;
};

/**
 * Data Asset to store default abilities and attributes for a character class (Schema V4 星型解耦与 Pawn/随机模板中枢)
 */
UCLASS(BlueprintType)
class COREGAS_API UCGAS_CharacterClassInfo : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Primary Asset Type 常量定义 (CGAS_CharacterClass) */
	static const FPrimaryAssetType PrimaryAssetType;

	/** Asset Bundle 常量定义 */
	static const FName Bundle_Server;
	static const FName Bundle_Client;
	static const FName Bundle_Sim;

	/** AssetRegistry 搜索键名：用于按 CharacterTag / RuntimeMode / ArchetypeMode 全局检索角色定义资产与冲突检测 */
	static const FName CharacterTagAssetRegistryTag;
	static const FName RuntimeModeAssetRegistryTag;
	static const FName ArchetypeModeAssetRegistryTag;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

#if WITH_EDITORONLY_DATA
	virtual void UpdateAssetBundleData() override;
	FAssetBundleData& GetAssetBundleDataRef() { return AssetBundleData; }
	const FAssetBundleData& GetAssetBundleDataRef() const { return AssetBundleData; }
#endif

	/** 获取指定 Bundles 对应的所有软资产路径 (包含 Profile 内引用的资源与 AssociatedDataAssets) */
	void GetAssetPathsForBundles(TArray<FSoftObjectPath>& OutPaths, const TArray<FName>& Bundles) const;

	/** 资产结构版本号 (0/1: 旧平铺结构, 2: Schema V2 多态 Profile, 3: Schema V3 星型解耦, 4: Schema V4 Pawn表现与随机模板) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreGAS|版本")
	int32 SchemaVersion = 4;

	// ---- 1. 角色核心身份与构建模式 (Identity & ArchetypeMode) ----

	/** 是否为随机角色模板 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|Character")
	bool IsRandomTemplate() const { return ArchetypeMode == ECGAS_CharacterArchetypeMode::RandomTemplate; }

	/** 切换角色构建模式 (具体角色 <-> 随机角色模板) */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Character")
	void SetArchetypeMode(ECGAS_CharacterArchetypeMode NewArchetypeMode);

	/** 角色全局唯一标识标签 (规范格式: Characters.<Category>.<SubGroup>.<Name>) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AssetRegistrySearchable, Category = "CoreGAS|Identity",
		meta = (DisplayName = "角色唯一标签 (CharacterTag)", Categories = "Character,Characters"))
	FGameplayTag CharacterTag;

	/** 角色游戏内显示名称 (支持本地化，用于 UI 名牌、对话气泡、图鉴) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Identity",
		meta = (DisplayName = "角色显示名称"))
	FText CharacterDisplayName;

	/** 角色称号或职能描述 (如 "铁匠铺老板"、"王城守卫") */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Identity",
		meta = (DisplayName = "角色称号/描述"))
	FText CharacterTitle;

	/** 角色头像/立绘缩略图 (工作台顶部横幅、对话头像、目标框共用) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Identity",
		meta = (DisplayName = "角色头像 (AvatarIcon)"))
	TSoftObjectPtr<UTexture2D> AvatarIcon;

	/** 所属阵营标签 (如 Faction.Townsfolk, Faction.Hostile) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Identity",
		meta = (DisplayName = "所属阵营 (FactionTag)", Categories = "Faction"))
	FGameplayTag FactionTag;

	// ---- 2. 跨插件模块化扩展 (Extensions - 星型解耦) ----

	/** 关联的外部业务 DataAsset 列表 (通用解耦容器，支持任意外部 UDataAsset) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Extensions",
		meta = (DisplayName = "关联数据资产列表", TitleProperty = "AssetClass"))
	TArray<FCGAS_AssociatedDataAssetEntry> AssociatedDataAssets;

	/** 轻量级内联角色片段列表 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Extensions",
		meta = (DisplayName = "内联角色片段 (CharacterFragments)", ExcludeBaseStruct))
	TArray<TInstancedStruct<FCGAS_CharacterFragment>> CharacterFragments;

	// ---- 3. 角色后端多态配置 Profile ----

	/**
	 * 角色后端多态配置 Profile。
	 * FullGAS 使用 UCGAS_FullProfile，SimulatedNPC 使用 UCGAS_SimProfile。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Instanced, Category = "CoreGAS|Character",
		meta = (DisplayName = "后端配置 Profile"))
	TObjectPtr<UCGAS_BackendProfile> Profile;

	/** 获取角色运行模式 (优先从 Profile 推导，兼容旧版计算属性) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|Character")
	ECGAS_CharacterRuntimeMode GetRuntimeMode() const;

	/** 便捷获取 FullProfile (若非 Full 模式返回 nullptr) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|Character")
	UCGAS_FullProfile* GetFullProfile() const;

	/** 便捷获取 SimProfile (若非 Sim 模式返回 nullptr) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|Character")
	UCGAS_SimProfile* GetSimProfile() const;

	/** 确保获取或创建 FullProfile (如果原本无 Profile 或类型不匹配则重新创建) */
	UCGAS_FullProfile* GetOrCreateFullProfile();

	/** 确保获取或创建 SimProfile (如果原本无 Profile 或类型不匹配则重新创建) */
	UCGAS_SimProfile* GetOrCreateSimProfile();

	/** 查找指定类型的关联 DataAsset (支持基类匹配，如传入 UDataAsset 子类) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|Character",
		meta = (DeterminesOutputType = "InAssetClass"))
	UDataAsset* FindAssociatedDataAsset(TSubclassOf<UDataAsset> InAssetClass, bool bLoadIfPending = true) const;

	template <typename T>
	T* FindAssociatedDataAsset(bool bLoadIfPending = true) const
	{
		return Cast<T>(FindAssociatedDataAsset(T::StaticClass(), bLoadIfPending));
	}

	/** 查找指定类型的内联角色片段 (FCGAS_CharacterFragment) */
	template <typename T>
	const T* FindFragment() const
	{
		for (const TInstancedStruct<FCGAS_CharacterFragment>& Fragment : CharacterFragments)
		{
			if (const T* Ptr = Fragment.GetPtr<T>()) return Ptr;
		}
		return nullptr;
	}

	/** 判断是否存在指定类型的内联角色片段 */
	template <typename T>
	bool HasFragment() const
	{
		return FindFragment<T>() != nullptr;
	}

	/** 供编辑器工作台调用的关联资产读写接口 */
	const TArray<FCGAS_AssociatedDataAssetEntry>& GetAssociatedDataAssetsForEditor() const { return AssociatedDataAssets; }
	void AddOrUpdateAssociatedDataAssetForEditor(TSubclassOf<UDataAsset> InAssetClass, UDataAsset* NewAsset, ECGAS_AssociatedAssetScope InScope = ECGAS_AssociatedAssetScope::Always, FName InBundleGroup = TEXT("Default"));
	void RemoveAssociatedDataAssetForEditor(TSubclassOf<UDataAsset> InAssetClass);

	virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;

	/**
	 * 重置并切换到目标运行模式对应的 Profile（清空旧模式数据，初始化目标模式新 Profile）
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Character")
	void ResetProfileForMode(ECGAS_CharacterRuntimeMode NewMode);

	virtual void PostLoad() override;

	// ---- 4. Schema V4: 顶层构建模式、轻量级 Pawn 本体与随机模板配置 ----

	/** 顶层构建模式：具体角色 (ConcreteCharacter) 或随机生成模板 (RandomTemplate) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AssetRegistrySearchable, Category = "CoreGAS|Identity",
		meta = (DisplayName = "角色构建模式 (ArchetypeMode)"))
	ECGAS_CharacterArchetypeMode ArchetypeMode = ECGAS_CharacterArchetypeMode::ConcreteCharacter;

	/** 角色 Pawn 本体常用配置 (Mesh、动画、挂载插槽、碰撞尺寸与移动参数) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Pawn",
		meta = (DisplayName = "Pawn 本体与表现配置 (PawnConfig)", ShowOnlyInnerProperties))
	FCGAS_PawnConfig PawnConfig;

	/** 随机角色模板配置 (仅在 ArchetypeMode == RandomTemplate 时激活) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|RandomTemplate",
		meta = (DisplayName = "随机生成规则 (RandomGeneration)", ShowOnlyInnerProperties, EditCondition = "ArchetypeMode == ECGAS_CharacterArchetypeMode::RandomTemplate", EditConditionHides))
	FCGAS_RandomGenerationConfig RandomGeneration;

	/** RPG 角色人设、生理特征 (姓名/性别/年龄/身高/体重) 与生平背景配置 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Persona",
		meta = (DisplayName = "RPG 角色设定与档案 (PersonaConfig)", ShowOnlyInnerProperties))
	FCGAS_CharacterPersonaConfig PersonaConfig;

	/** Resolves the per-definition override or the project-wide default registry. */
	USGAS_StatRegistry* ResolveSimStatRegistry() const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
