// Copyright Epic Games, Inc. All Rights Reserved.

#include "Modules/HB_BuildCommands.h"

#include "HomelandBuilderLog.h"

namespace
{
	FString SerializeGuid(const FGuid& Guid)
	{
		return Guid.IsValid() ? Guid.ToString(EGuidFormats::DigitsWithHyphensInBraces) : TEXT("");
	}

	bool DeserializeGuid(const FString& Value, FGuid& OutGuid)
	{
		return FGuid::ParseExact(Value, EGuidFormats::DigitsWithHyphensInBraces, OutGuid) || FGuid::Parse(Value, OutGuid);
	}

	FString SerializePrimaryAssetId(const FPrimaryAssetId& AssetId)
	{
		return AssetId.IsValid() ? AssetId.ToString() : TEXT("");
	}

	bool DeserializePrimaryAssetId(const FString& Value, FPrimaryAssetId& OutAssetId)
	{
		OutAssetId = Value.IsEmpty() ? FPrimaryAssetId() : FPrimaryAssetId::ParseTypeAndName(Value);
		return OutAssetId.IsValid() || Value.IsEmpty();
	}

	FString SerializeTransform(const FBuildTransform& Transform)
	{
		return FString::Printf(TEXT("%s;%s;%s"), *Transform.Location.ToString(), *Transform.Rotation.ToString(), *Transform.Scale3D.ToString());
	}

	bool DeserializeTransform(const FString& Value, FBuildTransform& OutTransform)
	{
		TArray<FString> Parts;
		Value.ParseIntoArray(Parts, TEXT(";"), /*bCullEmpty*/ false);
		if (Parts.Num() != 3) return false;

		if (!OutTransform.Location.InitFromString(Parts[0]) ||
			!OutTransform.Rotation.InitFromString(Parts[1]) ||
			!OutTransform.Scale3D.InitFromString(Parts[2]))
		{
			return false;
		}

		return true;
	}

	FString SerializeSnapHandle(const FHB_SnapSocketHandle& Handle)
	{
		if (!Handle.IsValid()) return TEXT("");
		return FString::Printf(TEXT("%s:%d"), *SerializeGuid(Handle.ProviderId), Handle.SocketIndex);
	}

	bool DeserializeSnapHandle(const FString& Value, FHB_SnapSocketHandle& OutHandle)
	{
		OutHandle = FHB_SnapSocketHandle();
		if (Value.IsEmpty()) return true;

		TArray<FString> Parts;
		Value.ParseIntoArray(Parts, TEXT(":"), /*bCullEmpty*/ false);
		if (Parts.Num() != 2) return false;

		FGuid ProviderId;
		int32 SocketIndex = INDEX_NONE;
		if (!DeserializeGuid(Parts[0], ProviderId) || !LexTryParseString(SocketIndex, *Parts[1]) || SocketIndex < 0)
		{
			return false;
		}

		OutHandle.ProviderId = ProviderId;
		OutHandle.SocketIndex = SocketIndex;
		return true;
	}

	FString SerializeRuntimeStateHex(const TArray<uint8>& Bytes)
	{
		if (Bytes.IsEmpty()) return TEXT("");
		return BytesToHex(Bytes.GetData(), Bytes.Num());
	}

	bool DeserializeRuntimeStateHex(const FString& Value, TArray<uint8>& OutBytes)
	{
		OutBytes.Reset();
		if (Value.IsEmpty()) return true;
		if ((Value.Len() & 1) != 0) return false;

		const int32 ByteCount = Value.Len() / 2;
		if (ByteCount > HB_WireLimits::MaxRuntimeStateBytes) return false;

		for (const TCHAR Ch : Value)
		{
			if (!FChar::IsHexDigit(Ch)) return false;
		}

		OutBytes.SetNumUninitialized(ByteCount);
		HexToBytes(Value, OutBytes.GetData());
		return true;
	}

