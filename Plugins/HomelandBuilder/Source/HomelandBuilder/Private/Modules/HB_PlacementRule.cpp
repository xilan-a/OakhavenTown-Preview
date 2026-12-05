// Copyright Epic Games, Inc. All Rights Reserved.

#include "Modules/HB_PlacementRule.h"

FBuildResult UBuildPlacementRuleBase::Evaluate(
	const FBuildPlacementContext& Context,
	const FBuildPlacementRequest& Request,
	const UBuildingAssetDefinition* AssetDefinition) const
{
	return EvaluatePlacement(Context, Request, AssetDefinition);
}

FBuildResult UBuildPlacementRuleBase::EvaluatePlacement_Implementation(
	const FBuildPlacementContext& Context,
	const FBuildPlacementRequest& Request,
	const UBuildingAssetDefinition* AssetDefinition) const
{
	FBuildResult Result;
	Result.bSuccess = false;
	Result.ValidationResult = EBuildValidationResult::RuleRejected;
	Result.Message = FText::FromString(TEXT("Placement rule not implemented."));
	return Result;
}
