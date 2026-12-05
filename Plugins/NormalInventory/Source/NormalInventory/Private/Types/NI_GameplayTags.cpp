// Copyright @Xilan

#include "Types/NI_GameplayTags.h"

namespace GameItems
{
	namespace Consumables
	{
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(Category, "GameItems.Consumables", "Consumables root category")
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(BuyOnly, "GameItems.Consumables.BuyOnly", "BuyOnly consumable")

		namespace Potions
		{
			UE_DEFINE_GAMEPLAY_TAG_COMMENT(Category, "GameItems.Consumables.Potions", "Potions category")
			UE_DEFINE_GAMEPLAY_TAG_COMMENT(Shrink, "GameItems.Consumables.Potions.Shrink", "Shrink potion")

			namespace Red
			{
				UE_DEFINE_GAMEPLAY_TAG_COMMENT(Small, "GameItems.Consumables.Potions.Red.Small", "Small")
				UE_DEFINE_GAMEPLAY_TAG_COMMENT(Large, "GameItems.Consumables.Potions.Red.Large", "Large")
			}

			namespace Blue
			{
				UE_DEFINE_GAMEPLAY_TAG_COMMENT(Small, "GameItems.Consumables.Potions.Blue.Small", "Small")
				UE_DEFINE_GAMEPLAY_TAG_COMMENT(Large, "GameItems.Consumables.Potions.Blue.Large", "Large")
			}
		}
	}

	namespace Craftables
	{
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(Category, "GameItems.Craftables", "Craftables root category")
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(FireFernFruit, "GameItems.Craftables.FireFernFruit", "FireFernFruit")
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(LuminDaisy, "GameItems.Craftables.LuminDaisy", "LuminDaisy")
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(ScorchPetalBlossom, "GameItems.Craftables.ScorchPetalBlossom", "ScorchPetalBlossom")
	}

	namespace Materials
	{
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(Category, "GameItems.Materials", "Materials root category")
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(Seed, "GameItems.Materials.Seed", "Seed")
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(SellOnlyGold, "GameItems.Materials.SellOnlyGold", "SellOnlyGold")
	}

	namespace Tools
	{
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(Category, "GameItems.Tools", "Tools root category")
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(WateringCan, "GameItems.Tools.WateringCan", "WateringCan")
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(Torch, "GameItems.Tools.Torch", "Torch")
	}

	namespace Weapons
	{
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(Category, "GameItems.Weapons", "Weapons root category")
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(ExternalSword, "GameItems.Weapons.ExternalSword", "ExternalSword")
	}

	namespace Quest
	{
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(Relic, "GameItems.Quest.Relic", "Quest Relic")
	}

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Container, "GameItems.Container", "Container item tag")

	namespace BuildAsset
	{
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(TestFurniture, "GameItems.BuildAsset.TestFurniture", "TestFurniture")
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(TestPlant, "GameItems.BuildAsset.TestPlant", "TestPlant")
	}
}

namespace NI
{
	namespace LostAndFound
	{
		namespace Reason
		{
			UE_DEFINE_GAMEPLAY_TAG_COMMENT(MissingDefinition, "NI.LostAndFound.Reason.MissingDefinition", "Missing Definition")
			UE_DEFINE_GAMEPLAY_TAG_COMMENT(SlotOverflow, "NI.LostAndFound.Reason.SlotOverflow", "Slot Overflow or Collision")
		}
	}

	namespace Equipment
	{
		namespace Failure
		{
			UE_DEFINE_GAMEPLAY_TAG_COMMENT(SlotMismatch, "NI.Equipment.Failure.SlotMismatch", "Slot Mismatch")
		}
	}
}

namespace Equipment
{
	namespace Slot
	{
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(MainHand, "Equipment.Slot.MainHand", "MainHand slot")
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(OffHand, "Equipment.Slot.OffHand", "OffHand slot")
	}
}

namespace GameplayEvent
{
	namespace Potion
	{
		UE_DEFINE_GAMEPLAY_TAG_COMMENT(Heal, "GameplayEvent.Potion.Heal", "Potion heal gameplay event")
	}
}

namespace FragmentTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(ImageFragment, "FragmentTags.ImageFragment", "ImageFragment")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StackableFragment, "FragmentTags.StackableFragment", "StackableFragment")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(ConsumableFragment, "FragmentTags.ConsumableFragment", "ConsumableFragment")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(ItemNameFragment, "FragmentTags.ItemNameFragment", "ItemNameFragment")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(PrimaryStatFragment, "FragmentTags.PrimaryStatFragment", "PrimaryStatFragment")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(DurabilityFragment, "FragmentTags.DurabilityFragment", "DurabilityFragment")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(MagazineFragment, "FragmentTags.MagazineFragment", "MagazineFragment")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(FlavorTextFragment, "FragmentTags.FlavorTextFragment", "FlavorTextFragment")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SellPriceFragment, "FragmentTags.SellPriceFragment", "SellPriceFragment")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(BuyPriceFragment, "FragmentTags.BuyPriceFragment", "BuyPriceFragment")
}