	bool DeserializeFlagsByte(const FString& Value, uint8& OutFlags)
	{
		int32 Parsed = 0;
		if (!LexTryParseString(Parsed, *Value) || Parsed < 0 || Parsed > 255) return false;
		OutFlags = static_cast<uint8>(Parsed);
		return true;
	}

	bool SplitCommandString(const FString& Input, const FString& ExpectedPrefix, TArray<FString>& OutParts)
	{
		if (!Input.StartsWith(ExpectedPrefix)) return false;

		const FString Payload = Input.Mid(ExpectedPrefix.Len());
		Payload.ParseIntoArray(OutParts, TEXT("|"), /*bCullEmpty*/ false);
		return true;
	}
}

bool UBuildCommandBase::Execute_Implementation()
{
	return false;
}

bool UBuildCommandBase::Undo_Implementation()
{
	return false;
}

FString UBuildCommandBase::SerializeCommand_Implementation() const
{
	return FString();
}

bool UBuildCommandBase::DeserializeCommand_Implementation(const FString& InSerializedCommand)
{
	(void)InSerializedCommand;
	return false;
}

bool UBuildCommandBase::HasExecuted() const
{
	return bHasExecuted;
}

bool UBuildCommandBase::ApplyToLayout(FBuildLayoutState& InOutLayoutState)
{
	(void)InOutLayoutState;
	return Execute();
}

bool UBuildCommandBase::UndoFromLayout(FBuildLayoutState& InOutLayoutState)
{
	(void)InOutLayoutState;
	return Undo();
}

bool UPlaceObjectBuildCommand::Execute_Implementation()
{
	if (!Command.ParcelId.IsValid() || !Command.ObjectId.IsValid() || !Command.AssetId.IsValid())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("UPlaceObjectBuildCommand::Execute failed. ParcelId valid: %d, ObjectId valid: %d, AssetId valid: %d"),
			Command.ParcelId.IsValid(), Command.ObjectId.IsValid(), Command.AssetId.IsValid());
		return false;
	}

	bHasExecuted = true;
	return true;
}

bool UPlaceObjectBuildCommand::Undo_Implementation()
{
	if (!bHasExecuted)
	{
		return false;
	}

	bHasExecuted = false;
	return true;
}

FString UPlaceObjectBuildCommand::SerializeCommand_Implementation() const
{
	const FString Base = FString::Printf(
		TEXT("PlaceObject|%s|%s|%s|%d|%s"),
		*SerializeGuid(Command.ParcelId.Value),
		*SerializeGuid(Command.ObjectId.Value),
		*SerializePrimaryAssetId(Command.AssetId),
		Command.VariantBits,
		*SerializeTransform(Command.RequestedTransform));

	if (Command.AttachedSocketHandle.IsValid() || Command.Flags != HB_PlacedObjectFlags::None || !Command.RuntimeState.IsEmpty())
	{
		return FString::Printf(
			TEXT("%s|%s|%u|%s"),
			*Base,
			*SerializeSnapHandle(Command.AttachedSocketHandle),
			static_cast<uint32>(Command.Flags),
			*SerializeRuntimeStateHex(Command.RuntimeState));
	}
	return Base;
}

bool UPlaceObjectBuildCommand::DeserializeCommand_Implementation(const FString& InSerializedCommand)
{
	TArray<FString> Parts;
	if (!SplitCommandString(InSerializedCommand, TEXT("PlaceObject|"), Parts)) return false;
	if (Parts.Num() != 5 && Parts.Num() != 8) return false;

	if (!DeserializeGuid(Parts[0], Command.ParcelId.Value) ||
		!DeserializeGuid(Parts[1], Command.ObjectId.Value) ||
		!DeserializePrimaryAssetId(Parts[2], Command.AssetId) ||
		!LexTryParseString(Command.VariantBits, *Parts[3]) ||
		!DeserializeTransform(Parts[4], Command.RequestedTransform))
	{
		return false;
	}

	if (Parts.Num() == 8)
	{
		if (!DeserializeSnapHandle(Parts[5], Command.AttachedSocketHandle) ||
			!DeserializeFlagsByte(Parts[6], Command.Flags) ||
			!DeserializeRuntimeStateHex(Parts[7], Command.RuntimeState))
		{
			return false;
		}
	}
	else
	{
		Command.AttachedSocketHandle = FHB_SnapSocketHandle();
		Command.Flags = HB_PlacedObjectFlags::None;
		Command.RuntimeState.Reset();
	}

	Command.Validation = FBuildPlacementValidationResult();
	bHasExecuted = false;
	return true;
}

