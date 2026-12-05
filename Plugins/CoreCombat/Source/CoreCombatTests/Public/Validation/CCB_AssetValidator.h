// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "GameplayTagContainer.h"
#include "Types/CCB_FireModeTypes.h"
#include "CCB_AssetValidator.generated.h"

/**
 * 校验严重度
 */
UENUM(BlueprintType)
enum class ECCB_ValidationSeverity : uint8
{
	Info UMETA(DisplayName = "Info"),
	Warning UMETA(DisplayName = "Warning"),
	Error UMETA(DisplayName = "Error")
};

/**
 * 校验问题明细
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_ValidationIssue
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Validation")
	FString RuleId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Validation")
	ECCB_ValidationSeverity Severity = ECCB_ValidationSeverity::Error;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Validation")
	FString AssetPath;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Validation")
	FString Message;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Validation")
	FString FixSuggestion;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Validation")
	bool bSuppressed = false;
};

/**
 * 武器 DoD (内容完成定义) 输入参数 (WP5.0)
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_WeaponDoDInput
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DoD")
	FString AssetPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DoD", meta = (Categories = "CCB,CoreCombat"))
	FGameplayTag CategoryTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DoD")
	TArray<FName> AvailableSockets;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DoD")
	bool bHasEquipMontage = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DoD")
	bool bHasTacticalReloadMontage = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DoD")
	bool bHasEmptyReloadMontage = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DoD")
	float FallbackEquipDuration = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DoD")
	float FallbackReloadDuration = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DoD")
	float ActualTTK = 0.35f;
};

/**
 * 资产与战斗配置纯逻辑校验器 (R10/R11)
 */
UCLASS()
class CORECOMBATTESTS_API UCCB_AssetValidator : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** 武器数值与模式校验 (CCB_VAL_W001, W002, W003) */
	UFUNCTION(BlueprintCallable, Category = "CCB|Validation")
	static void ValidateWeaponParams(
		const FString& AssetPath,
		float RPM,
		int32 Pellets,
		int32 MagCapacity,
		FName MuzzleSocket,
		const TArray<ECCB_FireModeType>& Modes,
		ECCB_FireModeType DefaultMode,
		TArray<FCCB_ValidationIssue>& OutIssues);

	/** 衰减曲线单调性与区间校验 (CCB_VAL_N001, N002) */
	static void ValidateFalloffPoints(
		const FString& AssetPath,
		const TArray<TPair<float, float>>& DistanceAndScalePairs,
		TArray<FCCB_ValidationIssue>& OutIssues);

	/** 命中区域与头部必须性校验 (CCB_VAL_H001, H002) */
	UFUNCTION(BlueprintCallable, Category = "CCB|Validation")
	static void ValidateHitZoneSetup(
		const FString& AssetPath,
		bool bHasHeadZone,
		bool bHasOverlappingPriority,
		TArray<FCCB_ValidationIssue>& OutIssues);

	/** 平衡与目标带校验 (CCB_VAL_B001: 产生 Warning，非法数值产生 Error) */
	UFUNCTION(BlueprintCallable, Category = "CCB|Validation")
	static void ValidateBalanceTTK(
		const FString& AssetPath,
		float ActualTTK,
		float MinTargetTTK,
		float MaxTargetTTK,
		TArray<FCCB_ValidationIssue>& OutIssues);

	/** 指定规则 ID 的平衡与目标带校验 (例如 DoD 规则 CCB_VAL_D003) */
	static void ValidateBalanceTTKWithRuleId(
		const FString& AssetPath,
		float ActualTTK,
		float MinTargetTTK,
		float MaxTargetTTK,
		const FString& RuleId,
		TArray<FCCB_ValidationIssue>& OutIssues);

	/** 配件互斥与依赖校验 (CCB_VAL_A001 互斥, CCB_VAL_A002 依赖缺失) */
	static void ValidateAttachments(
		const FString& AssetPath,
		const TArray<FName>& SelectedAttachments,
		const TArray<TPair<FName, FName>>& IncompatiblePairs,
		TArray<FCCB_ValidationIssue>& OutIssues,
		const TArray<TPair<FName, FName>>& RequiredDependencies = TArray<TPair<FName, FName>>());

	/** 应用基线抑制表 (格式为 "RuleId:AssetPath") */
	static void ApplySuppression(
		TArray<FCCB_ValidationIssue>& Issues,
		const TSet<FString>& Suppressions);

	/** 计算未被抑制的致命 Error 数量 */
	UFUNCTION(BlueprintPure, Category = "CCB|Validation")
	static int32 CountActiveErrors(const TArray<FCCB_ValidationIssue>& Issues);

	/** 武器内容完成定义 (DoD) 全量综合校验 (CCB_VAL_D001 ~ D004) */
	UFUNCTION(BlueprintCallable, Category = "CCB|Validation")
	static void ValidateWeaponDoD(
		const FCCB_WeaponDoDInput& DoDInput,
		TArray<FCCB_ValidationIssue>& OutIssues);
};
