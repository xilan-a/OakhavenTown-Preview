// Copyright Epic Games, Inc. All Rights Reserved.

#include "Types/HB_Tags.h"

namespace HB_Tags
{
	namespace Asset
	{
		UE_DEFINE_GAMEPLAY_TAG(Building, "HomelandBuilder.Asset.Building");
		UE_DEFINE_GAMEPLAY_TAG(Furniture, "HomelandBuilder.Asset.Furniture");
		UE_DEFINE_GAMEPLAY_TAG(Decoration, "HomelandBuilder.Asset.Decoration");
	}

	namespace Category
	{
		UE_DEFINE_GAMEPLAY_TAG(Building, "HomelandBuilder.Category.Building");
		UE_DEFINE_GAMEPLAY_TAG(Furniture, "HomelandBuilder.Category.Furniture");
		UE_DEFINE_GAMEPLAY_TAG(Decoration, "HomelandBuilder.Category.Decoration");
	}

	namespace Template
	{
		UE_DEFINE_GAMEPLAY_TAG(Room, "HomelandBuilder.Template.Room");
		UE_DEFINE_GAMEPLAY_TAG(Outdoor, "HomelandBuilder.Template.Outdoor");
	}

	namespace Socket
	{
		UE_DEFINE_GAMEPLAY_TAG(Floor, "HomelandBuilder.Socket.Floor");
		UE_DEFINE_GAMEPLAY_TAG(Wall, "HomelandBuilder.Socket.Wall");
		UE_DEFINE_GAMEPLAY_TAG(Ceiling, "HomelandBuilder.Socket.Ceiling");
		UE_DEFINE_GAMEPLAY_TAG(Utility, "HomelandBuilder.Socket.Utility");
	}

	namespace Surface
	{
		UE_DEFINE_GAMEPLAY_TAG(Soil, "HomelandBuilder.Surface.Soil");
		UE_DEFINE_GAMEPLAY_TAG(Floor, "HomelandBuilder.Surface.Floor");
		UE_DEFINE_GAMEPLAY_TAG(Table, "HomelandBuilder.Surface.Table");
		UE_DEFINE_GAMEPLAY_TAG(Wall, "HomelandBuilder.Surface.Wall");
		UE_DEFINE_GAMEPLAY_TAG(Ceiling, "HomelandBuilder.Surface.Ceiling");
		UE_DEFINE_GAMEPLAY_TAG(Seat, "HomelandBuilder.Surface.Seat");
	}

	namespace Parcel
	{
		UE_DEFINE_GAMEPLAY_TAG(Editable, "HomelandBuilder.Parcel.Editable");
		UE_DEFINE_GAMEPLAY_TAG(Owned, "HomelandBuilder.Parcel.Owned");
	}

	namespace Ownership
	{
		UE_DEFINE_GAMEPLAY_TAG(Player, "HomelandBuilder.Ownership.Player");
	}

	namespace Room
	{
		UE_DEFINE_GAMEPLAY_TAG(Interior, "HomelandBuilder.Room.Interior");
	}

	namespace Variant
	{
		UE_DEFINE_GAMEPLAY_TAG(Visual, "HomelandBuilder.Variant.Visual");
	}

	namespace Runtime
	{
		UE_DEFINE_GAMEPLAY_TAG(Predicted, "HomelandBuilder.Runtime.Predicted");
	}

	namespace RuleResult
	{
		UE_DEFINE_GAMEPLAY_TAG(Success, "HomelandBuilder.Rule.Result.Success");
		UE_DEFINE_GAMEPLAY_TAG(SlopeExceeded, "HomelandBuilder.Rule.Result.SlopeExceeded");
		UE_DEFINE_GAMEPLAY_TAG(SpacingTooClose, "HomelandBuilder.Rule.Result.SpacingTooClose");
		UE_DEFINE_GAMEPLAY_TAG(HeightOutOfBounds, "HomelandBuilder.Rule.Result.HeightOutOfBounds");
	}

	namespace Tool
	{
		UE_DEFINE_GAMEPLAY_TAG(Hoe, "GameItems.Tools.Hoe");
	}
}
