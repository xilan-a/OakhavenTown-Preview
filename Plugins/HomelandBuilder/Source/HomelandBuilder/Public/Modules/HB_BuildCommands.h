// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Data/HB_AssetDefinitions.h"
#include "Types/HB_ParcelTypes.h"
#include "Types/HB_LayoutTypes.h"
#include "Solvers/HB_PlacementValidation.h"
#include "UObject/Object.h"
#include "HB_BuildCommands.generated.h"

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FPlaceObjectCommand
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="目标地皮 Id（操作发生在哪个 Parcel）。"))
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="新放置物体的唯一 Id（一般由系统生成）。"))
	FPlacedObjectId ObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="所要放置资产的 PrimaryAssetId（指向 UBuildingAssetDefinition）。"))
	FPrimaryAssetId AssetId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="期望放置的世界 Transform（位置/旋转/缩放）。"))
	FBuildTransform RequestedTransform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="选用的变体位掩码。0 表示默认外观。"))
	int32 VariantBits = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本次放置之前客户端跑出的校验结果（仅供调试/UI 提示用，最终以服务器为准）。"))
	FBuildPlacementValidationResult Validation;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap", meta=(ToolTip="物体吸附到的父插槽句柄（用于预测与撤销还原）。"))
	FHB_SnapSocketHandle AttachedSocketHandle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="物体携带的运行时自定义状态字节流（用于撤销拆除时还原状态）。"))
	TArray<uint8> RuntimeState;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="权威标志位（见 HB_PlacedObjectFlags）。"))
	uint8 Flags = HB_PlacedObjectFlags::None;
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FRemoveObjectCommand
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="目标地皮 Id。"))
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="要移除的已放置物体 Id。"))
	FPlacedObjectId ObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="该物体使用的资产 PrimaryAssetId。"))
	FPrimaryAssetId AssetId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="物体被移除前的 Transform（用于 Undo 还原）。"))
	FBuildTransform PreviousTransform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="物体被移除前的变体位掩码（用于 Undo 还原）。"))
	int32 PreviousVariantBits = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap", meta=(ToolTip="物体被移除前吸附的父插槽句柄（用于 Undo 还原）。"))
	FHB_SnapSocketHandle PreviousAttachedSocketHandle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="物体被移除前的运行时自定义状态字节流（用于 Undo 还原）。"))
	TArray<uint8> PreviousRuntimeState;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="物体被移除前的权威标志位（用于 Undo 还原）。"))
	uint8 PreviousFlags = HB_PlacedObjectFlags::None;
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FChangeVariantCommand
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="目标地皮 Id。"))
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="要修改的已放置物体 Id。"))
	FPlacedObjectId ObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="该物体使用的资产 PrimaryAssetId。"))
	FPrimaryAssetId AssetId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="物体当前的世界 Transform（位置不变，仅切变体）。"))
	FBuildTransform ObjectTransform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="变更前的变体位掩码（用于 Undo 还原）。"))
	int32 PreviousVariantBits = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="目标变体位掩码。"))
	int32 NewVariantBits = 0;
};

UCLASS(Abstract, BlueprintType, EditInlineNew, DefaultToInstanced)
class HOMELANDBUILDER_API UBuildCommandBase : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, Category="HomelandBuilder")
	bool Execute();
	virtual bool Execute_Implementation();

	UFUNCTION(BlueprintNativeEvent, Category="HomelandBuilder")
	bool Undo();
	virtual bool Undo_Implementation();

	UFUNCTION(BlueprintNativeEvent, Category="HomelandBuilder")
	FString SerializeCommand() const;
	virtual FString SerializeCommand_Implementation() const;

	UFUNCTION(BlueprintNativeEvent, Category="HomelandBuilder")
	bool DeserializeCommand(const FString& InSerializedCommand);
	virtual bool DeserializeCommand_Implementation(const FString& InSerializedCommand);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	bool HasExecuted() const;

	virtual bool ApplyToLayout(FBuildLayoutState& InOutLayoutState);
	virtual bool UndoFromLayout(FBuildLayoutState& InOutLayoutState);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder")
	bool bHasExecuted = false;
};

