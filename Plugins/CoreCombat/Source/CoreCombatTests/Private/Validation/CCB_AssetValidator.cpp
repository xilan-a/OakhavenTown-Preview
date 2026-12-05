// Copyright Cooker Game. All Rights Reserved.

#include "Validation/CCB_AssetValidator.h"
#include "Types/CCB_Tags.h"

void UCCB_AssetValidator::ValidateWeaponParams(
	const FString& AssetPath,
	float RPM,
	int32 Pellets,
	int32 MagCapacity,
	FName MuzzleSocket,
	const TArray<ECCB_FireModeType>& Modes,
	ECCB_FireModeType DefaultMode,
	TArray<FCCB_ValidationIssue>& OutIssues)
{
	// 规则 CCB_VAL_W001: 基础数值必须为有限正数
	if (!FMath::IsFinite(RPM) || RPM <= 0.0f || Pellets <= 0 || MagCapacity <= 0)
	{
		FCCB_ValidationIssue Issue;
		Issue.RuleId = TEXT("CCB_VAL_W001");
		Issue.Severity = ECCB_ValidationSeverity::Error;
		Issue.AssetPath = AssetPath;
		Issue.Message = FString::Printf(TEXT("基础开火参数非法: RPM=%.1f, Pellets=%d, MagCapacity=%d"), RPM, Pellets, MagCapacity);
		Issue.FixSuggestion = TEXT("请在武器数据资产中配置有限且大于 0 的 RPM、弹丸数与弹匣容量。");
		OutIssues.Add(Issue);
	}

	// 规则 CCB_VAL_W002: 开火模式列表必须非空且包含默认模式
	if (Modes.Num() == 0)
	{
		FCCB_ValidationIssue Issue;
		Issue.RuleId = TEXT("CCB_VAL_W002");
		Issue.Severity = ECCB_ValidationSeverity::Error;
		Issue.AssetPath = AssetPath;
		Issue.Message = TEXT("允许的开火模式列表为空。");
		Issue.FixSuggestion = TEXT("请至少在 AllowedFireModes 中指定一种开火模式。");
		OutIssues.Add(Issue);
	}
	else if (!Modes.Contains(DefaultMode))
	{
		FCCB_ValidationIssue Issue;
		Issue.RuleId = TEXT("CCB_VAL_W002");
		Issue.Severity = ECCB_ValidationSeverity::Error;
		Issue.AssetPath = AssetPath;
		Issue.Message = TEXT("默认开火模式不在允许的模式列表中。");
		Issue.FixSuggestion = TEXT("请修改 DefaultFireMode 或将其加入 AllowedFireModes。");
		OutIssues.Add(Issue);
	}

	// 规则 CCB_VAL_W003: 枪口 Socket 必须合法
	if (MuzzleSocket.IsNone())
	{
		FCCB_ValidationIssue Issue;
		Issue.RuleId = TEXT("CCB_VAL_W003");
		Issue.Severity = ECCB_ValidationSeverity::Error;
		Issue.AssetPath = AssetPath;
		Issue.Message = TEXT("未配置有效的枪口 Socket 名称。");
		Issue.FixSuggestion = TEXT("请在武器或配件骨骼网格体中添加并指定 Muzzle 挂点 Socket。");
		OutIssues.Add(Issue);
	}
}

