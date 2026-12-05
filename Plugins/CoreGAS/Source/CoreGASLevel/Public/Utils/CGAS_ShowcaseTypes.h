// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]
// This entire directory can be cleanly deleted with 0 residue and 0 impact on CoreGAS.

#pragma once

#include "CoreMinimal.h"
#include "CGAS_ShowcaseTypes.generated.h"

/** 展区枚举 */
UENUM(BlueprintType)
enum class ECGAS_ShowcaseZone : uint8
{
	Zone0_CentralHub UMETA(DisplayName = "Zone 0: 中央总控大厅"),
	Zone1_AttributeSets UMETA(DisplayName = "Zone 1: 模块化属性集与上限策略"),
	Zone2_CombatPipeline UMETA(DisplayName = "Zone 2: 战斗伤害管线与生死闭环"),
	Zone3_AbilitiesAndTasks UMETA(DisplayName = "Zone 3: 技能、Task与反作弊"),
	Zone4_SimGASCore UMETA(DisplayName = "Zone 4: SimGAS轻量模拟与迟滞防抖"),
	Zone5_DynamicPromotion UMETA(DisplayName = "Zone 5: 双后端动态晋升与热换表"),
	Zone6_Persistence UMETA(DisplayName = "Zone 6: 跨后端持久化与自愈存档"),
	Zone7_ExtrapolationAndCrowd UMETA(DisplayName = "Zone 7: 客户端平滑外推、LOD与万人压测")
};

/** 受试假人预设类型 */
UENUM(BlueprintType)
enum class ECGAS_DummyPreset : uint8
{
	Full_VitalAndMeta UMETA(DisplayName = "FullGAS: 生命+元属性+战斗+移动+耐力"),
	Full_VitalOnly UMETA(DisplayName = "FullGAS: 仅生命属性 (按需授予隔离测试)"),
	Full_CoexistenceLegacy UMETA(DisplayName = "FullGAS: 新旧属性集并存 (防双倍扣血测试)"),
	Sim_StandardCitizen UMETA(DisplayName = "SimGAS: 标准村民 (饱食/精力/心情+迟滞规则)"),
	Sim_PromotableGuard UMETA(DisplayName = "SimGAS: 可晋升卫兵 (支持动态晋升为FullGAS)"),
	Sim_CustomSlots13To31 UMETA(DisplayName = "SimGAS: 扩展槽位 (13..31槽位冲击与亚整数)"),
	Sim_NoHealthConfigured UMETA(DisplayName = "SimGAS: 无生命生活体 (缺省生命防暴毙测试)")
};

/** 单条 QA 自动化测试用例结果 */
USTRUCT(BlueprintType)
struct COREGASLEVEL_API FCGAS_QATestRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "QA")
	FString TestId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "QA")
	FString ZoneName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "QA")
	FString Title;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "QA")
	FString ExpectedDesc;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "QA")
	FString ActualDesc;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "QA")
	bool bPassed = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "QA")
	bool bIsKnownEngineOrPluginBug = false;
};

/** 演示台可复制按钮描述 (供多人联机 3D 操作台同步按钮外观与 Server RPC 命令 ID) */
USTRUCT(BlueprintType)
struct COREGASLEVEL_API FCGAS_ReplicatedConsoleButton
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Showcase|Console")
	FText ButtonLabel;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Showcase|Console")
	FText Tooltip;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Showcase|Console")
	FLinearColor ButtonColor = FLinearColor(0.12f, 0.45f, 0.95f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Showcase|Console")
	FName CommandId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Showcase|Console")
	float CommandParam = 0.0f;
};

/** 演示台交互按钮定义 */
struct FCGAS_ConsoleButtonDef
{
	FText ButtonLabel;
	FText Tooltip;
	FLinearColor ButtonColor = FLinearColor(0.12f, 0.45f, 0.95f, 1.0f);
	FName CommandId = NAME_None;
	float CommandParam = 0.0f;
	TFunction<void()> OnPressed;
};