UCLASS(BlueprintType, Blueprintable, EditInlineNew, DefaultToInstanced)
class HOMELANDBUILDER_API UPlaceObjectBuildCommand : public UBuildCommandBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="放置命令的内容载荷（地皮、资产、Transform、变体、客户端预校验结果）。"))
	FPlaceObjectCommand Command;

	/** 级联恢复/放置的附着子物体记录（在撤销移除命令时随基座一同恢复）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	TArray<FPlacedObjectRecord> CascadePlacedChildren;

	virtual bool Execute_Implementation() override;
	virtual bool Undo_Implementation() override;
	virtual FString SerializeCommand_Implementation() const override;
	virtual bool DeserializeCommand_Implementation(const FString& InSerializedCommand) override;
	virtual bool ApplyToLayout(FBuildLayoutState& InOutLayoutState) override;
	virtual bool UndoFromLayout(FBuildLayoutState& InOutLayoutState) override;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	FBuildAuthorityPlacementRequest CreateAuthorityRequest(int32 ClientRevision) const;
};

UCLASS(BlueprintType, Blueprintable, EditInlineNew, DefaultToInstanced)
class HOMELANDBUILDER_API URemoveObjectBuildCommand : public UBuildCommandBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="移除命令的内容载荷（地皮、目标物体、原 Transform 与原变体，用于 Undo）。"))
	FRemoveObjectCommand Command;

	/** 级联移除的附着子物体记录（随基座一同移除并在撤销时恢复）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	TArray<FPlacedObjectRecord> CascadeRemovedChildren;

	virtual bool Execute_Implementation() override;
	virtual bool Undo_Implementation() override;
	virtual FString SerializeCommand_Implementation() const override;
	virtual bool DeserializeCommand_Implementation(const FString& InSerializedCommand) override;
	virtual bool ApplyToLayout(FBuildLayoutState& InOutLayoutState) override;
	virtual bool UndoFromLayout(FBuildLayoutState& InOutLayoutState) override;
};

UCLASS(BlueprintType, Blueprintable, EditInlineNew, DefaultToInstanced)
class HOMELANDBUILDER_API UChangeVariantBuildCommand : public UBuildCommandBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="变体切换命令的内容载荷（地皮、目标物体、新旧变体位）。"))
	FChangeVariantCommand Command;

	virtual bool Execute_Implementation() override;
	virtual bool Undo_Implementation() override;
	virtual FString SerializeCommand_Implementation() const override;
	virtual bool DeserializeCommand_Implementation(const FString& InSerializedCommand) override;
	virtual bool ApplyToLayout(FBuildLayoutState& InOutLayoutState) override;
	virtual bool UndoFromLayout(FBuildLayoutState& InOutLayoutState) override;
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FMoveObjectCommand
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="目标地皮 Id。"))
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="要移动的已放置物体 Id。"))
	FPlacedObjectId ObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="该物体使用的资产 PrimaryAssetId。"))
	FPrimaryAssetId AssetId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="移动前的 Transform（用于 Undo 还原）。"))
	FBuildTransform PreviousTransform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="目标 Transform。"))
	FBuildTransform NewTransform;
};

UCLASS(BlueprintType, Blueprintable, EditInlineNew, DefaultToInstanced)
class HOMELANDBUILDER_API UMoveObjectBuildCommand : public UBuildCommandBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="移动命令的内容载荷（地皮、目标物体、原 Transform 与新 Transform）。"))
	FMoveObjectCommand Command;

	/** 级联移动的附着子物体记录（随基座一同更新位置并在撤销时恢复）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	TArray<FPlacedObjectRecord> CascadeMovedChildren;

	/** 级联子物体在移动前的记录（用于 Undo 还原）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	TArray<FPlacedObjectRecord> CascadePreviousChildren;

	virtual bool Execute_Implementation() override;
	virtual bool Undo_Implementation() override;
	virtual FString SerializeCommand_Implementation() const override;
	virtual bool DeserializeCommand_Implementation(const FString& InSerializedCommand) override;
	virtual bool ApplyToLayout(FBuildLayoutState& InOutLayoutState) override;
	virtual bool UndoFromLayout(FBuildLayoutState& InOutLayoutState) override;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	FBuildAuthorityMoveRequest CreateAuthorityRequest(int32 ClientRevision) const;
};