void UCCB_AssetValidator::ValidateFalloffPoints(
	const FString& AssetPath,
	const TArray<TPair<float, float>>& DistanceAndScalePairs,
	TArray<FCCB_ValidationIssue>& OutIssues)
{
	if (DistanceAndScalePairs.Num() == 0)
	{
		FCCB_ValidationIssue Issue;
		Issue.RuleId = TEXT("CCB_VAL_N001");
		Issue.Severity = ECCB_ValidationSeverity::Warning;
		Issue.AssetPath = AssetPath;
		Issue.Message = TEXT("衰减曲线数组为空，未配置任何距离衰减断点。");
		Issue.FixSuggestion = TEXT("请至少配置起止两个合法的距离衰减断点。");
		OutIssues.Add(Issue);
		return;
	}

	for (int32 i = 0; i < DistanceAndScalePairs.Num(); ++i)
	{
		const float Dist = DistanceAndScalePairs[i].Key;
		const float Scale = DistanceAndScalePairs[i].Value;

		// 规则 CCB_VAL_N001: 距离有限、非负且严格单调递增
		if (!FMath::IsFinite(Dist) || Dist < 0.0f)
		{
			FCCB_ValidationIssue Issue;
			Issue.RuleId = TEXT("CCB_VAL_N001");
			Issue.Severity = ECCB_ValidationSeverity::Error;
			Issue.AssetPath = AssetPath;
			Issue.Message = FString::Printf(TEXT("衰减距离非法(NaN/Inf/负数): 第 %d 点 = %.3fm"), i, Dist);
			Issue.FixSuggestion = TEXT("距离断点必须为有限值且大于等于 0。");
			OutIssues.Add(Issue);
		}
		else if (i > 0 && FMath::IsFinite(DistanceAndScalePairs[i - 1].Key) && Dist <= DistanceAndScalePairs[i - 1].Key)
		{
			FCCB_ValidationIssue Issue;
			Issue.RuleId = TEXT("CCB_VAL_N001");
			Issue.Severity = ECCB_ValidationSeverity::Error;
			Issue.AssetPath = AssetPath;
			Issue.Message = FString::Printf(TEXT("衰减断点非单调递增: 第 %d 点 (%.1fm) <= 第 %d 点 (%.1fm)"), i, Dist, i - 1, DistanceAndScalePairs[i - 1].Key);
			Issue.FixSuggestion = TEXT("调整衰减断点使距离沿升序严格排列。");
			OutIssues.Add(Issue);
		}

		// 规则 CCB_VAL_N002: 系数必须有限且在 [0.0, 1.0] 范围内
		if (!FMath::IsFinite(Scale) || Scale < 0.0f || Scale > 1.0f)
		{
			FCCB_ValidationIssue Issue;
			Issue.RuleId = TEXT("CCB_VAL_N002");
			Issue.Severity = ECCB_ValidationSeverity::Error;
			Issue.AssetPath = AssetPath;
			Issue.Message = FString::Printf(TEXT("衰减系数非法或超出合法区间 [0.0, 1.0]: %.3f"), Scale);
			Issue.FixSuggestion = TEXT("将衰减乘数设置为有限值并限制在 0.0 到 1.0 之间。");
			OutIssues.Add(Issue);
		}
	}
}

void UCCB_AssetValidator::ValidateHitZoneSetup(
	const FString& AssetPath,
	bool bHasHeadZone,
	bool bHasOverlappingPriority,
	TArray<FCCB_ValidationIssue>& OutIssues)
{
	// 规则 CCB_VAL_H001: 必须映射头部
	if (!bHasHeadZone)
	{
		FCCB_ValidationIssue Issue;
		Issue.RuleId = TEXT("CCB_VAL_H001");
		Issue.Severity = ECCB_ValidationSeverity::Error;
		Issue.AssetPath = AssetPath;
		Issue.Message = TEXT("HitZoneProfile 中缺少头部 (CCB.Zone.Head) 刚体映射。");
		Issue.FixSuggestion = TEXT("为角色的头部骨骼刚体指定 CCB.Zone.Head 标签。");
		OutIssues.Add(Issue);
	}

	// 规则 CCB_VAL_H002: 重叠刚体无优先级警告
	if (!bHasOverlappingPriority)
	{
		FCCB_ValidationIssue Issue;
		Issue.RuleId = TEXT("CCB_VAL_H002");
		Issue.Severity = ECCB_ValidationSeverity::Warning;
		Issue.AssetPath = AssetPath;
		Issue.Message = TEXT("存在重叠 HitZone 刚体但未配置仲裁优先级。");
		Issue.FixSuggestion = TEXT("在 HitZoneProfile 中配置各部位的优先级数值以防穿透与遮挡歧义。");
		OutIssues.Add(Issue);
	}
}

void UCCB_AssetValidator::ValidateBalanceTTK(
	const FString& AssetPath,
	float ActualTTK,
	float MinTargetTTK,
	float MaxTargetTTK,
	TArray<FCCB_ValidationIssue>& OutIssues)
{
	ValidateBalanceTTKWithRuleId(AssetPath, ActualTTK, MinTargetTTK, MaxTargetTTK, TEXT("CCB_VAL_B001"), OutIssues);
}