bool UPlaceObjectBuildCommand::ApplyToLayout(FBuildLayoutState& InOutLayoutState)
{
	if (!Execute())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("Place command failed validation before layout apply."));
		return false;
	}

	FPlacedObjectRecord Record;
	Record.ParcelId = Command.ParcelId;
	Record.ObjectId = Command.ObjectId;
	Record.AssetId = Command.AssetId;
	Record.Transform = Command.RequestedTransform;
	Record.VariantBits = Command.VariantBits;
	Record.AttachedSocketHandle = Command.AttachedSocketHandle;
	Record.RuntimeState = Command.RuntimeState;
	Record.Flags = Command.Flags;
	if (!InOutLayoutState.AddPlacedObject(Record))
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("Place command failed to add object %s to layout."), *SerializeGuid(Command.ObjectId.Value));
		bHasExecuted = false;
		return false;
	}

	// 级联恢复/放置所有附着子物体
	for (const FPlacedObjectRecord& ChildRecord : CascadePlacedChildren)
	{
		InOutLayoutState.AddPlacedObject(ChildRecord);
	}

	return true;
}

bool UPlaceObjectBuildCommand::UndoFromLayout(FBuildLayoutState& InOutLayoutState)
{
	if (!bHasExecuted) return false;

	if (!InOutLayoutState.RemovePlacedObject(Command.ObjectId))
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("Place command undo could not remove object %s."), *SerializeGuid(Command.ObjectId.Value));
		return false;
	}

	for (const FPlacedObjectRecord& ChildRecord : CascadePlacedChildren)
	{
		FPlacedObjectRecord Temp;
		InOutLayoutState.RemovePlacedObject(ChildRecord.ObjectId, &Temp);
	}

	bHasExecuted = false;
	return true;
}

FBuildAuthorityPlacementRequest UPlaceObjectBuildCommand::CreateAuthorityRequest(int32 ClientRevision) const
{
	FBuildAuthorityPlacementRequest Request;
	Request.CommandId = FHB_BuildCommandId::NewCommandId();
	Request.ParcelId = Command.ParcelId;
	Request.ObjectId = Command.ObjectId;
	Request.AssetId = Command.AssetId;
	Request.RequestedTransform = Command.RequestedTransform;
	Request.VariantBits = Command.VariantBits;
	Request.ClientRevision = ClientRevision;
	Request.CascadeChildren = CascadePlacedChildren;
	Request.AttachedSocketHandle = Command.AttachedSocketHandle;
	return Request;
}

bool URemoveObjectBuildCommand::Execute_Implementation()
{
	if (!Command.ParcelId.IsValid() || !Command.ObjectId.IsValid() || !Command.AssetId.IsValid()) return false;

	bHasExecuted = true;
	return true;
}

bool URemoveObjectBuildCommand::Undo_Implementation()
{
	if (!bHasExecuted) return false;

	bHasExecuted = false;
	return true;
}

