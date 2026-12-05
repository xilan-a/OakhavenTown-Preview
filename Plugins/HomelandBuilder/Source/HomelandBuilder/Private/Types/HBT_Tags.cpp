// Copyright @Xilan

#include "Types/HBT_Tags.h"

namespace HBT_Tags
{
	namespace OrderState
	{
		UE_DEFINE_GAMEPLAY_TAG(None,      "HomelandBuilder.Template.OrderState.None");
		UE_DEFINE_GAMEPLAY_TAG(Building,  "HomelandBuilder.Template.OrderState.Building");
		UE_DEFINE_GAMEPLAY_TAG(Completed, "HomelandBuilder.Template.OrderState.Completed");
	}

	namespace Result
	{
		UE_DEFINE_GAMEPLAY_TAG(Success,            "HomelandBuilder.Template.Result.Success");
		UE_DEFINE_GAMEPLAY_TAG(InvalidParcel,      "HomelandBuilder.Template.Result.InvalidParcel");
		UE_DEFINE_GAMEPLAY_TAG(OwnershipDenied,    "HomelandBuilder.Template.Result.OwnershipDenied");
		UE_DEFINE_GAMEPLAY_TAG(AlreadyOccupied,    "HomelandBuilder.Template.Result.AlreadyOccupied");
		UE_DEFINE_GAMEPLAY_TAG(TemplateRejected,   "HomelandBuilder.Template.Result.TemplateRejected");
		UE_DEFINE_GAMEPLAY_TAG(InsufficientMoney,  "HomelandBuilder.Template.Result.InsufficientMoney");
		UE_DEFINE_GAMEPLAY_TAG(InsufficientItems,  "HomelandBuilder.Template.Result.InsufficientItems");
		UE_DEFINE_GAMEPLAY_TAG(NoActiveOrder,      "HomelandBuilder.Template.Result.NoActiveOrder");
	}

	namespace TemplateType
	{
		UE_DEFINE_GAMEPLAY_TAG(Shop,      "HomelandBuilder.Template.Type.Shop");
		UE_DEFINE_GAMEPLAY_TAG(Warehouse, "HomelandBuilder.Template.Type.Warehouse");
		UE_DEFINE_GAMEPLAY_TAG(House,     "HomelandBuilder.Template.Type.House");
		UE_DEFINE_GAMEPLAY_TAG(Apartment, "HomelandBuilder.Template.Type.Apartment");
	}
}
