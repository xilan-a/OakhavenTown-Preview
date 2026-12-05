// Copyright Epic Games, Inc. All Rights Reserved.

#include "Modules/HB_Rule_RequireSnap.h"

#include "Actors/HB_PlacedBuildingElements.h"
#include "Data/HB_AssetDefinitions.h"
#include "Engine/World.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Subsystems/HB_SnapRegistry.h"

#define LOCTEXT_NAMESPACE "HB_Rule_RequireSnap"

FBuildResult UHB_Rule_RequireSnap::Evaluate(
	const FBuildPlacementContext& Context,
	const FBuildPlacementRequest& Request,
	const UBuildingAssetDefinition* AssetDefinition) const
{
	FBuildResult Result;
	Result.bSuccess = false;
	Result.ValidationResult = EBuildValidationResult::RuleRejected;

	const UWorld* World = Context.World ? Context.World.Get() : GetWorld();
	if (!World)
	{
		// Rule 通常挂在 DataAsset 上，本身没有 World；调用方需要通过 Context.World 注入。
		Result.Message = LOCTEXT("RequireSnap_NoWorld", "RequireSnap 规则缺少 World 上下文，无法判定。");
		return Result;
	}

	if (!RequiredSocketCategoryTag.IsValid())
	{
		Result.Message = LOCTEXT("RequireSnap_NoTag", "RequireSnap 规则未配置 RequiredSocketCategoryTag。");
		return Result;
	}

	const UHB_SnapRegistry* Registry = World->GetSubsystem<UHB_SnapRegistry>();
	if (!Registry)
	{
		Result.Message = LOCTEXT("RequireSnap_NoRegistry", "RequireSnap 规则缺少 SnapRegistry 子系统，无法判定。");
		return Result;
	}

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig();
	if (!ActiveConfig.BuildPlacement.bEnableSnapSockets)
	{
		Result.Message = LOCTEXT("RequireSnap_SnapDisabled", "插槽吸附功能已在全局设置中关闭。");
		return Result;
	}

	float BaseSearchDistance = SearchDistance;
	if (AssetDefinition)
	{
		UClass* ActorClass = AssetDefinition->ActorClass.Get();
		if (!ActorClass && !AssetDefinition->ActorClass.IsNull()) ActorClass = AssetDefinition->ActorClass.LoadSynchronous();
		if (ActorClass && ActorClass->IsChildOf(AHB_PlacedCeiling::StaticClass())) BaseSearchDistance = FMath::Max(BaseSearchDistance, 350.0f);
	}
	const float EffectiveSearchDistance = BaseSearchDistance * FMath::Max(0.1f, ActiveConfig.BuildPlacement.GlobalSnapSearchDistanceScale);

	FHB_SnapSocketHandle Handle;
	FTransform SocketWorldTransform;
	const bool bHit = Registry->FindCompatibleFreeSocket(
		Request.RequestedTransform.Location,
		AttachDirection,
		RequiredSocketCategoryTag,
		EffectiveSearchDistance,
		Request.ObjectId,
		Handle,
		SocketWorldTransform);

	if (!bHit)
	{
		Result.Message = !CustomRejectionMessage.IsEmpty()
			? CustomRejectionMessage
			: LOCTEXT("RequireSnap_NoCompatibleSocket", "必须依附于有效支撑物（如墙壁/天花板/桌子）。");
		return Result;
	}

	Result.bSuccess = true;
	Result.ValidationResult = EBuildValidationResult::Valid;
	Result.Message = LOCTEXT("RequireSnap_Ok", "已落在兼容基座上。");
	Result.bResolvedSnapTransformValid = true;

	FHB_SnapSocket SocketDef;
	if (Registry->GetSocketDefinition(Handle, SocketDef) && !SocketDef.bConstrainYaw)
	{
		const FRotator SocketRot = SocketWorldTransform.Rotator();
		const float RequestedWorldYaw = Request.RequestedTransform.Rotation.Yaw;
		SocketWorldTransform.SetRotation(FRotator(SocketRot.Pitch, RequestedWorldYaw, SocketRot.Roll).Quaternion());
	}

	Result.ResolvedSnapTransform = SocketWorldTransform;
	Result.ResolvedSnapHandle = Handle;
	return Result;
}

#undef LOCTEXT_NAMESPACE