FString URemoveObjectBuildCommand::SerializeCommand_Implementation() const
{
	const FString Base = FString::Printf(
		TEXT("RemoveObject|%s|%s|%s|%d|%s"),
		*SerializeGuid(Command.ParcelId.Value),
		*SerializeGuid(Command.ObjectId.Value),
		*SerializePrimaryAssetId(Command.AssetId),
		Command.PreviousVariantBits,
		*SerializeTransform(Command.PreviousTransform));

	if (Command.PreviousAttachedSocketHandle.IsValid() || Command.PreviousFlags != HB_PlacedObjectFlags::None || !Command.PreviousRuntimeState.IsEmpty())
	{
		return FString::Printf(
			TEXT("%s|%s|%u|%s"),
			*Base,
			*SerializeSnapHandle(Command.PreviousAttachedSocketHandle),
			static_cast<uint32>(Command.PreviousFlags),
			*SerializeRuntimeStateHex(Command.PreviousRuntimeState));
	}
	return Base;
}

bool URemoveObjectBuildCommand::DeserializeCommand_Implementation(const FString& InSerializedCommand)
{
	TArray<FString> Parts;
	if (!SplitCommandString(InSerializedCommand, TEXT("RemoveObject|"), Parts)) return false;
	if (Parts.Num() != 5 && Parts.Num() != 8) return false;

	if (!DeserializeGuid(Parts[0], Command.ParcelId.Value) ||
		!DeserializeGuid(Parts[1], Command.ObjectId.Value) ||
		!DeserializePrimaryAssetId(Parts[2], Command.AssetId) ||
		!LexTryParseString(Command.PreviousVariantBits, *Parts[3]) ||
		!DeserializeTransform(Parts[4], Command.PreviousTransform))
	{
		return false;
	}

	if (Parts.Num() == 8)
	{
		if (!DeserializeSnapHandle(Parts[5], Command.PreviousAttachedSocketHandle) ||
			!DeserializeFlagsByte(Parts[6], Command.PreviousFlags) ||
			!DeserializeRuntimeStateHex(Parts[7], Command.PreviousRuntimeState))
		{
			return false;
		}
	}
	else
	{
		Command.PreviousAttachedSocketHandle = FHB_SnapSocketHandle();
		Command.PreviousFlags = HB_PlacedObjectFlags::None;
		Command.PreviousRuntimeState.Reset();
	}

	bHasExecuted = false;
	return true;
}

bool URemoveObjectBuildCommand::ApplyToLayout(FBuildLayoutState& InOutLayoutState)
{
	if (!Execute())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("Remove command failed validation before layout apply."));
		return false;
	}

	FPlacedObjectRecord RemovedRecord;
	if (!InOutLayoutState.RemovePlacedObject(Command.ObjectId, &RemovedRecord))
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("Remove command could not find object %s."), *SerializeGuid(Command.ObjectId.Value));
		bHasExecuted = false;
		return false;
	}

	Command.PreviousTransform = RemovedRecord.Transform;
	Command.PreviousVariantBits = RemovedRecord.VariantBits;
	Command.PreviousAttachedSocketHandle = RemovedRecord.AttachedSocketHandle;
	Command.PreviousRuntimeState = RemovedRecord.RuntimeState;
	Command.PreviousFlags = RemovedRecord.Flags;

	// 级联移除所有附着子物体，并保留权威/本地实时快照用于 Undo 还原
	for (FPlacedObjectRecord& ChildRecord : CascadeRemovedChildren)
	{
		FPlacedObjectRecord Temp;
		if (InOutLayoutState.RemovePlacedObject(ChildRecord.ObjectId, &Temp))
		{
			ChildRecord = Temp;
		}
	}

	return true;
}

bool URemoveObjectBuildCommand::UndoFromLayout(FBuildLayoutState& InOutLayoutState)
{
	if (!bHasExecuted) return false;

	FPlacedObjectRecord Record;
	Record.ParcelId = Command.ParcelId;
	Record.ObjectId = Command.ObjectId;
	Record.AssetId = Command.AssetId;
	Record.Transform = Command.PreviousTransform;
	Record.VariantBits = Command.PreviousVariantBits;
	Record.AttachedSocketHandle = Command.PreviousAttachedSocketHandle;
	Record.RuntimeState = Command.PreviousRuntimeState;
	Record.Flags = Command.PreviousFlags;
	if (!InOutLayoutState.AddPlacedObject(Record))
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("Remove command undo failed to restore object %s."), *SerializeGuid(Command.ObjectId.Value));
		return false;
	}

	// 级联恢复所有附着子物体
	for (const FPlacedObjectRecord& ChildRecord : CascadeRemovedChildren)
	{
		InOutLayoutState.AddPlacedObject(ChildRecord);
	}

	bHasExecuted = false;
	return true;
}