void UCCB_AssetValidator::ValidateBalanceTTKWithRuleId(
	const FString& AssetPath,
	float ActualTTK,
	float MinTargetTTK,
	float MaxTargetTTK,
	const FString& RuleId,
	TArray<FCCB_ValidationIssue>& OutIssues)
{
	const FString ResolvedRuleId = RuleId.IsEmpty() ? TEXT("CCB_VAL_B001") : RuleId;

	if (!FMath::IsFinite(ActualTTK) || !FMath::IsFinite(MinTargetTTK) || !FMath::IsFinite(MaxTargetTTK)
		|| ActualTTK < 0.0f || MinTargetTTK < 0.0f || MaxTargetTTK < MinTargetTTK)
	{
		FCCB_ValidationIssue Issue;
		Issue.RuleId = ResolvedRuleId;
		Issue.Severity = ECCB_ValidationSeverity::Error;
		Issue.AssetPath = AssetPath;
		Issue.Message = FString::Printf(TEXT("理论 TTK 或目标带参数非法(NaN/Inf/负值/倒置): Actual=%.3fs, Band=[%.3fs, %.3fs]"), ActualTTK, MinTargetTTK, MaxTargetTTK);
		Issue.FixSuggestion = TEXT("请检查武器攻击绑定、伤害与射速配置，确保计算得到有限非负的 TTK 与有效目标区间。");
		OutIssues.Add(Issue);
		return;
	}

	if (ActualTTK < MinTargetTTK || ActualTTK > MaxTargetTTK)
	{
		FCCB_ValidationIssue Issue;
		Issue.RuleId = ResolvedRuleId;
		Issue.Severity = ECCB_ValidationSeverity::Warning;
		Issue.AssetPath = AssetPath;
		Issue.Message = FString::Printf(TEXT("理论 TTK (%.3fs) 超出设计目标带 [%.3fs, %.3fs]"), ActualTTK, MinTargetTTK, MaxTargetTTK);
		Issue.FixSuggestion = TEXT("微调武器基础伤害或射速使其符合平衡目标带，或在 PR 中附带数值变更说明。");
		OutIssues.Add(Issue);
	}
}

void UCCB_AssetValidator::ValidateAttachments(
	const FString& AssetPath,
	const TArray<FName>& SelectedAttachments,
	const TArray<TPair<FName, FName>>& IncompatiblePairs,
	TArray<FCCB_ValidationIssue>& OutIssues,
	const TArray<TPair<FName, FName>>& RequiredDependencies)
{
	// 规则 CCB_VAL_A001: 互斥冲突检查 (支持单配件配置多条互斥项)
	for (const TPair<FName, FName>& Pair : IncompatiblePairs)
	{
		if (Pair.Key.IsNone() || Pair.Value.IsNone()) continue;
		if (SelectedAttachments.Contains(Pair.Key) && SelectedAttachments.Contains(Pair.Value))
		{
			FCCB_ValidationIssue Issue;
			Issue.RuleId = TEXT("CCB_VAL_A001");
			Issue.Severity = ECCB_ValidationSeverity::Error;
			Issue.AssetPath = AssetPath;
			Issue.Message = FString::Printf(TEXT("配件冲突: %s 与 %s 不能同时安装"), *Pair.Key.ToString(), *Pair.Value.ToString());
			Issue.FixSuggestion = TEXT("解除互斥配件同时装配或调整配件槽位限制。");
			OutIssues.Add(Issue);
		}
	}

	// 规则 CCB_VAL_A002: 前置依赖检查 (Key 依赖 Value)
	for (const TPair<FName, FName>& Dep : RequiredDependencies)
	{
		if (Dep.Key.IsNone() || Dep.Value.IsNone()) continue;
		if (SelectedAttachments.Contains(Dep.Key) && !SelectedAttachments.Contains(Dep.Value))
		{
			FCCB_ValidationIssue Issue;
			Issue.RuleId = TEXT("CCB_VAL_A002");
			Issue.Severity = ECCB_ValidationSeverity::Error;
			Issue.AssetPath = AssetPath;
			Issue.Message = FString::Printf(TEXT("配件依赖缺失: %s 需要先安装前置配件 %s"), *Dep.Key.ToString(), *Dep.Value.ToString());
			Issue.FixSuggestion = TEXT("请先安装所需的前置配件或移除依赖项。");
			OutIssues.Add(Issue);
		}
	}
}