bool UChangeVariantBuildCommand::Execute_Implementation()
{
	if (!Command.ParcelId.IsValid() || !Command.ObjectId.IsValid() || !Command.AssetId.IsValid())
	{
		return false;
	}

	bHasExecuted = true;
	return true;
}

bool UChangeVariantBuildCommand::Undo_Implementation()
{
	if (!bHasExecuted)
	{
		return false;
	}

	bHasExecuted = false;
	return true;
}

FString UChangeVariantBuildCommand::SerializeCommand_Implementation() const
{
	return FString::Printf(
		TEXT("ChangeVariant|%s|%s|%s|%d|%d|%s"),
		*SerializeGuid(Command.ParcelId.Value),
		*SerializeGuid(Command.ObjectId.Value),
		*SerializePrimaryAssetId(Command.AssetId),
		Command.PreviousVariantBits,
		Command.NewVariantBits,
		*SerializeTransform(Command.ObjectTransform));
}

bool UChangeVariantBuildCommand::DeserializeCommand_Implementation(const FString& InSerializedCommand)
{
	TArray<FString> Parts;
	if (!SplitCommandString(InSerializedCommand, TEXT("ChangeVariant|"), Parts) || Parts.Num() != 6)
	{
		return false;
	}

	if (!DeserializeGuid(Parts[0], Command.ParcelId.Value) ||
		!DeserializeGuid(Parts[1], Command.ObjectId.Value) ||
		!DeserializePrimaryAssetId(Parts[2], Command.AssetId) ||
		!LexTryParseString(Command.PreviousVariantBits, *Parts[3]) ||
		!LexTryParseString(Command.NewVariantBits, *Parts[4]) ||
		!DeserializeTransform(Parts[5], Command.ObjectTransform))
	{
		return false;
	}

	bHasExecuted = false;
	return true;
}

bool UChangeVariantBuildCommand::ApplyToLayout(FBuildLayoutState& InOutLayoutState)
{
	if (!Execute())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("ChangeVariant command failed validation before layout apply."));
		return false;
	}

	FPlacedObjectRecord PreviousRecord;
	if (!InOutLayoutState.ChangeVariant(Command.ObjectId, Command.NewVariantBits, &PreviousRecord))
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("ChangeVariant command could not find object %s."), *SerializeGuid(Command.ObjectId.Value));
		bHasExecuted = false;
		return false;
	}

	Command.PreviousVariantBits = PreviousRecord.VariantBits;
	Command.ObjectTransform = PreviousRecord.Transform;
	return true;
}

bool UChangeVariantBuildCommand::UndoFromLayout(FBuildLayoutState& InOutLayoutState)
{
	if (!bHasExecuted)
	{
		return false;
	}

	if (!InOutLayoutState.ChangeVariant(Command.ObjectId, Command.PreviousVariantBits))
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("ChangeVariant command undo could not find object %s."), *SerializeGuid(Command.ObjectId.Value));
		return false;
	}

	bHasExecuted = false;
	return true;
}

bool UMoveObjectBuildCommand::Execute_Implementation()
{
	if (!Command.ParcelId.IsValid() || !Command.ObjectId.IsValid()) return false;
	bHasExecuted = true;
	return true;
}

bool UMoveObjectBuildCommand::Undo_Implementation()
{
	if (!bHasExecuted) return false;
	bHasExecuted = false;
	return true;
}

FString UMoveObjectBuildCommand::SerializeCommand_Implementation() const
{
	return FString::Printf(
		TEXT("MoveObject|%s|%s|%s|%s|%s"),
		*SerializeGuid(Command.ParcelId.Value),
		*SerializeGuid(Command.ObjectId.Value),
		*SerializePrimaryAssetId(Command.AssetId),
		*SerializeTransform(Command.PreviousTransform),
		*SerializeTransform(Command.NewTransform));
}

bool UMoveObjectBuildCommand::DeserializeCommand_Implementation(const FString& InSerializedCommand)
{
	TArray<FString> Parts;
	if (!SplitCommandString(InSerializedCommand, TEXT("MoveObject|"), Parts) || Parts.Num() != 5) return false;

	if (!DeserializeGuid(Parts[0], Command.ParcelId.Value) ||
		!DeserializeGuid(Parts[1], Command.ObjectId.Value) ||
		!DeserializePrimaryAssetId(Parts[2], Command.AssetId) ||
		!DeserializeTransform(Parts[3], Command.PreviousTransform) ||
		!DeserializeTransform(Parts[4], Command.NewTransform))
	{
		return false;
	}

	bHasExecuted = false;
	return true;
}

bool UMoveObjectBuildCommand::ApplyToLayout(FBuildLayoutState& InOutLayoutState)
{
	if (!Execute())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("Move command failed validation before layout apply."));
		return false;
	}

	FPlacedObjectRecord* FoundRecord = InOutLayoutState.FindMutable(Command.ObjectId);
	if (!FoundRecord)
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("Move command could not find object %s in layout."), *SerializeGuid(Command.ObjectId.Value));
		bHasExecuted = false;
		return false;
	}

	Command.PreviousTransform = FoundRecord->Transform;
	FoundRecord->Transform = Command.NewTransform;
	FoundRecord->Revision++;
	InOutLayoutState.Revision++;

	CascadePreviousChildren.Reset();
	for (const FPlacedObjectRecord& ChildRecord : CascadeMovedChildren)
	{
		if (FPlacedObjectRecord* ChildFound = InOutLayoutState.FindMutable(ChildRecord.ObjectId))
		{
			CascadePreviousChildren.Add(*ChildFound);
			ChildFound->Transform = ChildRecord.Transform;
			ChildFound->Revision++;
			InOutLayoutState.Revision++;
		}
	}

	return true;
}

bool UMoveObjectBuildCommand::UndoFromLayout(FBuildLayoutState& InOutLayoutState)
{
	if (!bHasExecuted) return false;

	FPlacedObjectRecord* FoundRecord = InOutLayoutState.FindMutable(Command.ObjectId);
	if (!FoundRecord)
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("Move command undo could not find object %s."), *SerializeGuid(Command.ObjectId.Value));
		return false;
	}

	FoundRecord->Transform = Command.PreviousTransform;
	FoundRecord->Revision++;
	InOutLayoutState.Revision++;

	for (const FPlacedObjectRecord& PrevChild : CascadePreviousChildren)
	{
		if (FPlacedObjectRecord* ChildFound = InOutLayoutState.FindMutable(PrevChild.ObjectId))
		{
			ChildFound->Transform = PrevChild.Transform;
			ChildFound->Revision++;
			InOutLayoutState.Revision++;
		}
	}

	bHasExecuted = false;
	return true;
}

FBuildAuthorityMoveRequest UMoveObjectBuildCommand::CreateAuthorityRequest(int32 ClientRevision) const
{
	FBuildAuthorityMoveRequest Request;
	Request.CommandId = FHB_BuildCommandId::NewCommandId();
	Request.ParcelId = Command.ParcelId;
	Request.ObjectId = Command.ObjectId;
	Request.PreviousTransform = Command.PreviousTransform;
	Request.NewTransform = Command.NewTransform;
	Request.ClientRevision = ClientRevision;
	Request.CascadeMovedChildren = CascadeMovedChildren;
	return Request;
}