void UCCB_AssetValidator::ApplySuppression(
	TArray<FCCB_ValidationIssue>& Issues,
	const TSet<FString>& Suppressions)
{
	for (FCCB_ValidationIssue& Issue : Issues)
	{
		const FString SpecificKey = Issue.RuleId + TEXT(":") + Issue.AssetPath;
		if (Suppressions.Contains(SpecificKey) || Suppressions.Contains(Issue.RuleId))
		{
			Issue.bSuppressed = true;
		}
	}
}

int32 UCCB_AssetValidator::CountActiveErrors(const TArray<FCCB_ValidationIssue>& Issues)
{
	int32 ErrorCount = 0;
	for (const FCCB_ValidationIssue& Issue : Issues)
	{
		if (Issue.Severity == ECCB_ValidationSeverity::Error && !Issue.bSuppressed) ErrorCount++;
	}
	return ErrorCount;
}

void UCCB_AssetValidator::ValidateWeaponDoD(
	const FCCB_WeaponDoDInput& DoDInput,
	TArray<FCCB_ValidationIssue>& OutIssues)
{
	const bool bIsMeleeOrThrown = DoDInput.CategoryTag.IsValid()
		&& (DoDInput.CategoryTag.MatchesTag(CCB_Tags::Weapon_Melee)
			|| DoDInput.CategoryTag.MatchesTag(CCB_Tags::Weapon_Thrown));

	// 1. 骨骼 Socket 检查 (CCB_VAL_D001): 枪械必须具备 Muzzle 挂点与标准推荐挂点
	if (!bIsMeleeOrThrown)
	{
		if (!DoDInput.AvailableSockets.Contains(FName(TEXT("Muzzle"))))
		{
			FCCB_ValidationIssue Issue;
			Issue.RuleId = TEXT("CCB_VAL_D001");
			Issue.Severity = ECCB_ValidationSeverity::Error;
			Issue.AssetPath = DoDInput.AssetPath;
			Issue.Message = TEXT("武器缺少核心枪口 Socket (Muzzle)");
			Issue.FixSuggestion = TEXT("请在武器 SkeletalMesh/StaticMesh 资产中添加 Muzzle Socket。");
			OutIssues.Add(Issue);
		}

		const TArray<FName> RecommendedSockets = { FName(TEXT("Ejection")), FName(TEXT("Optic")), FName(TEXT("Grip")), FName(TEXT("Mag")) };
		for (const FName& Sock : RecommendedSockets)
		{
			if (DoDInput.AvailableSockets.Contains(Sock)) continue;
			FCCB_ValidationIssue Issue;
			Issue.RuleId = TEXT("CCB_VAL_D001");
			Issue.Severity = ECCB_ValidationSeverity::Warning;
			Issue.AssetPath = DoDInput.AssetPath;
			Issue.Message = FString::Printf(TEXT("武器缺少推荐标准 Socket: %s"), *Sock.ToString());
			Issue.FixSuggestion = TEXT("请按美术资产规格规范添加对应挂点 Socket。");
			OutIssues.Add(Issue);
		}
	}

	// 2. 动画蒙太奇与回退时长检查 (CCB_VAL_D002)
	if (!DoDInput.bHasEquipMontage && (!FMath::IsFinite(DoDInput.FallbackEquipDuration) || DoDInput.FallbackEquipDuration <= 0.0f))
	{
		FCCB_ValidationIssue Issue;
		Issue.RuleId = TEXT("CCB_VAL_D002");
		Issue.Severity = ECCB_ValidationSeverity::Error;
		Issue.AssetPath = DoDInput.AssetPath;
		Issue.Message = TEXT("武器缺少装备蒙太奇 (AM_Equip) 且无合法回退时长 (FallbackEquipDuration <= 0 或非有限值)");
		Issue.FixSuggestion = TEXT("请指定有效的 AM_Equip 蒙太奇，或配置有限正数 FallbackEquipDuration。");
		OutIssues.Add(Issue);
	}

	if (!bIsMeleeOrThrown && !DoDInput.bHasTacticalReloadMontage && !DoDInput.bHasEmptyReloadMontage
		&& (!FMath::IsFinite(DoDInput.FallbackReloadDuration) || DoDInput.FallbackReloadDuration <= 0.0f))
	{
		FCCB_ValidationIssue Issue;
		Issue.RuleId = TEXT("CCB_VAL_D002");
		Issue.Severity = ECCB_ValidationSeverity::Error;
		Issue.AssetPath = DoDInput.AssetPath;
		Issue.Message = TEXT("武器缺少换弹蒙太奇且无合法回退换弹时长 (FallbackReloadDuration <= 0 或非有限值)");
		Issue.FixSuggestion = TEXT("请配置战术/空仓换弹蒙太奇或合法的有限正数 FallbackReloadDuration。");
		OutIssues.Add(Issue);
	}

	// 3. 分类标签有效性检查 (CCB_VAL_D004)
	if (!DoDInput.CategoryTag.IsValid())
	{
		FCCB_ValidationIssue Issue;
		Issue.RuleId = TEXT("CCB_VAL_D004");
		Issue.Severity = ECCB_ValidationSeverity::Warning;
		Issue.AssetPath = DoDInput.AssetPath;
		Issue.Message = TEXT("武器缺少有效的原生 CategoryTag (CoreCombat.Weapon.*)，已回退至默认目标 TTK 区间。");
		Issue.FixSuggestion = TEXT("请在武器定义中配置注册的 CoreCombat.Weapon.* 原生 GameplayTag。");
		OutIssues.Add(Issue);
	}

	// 4. 目标 TTK 检验 (CCB_VAL_D003): 严格通过 FGameplayTag::MatchesTag 匹配原生 CCB_Tags::Weapon_*
	float MinTTK = 0.20f;
	float MaxTTK = 0.60f;
	const FGameplayTag& CatTag = DoDInput.CategoryTag;

	if (CatTag.IsValid())
	{
		if (CatTag.MatchesTag(CCB_Tags::Weapon_LightPistol))
		{
			MinTTK = 0.22f;
			MaxTTK = 0.45f;
		}
		else if (CatTag.MatchesTag(CCB_Tags::Weapon_Pistol))
		{
			MinTTK = 0.40f;
			MaxTTK = 0.65f;
		}
		else if (CatTag.MatchesTag(CCB_Tags::Weapon_SubmachineGun))
		{
			MinTTK = 0.22f;
			MaxTTK = 0.38f;
		}
		else if (CatTag.MatchesTag(CCB_Tags::Weapon_Shotgun))
		{
			MinTTK = 0.00f;
			MaxTTK = 0.25f;
		}
		else if (CatTag.MatchesTag(CCB_Tags::Weapon_AssaultRifle))
		{
			MinTTK = 0.28f;
			MaxTTK = 0.42f;
		}
		else if (CatTag.MatchesTag(CCB_Tags::Weapon_SniperRifle))
		{
			MinTTK = 0.00f;
			MaxTTK = 0.10f;
		}
		else if (CatTag.MatchesTag(CCB_Tags::Weapon_HeavyMachineGun))
		{
			MinTTK = 0.32f;
			MaxTTK = 0.48f;
		}
		else if (CatTag.MatchesTag(CCB_Tags::Weapon_RocketLauncher))
		{
			MinTTK = 0.00f;
			MaxTTK = 0.25f;
		}
		else if (CatTag.MatchesTag(CCB_Tags::Weapon_Melee))
		{
			MinTTK = 0.00f;
			MaxTTK = 1.20f;
		}
		else if (CatTag.MatchesTag(CCB_Tags::Weapon_Thrown))
		{
			MinTTK = 0.00f;
			MaxTTK = 1.00f;
		}
	}

	ValidateBalanceTTKWithRuleId(DoDInput.AssetPath, DoDInput.ActualTTK, MinTTK, MaxTTK, TEXT("CCB_VAL_D003"), OutIssues);
}
