// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"

#include "Engine/DataAsset.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"

#include "Actors/NI_ItemBaseActor.h"
#include "Actors/NI_InventoryInteractableActor.h"
#include "Actors/NI_InventoryInteractionComponent.h"
#include "Actors/NI_PickupInteractionComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Data/EI_InteractionKey.h"
#include "Engine/DemoNetConnection.h"
#include "Engine/LocalPlayer.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Actors/NI_DemoStationSignActor.h"
#include "UI/NI_DemoControlCenterWidget.h"
#include "Types/NI_GameplayTags.h"
#include "Data/NI_ItemDefinition.h"
#include "Types/NI_ItemFragment.h"
#include "Data/NI_InventoryItem.h"
#include "Types/NI_ItemStateTypes.h"

#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/Slider.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/ScrollBox.h"
#include "Components/WidgetSwitcher.h"
#include "Styling/CoreStyle.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/SCS_Node.h"
#include "Components/PointLightComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Framework/NI_DemoCharacter.h"
#include "Framework/NI_DemoPlayerController.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "Components/ChildActorComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/SkyLightComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "FileHelpers.h"
#include "EngineUtils.h"
#include "Framework/NI_DemoGameMode.h"
#include "Components/NI_ItemComponent.h"

namespace
{
void ClearAllBlueprintGraphNodes(UBlueprint* BP)
{
	if (!BP) return;

	for (UEdGraph* Graph : BP->UbergraphPages)
	{
		if (!Graph) continue;
		TArray<UEdGraphNode*> NodesToRemove = Graph->Nodes;
		for (UEdGraphNode* Node : NodesToRemove)
		{
			if (Node) FBlueprintEditorUtils::RemoveNode(BP, Node, true);
		}
		Graph->Nodes.Empty();
	}

	BP->FunctionGraphs.Empty();
	BP->MacroGraphs.Empty();
	BP->DelegateSignatureGraphs.Empty();
}

bool SaveAssetToPackage(UPackage* Package, UObject* Asset, const FString& PackagePath, bool bForceOverwrite = true)
{
	if (!Package || !Asset) return false;
	const FString PackageFileName = FPackageName::LongPackageNameToFilename(PackagePath, FPackageName::GetAssetPackageExtension());

	if (!bForceOverwrite && FPaths::FileExists(PackageFileName)) return true;

	if (FPaths::FileExists(PackageFileName) && IFileManager::Get().FileSize(*PackageFileName) > 0)
	{
		TUniquePtr<FArchive> LockProbe(IFileManager::Get().CreateFileWriter(*PackageFileName, FILEWRITE_Append | FILEWRITE_Silent));
		if (!LockProbe.IsValid())
		{
			UE_LOG(LogTemp, Error, TEXT("SaveAssetToPackage failed: package file is locked on disk: %s"), *PackageFileName);
			return false;
		}
		LockProbe->Close();
	}

	Asset->MarkPackageDirty();
	Package->MarkPackageDirty();

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(PackageFileName), true);

	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	SaveArgs.Error = GWarn;
	const bool bSaved = UPackage::SavePackage(Package, Asset, *PackageFileName, SaveArgs);
	if (!bSaved)
	{
		UE_LOG(LogTemp, Error, TEXT("SaveAssetToPackage failed to save package: %s"), *PackageFileName);
	}
	return bSaved;
}

template <typename TModifier>
void AddModifierToConsumable(FNI_ConsumableFragment& ConsumableFragment, const TModifier& Modifier)
{
	UScriptStruct* ConsumableStruct = FNI_ConsumableFragment::StaticStruct();
	FArrayProperty* ArrayProp = CastField<FArrayProperty>(ConsumableStruct->FindPropertyByName(TEXT("ConsumeModifiers")));
	if (!ArrayProp) return;

	FScriptArrayHelper Helper(ArrayProp, ArrayProp->ContainerPtrToValuePtr<void>(&ConsumableFragment));
	const int32 Index = Helper.AddValue();
	TInstancedStruct<FNI_ConsumeModifier>* ElemPtr = reinterpret_cast<TInstancedStruct<FNI_ConsumeModifier>*>(Helper.GetRawPtr(Index));
	if (ElemPtr) *ElemPtr = TInstancedStruct<FNI_ConsumeModifier>::Make<TModifier>(Modifier);
}

void SetInventoryMenuClass(UNI_InventoryBaseComponent* InvComp, UClass* InMenuClass);

UTexture2D* CreateOrGetProceduralDemoIconTexture(const FString& ItemAssetName)
{
	const FString TexName = FString::Printf(TEXT("T_Icon_%s"), *ItemAssetName);
	const FString PackagePath = FString::Printf(TEXT("/NormalInventory/NormalInventoryLevel/Art/Icons/%s"), *TexName);
	UPackage* Package = CreatePackage(*PackagePath);
	if (!Package) return nullptr;
	Package->FullyLoad();

	UTexture2D* Tex = FindObject<UTexture2D>(Package, *TexName);
	if (!Tex)
	{
		Tex = NewObject<UTexture2D>(Package, FName(*TexName), RF_Public | RF_Standalone);
	}
	if (!Tex) return nullptr;

	FColor PrimaryColor(220, 60, 60, 255);
	FColor AccentColor(255, 210, 120, 255);
	int32 ShapeType = 0; // 0=Flask, 1=LargeFlask, 2=Diamond/Seed, 3=Star/Flower, 4=Blade/Sword, 5=Tool/Can, 6=Torch, 7=Box/Bag

	if (ItemAssetName.Contains(TEXT("RedPotion_S"))) { PrimaryColor = FColor(235, 55, 65, 255); AccentColor = FColor(255, 180, 185, 255); ShapeType = 0; }
	else if (ItemAssetName.Contains(TEXT("RedPotion_L"))) { PrimaryColor = FColor(200, 25, 45, 255); AccentColor = FColor(255, 215, 90, 255); ShapeType = 1; }
	else if (ItemAssetName.Contains(TEXT("BluePotion_S"))) { PrimaryColor = FColor(45, 135, 245, 255); AccentColor = FColor(175, 225, 255, 255); ShapeType = 0; }
	else if (ItemAssetName.Contains(TEXT("BluePotion_L"))) { PrimaryColor = FColor(25, 85, 220, 255); AccentColor = FColor(120, 245, 255, 255); ShapeType = 1; }
	else if (ItemAssetName.Contains(TEXT("ShrinkPotion"))) { PrimaryColor = FColor(175, 65, 235, 255); AccentColor = FColor(245, 175, 255, 255); ShapeType = 0; }
	else if (ItemAssetName.Contains(TEXT("Seed"))) { PrimaryColor = FColor(75, 195, 85, 255); AccentColor = FColor(210, 255, 160, 255); ShapeType = 2; }
	else if (ItemAssetName.Contains(TEXT("FireFernFruit"))) { PrimaryColor = FColor(245, 115, 30, 255); AccentColor = FColor(255, 235, 95, 255); ShapeType = 2; }
	else if (ItemAssetName.Contains(TEXT("LuminDaisy"))) { PrimaryColor = FColor(250, 215, 55, 255); AccentColor = FColor(255, 255, 210, 255); ShapeType = 3; }
	else if (ItemAssetName.Contains(TEXT("ScorchWeapon"))) { PrimaryColor = FColor(240, 75, 25, 255); AccentColor = FColor(255, 220, 110, 255); ShapeType = 4; }
	else if (ItemAssetName.Contains(TEXT("WateringCan"))) { PrimaryColor = FColor(40, 195, 215, 255); AccentColor = FColor(200, 250, 255, 255); ShapeType = 5; }
	else if (ItemAssetName.Contains(TEXT("Torch"))) { PrimaryColor = FColor(245, 155, 35, 255); AccentColor = FColor(255, 240, 130, 255); ShapeType = 6; }
	else if (ItemAssetName.Contains(TEXT("QuestRelic"))) { PrimaryColor = FColor(235, 190, 45, 255); AccentColor = FColor(130, 245, 255, 255); ShapeType = 3; }
	else if (ItemAssetName.Contains(TEXT("BuyOnlyCoupon"))) { PrimaryColor = FColor(55, 200, 145, 255); AccentColor = FColor(220, 255, 235, 255); ShapeType = 7; }
	else if (ItemAssetName.Contains(TEXT("SellOnlyGold"))) { PrimaryColor = FColor(245, 195, 30, 255); AccentColor = FColor(255, 250, 190, 255); ShapeType = 7; }
	else if (ItemAssetName.Contains(TEXT("ContainerBag"))) { PrimaryColor = FColor(165, 110, 60, 255); AccentColor = FColor(240, 200, 135, 255); ShapeType = 7; }
	else if (ItemAssetName.Contains(TEXT("TestFurniture"))) { PrimaryColor = FColor(140, 95, 55, 255); AccentColor = FColor(220, 180, 130, 255); ShapeType = 7; }
	else if (ItemAssetName.Contains(TEXT("ExternalSword"))) { PrimaryColor = FColor(185, 205, 235, 255); AccentColor = FColor(255, 215, 90, 255); ShapeType = 4; }

	const int32 Size = 64;
	Tex->Source.Init(Size, Size, 1, 1, TSF_BGRA8);
	Tex->SRGB = true;
	Tex->MipGenSettings = TMGS_NoMipmaps;
	Tex->CompressionSettings = TC_EditorIcon;
	Tex->Filter = TF_Bilinear;

	uint8* MipData = Tex->Source.LockMip(0);
	if (MipData)
	{
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const float NX = (static_cast<float>(X) - 31.5f) / 31.5f;
				const float NY = (static_cast<float>(Y) - 31.5f) / 31.5f;
				const float Dist = FMath::Sqrt(NX * NX + NY * NY);

				FColor Pixel(18, 22, 30, 245);
				// Outer border
				if (X < 3 || X >= Size - 3 || Y < 3 || Y >= Size - 3)
				{
					Pixel = FColor(PrimaryColor.R / 2, PrimaryColor.G / 2, PrimaryColor.B / 2, 255);
				}
				else
				{
					bool bInShape = false;
					bool bInHighlight = false;
					if (ShapeType == 0 || ShapeType == 1)
					{
						const float Radius = (ShapeType == 1) ? 0.62f : 0.48f;
						const float BellyDist = FMath::Sqrt(NX * NX + (NY - 0.18f) * (NY - 0.18f));
						const bool bNeck = (FMath::Abs(NX) < 0.16f && NY >= -0.62f && NY <= -0.10f);
						const bool bRim = (FMath::Abs(NX) < 0.24f && NY >= -0.72f && NY < -0.58f);
						bInShape = (BellyDist <= Radius) || bNeck || bRim;
						bInHighlight = bRim || (BellyDist <= Radius * 0.45f && NX < 0.f && NY < 0.25f);
					}
					else if (ShapeType == 2)
					{
						const float Manhattan = FMath::Abs(NX) * 1.2f + FMath::Abs(NY);
						bInShape = (Manhattan <= 0.72f);
						bInHighlight = (Manhattan <= 0.32f);
					}
					else if (ShapeType == 3)
					{
						const float Angle = FMath::Atan2(NY, NX);
						const float Petal = 0.52f + 0.18f * FMath::Cos(Angle * 6.0f);
						bInShape = (Dist <= Petal);
						bInHighlight = (Dist <= 0.24f);
					}
					else if (ShapeType == 4)
					{
						const float Diag = FMath::Abs(NX + NY) * 0.707f;
						const float Cross = FMath::Abs(NX - NY) * 0.707f;
						const bool bBlade = (Diag <= 0.13f && Cross <= 0.72f);
						const bool bGuard = (Cross >= 0.22f && Cross <= 0.34f && Diag <= 0.36f);
						bInShape = bBlade || bGuard;
						bInHighlight = (Diag <= 0.05f && Cross <= 0.65f) || bGuard;
					}
					else if (ShapeType == 5)
					{
						const bool bCanBody = (FMath::Abs(NX - 0.05f) <= 0.36f && NY >= -0.20f && NY <= 0.55f);
						const bool bSpout = (NX < -0.15f && NX >= -0.68f && FMath::Abs(NY + 0.15f - (NX + 0.3f) * 0.6f) <= 0.11f);
						const bool bHandle = (NX > 0.35f && NX <= 0.62f && FMath::Abs(NY - 0.15f) <= 0.28f);
						bInShape = bCanBody || bSpout || bHandle;
						bInHighlight = bSpout || (bCanBody && NY < 0.0f);
					}
					else if (ShapeType == 6)
					{
						const bool bStick = (FMath::Abs(NX) <= 0.12f && NY >= -0.10f && NY <= 0.70f);
						const float FlameDist = FMath::Sqrt(NX * NX * 1.8f + (NY + 0.35f) * (NY + 0.35f));
						bInShape = bStick || (FlameDist <= 0.42f);
						bInHighlight = (FlameDist <= 0.24f);
					}
					else
					{
						bInShape = (FMath::Abs(NX) <= 0.58f && FMath::Abs(NY) <= 0.52f);
						bInHighlight = (FMath::Abs(NX) <= 0.42f && FMath::Abs(NY + 0.15f) <= 0.12f);
					}

					if (bInHighlight) Pixel = AccentColor;
					else if (bInShape) Pixel = PrimaryColor;
				}

				const int32 Idx = (Y * Size + X) * 4;
				MipData[Idx + 0] = Pixel.B;
				MipData[Idx + 1] = Pixel.G;
				MipData[Idx + 2] = Pixel.R;
				MipData[Idx + 3] = Pixel.A;
			}
		}
	}
	Tex->Source.UnlockMip(0);
	Tex->UpdateResource();
	SaveAssetToPackage(Package, Tex, PackagePath, true);
	return Tex;
}

UNI_ItemDefinition* CreateOrGetItemDefinition(const FString& AssetName, const FString& SubDir = TEXT("Data"))
{
	const FString PackagePath = FString::Printf(TEXT("/NormalInventory/NormalInventoryLevel/%s/%s"), *SubDir, *AssetName);
	UPackage* Package = CreatePackage(*PackagePath);
	if (!Package) return nullptr;
	Package->FullyLoad();

	UNI_ItemDefinition* ItemDef = FindObject<UNI_ItemDefinition>(Package, *AssetName);
	if (!ItemDef)
	{
		ItemDef = NewObject<UNI_ItemDefinition>(Package, FName(*AssetName), RF_Public | RF_Standalone);
	}
	else
	{
		ItemDef->GetDefaultFragments().Empty();
	}
	return ItemDef;
}

bool SaveItemDefinitionPackage(UNI_ItemDefinition* ItemDef, const FString& AssetName, const FString& SubDir = TEXT("Data"), bool bForceOverwrite = true)
{
	if (!ItemDef) return false;
	UPackage* Package = ItemDef->GetPackage();
	if (!Package) return false;

	if (AssetName != TEXT("DA_Demo_NoIconItem"))
	{
		if (UTexture2D* IconTex = CreateOrGetProceduralDemoIconTexture(AssetName))
		{
			if (FProperty* IconProp = UNI_ItemDefinition::StaticClass()->FindPropertyByName(TEXT("Icon")))
			{
				if (TSoftObjectPtr<UTexture2D>* IconPtr = IconProp->ContainerPtrToValuePtr<TSoftObjectPtr<UTexture2D>>(ItemDef))
				{
					*IconPtr = TSoftObjectPtr<UTexture2D>(IconTex);
				}
			}

			bool bHasImageFrag = false;
			for (TInstancedStruct<FNI_ItemFragment>& Frag : ItemDef->GetDefaultFragments())
			{
				if (FNI_ImageFragment* ImgFrag = Frag.GetMutablePtr<FNI_ImageFragment>())
				{
					ImgFrag->SetFragmentTag(FragmentTags::ImageFragment.GetTag());
					ImgFrag->SetIcon(TSoftObjectPtr<UTexture2D>(IconTex));
					bHasImageFrag = true;
					break;
				}
			}
			if (!bHasImageFrag)
			{
				FNI_ImageFragment ImgFrag;
				ImgFrag.SetFragmentTag(FragmentTags::ImageFragment.GetTag());
				ImgFrag.SetIcon(TSoftObjectPtr<UTexture2D>(IconTex));
				ItemDef->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_ImageFragment>(ImgFrag));
			}
		}
	}
	else
	{
		if (FProperty* IconProp = UNI_ItemDefinition::StaticClass()->FindPropertyByName(TEXT("Icon")))
		{
			if (TSoftObjectPtr<UTexture2D>* IconPtr = IconProp->ContainerPtrToValuePtr<TSoftObjectPtr<UTexture2D>>(ItemDef))
			{
				IconPtr->Reset();
			}
		}
	}

	const FString PackagePath = FString::Printf(TEXT("/NormalInventory/NormalInventoryLevel/%s/%s"), *SubDir, *AssetName);
	return SaveAssetToPackage(Package, ItemDef, PackagePath, bForceOverwrite);
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_DemoLevelSetupItemDefinitionsTest,
	"NormalInventoryTools.DemoLevel.SetupItemDefinitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::Disabled)

bool FNI_DemoLevelSetupItemDefinitionsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 01. DA_Demo_RedPotion_S
	{
		const FString AssetName = TEXT("DA_Demo_RedPotion_S");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_RedPotion_S object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Consumables::Potions::Red::Small.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Consumable;
		Defaults.MaxStackSize = 20;
		Defaults.BuyPrice = 50;
		Defaults.SellPrice = 25;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("小型生命药水"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_TextFragment FlavorFrag;
		FlavorFrag.SetFragmentTag(FragmentTags::FlavorTextFragment.GetTag());
		FlavorFrag.SetText(INVTEXT("充盈着微型生命能量的药剂，可快速恢复生命，亦可作为战术喷水壶的充能弹药。"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(FlavorFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(50);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(25);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(20);
		StackFrag.SetStackCount(1);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		FNI_ConsumableFragment ConsumableFrag;
		ConsumableFrag.SetFragmentTag(FragmentTags::ConsumableFragment.GetTag());
		FNI_GameplayEventConsumeModifier EventMod;
		EventMod.EventTag = GameplayEvent::Potion::Heal.GetTag();
		EventMod.EventMagnitude = 25.0f;
		EventMod.SetValue(25.0f);
		EventMod.SetLabelText(INVTEXT("治疗量"));
		AddModifierToConsumable(ConsumableFrag, EventMod);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_ConsumableFragment>(ConsumableFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_RedPotion_S saved successfully"), bSaved);
	}

	// 02. DA_Demo_RedPotion_L
	{
		const FString AssetName = TEXT("DA_Demo_RedPotion_L");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_RedPotion_L object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Consumables::Potions::Red::Large.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Consumable;
		Defaults.MaxStackSize = 5;
		Defaults.BuyPrice = 150;
		Defaults.SellPrice = 75;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Sphere.Sphere")));
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("大型金钱药袋"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(150);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(75);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(5);
		StackFrag.SetStackCount(1);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		FNI_ConsumableFragment ConsumableFrag;
		ConsumableFrag.SetFragmentTag(FragmentTags::ConsumableFragment.GetTag());
		FNI_MoneyConsumeModifier MoneyMod;
		MoneyMod.SetValue(100.0f);
		MoneyMod.SetLabelText(INVTEXT("金币增加"));
		AddModifierToConsumable(ConsumableFrag, MoneyMod);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_ConsumableFragment>(ConsumableFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_RedPotion_L saved successfully"), bSaved);
	}

	// 03. DA_Demo_BluePotion_S
	{
		const FString AssetName = TEXT("DA_Demo_BluePotion_S");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_BluePotion_S object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Consumables::Potions::Blue::Small.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Consumable;
		Defaults.MaxStackSize = 10;
		Defaults.BuyPrice = 80;
		Defaults.SellPrice = 40;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("背包扩容秘药"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(80);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(40);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(10);
		StackFrag.SetStackCount(1);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		FNI_ConsumableFragment ConsumableFrag;
		ConsumableFrag.SetFragmentTag(FragmentTags::ConsumableFragment.GetTag());
		FNI_InventorySlotConsumeModifier SlotMod;
		SlotMod.SetValue(5.0f);
		SlotMod.SetLabelText(INVTEXT("背包扩容"));
		AddModifierToConsumable(ConsumableFrag, SlotMod);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_ConsumableFragment>(ConsumableFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_BluePotion_S saved successfully"), bSaved);
	}

	// 04. DA_Demo_BluePotion_L
	{
		const FString AssetName = TEXT("DA_Demo_BluePotion_L");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_BluePotion_L object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Consumables::Potions::Blue::Large.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Consumable;
		Defaults.MaxStackSize = 10;
		Defaults.BuyPrice = 120;
		Defaults.SellPrice = 60;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("快捷栏扩容秘药"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(120);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(60);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(10);
		StackFrag.SetStackCount(1);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		FNI_ConsumableFragment ConsumableFrag;
		ConsumableFrag.SetFragmentTag(FragmentTags::ConsumableFragment.GetTag());
		FNI_HotbarSlotConsumeModifier HotbarMod;
		HotbarMod.SetValue(1.0f);
		HotbarMod.SetLabelText(INVTEXT("快捷栏扩容"));
		AddModifierToConsumable(ConsumableFrag, HotbarMod);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_ConsumableFragment>(ConsumableFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_BluePotion_L saved successfully"), bSaved);
	}

	// 05. DA_Demo_ShrinkPotion
	{
		const FString AssetName = TEXT("DA_Demo_ShrinkPotion");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_ShrinkPotion object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Consumables::Potions::Shrink.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Consumable;
		Defaults.MaxStackSize = 10;
		Defaults.BuyPrice = 40;
		Defaults.SellPrice = 20;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cone.Cone")));
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("背包缩容药水"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(40);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(20);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(10);
		StackFrag.SetStackCount(1);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		FNI_ConsumableFragment ConsumableFrag;
		ConsumableFrag.SetFragmentTag(FragmentTags::ConsumableFragment.GetTag());
		FNI_InventorySlotConsumeModifier SlotMod;
		SlotMod.SetValue(-5.0f);
		SlotMod.SetLabelText(INVTEXT("背包缩容"));
		AddModifierToConsumable(ConsumableFrag, SlotMod);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_ConsumableFragment>(ConsumableFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_ShrinkPotion saved successfully"), bSaved);
	}

	// 06. DA_Demo_Seed
	{
		const FString AssetName = TEXT("DA_Demo_Seed");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_Seed object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Materials::Seed.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Craftable;
		Defaults.MaxStackSize = 99;
		Defaults.BuyPrice = 10;
		Defaults.SellPrice = 5;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Sphere.Sphere")));
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("普通种子"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(10);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(5);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(99);
		StackFrag.SetStackCount(1);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_Seed saved successfully"), bSaved);
	}

	// 07. DA_Demo_FireFernFruit
	{
		const FString AssetName = TEXT("DA_Demo_FireFernFruit");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_FireFernFruit object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Craftables::FireFernFruit.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Craftable;
		Defaults.MaxStackSize = 10;
		Defaults.BuyPrice = 100;
		Defaults.SellPrice = 50;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Sphere.Sphere")));
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("火蕨果(随机词条)"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(100);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(50);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(10);
		StackFrag.SetStackCount(1);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		FNI_LabeledNumberFragment StatFrag;
		StatFrag.SetFragmentTag(FragmentTags::PrimaryStatFragment.GetTag());
		StatFrag.SetValueAndLabel(10.0f, INVTEXT("火属性威力"));
		StatFrag.SetRange(10.0f, 50.0f);
		StatFrag.SetRandomizeOnManifest(true);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_LabeledNumberFragment>(StatFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_FireFernFruit saved successfully"), bSaved);
	}

	// 08. DA_Demo_LuminDaisy
	{
		const FString AssetName = TEXT("DA_Demo_LuminDaisy");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_LuminDaisy object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Craftables::LuminDaisy.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Craftable;
		Defaults.MaxStackSize = 10;
		Defaults.BuyPrice = 200;
		Defaults.SellPrice = 100;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/NormalInventory/Art/Meshes/SM_FlowersPlant_01.SM_FlowersPlant_01")));
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("流光雏菊"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(200);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(100);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(10);
		StackFrag.SetStackCount(1);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		FNI_AssociatedDataAssetsFragment AssocFrag;
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_AssociatedDataAssetsFragment>(AssocFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_LuminDaisy saved successfully"), bSaved);
	}

	// 09. DA_Demo_ScorchWeapon
	{
		const FString AssetName = TEXT("DA_Demo_ScorchWeapon");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_ScorchWeapon object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Craftables::ScorchPetalBlossom.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Craftable;
		Defaults.MaxStackSize = 1;
		Defaults.BuyPrice = 500;
		Defaults.SellPrice = 250;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Defaults.HandStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Defaults.AttachSocket = TEXT("hand_rSocket");
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("炽焰之刃"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(500);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(250);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_DurabilityFragment DurFrag;
		DurFrag.SetFragmentTag(FragmentTags::DurabilityFragment.GetTag());
		DurFrag.SetConsumptionMode(ENI_DurabilityConsumptionMode::Manual);
		DurFrag.SetMaxDurability(100.0f);
		DurFrag.SetCurrentDurability(100.0f);
		DurFrag.SetRemoveWhenDepleted(true);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(DurFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_ScorchWeapon saved successfully"), bSaved);
	}

	// 10. DA_Demo_WateringCan
	{
		const FString AssetName = TEXT("DA_Demo_WateringCan");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_WateringCan object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Tools::WateringCan.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Craftable;
		Defaults.MaxStackSize = 1;
		Defaults.BuyPrice = 300;
		Defaults.SellPrice = 150;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
		Defaults.HandSkeletalMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube")));
		Defaults.AttachSocket = TEXT("hand_rSocket");
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("战术喷水壶"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(300);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(150);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_DurabilityFragment DurFrag;
		DurFrag.SetFragmentTag(FragmentTags::DurabilityFragment.GetTag());
		DurFrag.SetConsumptionMode(ENI_DurabilityConsumptionMode::PerUse);
		DurFrag.SetMaxDurability(50.0f);
		DurFrag.SetCurrentDurability(50.0f);
		DurFrag.SetDurabilityPerUse(5.0f);
		DurFrag.SetRemoveWhenDepleted(false);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(DurFrag));

		FNI_MagazineFragment MagFrag;
		MagFrag.SetFragmentTag(FragmentTags::MagazineFragment.GetTag());
		MagFrag.SetAmmoItemTag(GameItems::Consumables::Potions::Red::Small.GetTag());
		MagFrag.SetMagazineCapacity(6);
		MagFrag.SetRoundsInMagazine(2);
		MagFrag.SetRoundsPerUse(1);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_MagazineFragment>(MagFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_WateringCan saved successfully"), bSaved);
	}

	// 11. DA_Demo_Torch
	{
		const FString AssetName = TEXT("DA_Demo_Torch");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_Torch object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Tools::Torch.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Craftable;
		Defaults.MaxStackSize = 1;
		Defaults.BuyPrice = 80;
		Defaults.SellPrice = 30;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
		Defaults.AttachSocket = TEXT("hand_rSocket");
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Defaults.EquippedActorClass = TSoftClassPtr<AActor>(FSoftObjectPath(TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_EquippedTorchActor.BP_NI_Demo_EquippedTorchActor_C")));
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("永恒火把"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(80);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(30);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_DurabilityFragment DurFrag;
		DurFrag.SetFragmentTag(FragmentTags::DurabilityFragment.GetTag());
		DurFrag.SetConsumptionMode(ENI_DurabilityConsumptionMode::OverTime);
		DurFrag.SetMaxDurability(60.0f);
		DurFrag.SetCurrentDurability(60.0f);
		DurFrag.SetDurabilityPerSecond(2.0f);
		DurFrag.SetRemoveWhenDepleted(false);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(DurFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_Torch saved successfully"), bSaved);
	}

	// 12. DA_Demo_QuestRelic
	{
		const FString AssetName = TEXT("DA_Demo_QuestRelic");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_QuestRelic object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Quest::Relic.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::None;
		Defaults.MaxStackSize = 1;
		Defaults.BuyPrice = 0;
		Defaults.SellPrice = 0;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/NormalInventory/Art/Meshes/SM_Clock.SM_Clock")));
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("古代任务圣物(非卖品)"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_QuestRelic saved successfully"), bSaved);
	}

	// 13. DA_Demo_BuyOnlyCoupon
	{
		const FString AssetName = TEXT("DA_Demo_BuyOnlyCoupon");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_BuyOnlyCoupon object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Consumables::BuyOnly.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Consumable;
		Defaults.MaxStackSize = 10;
		Defaults.BuyPrice = 100;
		Defaults.SellPrice = 0;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("单向礼券(仅可买不可卖)"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(100);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(10);
		StackFrag.SetStackCount(1);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_BuyOnlyCoupon saved successfully"), bSaved);
	}

	// 14. DA_Demo_SellOnlyGold
	{
		const FString AssetName = TEXT("DA_Demo_SellOnlyGold");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_SellOnlyGold object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Materials::SellOnlyGold.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Craftable;
		Defaults.MaxStackSize = 10;
		Defaults.BuyPrice = 0;
		Defaults.SellPrice = 200;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("纯金金条(仅可卖不可买)"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(200);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(10);
		StackFrag.SetStackCount(1);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_SellOnlyGold saved successfully"), bSaved);
	}

	// 15. DA_Demo_ContainerBag
	{
		const FString AssetName = TEXT("DA_Demo_ContainerBag");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_ContainerBag object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Container.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Craftable;
		Defaults.MaxStackSize = 1;
		Defaults.BuyPrice = 400;
		Defaults.SellPrice = 200;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("空间折叠袋(容器物品)"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(400);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(200);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_ContainerFragment ContainerFrag;
		ContainerFrag.SetSlotCount(6);
		ContainerFrag.SetGridColumns(3);
		ContainerFrag.SetAllowNestedContainers(false);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_ContainerFragment>(ContainerFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_ContainerBag saved successfully"), bSaved);
	}

	// 16. DA_Demo_TestFurniture
	{
		const FString AssetName = TEXT("DA_Demo_TestFurniture");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_TestFurniture object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::BuildAsset::TestFurniture.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::BuildAsset;
		Defaults.MaxStackSize = 10;
		Defaults.BuyPrice = 60;
		Defaults.SellPrice = 30;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Defaults.HandStaticMesh = nullptr;
		Defaults.PickupActorClass = nullptr;
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("测试家具"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(60);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(30);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(10);
		StackFrag.SetStackCount(1);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_TestFurniture saved successfully"), bSaved);
	}

	// 17. DA_Demo_NoIconItem
	{
		const FString AssetName = TEXT("DA_Demo_NoIconItem");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_NoIconItem object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::BuildAsset::TestPlant.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::BuildAsset;
		Defaults.MaxStackSize = 5;
		Defaults.BuyPrice = 20;
		Defaults.SellPrice = 10;
		Defaults.Icon = nullptr;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cone.Cone")));
		Defaults.HandStaticMesh = nullptr;
		Defaults.PickupActorClass = nullptr;
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("无图标测试植物"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(20);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(10);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(5);
		StackFrag.SetStackCount(1);
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_NoIconItem saved successfully"), bSaved);
	}

	// 18. DA_Demo_ExternalSword
	{
		const FString AssetName = TEXT("DA_Demo_ExternalSword");
		UNI_ItemDefinition* Def = CreateOrGetItemDefinition(AssetName);
		TestNotNull(TEXT("DA_Demo_ExternalSword object"), Def);
		if (!Def) return false;

		FNI_ItemDefinitionEditorDefaults Defaults;
		Defaults.ItemTag = GameItems::Weapons::ExternalSword.GetTag();
		Defaults.ItemCategory = ENI_ItemCategory::Craftable;
		Defaults.MaxStackSize = 1;
		Defaults.BuyPrice = 600;
		Defaults.SellPrice = 300;
		Defaults.WorldStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Defaults.HandStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Defaults.AttachSocket = TEXT("hand_rSocket");
		Defaults.PickupActorClass = TSoftClassPtr<ANI_ItemBaseActor>(ANI_ItemBaseActor::StaticClass());
		Def->ApplyEditorDefaults(Defaults);

		FNI_TextFragment NameFrag;
		NameFrag.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
		NameFrag.SetText(INVTEXT("外部托管大剑"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NameFrag));

		FNI_PriceFragment BuyPriceFrag;
		BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPriceFrag.SetPrice(600);
		BuyPriceFrag.SetLabelText(INVTEXT("购买价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));

		FNI_PriceFragment SellPriceFrag;
		SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPriceFrag.SetPrice(300);
		SellPriceFrag.SetLabelText(INVTEXT("出售价格"));
		Def->GetDefaultFragments().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));

		const bool bSaved = SaveItemDefinitionPackage(Def, AssetName);
		TestTrue(TEXT("DA_Demo_ExternalSword saved successfully"), bSaved);
	}

	// Verify all 18 files exist on disk and BuildManifest succeeds
	const TCHAR* ExpectedAssets[] = {
		TEXT("DA_Demo_RedPotion_S"),
		TEXT("DA_Demo_RedPotion_L"),
		TEXT("DA_Demo_BluePotion_S"),
		TEXT("DA_Demo_BluePotion_L"),
		TEXT("DA_Demo_ShrinkPotion"),
		TEXT("DA_Demo_Seed"),
		TEXT("DA_Demo_FireFernFruit"),
		TEXT("DA_Demo_LuminDaisy"),
		TEXT("DA_Demo_ScorchWeapon"),
		TEXT("DA_Demo_WateringCan"),
		TEXT("DA_Demo_Torch"),
		TEXT("DA_Demo_QuestRelic"),
		TEXT("DA_Demo_BuyOnlyCoupon"),
		TEXT("DA_Demo_SellOnlyGold"),
		TEXT("DA_Demo_ContainerBag"),
		TEXT("DA_Demo_TestFurniture"),
		TEXT("DA_Demo_NoIconItem"),
		TEXT("DA_Demo_ExternalSword"),
	};

	for (const TCHAR* AssetName : ExpectedAssets)
	{
		const FString PackagePath = FString::Printf(TEXT("/NormalInventory/NormalInventoryLevel/Data/%s"), AssetName);
		const FString DiskPath = FPackageName::LongPackageNameToFilename(PackagePath, FPackageName::GetAssetPackageExtension());
		TestTrue(FString::Printf(TEXT("Asset file exists on disk: %s"), AssetName), IFileManager::Get().FileExists(*DiskPath));

		UNI_ItemDefinition* LoadedDef = LoadObject<UNI_ItemDefinition>(nullptr, *FString::Printf(TEXT("%s.%s"), *PackagePath, AssetName));
		TestNotNull(FString::Printf(TEXT("Loaded ItemDefinition: %s"), AssetName), LoadedDef);
		if (LoadedDef)
		{
			const FNI_ItemManifest Manifest = LoadedDef->BuildManifest();
			TestTrue(FString::Printf(TEXT("%s Manifest has valid InstanceId"), AssetName), Manifest.GetInstanceId().IsValid());
			TestEqual(FString::Printf(TEXT("%s Manifest ItemTag matches Definition"), AssetName), Manifest.GetItemTypeTag(), LoadedDef->GetItemTag());
			if (FString(AssetName) == TEXT("DA_Demo_NoIconItem"))
			{
				TestTrue(TEXT("DA_Demo_NoIconItem has null Icon as required by Zone B"), LoadedDef->GetIcon().IsNull());
			}
			else
			{
				TestFalse(FString::Printf(TEXT("%s has valid Icon soft reference"), AssetName), LoadedDef->GetIcon().IsNull());
				TestNotNull(FString::Printf(TEXT("%s Manifest has FNI_ImageFragment"), AssetName), Manifest.GetFragment<FNI_ImageFragment>());
			}
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_DemoLevelSetupBlueprintsTest,
	"NormalInventoryTools.DemoLevel.SetupBlueprints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::Disabled)

bool FNI_DemoLevelSetupBlueprintsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. WBP_NI_Demo_Signboard
	{
		const FString PackagePath = TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_Signboard");
		UPackage* Package = CreatePackage(*PackagePath);
		TestNotNull(TEXT("WBP_NI_Demo_Signboard package created"), Package);
		if (!Package) return false;
		Package->FullyLoad();

		UWidgetBlueprint* WBP = FindObject<UWidgetBlueprint>(Package, TEXT("WBP_NI_Demo_Signboard"));
		if (!WBP)
		{
			WBP = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
				UNI_DemoSignboardWidget::StaticClass(),
				Package,
				TEXT("WBP_NI_Demo_Signboard"),
				BPTYPE_Normal,
				UWidgetBlueprint::StaticClass(),
				UWidgetBlueprintGeneratedClass::StaticClass()));
		}
		TestNotNull(TEXT("WBP_NI_Demo_Signboard blueprint created"), WBP);
		if (!WBP) return false;

		if (!WBP->WidgetTree) WBP->WidgetTree = NewObject<UWidgetTree>(WBP, TEXT("WidgetTree"));

		UBorder* Border_Accent = WBP->WidgetTree->FindWidget<UBorder>(TEXT("Border_Accent"));
		if (!Border_Accent)
		{
			Border_Accent = WBP->WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_Accent"));
			Border_Accent->bIsVariable = true;
			WBP->WidgetTree->RootWidget = Border_Accent;
		}

		UVerticalBox* VB_Content = WBP->WidgetTree->FindWidget<UVerticalBox>(TEXT("VB_Content"));
		if (!VB_Content)
		{
			VB_Content = WBP->WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("VB_Content"));
			VB_Content->bIsVariable = true;
			Border_Accent->AddChild(VB_Content);
		}

		const FName TextNames[] = {
			TEXT("Text_ZoneTitle"),
			TEXT("Text_PlayerSteps"),
			TEXT("Text_ExpectedResult"),
			TEXT("Text_QACheckpoint")
		};
		for (const FName& TextName : TextNames)
		{
			UTextBlock* TextBlock = WBP->WidgetTree->FindWidget<UTextBlock>(TextName);
			if (!TextBlock)
			{
				TextBlock = WBP->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TextName);
				TextBlock->bIsVariable = true;
				TextBlock->SetText(FText::FromName(TextName));
				TextBlock->SetAutoWrapText(true);
				if (UVerticalBoxSlot* VBSlot = Cast<UVerticalBoxSlot>(VB_Content->AddChild(TextBlock)))
				{
					VBSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 12.0f));
				}
			}
			else
			{
				TextBlock->SetAutoWrapText(true);
			}
		}

		ClearAllBlueprintGraphNodes(WBP);
		FKismetEditorUtilities::CompileBlueprint(WBP);

		const bool bSaved = SaveAssetToPackage(Package, WBP, PackagePath);
		TestTrue(TEXT("WBP_NI_Demo_Signboard saved successfully"), bSaved);
	}

	// 2. WBP_NI_Demo_ControlCenter
	{
		const FString PackagePath = TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_ControlCenter");
		UPackage* Package = CreatePackage(*PackagePath);
		TestNotNull(TEXT("WBP_NI_Demo_ControlCenter package created"), Package);
		if (!Package) return false;
		Package->FullyLoad();

		UWidgetBlueprint* WBP = FindObject<UWidgetBlueprint>(Package, TEXT("WBP_NI_Demo_ControlCenter"));
		if (!WBP)
		{
			WBP = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
				UNI_DemoControlCenterWidget::StaticClass(),
				Package,
				TEXT("WBP_NI_Demo_ControlCenter"),
				BPTYPE_Normal,
				UWidgetBlueprint::StaticClass(),
				UWidgetBlueprintGeneratedClass::StaticClass()));
		}
		TestNotNull(TEXT("WBP_NI_Demo_ControlCenter blueprint created"), WBP);
		if (!WBP) return false;

		if (!WBP->WidgetTree) WBP->WidgetTree = NewObject<UWidgetTree>(WBP, TEXT("WidgetTree"));
		WBP->bCanCallInitializedWithoutPlayerContext = true;

		UCanvasPanel* RootCanvas = Cast<UCanvasPanel>(WBP->WidgetTree->RootWidget);
		if (!RootCanvas)
		{
			RootCanvas = WBP->WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
			WBP->WidgetTree->RootWidget = RootCanvas;
		}
		else
		{
			RootCanvas->ClearChildren();
			WBP->WidgetVariableNameToGuidMap.Empty();
		}

		auto AddCanvasBackdrop = [&](const FName& Name, const FVector2D& Pos, const FVector2D& Size, const FLinearColor& Color)
		{
			UBorder* Bg = WBP->WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), Name);
			Bg->SetBrushColor(Color);
			Bg->SetVisibility(ESlateVisibility::HitTestInvisible);
			RootCanvas->AddChild(Bg);
			if (UCanvasPanelSlot* BgSlot = Cast<UCanvasPanelSlot>(Bg->Slot))
			{
				BgSlot->SetPosition(Pos);
				BgSlot->SetSize(Size);
			}
		};

		AddCanvasBackdrop(TEXT("Border_FullScreenBg"), FVector2D(0.f, 0.f), FVector2D(1920.f, 1080.f), FLinearColor(0.015f, 0.02f, 0.035f, 0.90f));
		AddCanvasBackdrop(TEXT("Border_TopBarBg"), FVector2D(0.f, 0.f), FVector2D(1920.f, 70.f), FLinearColor(0.04f, 0.06f, 0.10f, 0.96f));
		AddCanvasBackdrop(TEXT("Border_LeftPanelBg"), FVector2D(8.f, 78.f), FVector2D(354.f, 984.f), FLinearColor(0.035f, 0.05f, 0.085f, 0.94f));
		AddCanvasBackdrop(TEXT("Border_CenterPanelBg"), FVector2D(368.f, 78.f), FVector2D(1084.f, 984.f), FLinearColor(0.03f, 0.045f, 0.075f, 0.94f));
		AddCanvasBackdrop(TEXT("Border_RightPanelBg"), FVector2D(1458.f, 78.f), FVector2D(454.f, 984.f), FLinearColor(0.035f, 0.05f, 0.085f, 0.94f));

		// 1. Top Bar Panel (Horizontal)
		UScrollBox* Panel_TopBar = WBP->WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("Panel_TopBar"));
		Panel_TopBar->SetOrientation(EOrientation::Orient_Horizontal);
		RootCanvas->AddChild(Panel_TopBar);
		if (UCanvasPanelSlot* TopSlot = Cast<UCanvasPanelSlot>(Panel_TopBar->Slot))
		{
			TopSlot->SetPosition(FVector2D(12.f, 10.f));
			TopSlot->SetSize(FVector2D(1896.f, 52.f));
		}

		// 2. Left Panel (Vertical)
		UScrollBox* Panel_Left = WBP->WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("Panel_Left"));
		Panel_Left->SetOrientation(EOrientation::Orient_Vertical);
		RootCanvas->AddChild(Panel_Left);
		if (UCanvasPanelSlot* LeftSlot = Cast<UCanvasPanelSlot>(Panel_Left->Slot))
		{
			LeftSlot->SetPosition(FVector2D(16.f, 86.f));
			LeftSlot->SetSize(FVector2D(338.f, 968.f));
		}

		// 3. Center Panel (Vertical container for Tab Buttons Bar + Switcher_Tabs)
		UVerticalBox* Panel_Center = WBP->WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Panel_Center"));
		RootCanvas->AddChild(Panel_Center);
		if (UCanvasPanelSlot* CenterSlot = Cast<UCanvasPanelSlot>(Panel_Center->Slot))
		{
			CenterSlot->SetPosition(FVector2D(378.f, 86.f));
			CenterSlot->SetSize(FVector2D(1064.f, 968.f));
		}

		// 3a. Tab Buttons Bar inside Center Panel
		UScrollBox* Bar_Tabs = WBP->WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("Bar_Tabs"));
		Bar_Tabs->SetOrientation(EOrientation::Orient_Horizontal);
		Panel_Center->AddChild(Bar_Tabs);

		// 3b. Switcher_Tabs inside Center Panel
		UWidgetSwitcher* Switcher_Tabs = WBP->WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(), TEXT("Switcher_Tabs"));
		Switcher_Tabs->bIsVariable = true;
		if (UVerticalBoxSlot* SwitcherVBSlot = Panel_Center->AddChildToVerticalBox(Switcher_Tabs))
		{
			FSlateChildSize FillSize;
			FillSize.SizeRule = ESlateSizeRule::Fill;
			FillSize.Value = 1.0f;
			SwitcherVBSlot->SetSize(FillSize);
			SwitcherVBSlot->SetPadding(FMargin(0.0f, 8.0f, 0.0f, 0.0f));
		}

		// 3c. Six child panels inside Switcher_Tabs (Indices 0..5)
		UScrollBox* Panel_Tab_Spawner = WBP->WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("Panel_Tab_Spawner"));
		Switcher_Tabs->AddChild(Panel_Tab_Spawner); // Index 0

		UScrollBox* Panel_Tab_Capacity = WBP->WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("Panel_Tab_Capacity"));
		Switcher_Tabs->AddChild(Panel_Tab_Capacity); // Index 1

		UScrollBox* Panel_Tab_Durability = WBP->WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("Panel_Tab_Durability"));
		Switcher_Tabs->AddChild(Panel_Tab_Durability); // Index 2

		UScrollBox* Panel_Tab_MultiInv = WBP->WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("Panel_Tab_MultiInv"));
		Switcher_Tabs->AddChild(Panel_Tab_MultiInv); // Index 3

		UScrollBox* Panel_Tab_ShopSecurity = WBP->WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("Panel_Tab_ShopSecurity"));
		Switcher_Tabs->AddChild(Panel_Tab_ShopSecurity); // Index 4

		UScrollBox* Panel_Tab_SaveNet = WBP->WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("Panel_Tab_SaveNet"));
		Switcher_Tabs->AddChild(Panel_Tab_SaveNet); // Index 5

		// 4. Right Panel (Vertical)
		UVerticalBox* Panel_Right = WBP->WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Panel_Right"));
		RootCanvas->AddChild(Panel_Right);
		if (UCanvasPanelSlot* RightSlot = Cast<UCanvasPanelSlot>(Panel_Right->Slot))
		{
			RightSlot->SetPosition(FVector2D(1466.f, 86.f));
			RightSlot->SetSize(FVector2D(438.f, 968.f));
		}

		// 4a. ScrollBox_AuditLog inside Panel_Right
		UScrollBox* ScrollBox_AuditLog = WBP->WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("ScrollBox_AuditLog"));
		ScrollBox_AuditLog->bIsVariable = true;

		// 5. ScrollBox_LostAndFound inside Panel_Tab_SaveNet (Tab 5)
		UScrollBox* ScrollBox_LostAndFound = WBP->WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("ScrollBox_LostAndFound"));
		ScrollBox_LostAndFound->bIsVariable = true;

		// Build explicit routing map for all 107 remaining BindWidgets
		TMap<FName, UPanelWidget*> PanelRoutingMap;

		const FName TopBarNames[] = {
			TEXT("Text_FPS"), TEXT("Text_NetMode"),
			TEXT("Btn_Teleport_Spawn"), TEXT("Btn_Teleport_ZoneA"), TEXT("Btn_Teleport_ZoneB"),
			TEXT("Btn_Teleport_ZoneC"), TEXT("Btn_Teleport_ZoneD"), TEXT("Btn_Teleport_ZoneE"),
			TEXT("Btn_Teleport_ZoneF"), TEXT("Btn_Teleport_ZoneG"), TEXT("Btn_Teleport_ZoneH"),
			TEXT("Btn_Close")
		};
		for (const FName& N : TopBarNames) PanelRoutingMap.Add(N, Panel_TopBar);

		const FName LeftPanelNames[] = {
			TEXT("Text_PlayerMoney"), TEXT("Btn_AddMoney100"), TEXT("Btn_SubMoney100"),
			TEXT("Text_SlotCount"), TEXT("Text_HotbarCount"), TEXT("Text_SelectedHotbar"),
			TEXT("Text_HeldItemTag"), TEXT("Text_MainHandItem"), TEXT("Text_OffHandItem"),
			TEXT("Text_LightweightCount"), TEXT("Text_LostAndFoundCount"),
			TEXT("Btn_ClearInventory"), TEXT("Btn_FillInventory")
		};
		for (const FName& N : LeftPanelNames) PanelRoutingMap.Add(N, Panel_Left);

		const FName TabButtonNames[] = {
			TEXT("Btn_Tab_Spawner"), TEXT("Btn_Tab_Capacity"), TEXT("Btn_Tab_Durability"),
			TEXT("Btn_Tab_MultiInv"), TEXT("Btn_Tab_ShopSecurity"), TEXT("Btn_Tab_SaveNet")
		};
		for (const FName& N : TabButtonNames) PanelRoutingMap.Add(N, Bar_Tabs);

		const FName Tab0Names[] = {
			TEXT("Combo_SpawnItemTag"), TEXT("Slider_SpawnQuantity"), TEXT("Text_SpawnQuantity"),
			TEXT("Btn_TryAddItemByTag"), TEXT("Btn_TryAddItemAtomic"), TEXT("Btn_SpawnPickupInWorld"),
			TEXT("Edit_RuntimeInscription"), TEXT("Btn_ApplyInscription"),
			TEXT("Slider_OverridePrice"), TEXT("Text_OverridePrice"), TEXT("Btn_ApplyPriceOverride"),
			TEXT("Btn_SpawnIdenticalFireFernFruit"), TEXT("Btn_SpawnDifferentFireFernFruit")
		};
		for (const FName& N : Tab0Names) PanelRoutingMap.Add(N, Panel_Tab_Spawner);

		const FName Tab1Names[] = {
			TEXT("Slider_InventorySlotCount"), TEXT("Text_InventorySlotCount"), TEXT("Btn_ApplyInventorySlotCount"),
			TEXT("Slider_HotbarSlotCount"), TEXT("Text_HotbarSlotCount"), TEXT("Btn_ApplyHotbarSlotCount"),
			TEXT("Combo_SortRule"), TEXT("Check_IncludeHotbarInSort"),
			TEXT("Btn_SortMainInventory"), TEXT("Btn_SortExternalInventory"), TEXT("Btn_SortLightweightInventory"),
			TEXT("Btn_Filter_Slots0to2Tools"), TEXT("Btn_Filter_BlacklistRedPotion"),
			TEXT("Btn_Filter_AllowCraftablesOnly"), TEXT("Btn_Filter_ClearAll")
		};
		for (const FName& N : Tab1Names) PanelRoutingMap.Add(N, Panel_Tab_Capacity);

		const FName Tab2Names[] = {
			TEXT("Btn_CommitItemUse"), TEXT("Btn_CommitItemUseAutoReload"), TEXT("Btn_ReloadMagazine"),
			TEXT("Btn_ApplyDurabilityLoss25"), TEXT("Btn_CommitEquippedItemUse"), TEXT("Btn_ReloadEquippedMagazine"),
			TEXT("Btn_ApplyEquippedDurabilityLoss25"), TEXT("Check_SimulateOverTimeDrain"),
			TEXT("Check_AutoSyncHeldItem"), TEXT("Check_SuppressExternalSwordMesh"),
			TEXT("Check_EnableCustomItemUseHandler")
		};
		for (const FName& N : Tab2Names) PanelRoutingMap.Add(N, Panel_Tab_Durability);

		const FName Tab3Names[] = {
			TEXT("Text_MainInventorySummary"), TEXT("Text_LightweightSummary"),
			TEXT("Btn_Lightweight_AddSeed50"), TEXT("Btn_Lightweight_RemoveSeed20"),
			TEXT("Btn_Lightweight_AddWeaponFail"), TEXT("Btn_TransferPotionsToChest"),
			TEXT("Btn_TransferSeedByPersistentId")
		};
		for (const FName& N : Tab3Names) PanelRoutingMap.Add(N, Panel_Tab_MultiInv);

		const FName Tab4Names[] = {
			TEXT("Check_IsShopInventory"), TEXT("Check_ShopCanSellToPlayers"), TEXT("Check_ShopCanBuyFromPlayers"),
			TEXT("Check_ShopHasInfiniteStock"), TEXT("Check_ShopStoresPurchasedItems"), TEXT("Check_ShopRequiresMoney"),
			TEXT("Check_AllowFreePurchase"), TEXT("Check_AllowZeroPriceSale"), TEXT("Check_RequireLineOfSight"),
			TEXT("Slider_MaxInteractionDistance"), TEXT("Text_MaxInteractionDistance"),
			TEXT("Slider_LockTimeoutSeconds"), TEXT("Text_LockTimeoutSeconds"),
			TEXT("Btn_SpawnDummyAcquireLock"), TEXT("Btn_DestroyDummyHoldingLock"),
			TEXT("Btn_RefreshLockHeartbeat"), TEXT("Btn_SendMaliciousShopCommand")
		};
		for (const FName& N : Tab4Names) PanelRoutingMap.Add(N, Panel_Tab_ShopSecurity);

		const FName Tab5Names[] = {
			TEXT("Btn_SaveWorldInventories"), TEXT("Btn_LoadWorldInventories"),
			TEXT("Btn_InjectCorruptedSaveData"),
			TEXT("Btn_ClaimLostAndFound"), TEXT("Btn_ForceIncrementServerRevision15"),
			TEXT("Btn_SendDuplicateCommandId")
		};
		for (const FName& N : Tab5Names) PanelRoutingMap.Add(N, Panel_Tab_SaveNet);

		const FName RightPanelNames[] = {
			TEXT("Text_ServerRevision"), TEXT("Text_ExternalRevision"),
			TEXT("Text_PendingPredictions"), TEXT("Text_ActiveTarget"),
			TEXT("Btn_ClearLog"), TEXT("Btn_CopyLog")
		};
		for (const FName& N : RightPanelNames) PanelRoutingMap.Add(N, Panel_Right);

		const TMap<FName, FString> ButtonDisplayLabels = {
			{TEXT("Btn_Teleport_Spawn"), TEXT("出生点大厅")},
			{TEXT("Btn_Teleport_ZoneA"), TEXT("Zone A: 拾取与表现")},
			{TEXT("Btn_Teleport_ZoneB"), TEXT("Zone B: 容量与排序")},
			{TEXT("Btn_Teleport_ZoneC"), TEXT("Zone C: 动态词条")},
			{TEXT("Btn_Teleport_ZoneD"), TEXT("Zone D: 耐久与弹匣")},
			{TEXT("Btn_Teleport_ZoneE"), TEXT("Zone E: 装备与挂载")},
			{TEXT("Btn_Teleport_ZoneF"), TEXT("Zone F: 跨容器与过滤")},
			{TEXT("Btn_Teleport_ZoneG"), TEXT("Zone G: 商店与安全锁")},
			{TEXT("Btn_Teleport_ZoneH"), TEXT("Zone H: 存档与网络预测")},
			{TEXT("Btn_Close"), TEXT("关闭面板 [Tab]")},
			{TEXT("Btn_AddMoney100"), TEXT("金币 +100")},
			{TEXT("Btn_SubMoney100"), TEXT("金币 -100")},
			{TEXT("Btn_ClearInventory"), TEXT("清空主背包 (Clear)")},
			{TEXT("Btn_FillInventory"), TEXT("一键塞满主背包 (Fill)")},
			{TEXT("Btn_Tab_Spawner"), TEXT("【Tab1: 发放与词条】")},
			{TEXT("Btn_Tab_Capacity"), TEXT("【Tab2: 容量与过滤】")},
			{TEXT("Btn_Tab_Durability"), TEXT("【Tab3: 耐久与弹匣】")},
			{TEXT("Btn_Tab_MultiInv"), TEXT("【Tab4: 多容器与轻量包】")},
			{TEXT("Btn_Tab_ShopSecurity"), TEXT("【Tab5: 商店与安全锁】")},
			{TEXT("Btn_Tab_SaveNet"), TEXT("【Tab6: 存档与网络预测】")},
			{TEXT("Btn_TryAddItemByTag"), TEXT("【按Tag入主包 (TryAddItemByTag)】")},
			{TEXT("Btn_TryAddItemAtomic"), TEXT("【原子入包 (TryAddItemAtomic)】")},
			{TEXT("Btn_SpawnPickupInWorld"), TEXT("【在玩家前方生成世界掉落物】")},
			{TEXT("Btn_ApplyInscription"), TEXT("【将铭文写入当前选中快捷栏物品】")},
			{TEXT("Btn_ApplyPriceOverride"), TEXT("【覆盖当前选中物品售价 (SellPrice)】")},
			{TEXT("Btn_SpawnIdenticalFireFernFruit"), TEXT("【发放 2 个同铭文火蕨果 (可合并)】")},
			{TEXT("Btn_SpawnDifferentFireFernFruit"), TEXT("【发放 2 个异铭文火蕨果 (拒绝合并)】")},
			{TEXT("Btn_ApplyInventorySlotCount"), TEXT("【应用主包容量 (SetInventorySlotCount)】")},
			{TEXT("Btn_ApplyHotbarSlotCount"), TEXT("【应用快捷栏容量 (SetHotbarSlotCount)】")},
			{TEXT("Btn_SortMainInventory"), TEXT("【整理玩家主背包 (Sort Main)】")},
			{TEXT("Btn_SortExternalInventory"), TEXT("【整理当前交互容器 (Sort External)】")},
			{TEXT("Btn_SortLightweightInventory"), TEXT("【整理建造轻量包 (Sort Lightweight)】")},
			{TEXT("Btn_Filter_Slots0to2Tools"), TEXT("【主包槽位 0-2 仅限 Tools 工具】")},
			{TEXT("Btn_Filter_BlacklistRedPotion"), TEXT("【主包容器黑名单：禁止小型生命药水】")},
			{TEXT("Btn_Filter_AllowCraftablesOnly"), TEXT("【主包容器白名单：仅允许 Craftable】")},
			{TEXT("Btn_Filter_ClearAll"), TEXT("【清除主包所有过滤规则】")},
			{TEXT("Btn_CommitItemUse"), TEXT("【提交选中物品使用 (不自动换弹)】")},
			{TEXT("Btn_CommitItemUseAutoReload"), TEXT("【提交选中物品使用 (自动换弹)】")},
			{TEXT("Btn_ReloadMagazine"), TEXT("【手动装填选中物品弹匣 (Reload)】")},
			{TEXT("Btn_ApplyDurabilityLoss25"), TEXT("【选中物品扣除 25 点耐久】")},
			{TEXT("Btn_CommitEquippedItemUse"), TEXT("【提交主手已装备物品使用 (CommitEquippedItemUse)】")},
			{TEXT("Btn_ReloadEquippedMagazine"), TEXT("【装填主手已装备物品弹匣 (ReloadEquippedMagazine)】")},
			{TEXT("Btn_ApplyEquippedDurabilityLoss25"), TEXT("【主手已装备物品扣除 25 点耐久】")},
			{TEXT("Btn_Lightweight_AddSeed50"), TEXT("【向建造轻量包添加 50 个种子】")},
			{TEXT("Btn_Lightweight_RemoveSeed20"), TEXT("【从建造轻量包移除 20 个种子】")},
			{TEXT("Btn_Lightweight_AddWeaponFail"), TEXT("【尝试向轻量包添加炽焰之刃 (触发阻断)】")},
			{TEXT("Btn_TransferPotionsToChest"), TEXT("【批量转移所有药水至当前外部箱】")},
			{TEXT("Btn_TransferSeedByPersistentId"), TEXT("【按 PersistentId 跨容器转移 1 个种子】")},
			{TEXT("Btn_SpawnDummyAcquireLock"), TEXT("【生成假人抢占当前容器交互锁】")},
			{TEXT("Btn_DestroyDummyHoldingLock"), TEXT("【销毁持锁假人 (验证自动释放锁)】")},
			{TEXT("Btn_RefreshLockHeartbeat"), TEXT("【刷新当前容器交互锁心跳】")},
			{TEXT("Btn_SendMaliciousShopCommand"), TEXT("【向普通箱发送恶意商店购买指令 (测试拦截)】")},
			{TEXT("Btn_SaveWorldInventories"), TEXT("【保存全图库存与掉落物至槽位 DemoSlot_01】")},
			{TEXT("Btn_LoadWorldInventories"), TEXT("【从槽位 DemoSlot_01 读档恢复全图库存】")},
			{TEXT("Btn_InjectCorruptedSaveData"), TEXT("【注入损坏物品 Tag 至失物招领箱】")},
			{TEXT("Btn_ClaimLostAndFound"), TEXT("【认领失物招领箱第 0 项 (恢复为红药水)】")},
			{TEXT("Btn_ForceIncrementServerRevision15"), TEXT("【强制推进 ServerRevision +15 (触发版本过期拒绝)】")},
			{TEXT("Btn_SendDuplicateCommandId"), TEXT("【连续发送相同 CommandId 两次 (验证幂等拦截)】")},
			{TEXT("Btn_ClearLog"), TEXT("清空日志")},
			{TEXT("Btn_CopyLog"), TEXT("输出日志到控制台")}
		};

		const TMap<FName, FString> RowFieldLabels = {
			{TEXT("Text_PlayerMoney"), TEXT("当前金币 (Money):")},
			{TEXT("Text_SlotCount"), TEXT("主包容量 (Slots):")},
			{TEXT("Text_HotbarCount"), TEXT("快捷栏数 (Hotbar):")},
			{TEXT("Text_SelectedHotbar"), TEXT("当前快捷栏槽:")},
			{TEXT("Text_HeldItemTag"), TEXT("手持视觉 Tag:")},
			{TEXT("Text_MainHandItem"), TEXT("主手装备 (MainHand):")},
			{TEXT("Text_OffHandItem"), TEXT("副手装备 (OffHand):")},
			{TEXT("Text_LightweightCount"), TEXT("轻量包词条数:")},
			{TEXT("Text_LostAndFoundCount"), TEXT("失物招领待领数:")},
			{TEXT("Slider_SpawnQuantity"), TEXT("发放数量 (1-99):")},
			{TEXT("Slider_OverridePrice"), TEXT("覆盖售价 (0-500):")},
			{TEXT("Slider_InventorySlotCount"), TEXT("主包目标格数 (5-40):")},
			{TEXT("Slider_HotbarSlotCount"), TEXT("快捷栏目标数 (1-9):")},
			{TEXT("Check_IncludeHotbarInSort"), TEXT("整理时包含快捷栏槽位 (bIncludeHotbar)")},
			{TEXT("Check_SimulateOverTimeDrain"), TEXT("开启 OverTime 装备持续耐久消耗模拟")},
			{TEXT("Check_AutoSyncHeldItem"), TEXT("快捷栏切换自动同步手持外观 (bAutoSyncHeldItem)")},
			{TEXT("Check_SuppressExternalSwordMesh"), TEXT("隐藏外置大剑内置手持网格 (bSuppressSwordMesh)")},
			{TEXT("Check_EnableCustomItemUseHandler"), TEXT("启用自定义 ItemUseHandler (拦截药水并翻倍回复)")},
			{TEXT("Check_IsShopInventory"), TEXT("当前目标容器作为商店 (bIsShopInventory)")},
			{TEXT("Check_ShopCanSellToPlayers"), TEXT("商店可向玩家出售 (bShopCanSellToPlayers)")},
			{TEXT("Check_ShopCanBuyFromPlayers"), TEXT("商店可从玩家收购 (bShopCanBuyFromPlayers)")},
			{TEXT("Check_ShopHasInfiniteStock"), TEXT("商店无限库存 (bShopHasInfiniteStock)")},
			{TEXT("Check_ShopStoresPurchasedItems"), TEXT("商店保留收购的物品 (bShopStoresPurchasedItems)")},
			{TEXT("Check_ShopRequiresMoney"), TEXT("玩家购买需消耗金币 (bShopRequiresMoney)")},
			{TEXT("Check_AllowFreePurchase"), TEXT("允许 0 元免费购买 (bAllowFreePurchase)")},
			{TEXT("Check_AllowZeroPriceSale"), TEXT("允许 0 元无偿出售 (bAllowZeroPriceSale)")},
			{TEXT("Check_RequireLineOfSight"), TEXT("交互需保持视线无遮挡 (bRequireLineOfSight)")},
			{TEXT("Slider_MaxInteractionDistance"), TEXT("最大交互距离 (100-2000cm):")},
			{TEXT("Slider_LockTimeoutSeconds"), TEXT("交互锁超时秒数 (3-60s):")},
			{TEXT("Text_ServerRevision"), TEXT("主包权威版本 (ServerRevision):")},
			{TEXT("Text_ExternalRevision"), TEXT("目标容器版本 (ExternalRevision):")},
			{TEXT("Text_PendingPredictions"), TEXT("待确认预测数 (PendingPredictions):")},
			{TEXT("Text_ActiveTarget"), TEXT("当前锁定目标容器:")}
		};

		// Reflect and construct all widgets
		int32 BoundWidgetCount = 0;
		for (TFieldIterator<FProperty> PropIt(UNI_DemoControlCenterWidget::StaticClass()); PropIt; ++PropIt)
		{
			FProperty* Prop = *PropIt;
			if (!Prop->HasMetaData(TEXT("BindWidget"))) continue;
			FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(Prop);
			if (!ObjProp || !ObjProp->PropertyClass || !ObjProp->PropertyClass->IsChildOf(UWidget::StaticClass())) continue;

			const FName WidgetName = Prop->GetFName();
			if (WBP->WidgetTree->FindWidget(WidgetName))
			{
				++BoundWidgetCount;
				continue;
			}

			UWidget* NewWidget = WBP->WidgetTree->ConstructWidget<UWidget>(ObjProp->PropertyClass, WidgetName);
			if (NewWidget)
			{
				NewWidget->bIsVariable = true;
				UPanelWidget* TargetPanel = PanelRoutingMap.FindRef(WidgetName);
				if (!TargetPanel) TargetPanel = RootCanvas;

				if (USlider* Slider = Cast<USlider>(NewWidget))
				{
					if (WidgetName == TEXT("Slider_SpawnQuantity")) { Slider->SetMinValue(1.f); Slider->SetMaxValue(99.f); Slider->SetStepSize(1.f); Slider->SetValue(1.f); }
					else if (WidgetName == TEXT("Slider_OverridePrice")) { Slider->SetMinValue(0.f); Slider->SetMaxValue(500.f); Slider->SetStepSize(5.f); Slider->SetValue(50.f); }
					else if (WidgetName == TEXT("Slider_InventorySlotCount")) { Slider->SetMinValue(5.f); Slider->SetMaxValue(40.f); Slider->SetStepSize(1.f); Slider->SetValue(20.f); }
					else if (WidgetName == TEXT("Slider_HotbarSlotCount")) { Slider->SetMinValue(1.f); Slider->SetMaxValue(9.f); Slider->SetStepSize(1.f); Slider->SetValue(5.f); }
					else if (WidgetName == TEXT("Slider_MaxInteractionDistance")) { Slider->SetMinValue(100.f); Slider->SetMaxValue(2000.f); Slider->SetStepSize(25.f); Slider->SetValue(450.f); }
					else if (WidgetName == TEXT("Slider_LockTimeoutSeconds")) { Slider->SetMinValue(3.f); Slider->SetMaxValue(60.f); Slider->SetStepSize(1.f); Slider->SetValue(10.f); }
				}

				if (UTextBlock* TB = Cast<UTextBlock>(NewWidget))
				{
					FSlateFontInfo FontInfo = FCoreStyle::GetDefaultFontStyle("Regular", 11);
					if (FontInfo.HasValidFont()) TB->SetFont(FontInfo);
					TB->SetColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.96f, 1.0f, 1.0f)));
				}

				if (const FString* RowLabelStr = RowFieldLabels.Find(WidgetName))
				{
					UHorizontalBox* RowBox = WBP->WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), *FString::Printf(TEXT("Row_%s"), *WidgetName.ToString()));
					UTextBlock* PrefixLabel = WBP->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *FString::Printf(TEXT("Prefix_%s"), *WidgetName.ToString()));
					PrefixLabel->SetText(FText::FromString(*RowLabelStr));
					FSlateFontInfo PrefixFont = FCoreStyle::GetDefaultFontStyle("Regular", 11);
					if (PrefixFont.HasValidFont()) PrefixLabel->SetFont(PrefixFont);
					PrefixLabel->SetColorAndOpacity(FSlateColor(FLinearColor(0.72f, 0.84f, 0.96f, 1.0f)));

					if (UHorizontalBoxSlot* LabelSlot = RowBox->AddChildToHorizontalBox(PrefixLabel))
					{
						LabelSlot->SetPadding(FMargin(4.f, 3.f, 10.f, 3.f));
						LabelSlot->SetVerticalAlignment(VAlign_Center);
					}
					if (UHorizontalBoxSlot* WidgetSlot = RowBox->AddChildToHorizontalBox(NewWidget))
					{
						WidgetSlot->SetPadding(FMargin(2.f, 3.f, 6.f, 3.f));
						WidgetSlot->SetVerticalAlignment(VAlign_Center);
						if (NewWidget->IsA<USlider>())
						{
							FSlateChildSize FillSize;
							FillSize.SizeRule = ESlateSizeRule::Fill;
							FillSize.Value = 1.0f;
							WidgetSlot->SetSize(FillSize);
						}
					}
					TargetPanel->AddChild(RowBox);
				}
				else
				{
					TargetPanel->AddChild(NewWidget);
				}

				if (UButton* Button = Cast<UButton>(NewWidget))
				{
					UTextBlock* BtnText = WBP->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *FString::Printf(TEXT("Label_%s"), *WidgetName.ToString()));
					if (BtnText)
					{
						const FString* CustomLabel = ButtonDisplayLabels.Find(WidgetName);
						BtnText->SetText(CustomLabel ? FText::FromString(*CustomLabel) : FText::FromName(WidgetName));
						FSlateFontInfo BtnFont = FCoreStyle::GetDefaultFontStyle("Bold", 11);
						if (BtnFont.HasValidFont()) BtnText->SetFont(BtnFont);
						Button->AddChild(BtnText);
					}
				}
			}
			++BoundWidgetCount;
		}

		// Append ScrollBox_LostAndFound and ScrollBox_AuditLog at the bottom of their respective panels
		Panel_Tab_SaveNet->AddChild(ScrollBox_LostAndFound);
		if (UVerticalBoxSlot* AuditSlot = Panel_Right->AddChildToVerticalBox(ScrollBox_AuditLog))
		{
			FSlateChildSize FillSize;
			FillSize.SizeRule = ESlateSizeRule::Fill;
			FillSize.Value = 1.0f;
			AuditSlot->SetSize(FillSize);
			AuditSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
		}

		TestTrue(TEXT("Found expected BindWidget properties on UNI_DemoControlCenterWidget"), BoundWidgetCount >= 109);

		ClearAllBlueprintGraphNodes(WBP);
		FKismetEditorUtilities::CompileBlueprint(WBP);

		const bool bSaved = SaveAssetToPackage(Package, WBP, PackagePath);
		TestTrue(TEXT("WBP_NI_Demo_ControlCenter saved successfully"), bSaved);
	}

	// 3. BP_NI_Demo_Pickup_Generic (in Actors/)
	const FString PickupPaths[] = {
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_Pickup_Generic")
	};
	for (const FString& PackagePath : PickupPaths)
	{
		const FString AssetName = FPackageName::GetLongPackageAssetName(PackagePath);
		UPackage* Package = CreatePackage(*PackagePath);
		if (!Package) continue;
		Package->FullyLoad();

		UBlueprint* BP = FindObject<UBlueprint>(Package, *AssetName);
		if (!BP)
		{
			BP = FKismetEditorUtilities::CreateBlueprint(
				ANI_ItemBaseActor::StaticClass(),
				Package,
				FName(*AssetName),
				BPTYPE_Normal,
				UBlueprint::StaticClass(),
				UBlueprintGeneratedClass::StaticClass());
		}
		TestNotNull(FString::Printf(TEXT("%s blueprint created"), *AssetName), BP);
		if (!BP) continue;

		ClearAllBlueprintGraphNodes(BP);
		FKismetEditorUtilities::CompileBlueprint(BP);

		ANI_ItemBaseActor* CDO = Cast<ANI_ItemBaseActor>(BP->GeneratedClass->GetDefaultObject());
		if (CDO)
		{
			if (FProperty* Prop = ANI_ItemBaseActor::StaticClass()->FindPropertyByName(TEXT("bUseDefinitionWorldMesh")))
			{
				*Prop->ContainerPtrToValuePtr<bool>(CDO) = true;
			}
			if (FProperty* Prop = ANI_ItemBaseActor::StaticClass()->FindPropertyByName(TEXT("InteractionPriority")))
			{
				*Prop->ContainerPtrToValuePtr<float>(CDO) = 1.0f;
			}
			CDO->MarkPackageDirty();
		}

		const bool bSaved = SaveAssetToPackage(Package, BP, PackagePath);
		TestTrue(FString::Printf(TEXT("%s saved successfully"), *PackagePath), bSaved);
	}

	// 4. BP_NI_Demo_EquippedTorchActor (in Actors/)
	const FString TorchActorPaths[] = {
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_EquippedTorchActor")
	};
	for (const FString& PackagePath : TorchActorPaths)
	{
		const FString AssetName = FPackageName::GetLongPackageAssetName(PackagePath);
		UPackage* Package = CreatePackage(*PackagePath);
		if (!Package) continue;
		Package->FullyLoad();

		UBlueprint* BP = FindObject<UBlueprint>(Package, *AssetName);
		if (!BP)
		{
			BP = FKismetEditorUtilities::CreateBlueprint(
				AActor::StaticClass(),
				Package,
				FName(*AssetName),
				BPTYPE_Normal,
				UBlueprint::StaticClass(),
				UBlueprintGeneratedClass::StaticClass());
		}
		TestNotNull(FString::Printf(TEXT("%s blueprint created"), *AssetName), BP);
		if (!BP) continue;

		USimpleConstructionScript* SCS = BP->SimpleConstructionScript;
		if (SCS)
		{
			// 1. Obtain root scene node (DefaultSceneRoot)
			USCS_Node* RootNode = SCS->GetDefaultSceneRootNode();
			if (!RootNode && SCS->GetRootNodes().Num() > 0)
			{
				RootNode = SCS->GetRootNodes()[0];
			}
			if (!RootNode)
			{
				RootNode = SCS->CreateNode(USceneComponent::StaticClass(), USceneComponent::GetDefaultSceneRootVariableName());
				SCS->AddNode(RootNode);
			}

			// 2. Add or retrieve TorchMesh (Cylinder)
			USCS_Node* MeshNode = SCS->FindSCSNode(TEXT("TorchMesh"));
			if (!MeshNode)
			{
				MeshNode = SCS->CreateNode(UStaticMeshComponent::StaticClass(), TEXT("TorchMesh"));
				RootNode->AddChildNode(MeshNode);
			}
			if (UStaticMeshComponent* MeshTemplate = Cast<UStaticMeshComponent>(MeshNode->ComponentTemplate))
			{
				UStaticMesh* CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
				if (CylinderMesh) MeshTemplate->SetStaticMesh(CylinderMesh);
				MeshTemplate->SetRelativeScale3D(FVector(0.1f, 0.1f, 0.6f));
			}

			// 3. Add or retrieve TorchLight (PointLight)
			USCS_Node* LightNode = SCS->FindSCSNode(TEXT("TorchLight"));
			if (!LightNode)
			{
				LightNode = SCS->CreateNode(UPointLightComponent::StaticClass(), TEXT("TorchLight"));
				RootNode->AddChildNode(LightNode);
			}
			if (UPointLightComponent* LightTemplate = Cast<UPointLightComponent>(LightNode->ComponentTemplate))
			{
				LightTemplate->Intensity = 2000.f;
				LightTemplate->SetLightColor(FLinearColor(1.0f, 0.6f, 0.2f));
				LightTemplate->AttenuationRadius = 800.f;
				LightTemplate->SetRelativeLocation(FVector(0.f, 0.f, 35.f));
				LightTemplate->SetVisibility(false);
			}

			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
		}

		ClearAllBlueprintGraphNodes(BP);
		FKismetEditorUtilities::CompileBlueprint(BP);

		const bool bSaved = SaveAssetToPackage(Package, BP, PackagePath);
		TestTrue(FString::Printf(TEXT("%s saved successfully"), *PackagePath), bSaved);
	}

	// 5. BP_NI_Demo_Chest_Filter (in Actors/)
	const FString ChestPaths[] = {
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_Chest_Filter")
	};
	for (const FString& PackagePath : ChestPaths)
	{
		const FString AssetName = FPackageName::GetLongPackageAssetName(PackagePath);
		UPackage* Package = CreatePackage(*PackagePath);
		if (!Package) continue;
		Package->FullyLoad();

		UBlueprint* BP = FindObject<UBlueprint>(Package, *AssetName);
		if (!BP)
		{
			BP = FKismetEditorUtilities::CreateBlueprint(
				ANI_InventoryInteractableActor::StaticClass(),
				Package,
				FName(*AssetName),
				BPTYPE_Normal,
				UBlueprint::StaticClass(),
				UBlueprintGeneratedClass::StaticClass());
		}
		TestNotNull(FString::Printf(TEXT("%s blueprint created"), *AssetName), BP);
		if (!BP) continue;

		ClearAllBlueprintGraphNodes(BP);
		FKismetEditorUtilities::CompileBlueprint(BP);

		ANI_InventoryInteractableActor* CDO = Cast<ANI_InventoryInteractableActor>(BP->GeneratedClass->GetDefaultObject());
		if (CDO)
		{
			if (UStaticMeshComponent* DisplayMesh = CDO->GetDisplayMesh())
			{
				if (!DisplayMesh->GetStaticMesh())
				{
					UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
					if (CubeMesh) DisplayMesh->SetStaticMesh(CubeMesh);
				}
			}

			if (UNI_InventoryBaseComponent* Inv = CDO->GetInventoryComponent())
			{
				Inv->SetPersistentInventoryId(TEXT("Demo_Chest_Filter"));

				if (FProperty* Prop = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("InitialSlotCount")))
				{
					*Prop->ContainerPtrToValuePtr<int32>(Inv) = 12;
				}
				if (FProperty* Prop = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("InventorySlotCount")))
				{
					*Prop->ContainerPtrToValuePtr<int32>(Inv) = 12;
				}
				if (FProperty* Prop = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("bAllowNestedContainers")))
				{
					*Prop->ContainerPtrToValuePtr<bool>(Inv) = false;
				}
				if (FProperty* Prop = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("ContainerBlockedItemTags")))
				{
					FGameplayTagContainer* BlockedTags = Prop->ContainerPtrToValuePtr<FGameplayTagContainer>(Inv);
					BlockedTags->Reset();
					BlockedTags->AddTag(GameItems::Consumables::Potions::Blue::Small.GetTag());
				}
				if (FProperty* Prop = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("SlotFilterRules")))
				{
					TArray<FNI_SlotFilterRule>* Rules = Prop->ContainerPtrToValuePtr<TArray<FNI_SlotFilterRule>>(Inv);
					Rules->Empty();

					FNI_SlotFilterRule Rule0;
					Rule0.StartSlotIndex = 0;
					Rule0.EndSlotIndex = 2;
					Rule0.AllowedItemTags.AddTag(GameItems::Tools::Category.GetTag());
					Rules->Add(Rule0);

					FNI_SlotFilterRule Rule1;
					Rule1.StartSlotIndex = 3;
					Rule1.EndSlotIndex = 5;
					Rule1.AllowedItemTags.AddTag(GameItems::Materials::Category.GetTag());
					Rules->Add(Rule1);
				}
				Inv->MarkPackageDirty();
			}
			CDO->MarkPackageDirty();
		}

		const bool bSaved = SaveAssetToPackage(Package, BP, PackagePath);
		TestTrue(FString::Printf(TEXT("%s saved successfully"), *PackagePath), bSaved);
	}

	// 6. BP_NI_Demo_NPC_LootDummy (in Actors/)
	const FString NpcDummyPaths[] = {
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_NPC_LootDummy")
	};
	for (const FString& PackagePath : NpcDummyPaths)
	{
		const FString AssetName = FPackageName::GetLongPackageAssetName(PackagePath);
		UPackage* Package = CreatePackage(*PackagePath);
		if (!Package) continue;
		Package->FullyLoad();

		UBlueprint* BP = FindObject<UBlueprint>(Package, *AssetName);
		if (!BP)
		{
			BP = FKismetEditorUtilities::CreateBlueprint(
				APawn::StaticClass(),
				Package,
				FName(*AssetName),
				BPTYPE_Normal,
				UBlueprint::StaticClass(),
				UBlueprintGeneratedClass::StaticClass());
		}
		TestNotNull(FString::Printf(TEXT("%s blueprint created"), *AssetName), BP);
		if (!BP) continue;

		USimpleConstructionScript* SCS = BP->SimpleConstructionScript;
		if (SCS)
		{
			// 1. Root: CapsuleComponent (replaces DefaultSceneRoot)
			USCS_Node* CapsuleNode = SCS->FindSCSNode(TEXT("CapsuleComponent"));
			if (!CapsuleNode)
			{
				CapsuleNode = SCS->CreateNode(UCapsuleComponent::StaticClass(), TEXT("CapsuleComponent"));
				if (UCapsuleComponent* CapsuleTemplate = Cast<UCapsuleComponent>(CapsuleNode->ComponentTemplate))
				{
					CapsuleTemplate->InitCapsuleSize(42.f, 96.f);
					CapsuleTemplate->SetCollisionProfileName(TEXT("Pawn"));
					CapsuleTemplate->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
				}
				SCS->AddNode(CapsuleNode);

				// Ensure old DefaultSceneRoot is cleaned up if still present in root nodes
				if (USCS_Node* DefaultRoot = SCS->GetDefaultSceneRootNode())
				{
					if (SCS->GetRootNodes().Contains(DefaultRoot))
					{
						SCS->RemoveNode(DefaultRoot);
					}
				}
			}
			else
			{
				if (UCapsuleComponent* CapsuleTemplate = Cast<UCapsuleComponent>(CapsuleNode->ComponentTemplate))
				{
					CapsuleTemplate->InitCapsuleSize(42.f, 96.f);
					CapsuleTemplate->SetCollisionProfileName(TEXT("Pawn"));
					CapsuleTemplate->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
				}
			}

			// 2. Child Mesh: USkeletalMeshComponent attached to CapsuleComponent
			USCS_Node* MeshNode = SCS->FindSCSNode(TEXT("Mesh"));
			if (!MeshNode)
			{
				MeshNode = SCS->CreateNode(USkeletalMeshComponent::StaticClass(), TEXT("Mesh"));
				CapsuleNode->AddChildNode(MeshNode);
			}
			if (USkeletalMeshComponent* MeshTemplate = Cast<USkeletalMeshComponent>(MeshNode->ComponentTemplate))
			{
				USkeletalMesh* SkelMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/NormalInventory/Art/Mannequin/Character/Mesh/SK_Mannequin.SK_Mannequin"));
				if (SkelMesh) MeshTemplate->SetSkeletalMeshAsset(SkelMesh);
				MeshTemplate->SetRelativeLocation(FVector(0.f, 0.f, -90.f));
				MeshTemplate->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
			}

			// 3. UNI_InventoryBaseComponent attached to CapsuleNode
			USCS_Node* InvNode = SCS->FindSCSNode(TEXT("InventoryComponent"));
			if (!InvNode)
			{
				InvNode = SCS->CreateNode(UNI_InventoryBaseComponent::StaticClass(), TEXT("InventoryComponent"));
				CapsuleNode->AddChildNode(InvNode);
			}
			if (UNI_InventoryBaseComponent* InvTemplate = Cast<UNI_InventoryBaseComponent>(InvNode->ComponentTemplate))
			{
				InvTemplate->SetPersistentInventoryId(TEXT("Demo_NPC_LootDummy"));
				InvTemplate->SetStorageMode(ENI_InventoryStorageMode::Itemized);
				InvTemplate->SetAutoResolveTarget(false);
				InvTemplate->SetAllowExternalInteraction(true);
				FNI_DefaultInventorySeedItem SeedConfig;
				SeedConfig.ItemDefinition = TSoftObjectPtr<UNI_ItemDefinition>(
					FSoftObjectPath(TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_Seed.DA_Demo_Seed")));
				SeedConfig.SlotIndex = 0;
				SeedConfig.StackCount = 5;
				InvTemplate->DefaultSeedItems.Reset();
				InvTemplate->DefaultSeedItems.Add(SeedConfig);
				if (FProperty* Prop = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("InitialSlotCount")))
				{
					*Prop->ContainerPtrToValuePtr<int32>(InvTemplate) = 10;
				}
				if (FProperty* Prop = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("InventorySlotCount")))
				{
					*Prop->ContainerPtrToValuePtr<int32>(InvTemplate) = 10;
				}
				UClass* ChestWidgetClass = LoadClass<UUserWidget>(nullptr, TEXT("/NormalInventory/UI/Chest/WBP_ChestWidget.WBP_ChestWidget_C"));
				SetInventoryMenuClass(InvTemplate, ChestWidgetClass);
			}

			// 4. UNI_InventoryInteractionComponent attached to CapsuleNode
			UClass* InteractionCompClass = ANI_InventoryInteractableActor::GetDefaultInventoryInteractionComponentClass();
			if (!InteractionCompClass) InteractionCompClass = UNI_InventoryInteractionComponent::StaticClass();
			if (InteractionCompClass)
			{
				USCS_Node* InteractorNode = SCS->FindSCSNode(TEXT("InventoryInteractionComponent"));
				if (!InteractorNode)
				{
					InteractorNode = SCS->CreateNode(InteractionCompClass, TEXT("InventoryInteractionComponent"));
					CapsuleNode->AddChildNode(InteractorNode);
				}
			}

			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
		}

		ClearAllBlueprintGraphNodes(BP);
		FKismetEditorUtilities::CompileBlueprint(BP);

		const bool bSaved = SaveAssetToPackage(Package, BP, PackagePath);
		TestTrue(FString::Printf(TEXT("%s saved successfully"), *PackagePath), bSaved);
	}

	// 7. Wire DA_Demo_Torch EquippedActorClass
	{
		const FString AssetName = TEXT("DA_Demo_Torch");
		const FString PackagePath = FString::Printf(TEXT("/NormalInventory/NormalInventoryLevel/Data/%s"), *AssetName);
		UPackage* Package = LoadPackage(nullptr, *PackagePath, LOAD_None);
		if (!Package) Package = CreatePackage(*PackagePath);
		if (Package)
		{
			Package->FullyLoad();
			UNI_ItemDefinition* Def = FindObject<UNI_ItemDefinition>(Package, *AssetName);
			TestNotNull(TEXT("Loaded DA_Demo_Torch for wiring"), Def);
			if (Def)
			{
				FProperty* Prop = UNI_ItemDefinition::StaticClass()->FindPropertyByName(TEXT("EquippedActorClass"));
				TestNotNull(TEXT("EquippedActorClass property found on UNI_ItemDefinition"), Prop);
				if (Prop)
				{
					const FSoftObjectPath EquippedActorPath(TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_EquippedTorchActor.BP_NI_Demo_EquippedTorchActor_C"));
					TSoftClassPtr<AActor>* CurrentActorClassPtr = Prop->ContainerPtrToValuePtr<TSoftClassPtr<AActor>>(Def);
					if (CurrentActorClassPtr && CurrentActorClassPtr->ToSoftObjectPath() == EquippedActorPath)
					{
						TestTrue(TEXT("DA_Demo_Torch already wired"), true);
					}
					else
					{
						if (CurrentActorClassPtr) *CurrentActorClassPtr = TSoftClassPtr<AActor>(EquippedActorPath);
						Def->MarkPackageDirty();
						Package->MarkPackageDirty();

						const FString DiskPath = FPackageName::LongPackageNameToFilename(PackagePath, FPackageName::GetAssetPackageExtension());
						FSavePackageArgs SaveArgs;
						SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
						const bool bSaved = UPackage::SavePackage(Package, Def, *DiskPath, SaveArgs);
						TestTrue(TEXT("DA_Demo_Torch successfully wired and saved"), bSaved);
					}
				}
			}
		}
	}

	// 8. Comprehensive Assertions & Verification
	const TCHAR* ExpectedBlueprintPaths[] = {
		TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_Signboard"),
		TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_ControlCenter"),
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_Pickup_Generic"),
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_EquippedTorchActor"),
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_Chest_Filter"),
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_NPC_LootDummy"),
	};

	for (const TCHAR* BPPath : ExpectedBlueprintPaths)
	{
		const FString DiskPath = FPackageName::LongPackageNameToFilename(BPPath, FPackageName::GetAssetPackageExtension());
		TestTrue(FString::Printf(TEXT("Blueprint asset exists on disk: %s"), BPPath), IFileManager::Get().FileExists(*DiskPath));

		UBlueprint* BP = LoadObject<UBlueprint>(nullptr, BPPath);
		TestNotNull(FString::Printf(TEXT("Loaded blueprint: %s"), BPPath), BP);
		if (BP)
		{
			int32 EventNodeCount = 0;
			for (UEdGraph* Graph : BP->UbergraphPages)
			{
				if (Graph) EventNodeCount += Graph->Nodes.Num();
			}
			TestEqual(FString::Printf(TEXT("%s has 0 EventGraph nodes"), BPPath), EventNodeCount, 0);
			TestEqual(FString::Printf(TEXT("%s has 0 FunctionGraphs"), BPPath), BP->FunctionGraphs.Num(), 0);
			TestEqual(FString::Printf(TEXT("%s has 0 MacroGraphs"), BPPath), BP->MacroGraphs.Num(), 0);
		}
	}

	// Verify DA_Demo_Torch EquippedActorClass
	{
		UNI_ItemDefinition* TorchDef = LoadObject<UNI_ItemDefinition>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_Torch.DA_Demo_Torch"));
		TestNotNull(TEXT("TorchDef loaded for verification"), TorchDef);
		if (TorchDef)
		{
			TestEqual(TEXT("Torch EquippedActorClass points to BP_NI_Demo_EquippedTorchActor_C"),
				TorchDef->GetEquippedActorClass().ToString(),
				TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_EquippedTorchActor.BP_NI_Demo_EquippedTorchActor_C"));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_DemoLevelMilestone3ChallengerTest,
	"NormalInventory.DemoLevel.Milestone3Challenger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_DemoLevelMilestone3ChallengerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("M3ChallengerWorld"));
	if (!World) return false;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.OwningGameInstance = GameInstance;
	World->SetGameInstance(GameInstance);
	WorldContext.SetCurrentWorld(World);
	GameInstance->Init();

	// =========================================================================
	// 1. Challenge BP_NI_Demo_Pickup_Generic (Actors/)
	// =========================================================================
	const FString PickupPaths[] = {
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_Pickup_Generic")
	};
	for (const FString& PackagePath : PickupPaths)
	{
		UBlueprint* BP = LoadObject<UBlueprint>(nullptr, *PackagePath);
		TestNotNull(FString::Printf(TEXT("%s blueprint loaded"), *PackagePath), BP);
		if (!BP || !BP->GeneratedClass) continue;

		TestTrue(FString::Printf(TEXT("%s inherits ANI_ItemBaseActor"), *PackagePath),
			BP->GeneratedClass->IsChildOf(ANI_ItemBaseActor::StaticClass()));

		// Verify CDO property values
		ANI_ItemBaseActor* CDO = Cast<ANI_ItemBaseActor>(BP->GeneratedClass->GetDefaultObject());
		TestNotNull(FString::Printf(TEXT("%s CDO valid"), *PackagePath), CDO);
		if (CDO)
		{
			FProperty* MeshProp = ANI_ItemBaseActor::StaticClass()->FindPropertyByName(TEXT("bUseDefinitionWorldMesh"));
			TestNotNull(TEXT("bUseDefinitionWorldMesh property exists"), MeshProp);
			if (MeshProp)
			{
				TestTrue(FString::Printf(TEXT("%s CDO bUseDefinitionWorldMesh == true"), *PackagePath),
					*MeshProp->ContainerPtrToValuePtr<bool>(CDO));
			}

			FProperty* PrioProp = ANI_ItemBaseActor::StaticClass()->FindPropertyByName(TEXT("InteractionPriority"));
			TestNotNull(TEXT("InteractionPriority property exists"), PrioProp);
			if (PrioProp)
			{
				TestEqual(FString::Printf(TEXT("%s CDO InteractionPriority == 1.0f"), *PackagePath),
					*PrioProp->ContainerPtrToValuePtr<float>(CDO), 1.0f);
			}
		}

		// Verify spawned instance property values
		ANI_ItemBaseActor* Instance = World->SpawnActor<ANI_ItemBaseActor>(BP->GeneratedClass);
		TestNotNull(FString::Printf(TEXT("%s instance spawned"), *PackagePath), Instance);
		if (Instance)
		{
			FProperty* MeshProp = ANI_ItemBaseActor::StaticClass()->FindPropertyByName(TEXT("bUseDefinitionWorldMesh"));
			if (MeshProp)
			{
				TestTrue(FString::Printf(TEXT("%s instance bUseDefinitionWorldMesh == true"), *PackagePath),
					*MeshProp->ContainerPtrToValuePtr<bool>(Instance));
			}

			FProperty* PrioProp = ANI_ItemBaseActor::StaticClass()->FindPropertyByName(TEXT("InteractionPriority"));
			if (PrioProp)
			{
				TestEqual(FString::Printf(TEXT("%s instance InteractionPriority == 1.0f"), *PackagePath),
					*PrioProp->ContainerPtrToValuePtr<float>(Instance), 1.0f);
			}
			Instance->Destroy();
		}
	}

	// =========================================================================
	// 2. Challenge BP_NI_Demo_EquippedTorchActor, DA_Demo_Torch, & HeldItemVisual
	// =========================================================================
	const FString TorchActorPaths[] = {
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_EquippedTorchActor")
	};
	for (const FString& PackagePath : TorchActorPaths)
	{
		UBlueprint* BP = LoadObject<UBlueprint>(nullptr, *PackagePath);
		TestNotNull(FString::Printf(TEXT("%s blueprint loaded"), *PackagePath), BP);
		if (!BP || !BP->GeneratedClass) continue;

		TestTrue(FString::Printf(TEXT("%s inherits AActor"), *PackagePath),
			BP->GeneratedClass->IsChildOf(AActor::StaticClass()));

		AActor* TorchActor = World->SpawnActor<AActor>(BP->GeneratedClass);
		TestNotNull(FString::Printf(TEXT("%s spawned in world"), *PackagePath), TorchActor);
		if (TorchActor)
		{
			TestNotNull(TEXT("TorchActor has root component"), TorchActor->GetRootComponent());
			if (TorchActor->GetRootComponent())
			{
				TestTrue(TEXT("TorchActor root is USceneComponent"),
					TorchActor->GetRootComponent()->IsA(USceneComponent::StaticClass()));
			}

			UStaticMeshComponent* MeshComp = TorchActor->FindComponentByClass<UStaticMeshComponent>();
			TestNotNull(TEXT("TorchActor has StaticMeshComponent"), MeshComp);
			if (MeshComp)
			{
				TestNotNull(TEXT("Torch StaticMesh is valid"), MeshComp->GetStaticMesh().Get());
				if (MeshComp->GetStaticMesh())
				{
					TestEqual(TEXT("Torch StaticMesh name is Cylinder"),
						MeshComp->GetStaticMesh()->GetName(), TEXT("Cylinder"));
				}
				TestEqual(TEXT("Torch StaticMesh relative scale is (0.1, 0.1, 0.6)"),
					MeshComp->GetRelativeScale3D(), FVector(0.1f, 0.1f, 0.6f));
			}

			UPointLightComponent* LightComp = TorchActor->FindComponentByClass<UPointLightComponent>();
			TestNotNull(TEXT("TorchActor has PointLightComponent"), LightComp);
			if (LightComp)
			{
				TestEqual(TEXT("Torch Light Intensity == 2000.f"), LightComp->Intensity, 2000.f);
				TestEqual(TEXT("Torch Light AttenuationRadius == 800.f"), LightComp->AttenuationRadius, 800.f);
				TestEqual(TEXT("Torch Light RelativeLocation Z == 35.f"), LightComp->GetRelativeLocation().Z, 35.0);
			}
			TorchActor->Destroy();
		}
	}

	// Verify DA_Demo_Torch EquippedActorClass and ANI_DemoCharacter ChildActor instantiation
	{
		UNI_ItemDefinition* TorchDef = LoadObject<UNI_ItemDefinition>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_Torch.DA_Demo_Torch"));
		TestNotNull(TEXT("DA_Demo_Torch loaded for attachment challenge"), TorchDef);
		if (TorchDef)
		{
			if (UNI_ItemRegistrySubsystem* Registry = UNI_ItemRegistrySubsystem::Get(World)) Registry->RegisterItemDefinition(TorchDef);

			TestEqual(TEXT("DA_Demo_Torch EquippedActorClass path"),
				TorchDef->GetEquippedActorClass().ToString(),
				TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_EquippedTorchActor.BP_NI_Demo_EquippedTorchActor_C"));

			UClass* TorchActorClass = TorchDef->GetEquippedActorClass().LoadSynchronous();
			TestNotNull(TEXT("TorchActorClass loaded synchronously"), TorchActorClass);

			static IConsoleVariable* DelayFramesCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("s.StreamableDelegateDelayFrames"));
			const int32 PrevDelayFrames = DelayFramesCVar ? DelayFramesCVar->GetInt() : 1;
			if (DelayFramesCVar) DelayFramesCVar->Set(0, ECVF_SetByCode);

			ANI_DemoCharacter* DemoChar = World->SpawnActor<ANI_DemoCharacter>();
			TestNotNull(TEXT("ANI_DemoCharacter spawned"), DemoChar);
			if (DemoChar)
			{
				const FNI_ItemManifest TorchManifest = TorchDef->BuildManifest(1);
				FGameplayTag EquipFailure;
				const bool bCanEquip = DemoChar->CanEquipItem(DemoChar, Equipment::Slot::MainHand.GetTag(), TorchManifest, EquipFailure);
				TestTrue(TEXT("DemoChar CanEquipItem Torch in MainHand"), bCanEquip);

				const FNI_EquipmentOperationResult EquipResult = DemoChar->EquipItem(DemoChar, Equipment::Slot::MainHand.GetTag(), TorchManifest);
				TestTrue(TEXT("DemoChar EquipItem Torch succeeded"), EquipResult.bSuccess);

				UNI_HeldItemVisualComponent* HeldVis = DemoChar->FindComponentByClass<UNI_HeldItemVisualComponent>();
				TestNotNull(TEXT("HeldItemVisualComponent exists on DemoChar"), HeldVis);
				if (HeldVis)
				{
					if (HeldVis->HeldItemLoadHandle.IsValid())
					{
						HeldVis->HeldItemLoadHandle->WaitUntilComplete();
					}
					FlushAsyncLoading();

					TestEqual(TEXT("HeldVis has Torch tag"), HeldVis->GetHeldItemTag(), TorchDef->GetItemTag());

					// Verify ChildActorComponent is created on DemoChar and has valid child actor
					UChildActorComponent* ChildComp = DemoChar->FindComponentByClass<UChildActorComponent>();
					TestNotNull(TEXT("ChildActorComponent created on DemoChar"), ChildComp);
					if (ChildComp)
					{
						TestEqual(TEXT("ChildActorClass matches BP_NI_Demo_EquippedTorchActor_C"),
							ChildComp->GetChildActorClass().Get(), TorchActorClass);
						AActor* SpawnedChild = ChildComp->GetChildActor();
						TestNotNull(TEXT("Child actor spawned via ChildActorComponent"), SpawnedChild);
						if (SpawnedChild)
						{
							TestNotNull(TEXT("Spawned child actor has PointLightComponent"),
								SpawnedChild->FindComponentByClass<UPointLightComponent>());
							TestNotNull(TEXT("Spawned child actor has StaticMeshComponent"),
								SpawnedChild->FindComponentByClass<UStaticMeshComponent>());
						}
					}
				}
				DemoChar->Destroy();
			}
			if (DelayFramesCVar) DelayFramesCVar->Set(PrevDelayFrames, ECVF_SetByCode);
		}
	}

	// =========================================================================
	// 3. Challenge BP_NI_Demo_Chest_Filter (Container Filtering & Bypass Tests)
	// =========================================================================
	const FString ChestPaths[] = {
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_Chest_Filter")
	};
	for (const FString& PackagePath : ChestPaths)
	{
		UBlueprint* BP = LoadObject<UBlueprint>(nullptr, *PackagePath);
		TestNotNull(FString::Printf(TEXT("%s blueprint loaded"), *PackagePath), BP);
		if (!BP || !BP->GeneratedClass) continue;

		TestTrue(FString::Printf(TEXT("%s inherits ANI_InventoryInteractableActor"), *PackagePath),
			BP->GeneratedClass->IsChildOf(ANI_InventoryInteractableActor::StaticClass()));

		ANI_InventoryInteractableActor* ChestActor = World->SpawnActor<ANI_InventoryInteractableActor>(BP->GeneratedClass);
		TestNotNull(FString::Printf(TEXT("%s spawned in world"), *PackagePath), ChestActor);
		if (!ChestActor) continue;

		UNI_InventoryBaseComponent* ChestInv = ChestActor->GetInventoryComponent();
		TestNotNull(TEXT("Chest has InventoryComponent"), ChestInv);
		if (!ChestInv) { ChestActor->Destroy(); continue; }

		TestEqual(TEXT("Chest slot count == 12"), ChestInv->GetInventorySlotCount(), 12);
		TestFalse(TEXT("Chest bAllowNestedContainers == false"), ChestInv->AllowsNestedContainers());
		TestEqual(TEXT("Chest PersistentInventoryId"), ChestInv->GetPersistentInventoryId(), TEXT("Demo_Chest_Filter"));

		// Load test item definitions
		UNI_ItemDefinition* BluePotionDef = LoadObject<UNI_ItemDefinition>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_BluePotion_S.DA_Demo_BluePotion_S"));
		UNI_ItemDefinition* ContainerDef = LoadObject<UNI_ItemDefinition>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_ContainerBag.DA_Demo_ContainerBag"));
		UNI_ItemDefinition* ToolDef = LoadObject<UNI_ItemDefinition>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_WateringCan.DA_Demo_WateringCan"));
		UNI_ItemDefinition* MaterialDef = LoadObject<UNI_ItemDefinition>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_Seed.DA_Demo_Seed"));
		UNI_ItemDefinition* WeaponDef = LoadObject<UNI_ItemDefinition>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_ScorchWeapon.DA_Demo_ScorchWeapon"));
		UNI_ItemDefinition* RedPotionDef = LoadObject<UNI_ItemDefinition>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_RedPotion_S.DA_Demo_RedPotion_S"));

		TestNotNull(TEXT("BluePotionDef loaded"), BluePotionDef);
		TestNotNull(TEXT("ContainerDef loaded"), ContainerDef);
		TestNotNull(TEXT("ToolDef loaded"), ToolDef);
		TestNotNull(TEXT("MaterialDef loaded"), MaterialDef);
		TestNotNull(TEXT("WeaponDef loaded"), WeaponDef);
		TestNotNull(TEXT("RedPotionDef loaded"), RedPotionDef);

		if (!BluePotionDef || !ContainerDef || !ToolDef || !MaterialDef || !WeaponDef || !RedPotionDef)
		{
			ChestActor->Destroy();
			continue;
		}

		const FNI_ItemManifest BlueManifest = BluePotionDef->BuildManifest(1);
		const FNI_ItemManifest ContManifest = ContainerDef->BuildManifest(1);
		const FNI_ItemManifest ToolManifest = ToolDef->BuildManifest(1);
		const FNI_ItemManifest MatManifest = MaterialDef->BuildManifest(1);
		const FNI_ItemManifest WeapManifest = WeaponDef->BuildManifest(1);
		const FNI_ItemManifest RedManifest = RedPotionDef->BuildManifest(1);

		// Container-level admission checks
		TestFalse(TEXT("Chest rejects Blue Potion (ContainerBlockedItemTags)"), ChestInv->CanAcceptManifestAsItem(BlueManifest));
		TestFalse(TEXT("Chest rejects Container Bag (!bAllowNestedContainers)"), ChestInv->CanAcceptManifestAsItem(ContManifest));
		TestTrue(TEXT("Chest accepts Tool"), ChestInv->CanAcceptManifestAsItem(ToolManifest));
		TestTrue(TEXT("Chest accepts Material"), ChestInv->CanAcceptManifestAsItem(MatManifest));
		TestTrue(TEXT("Chest accepts Red Potion"), ChestInv->CanAcceptManifestAsItem(RedManifest));

		// Slot filter rule checks
		// Slots 0..2: Tools only
		for (int32 Slot = 0; Slot <= 2; ++Slot)
		{
			TestTrue(FString::Printf(TEXT("Slot %d accepts Tool"), Slot), ChestInv->CanSlotAcceptManifest(Slot, ToolManifest));
			TestFalse(FString::Printf(TEXT("Slot %d rejects Material"), Slot), ChestInv->CanSlotAcceptManifest(Slot, MatManifest));
			TestFalse(FString::Printf(TEXT("Slot %d rejects Weapon"), Slot), ChestInv->CanSlotAcceptManifest(Slot, WeapManifest));
			TestFalse(FString::Printf(TEXT("Slot %d rejects RedPotion"), Slot), ChestInv->CanSlotAcceptManifest(Slot, RedManifest));
			TestFalse(FString::Printf(TEXT("Slot %d rejects BluePotion"), Slot), ChestInv->CanSlotAcceptManifest(Slot, BlueManifest));
			TestFalse(FString::Printf(TEXT("Slot %d rejects Container"), Slot), ChestInv->CanSlotAcceptManifest(Slot, ContManifest));
		}

		// Slots 3..5: Materials only
		for (int32 Slot = 3; Slot <= 5; ++Slot)
		{
			TestTrue(FString::Printf(TEXT("Slot %d accepts Material"), Slot), ChestInv->CanSlotAcceptManifest(Slot, MatManifest));
			TestFalse(FString::Printf(TEXT("Slot %d rejects Tool"), Slot), ChestInv->CanSlotAcceptManifest(Slot, ToolManifest));
			TestFalse(FString::Printf(TEXT("Slot %d rejects Weapon"), Slot), ChestInv->CanSlotAcceptManifest(Slot, WeapManifest));
			TestFalse(FString::Printf(TEXT("Slot %d rejects RedPotion"), Slot), ChestInv->CanSlotAcceptManifest(Slot, RedManifest));
			TestFalse(FString::Printf(TEXT("Slot %d rejects BluePotion"), Slot), ChestInv->CanSlotAcceptManifest(Slot, BlueManifest));
			TestFalse(FString::Printf(TEXT("Slot %d rejects Container"), Slot), ChestInv->CanSlotAcceptManifest(Slot, ContManifest));
		}

		// Slots 6..11: General slots (no filter rule)
		for (int32 Slot = 6; Slot <= 11; ++Slot)
		{
			TestTrue(FString::Printf(TEXT("Slot %d accepts Tool"), Slot), ChestInv->CanSlotAcceptManifest(Slot, ToolManifest));
			TestTrue(FString::Printf(TEXT("Slot %d accepts Material"), Slot), ChestInv->CanSlotAcceptManifest(Slot, MatManifest));
			TestTrue(FString::Printf(TEXT("Slot %d accepts Weapon"), Slot), ChestInv->CanSlotAcceptManifest(Slot, WeapManifest));
			TestTrue(FString::Printf(TEXT("Slot %d accepts RedPotion"), Slot), ChestInv->CanSlotAcceptManifest(Slot, RedManifest));
			TestFalse(FString::Printf(TEXT("Slot %d rejects BluePotion"), Slot), ChestInv->CanSlotAcceptManifest(Slot, BlueManifest));
			TestFalse(FString::Printf(TEXT("Slot %d rejects Container"), Slot), ChestInv->CanSlotAcceptManifest(Slot, ContManifest));
		}

		// Bypass tests via TryAddItemManifestAtomic
		const FNI_InventoryOperationResult BlueOp = ChestInv->TryAddItemManifestAtomic(BlueManifest);
		TestFalse(TEXT("Atomic add BluePotion blocked"), BlueOp.bSuccess);
		TestEqual(TEXT("BluePotion failure is FilterRejected"), BlueOp.FailureReason, ENI_InventoryOperationFailureReason::FilterRejected);

		const FNI_InventoryOperationResult ContOp = ChestInv->TryAddItemManifestAtomic(ContManifest);
		TestFalse(TEXT("Atomic add ContainerBag blocked"), ContOp.bSuccess);
		TestEqual(TEXT("ContainerBag failure is InvalidTarget"), ContOp.FailureReason, ENI_InventoryOperationFailureReason::InvalidTarget);

		const FNI_InventoryOperationResult ToolOp = ChestInv->TryAddItemManifestAtomic(ToolManifest);
		TestTrue(TEXT("Atomic add Tool succeeds"), ToolOp.bSuccess);

		const FNI_InventoryOperationResult MatOp = ChestInv->TryAddItemManifestAtomic(MatManifest);
		TestTrue(TEXT("Atomic add Material succeeds"), MatOp.bSuccess);

		ChestActor->Destroy();
	}

	// =========================================================================
	// 4. Challenge BP_NI_Demo_NPC_LootDummy (Actors/)
	// =========================================================================
	const FString NpcDummyPaths[] = {
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_NPC_LootDummy")
	};
	for (const FString& PackagePath : NpcDummyPaths)
	{
		UBlueprint* BP = LoadObject<UBlueprint>(nullptr, *PackagePath);
		TestNotNull(FString::Printf(TEXT("%s blueprint loaded"), *PackagePath), BP);
		if (!BP || !BP->GeneratedClass) continue;

		TestTrue(FString::Printf(TEXT("%s inherits APawn"), *PackagePath),
			BP->GeneratedClass->IsChildOf(APawn::StaticClass()));

		APawn* DummyPawn = World->SpawnActor<APawn>(BP->GeneratedClass);
		TestNotNull(FString::Printf(TEXT("%s spawned in world"), *PackagePath), DummyPawn);
		if (!DummyPawn) continue;

		UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(DummyPawn->GetRootComponent());
		TestNotNull(TEXT("Dummy has root CapsuleComponent"), Capsule);
		if (Capsule)
		{
			TestEqual(TEXT("Capsule radius == 42.f"), Capsule->GetUnscaledCapsuleRadius(), 42.f);
			TestEqual(TEXT("Capsule half-height == 96.f"), Capsule->GetUnscaledCapsuleHalfHeight(), 96.f);
			const FName ProfileName = Capsule->GetCollisionProfileName();
			TestTrue(TEXT("Capsule collision profile is Pawn or Custom (with Visibility blocked)"),
				ProfileName == FName(TEXT("Pawn")) || ProfileName == FName(TEXT("Custom")));
			TestEqual(TEXT("Capsule blocks ECC_Visibility"), Capsule->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
		}

		USkeletalMeshComponent* SkelMesh = DummyPawn->FindComponentByClass<USkeletalMeshComponent>();
		TestNotNull(TEXT("Dummy has SkeletalMeshComponent"), SkelMesh);
		if (SkelMesh)
		{
			TestNotNull(TEXT("Dummy SkeletalMesh asset is loaded"), SkelMesh->GetSkeletalMeshAsset());
			if (SkelMesh->GetSkeletalMeshAsset())
			{
				TestEqual(TEXT("Dummy SkeletalMesh name is SK_Mannequin"),
					SkelMesh->GetSkeletalMeshAsset()->GetName(), TEXT("SK_Mannequin"));
			}
			TestEqual(TEXT("Dummy mesh relative location Z == -90.f"), SkelMesh->GetRelativeLocation().Z, -90.0);
		}

		UNI_InventoryBaseComponent* DummyInv = DummyPawn->FindComponentByClass<UNI_InventoryBaseComponent>();
		TestNotNull(TEXT("Dummy has InventoryBaseComponent"), DummyInv);
		if (DummyInv)
		{
			TestEqual(TEXT("Dummy slot count == 10"), DummyInv->GetInventorySlotCount(), 10);
			TestEqual(TEXT("Dummy PersistentInventoryId"), DummyInv->GetPersistentInventoryId(), TEXT("Demo_NPC_LootDummy"));
			TestFalse(TEXT("Dummy bAutoResolveTarget == false"), DummyInv->IsAutoResolveTarget());
			TestTrue(TEXT("Dummy bAllowExternalInteraction == true"), DummyInv->SupportsExternalInteraction());
		}

		UClass* InteractionClass = ANI_InventoryInteractableActor::GetDefaultInventoryInteractionComponentClass();
		if (!InteractionClass) InteractionClass = UNI_InventoryInteractionComponent::StaticClass();
		TestNotNull(TEXT("InteractionClass resolved"), InteractionClass);
		if (InteractionClass)
		{
			UActorComponent* InterComp = DummyPawn->FindComponentByClass(InteractionClass);
			TestNotNull(TEXT("Dummy has InventoryInteractionComponent"), InterComp);
		}

		DummyPawn->Destroy();
	}

	// =========================================================================
	// 5. Challenge "Zero Blueprint Logic" Across All 6 Blueprint Paths
	// =========================================================================
	const TCHAR* AllBlueprints[] = {
		TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_Signboard"),
		TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_ControlCenter"),
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_Pickup_Generic"),
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_EquippedTorchActor"),
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_Chest_Filter"),
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_NPC_LootDummy")
	};

	for (const TCHAR* BPPath : AllBlueprints)
	{
		UBlueprint* BP = LoadObject<UBlueprint>(nullptr, BPPath);
		TestNotNull(FString::Printf(TEXT("%s loaded for zero-logic check"), BPPath), BP);
		if (!BP) continue;

		int32 EventNodes = 0;
		for (UEdGraph* Graph : BP->UbergraphPages)
		{
			if (Graph) EventNodes += Graph->Nodes.Num();
		}
		TestEqual(FString::Printf(TEXT("%s EventGraph node count == 0"), BPPath), EventNodes, 0);
		TestEqual(FString::Printf(TEXT("%s FunctionGraphs.Num() == 0"), BPPath), BP->FunctionGraphs.Num(), 0);
		TestEqual(FString::Printf(TEXT("%s MacroGraphs.Num() == 0"), BPPath), BP->MacroGraphs.Num(), 0);
		TestEqual(FString::Printf(TEXT("%s DelegateSignatureGraphs.Num() == 0"), BPPath), BP->DelegateSignatureGraphs.Num(), 0);
	}

	if (World->GetGameInstance()) World->GetGameInstance()->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_DemoLevelWidgetEmpiricalChallengeTest,
	"NormalInventory.DemoLevel.WidgetEmpiricalChallenge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_DemoLevelWidgetEmpiricalChallengeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Inspect all 109 BindWidget properties in UNI_DemoControlCenterWidget
	int32 TotalBindWidgetProps = 0;
	TArray<FName> MissingWidgets;
	TArray<FName> MismatchedWidgets;

	UWidgetBlueprint* WBP_CC = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_ControlCenter.WBP_NI_Demo_ControlCenter"));
	TestNotNull(TEXT("WBP_NI_Demo_ControlCenter loaded"), WBP_CC);
	if (!WBP_CC || !WBP_CC->WidgetTree) return false;

	for (TFieldIterator<FProperty> PropIt(UNI_DemoControlCenterWidget::StaticClass()); PropIt; ++PropIt)
	{
		FProperty* Prop = *PropIt;
		if (!Prop->HasMetaData(TEXT("BindWidget"))) continue;
		++TotalBindWidgetProps;

		FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(Prop);
		if (!ObjProp || !ObjProp->PropertyClass || !ObjProp->PropertyClass->IsChildOf(UWidget::StaticClass())) continue;

		UWidget* BoundWidget = WBP_CC->WidgetTree->FindWidget(Prop->GetFName());
		if (!BoundWidget) MissingWidgets.Add(Prop->GetFName());
		else if (!BoundWidget->GetClass()->IsChildOf(ObjProp->PropertyClass)) MismatchedWidgets.Add(Prop->GetFName());
	}

	TestEqual(TEXT("Total BindWidget count in UNI_DemoControlCenterWidget is exactly 109"), TotalBindWidgetProps, 109);
	TestEqual(TEXT("No missing BindWidgets in WBP_NI_Demo_ControlCenter"), MissingWidgets.Num(), 0);
	TestEqual(TEXT("No mismatched class BindWidgets in WBP_NI_Demo_ControlCenter"), MismatchedWidgets.Num(), 0);

	// 2. Inspect WBP_NI_Demo_Signboard
	UWidgetBlueprint* WBP_Sign = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_Signboard.WBP_NI_Demo_Signboard"));
	TestNotNull(TEXT("WBP_NI_Demo_Signboard loaded"), WBP_Sign);
	if (WBP_Sign && WBP_Sign->WidgetTree)
	{
		const FName SignWidgets[] = {
			TEXT("Border_Accent"),
			TEXT("Text_ZoneTitle"),
			TEXT("Text_PlayerSteps"),
			TEXT("Text_ExpectedResult"),
			TEXT("Text_QACheckpoint")
		};
		for (const FName& WName : SignWidgets)
		{
			UWidget* FoundW = WBP_Sign->WidgetTree->FindWidget(WName);
			TestNotNull(FString::Printf(TEXT("Signboard widget %s exists in WidgetTree"), *WName.ToString()), FoundW);
		}
	}

	// 3. Challenge Layout Hierarchy: Switcher_Tabs, ScrollBox_AuditLog, ScrollBox_LostAndFound
	UWidgetSwitcher* Switcher = WBP_CC->WidgetTree->FindWidget<UWidgetSwitcher>(TEXT("Switcher_Tabs"));
	TestNotNull(TEXT("Switcher_Tabs exists in WBP_CC"), Switcher);
	if (Switcher)
	{
		const int32 SwitcherChildCount = Switcher->GetChildrenCount();
		TestEqual(TEXT("Switcher_Tabs child count in WBP_NI_Demo_ControlCenter is 6"), SwitcherChildCount, 6);
	}

	UScrollBox* AuditLog = WBP_CC->WidgetTree->FindWidget<UScrollBox>(TEXT("ScrollBox_AuditLog"));
	TestNotNull(TEXT("ScrollBox_AuditLog exists in WBP_CC"), AuditLog);

	UScrollBox* LostAndFound = WBP_CC->WidgetTree->FindWidget<UScrollBox>(TEXT("ScrollBox_LostAndFound"));
	TestNotNull(TEXT("ScrollBox_LostAndFound exists in WBP_CC"), LostAndFound);

	// 4. Instantiation and runtime binding test
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (World && WBP_CC->GeneratedClass)
	{
		if (UWidgetBlueprintGeneratedClass* BPGClass = Cast<UWidgetBlueprintGeneratedClass>(WBP_CC->GeneratedClass.Get()))
		{
			BPGClass->bCanCallInitializedWithoutPlayerContext = true;
		}

		TSubclassOf<UUserWidget> WidgetClass(WBP_CC->GeneratedClass.Get());
		UNI_DemoControlCenterWidget* CCWidget = CreateWidget<UNI_DemoControlCenterWidget>(World, WidgetClass);
		TestNotNull(TEXT("CreateWidget<UNI_DemoControlCenterWidget> succeeded"), CCWidget);
		if (CCWidget)
		{
			int32 UnboundPointerCount = 0;
			for (TFieldIterator<FProperty> PropIt(UNI_DemoControlCenterWidget::StaticClass()); PropIt; ++PropIt)
			{
				FProperty* Prop = *PropIt;
				if (!Prop->HasMetaData(TEXT("BindWidget"))) continue;
				FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(Prop);
				if (!ObjProp) continue;

				UObject* BoundVal = ObjProp->GetObjectPropertyValue(ObjProp->ContainerPtrToValuePtr<void>(CCWidget));
				if (!BoundVal) ++UnboundPointerCount;
			}
			TestEqual(TEXT("All 109 reflected member pointers bound in instantiated widget"), UnboundPointerCount, 0);

			if (CCWidget->ScrollBox_AuditLog)
			{
				const int32 PreCount = CCWidget->ScrollBox_AuditLog->GetChildrenCount();
				CCWidget->AddAuditLogEntry(TEXT("Challenge"), TEXT("Test Message"), FLinearColor::Green);
				TestEqual(TEXT("AddAuditLogEntry adds child to ScrollBox_AuditLog"), CCWidget->ScrollBox_AuditLog->GetChildrenCount(), PreCount + 1);
			}

			// Empirically challenge tab switching across all 6 indices (0..5) via both button broadcast and direct member call
			if (CCWidget->Switcher_Tabs)
			{
				if (CCWidget->Btn_Tab_Capacity)
				{
					CCWidget->Btn_Tab_Capacity->OnClicked.Broadcast();
					TestEqual(TEXT("Btn_Tab_Capacity broadcast sets active widget index 1"), CCWidget->Switcher_Tabs->GetActiveWidgetIndex(), 1);
				}
				if (CCWidget->Btn_Tab_Durability)
				{
					CCWidget->Btn_Tab_Durability->OnClicked.Broadcast();
					TestEqual(TEXT("Btn_Tab_Durability broadcast sets active widget index 2"), CCWidget->Switcher_Tabs->GetActiveWidgetIndex(), 2);
				}
				if (CCWidget->Btn_Tab_MultiInv)
				{
					CCWidget->Btn_Tab_MultiInv->OnClicked.Broadcast();
					TestEqual(TEXT("Btn_Tab_MultiInv broadcast sets active widget index 3"), CCWidget->Switcher_Tabs->GetActiveWidgetIndex(), 3);
				}
				if (CCWidget->Btn_Tab_ShopSecurity)
				{
					CCWidget->Btn_Tab_ShopSecurity->OnClicked.Broadcast();
					TestEqual(TEXT("Btn_Tab_ShopSecurity broadcast sets active widget index 4"), CCWidget->Switcher_Tabs->GetActiveWidgetIndex(), 4);
				}
				if (CCWidget->Btn_Tab_SaveNet)
				{
					CCWidget->Btn_Tab_SaveNet->OnClicked.Broadcast();
					TestEqual(TEXT("Btn_Tab_SaveNet broadcast sets active widget index 5"), CCWidget->Switcher_Tabs->GetActiveWidgetIndex(), 5);
				}
				if (CCWidget->Btn_Tab_Spawner)
				{
					CCWidget->Btn_Tab_Spawner->OnClicked.Broadcast();
					TestEqual(TEXT("Btn_Tab_Spawner broadcast sets active widget index 0"), CCWidget->Switcher_Tabs->GetActiveWidgetIndex(), 0);
				}

				// Direct method invocation challenge
				CCWidget->OnClickTabSaveNet();
				TestEqual(TEXT("OnClickTabSaveNet sets active widget index 5"), CCWidget->Switcher_Tabs->GetActiveWidgetIndex(), 5);
				CCWidget->OnClickTabShopSecurity();
				TestEqual(TEXT("OnClickTabShopSecurity sets active widget index 4"), CCWidget->Switcher_Tabs->GetActiveWidgetIndex(), 4);
				CCWidget->OnClickTabMultiInv();
				TestEqual(TEXT("OnClickTabMultiInv sets active widget index 3"), CCWidget->Switcher_Tabs->GetActiveWidgetIndex(), 3);
				CCWidget->OnClickTabDurability();
				TestEqual(TEXT("OnClickTabDurability sets active widget index 2"), CCWidget->Switcher_Tabs->GetActiveWidgetIndex(), 2);
				CCWidget->OnClickTabCapacity();
				TestEqual(TEXT("OnClickTabCapacity sets active widget index 1"), CCWidget->Switcher_Tabs->GetActiveWidgetIndex(), 1);
				CCWidget->OnClickTabSpawner();
				TestEqual(TEXT("OnClickTabSpawner sets active widget index 0"), CCWidget->Switcher_Tabs->GetActiveWidgetIndex(), 0);
			}

			// Empirically challenge ScrollBox_LostAndFound empty placeholder, population, claiming, and cleanup
			if (CCWidget->ScrollBox_LostAndFound)
			{
				AActor* TestActor = World->SpawnActor<AActor>();
				UNI_InventoryBaseComponent* TestInv = NewObject<UNI_InventoryBaseComponent>(TestActor);
				TestInv->RegisterComponent();
				CCWidget->SubscribedMainInventory = TestInv;

				// 1. Verify placeholder text when Lost & Found is empty
				CCWidget->RefreshLostAndFoundList();
				TestEqual(TEXT("Empty Lost & Found has 1 child widget (placeholder)"), CCWidget->ScrollBox_LostAndFound->GetChildrenCount(), 1);
				if (UTextBlock* EmptyTB = Cast<UTextBlock>(CCWidget->ScrollBox_LostAndFound->GetChildAt(0)))
				{
					TestTrue(TEXT("Placeholder text contains 'No items in Lost & Found'"),
						EmptyTB->GetText().ToString().Contains(TEXT("No items in Lost & Found")));
				}

				// 2. Verify population after injecting corrupted save data
				CCWidget->OnClickInjectCorruptedSaveData();
				TestTrue(TEXT("ScrollBox_LostAndFound has entries after injecting corrupted data"), CCWidget->ScrollBox_LostAndFound->GetChildrenCount() > 0);
				if (UTextBlock* EntryTB = Cast<UTextBlock>(CCWidget->ScrollBox_LostAndFound->GetChildAt(0)))
				{
					const FString EntryStr = EntryTB->GetText().ToString();
					TestTrue(TEXT("Entry text contains 'Qty: 5'"), EntryStr.Contains(TEXT("Qty: 5")));
					TestTrue(TEXT("Entry text contains 'Reason:'"), EntryStr.Contains(TEXT("Reason:")));
				}

				// 3. Verify claiming updates the list appropriately
				CCWidget->OnClickClaimLostAndFound();
				TestTrue(TEXT("ScrollBox_LostAndFound contains valid child widgets after claiming"), CCWidget->ScrollBox_LostAndFound->GetChildrenCount() >= 1);

				// 4. Verify clearing SubscribedMainInventory cleans up safely
				CCWidget->SubscribedMainInventory = nullptr;
				CCWidget->RefreshLostAndFoundList();
				TestEqual(TEXT("RefreshLostAndFoundList with null inventory clears scrollbox"), CCWidget->ScrollBox_LostAndFound->GetChildrenCount(), 0);

				if (TestActor) TestActor->Destroy();
			}
		}

		World->DestroyWorld(false);
	}

	// 5. Challenge Missing BindWidget Compiler Warning & Runtime Nullptr Behavior
	{
		UPackage* TempPkg = CreatePackage(TEXT("/Engine/Transient/Test_MissingBindWidget"));
		UWidgetBlueprint* MissingWBP = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
			UNI_DemoSignboardWidget::StaticClass(),
			TempPkg,
			TEXT("WBP_MissingBindWidget"),
			BPTYPE_Normal,
			UWidgetBlueprint::StaticClass(),
			UWidgetBlueprintGeneratedClass::StaticClass()));

		if (MissingWBP)
		{
			MissingWBP->WidgetTree = NewObject<UWidgetTree>(MissingWBP, TEXT("WidgetTree"));
			UTextBlock* TB = MissingWBP->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Text_ZoneTitle"));
			MissingWBP->WidgetTree->RootWidget = TB;

			// In UMG, missing BindWidget emits a compiler warning (BS_UpToDateWithWarnings)
			FKismetEditorUtilities::CompileBlueprint(MissingWBP);
			TestTrue(TEXT("Compiler emits warning and marks BS_UpToDateWithWarnings when required BindWidget is missing"),
				MissingWBP->Status == BS_UpToDateWithWarnings);

			// At runtime, the missing pointer remains nullptr without crashing CreateWidget
			UWorld* MissingWorld = UWorld::CreateWorld(EWorldType::Game, false);
			if (MissingWorld && MissingWBP->GeneratedClass)
			{
				TSubclassOf<UUserWidget> MissingClass = Cast<UClass>(MissingWBP->GeneratedClass);
				UNI_DemoSignboardWidget* MissingInst = CreateWidget<UNI_DemoSignboardWidget>(MissingWorld, MissingClass);
				if (MissingInst)
				{
					TestNull(TEXT("Unbound pointer Border_Accent is nullptr at runtime"), MissingInst->Border_Accent.Get());
				}
				MissingWorld->DestroyWorld(false);
			}
		}
	}

	// 6. Verify Zero BP Logic across all Milestone M3 Blueprints
	const TCHAR* BlueprintsToCheck[] = {
		TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_ControlCenter"),
		TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_Signboard"),
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_Pickup_Generic"),
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_EquippedTorchActor"),
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_Chest_Filter"),
		TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_NPC_LootDummy")
	};
	for (const TCHAR* BPPath : BlueprintsToCheck)
	{
		UBlueprint* BP = LoadObject<UBlueprint>(nullptr, BPPath);
		TestNotNull(FString::Printf(TEXT("Loaded %s for Zero BP Logic check"), BPPath), BP);
		if (BP)
		{
			int32 NodeCount = 0;
			for (UEdGraph* Graph : BP->UbergraphPages)
			{
				if (Graph) NodeCount += Graph->Nodes.Num();
			}
			TestEqual(FString::Printf(TEXT("%s has 0 graph nodes"), BPPath), NodeCount, 0);
			TestEqual(FString::Printf(TEXT("%s has 0 FunctionGraphs"), BPPath), BP->FunctionGraphs.Num(), 0);
			TestEqual(FString::Printf(TEXT("%s has 0 MacroGraphs"), BPPath), BP->MacroGraphs.Num(), 0);
			TestEqual(FString::Printf(TEXT("%s has 0 DelegateSignatureGraphs"), BPPath), BP->DelegateSignatureGraphs.Num(), 0);
		}
	}

	return true;
}

namespace
{
AStaticMeshActor* SpawnStaticMeshBox(
	UWorld* World,
	const FString& InActorName,
	const FVector& InLocation,
	const FVector& InScale,
	UStaticMesh* InMesh,
	const FName& InCollisionProfile = TEXT("BlockAll"),
	const FRotator& InRotation = FRotator::ZeroRotator)
{
	if (!World) return nullptr;
	FActorSpawnParameters SpawnParams;
	SpawnParams.Name = FName(*InActorName);
	SpawnParams.OverrideLevel = World->PersistentLevel;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AStaticMeshActor* SMA = World->SpawnActor<AStaticMeshActor>(
		AStaticMeshActor::StaticClass(), InLocation, InRotation, SpawnParams);
	if (!SMA) return nullptr;

	if (UStaticMeshComponent* SMC = SMA->GetStaticMeshComponent())
	{
		if (InMesh) SMC->SetStaticMesh(InMesh);
		SMC->SetWorldScale3D(InScale);
		SMC->SetCollisionProfileName(InCollisionProfile);
		SMC->SetMobility(EComponentMobility::Static);
	}
	SMA->SetReplicates(false);
	SMA->MarkPackageDirty();
	return SMA;
}

ANI_DemoStationSignActor* SpawnStationSignboard(
	UWorld* World,
	const FString& InActorName,
	const FVector& InLocation,
	const FRotator& InRotation,
	const FText& InTitle,
	const FText& InSteps,
	const FText& InExpected,
	const FText& InCheckpoint,
	const FLinearColor& InColor,
	UClass* InSignboardWBPClass)
{
	if (!World) return nullptr;
	FActorSpawnParameters SpawnParams;
	SpawnParams.Name = FName(*InActorName);
	SpawnParams.OverrideLevel = World->PersistentLevel;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ANI_DemoStationSignActor* Sign = World->SpawnActor<ANI_DemoStationSignActor>(
		ANI_DemoStationSignActor::StaticClass(), InLocation, InRotation, SpawnParams);
	if (!Sign) return nullptr;

	if (InSignboardWBPClass && Sign->SignWidgetComponent)
	{
		Sign->SignWidgetComponent->SetWidgetClass(InSignboardWBPClass);
	}

	Sign->SetupSignboardData(InTitle, InSteps, InExpected, InCheckpoint, InColor);
	Sign->MarkPackageDirty();
	return Sign;
}

ANI_ItemBaseActor* SpawnPickupItemActor(
	UWorld* World,
	const FString& InActorName,
	const FVector& InLocation,
	UNI_ItemDefinition* InItemDef,
	int32 InQuantity = 1,
	ENI_ItemQuality InQuality = ENI_ItemQuality::Common,
	float InPriority = 0.0f,
	const FString& InPickupMessage = TEXT(""),
	FName InPersistentPickupId = NAME_None,
	UClass* InActorClass = nullptr)
{
	if (!World) return nullptr;
	FActorSpawnParameters SpawnParams;
	SpawnParams.Name = FName(*InActorName);
	SpawnParams.OverrideLevel = World->PersistentLevel;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	UClass* ClassToSpawn = InActorClass ? InActorClass : ANI_ItemBaseActor::StaticClass();
	ANI_ItemBaseActor* ItemActor = Cast<ANI_ItemBaseActor>(World->SpawnActor<AActor>(
		ClassToSpawn, InLocation, FRotator::ZeroRotator, SpawnParams));
	if (!ItemActor) return nullptr;

	if (FProperty* QualityProp = ANI_ItemBaseActor::StaticClass()->FindPropertyByName(TEXT("HighlightQuality")))
	{
		if (FEnumProperty* EnumProp = CastField<FEnumProperty>(QualityProp))
		{
			void* PropAddr = EnumProp->ContainerPtrToValuePtr<void>(ItemActor);
			EnumProp->GetUnderlyingProperty()->SetIntPropertyValue(PropAddr, static_cast<int64>(InQuality));
		}
		else if (FByteProperty* ByteProp = CastField<FByteProperty>(QualityProp))
		{
			ByteProp->SetPropertyValue_InContainer(ItemActor, static_cast<uint8>(InQuality));
		}
	}

	if (FFloatProperty* PrioProp = CastField<FFloatProperty>(ANI_ItemBaseActor::StaticClass()->FindPropertyByName(TEXT("InteractionPriority"))))
	{
		PrioProp->SetPropertyValue_InContainer(ItemActor, InPriority);
	}

	if (UNI_ItemComponent* ItemComp = ItemActor->GetItemComponent())
	{
		if (FSoftObjectProperty* DefProp = CastField<FSoftObjectProperty>(UNI_ItemComponent::StaticClass()->FindPropertyByName(TEXT("ItemDefinition"))))
		{
			DefProp->SetPropertyValue_InContainer(ItemComp, FSoftObjectPtr(InItemDef));
		}

		if (!InPickupMessage.IsEmpty())
		{
			if (FStrProperty* MsgProp = CastField<FStrProperty>(UNI_ItemComponent::StaticClass()->FindPropertyByName(TEXT("PickupMessage"))))
			{
				MsgProp->SetPropertyValue_InContainer(ItemComp, InPickupMessage);
			}
		}

		ItemComp->SetPickupQuantity(InQuantity);

		if (!InPersistentPickupId.IsNone())
		{
			ItemComp->SetPersistentPickupId(InPersistentPickupId);
		}

		if (InItemDef)
		{
			ItemComp->InitItemManifest(InItemDef->BuildManifest(InQuantity));
		}
	}

	if (UNI_HighLightStaticMesh* MeshComp = ItemActor->GetItemMesh())
	{
		UStaticMesh* MeshToUse = nullptr;
		if (InItemDef && !InItemDef->GetWorldStaticMesh().IsNull())
		{
			MeshToUse = InItemDef->GetWorldStaticMesh().LoadSynchronous();
		}
		if (!MeshToUse)
		{
			MeshToUse = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		}
		if (MeshToUse)
		{
			MeshComp->SetStaticMesh(MeshToUse);
			if (MeshToUse->GetPathName().StartsWith(TEXT("/Engine/BasicShapes/")))
			{
				MeshComp->SetRelativeScale3D(FVector(0.35f, 0.35f, 0.35f));
			}
		}
	}

	ItemActor->MarkPackageDirty();
	return ItemActor;
}

void SetComponentFloatProperty(UObject* Target, FName PropName, float Value)
{
	if (!Target) return;
	if (FFloatProperty* Prop = CastField<FFloatProperty>(Target->GetClass()->FindPropertyByName(PropName)))
	{
		Prop->SetPropertyValue_InContainer(Target, Value);
	}
}

void SetComponentBoolProperty(UObject* Target, FName PropName, bool Value)
{
	if (!Target) return;
	if (FBoolProperty* Prop = CastField<FBoolProperty>(Target->GetClass()->FindPropertyByName(PropName)))
	{
		Prop->SetPropertyValue_InContainer(Target, Value);
	}
}

void SetInventoryMenuClass(UNI_InventoryBaseComponent* InvComp, UClass* InMenuClass)
{
	if (!InvComp || !InMenuClass) return;
	if (FClassProperty* MenuClassProp = CastField<FClassProperty>(UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("InventoryMenuClass"))))
	{
		MenuClassProp->SetPropertyValue_InContainer(InvComp, InMenuClass);
	}
}

ANI_InventoryInteractableActor* SpawnInventoryInteractableActor(
	UWorld* World,
	const FString& InActorName,
	const FVector& InLocation,
	const FRotator& InRotation,
	UClass* InActorClass,
	UClass* InMenuClass,
	const FNI_InventorySaveData& InSaveData,
	UStaticMesh* InMesh = nullptr,
	const FVector& InMeshScale = FVector(0.8f, 0.8f, 0.8f))
{
	if (!World) return nullptr;
	FActorSpawnParameters SpawnParams;
	SpawnParams.Name = FName(*InActorName);
	SpawnParams.OverrideLevel = World->PersistentLevel;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	UClass* ClassToSpawn = InActorClass ? InActorClass : ANI_InventoryInteractableActor::StaticClass();
	ANI_InventoryInteractableActor* Interactable = Cast<ANI_InventoryInteractableActor>(World->SpawnActor<AActor>(
		ClassToSpawn, InLocation, InRotation, SpawnParams));
	if (!Interactable) return nullptr;

	if (InMesh && Interactable->GetDisplayMesh())
	{
		Interactable->GetDisplayMesh()->SetStaticMesh(InMesh);
		Interactable->GetDisplayMesh()->SetRelativeScale3D(InMeshScale);
		Interactable->GetDisplayMesh()->SetCollisionProfileName(TEXT("BlockAll"));
	}

	if (UNI_InventoryBaseComponent* InvComp = Interactable->GetInventoryComponent())
	{
		SetInventoryMenuClass(InvComp, InMenuClass);
		InvComp->ApplyInventorySaveData(InSaveData);
	}

	Interactable->MarkPackageDirty();
	return Interactable;
}

APawn* SpawnNpcLootDummy(
	UWorld* World,
	const FString& InActorName,
	const FVector& InLocation,
	const FRotator& InRotation,
	UClass* InDummyClass,
	UClass* InMenuClass,
	UNI_ItemDefinition* InSeedDef)
{
	if (!World) return nullptr;
	FActorSpawnParameters SpawnParams;
	SpawnParams.Name = FName(*InActorName);
	SpawnParams.OverrideLevel = World->PersistentLevel;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	UClass* ClassToSpawn = InDummyClass ? InDummyClass : APawn::StaticClass();
	APawn* DummyPawn = World->SpawnActor<APawn>(ClassToSpawn, InLocation, InRotation, SpawnParams);
	if (!DummyPawn) return nullptr;

	if (UNI_InventoryBaseComponent* InvComp = DummyPawn->FindComponentByClass<UNI_InventoryBaseComponent>())
	{
		SetInventoryMenuClass(InvComp, InMenuClass);

		FNI_InventorySaveData SaveData;
		SaveData.InventoryId = FName(TEXT("Demo_NPC_LootDummy"));
		SaveData.bUsesExplicitInventoryId = true;
		SaveData.StorageMode = ENI_InventoryStorageMode::Itemized;
		SaveData.InventorySlotCount = 10;
		SaveData.bAllowExternalInteraction = true;
		SaveData.bAllowPlayerInteraction = true;

		if (InSeedDef)
		{
			FNI_InventoryItemSaveData Entry;
			Entry.SlotIndex = 0;
			Entry.StackCount = 5;
			Entry.ItemTag = InSeedDef->GetItemTag();
			Entry.ItemDefinition = InSeedDef;
			Entry.ItemManifest = InSeedDef->BuildManifest(5);
			SaveData.Items.Add(Entry);
		}

		InvComp->ApplyInventorySaveData(SaveData);
	}

	DummyPawn->MarkPackageDirty();
	return DummyPawn;
}

bool GenerateNormalInventoryDemoMap(FAutomationTestBase* TestRunner, bool bForceOverwrite)
{
	const FString MapPackagePath = TEXT("/NormalInventory/NormalInventoryLevel/Maps/L_NI_NormalInventoryMap");
	const FString MapFileName = FPackageName::LongPackageNameToFilename(MapPackagePath, FPackageName::GetMapPackageExtension());

	if (!bForceOverwrite && FPaths::FileExists(MapFileName))
	{
		if (TestRunner) TestRunner->TestTrue(TEXT("L_NI_NormalInventoryMap already exists on disk (idempotent skip)"), true);
		return true;
	}

	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!World)
	{
		if (TestRunner) TestRunner->TestNotNull(TEXT("NewBlankMap should create valid editor world"), World);
		return false;
	}

	if (AWorldSettings* WS = World->GetWorldSettings())
	{
		WS->DefaultGameMode = ANI_DemoGameMode::StaticClass();
	}

	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UClass* SignboardWBPClass = LoadClass<UUserWidget>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_Signboard.WBP_NI_Demo_Signboard_C"));
	UClass* ChestWidgetClass = LoadClass<UUserWidget>(nullptr, TEXT("/NormalInventory/UI/Chest/WBP_ChestWidget.WBP_ChestWidget_C"));
	UClass* ShopWidgetClass = LoadClass<UUserWidget>(nullptr, TEXT("/NormalInventory/UI/Shop/WBP_ShopWidget.WBP_ShopWidget_C"));
	UClass* GenericPickupClass = LoadClass<AActor>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_Pickup_Generic.BP_NI_Demo_Pickup_Generic_C"));
	UClass* ChestFilterBPClass = LoadClass<ANI_InventoryInteractableActor>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_Chest_Filter.BP_NI_Demo_Chest_Filter_C"));
	UClass* DummyBPClass = LoadClass<APawn>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_NPC_LootDummy.BP_NI_Demo_NPC_LootDummy_C"));

	auto LoadDemoItemDef = [](const FString& Name) -> UNI_ItemDefinition*
	{
		const FString Path = FString::Printf(TEXT("/NormalInventory/NormalInventoryLevel/Data/%s.%s"), *Name, *Name);
		return LoadObject<UNI_ItemDefinition>(nullptr, *Path);
	};

	UNI_ItemDefinition* Def_Seed = LoadDemoItemDef(TEXT("DA_Demo_Seed"));
	UNI_ItemDefinition* Def_RedPotionS = LoadDemoItemDef(TEXT("DA_Demo_RedPotion_S"));
	UNI_ItemDefinition* Def_RedPotionL = LoadDemoItemDef(TEXT("DA_Demo_RedPotion_L"));
	UNI_ItemDefinition* Def_BluePotionS = LoadDemoItemDef(TEXT("DA_Demo_BluePotion_S"));
	UNI_ItemDefinition* Def_BluePotionL = LoadDemoItemDef(TEXT("DA_Demo_BluePotion_L"));
	UNI_ItemDefinition* Def_ShrinkPotion = LoadDemoItemDef(TEXT("DA_Demo_ShrinkPotion"));
	UNI_ItemDefinition* Def_FireFernFruit = LoadDemoItemDef(TEXT("DA_Demo_FireFernFruit"));
	UNI_ItemDefinition* Def_LuminDaisy = LoadDemoItemDef(TEXT("DA_Demo_LuminDaisy"));
	UNI_ItemDefinition* Def_ScorchWeapon = LoadDemoItemDef(TEXT("DA_Demo_ScorchWeapon"));
	UNI_ItemDefinition* Def_WateringCan = LoadDemoItemDef(TEXT("DA_Demo_WateringCan"));
	UNI_ItemDefinition* Def_Torch = LoadDemoItemDef(TEXT("DA_Demo_Torch"));
	UNI_ItemDefinition* Def_NoIconItem = LoadDemoItemDef(TEXT("DA_Demo_NoIconItem"));
	UNI_ItemDefinition* Def_TestFurniture = LoadDemoItemDef(TEXT("DA_Demo_TestFurniture"));
	UNI_ItemDefinition* Def_ContainerBag = LoadDemoItemDef(TEXT("DA_Demo_ContainerBag"));
	UNI_ItemDefinition* Def_ExternalSword = LoadDemoItemDef(TEXT("DA_Demo_ExternalSword"));
	UNI_ItemDefinition* Def_QuestRelic = LoadDemoItemDef(TEXT("DA_Demo_QuestRelic"));
	UNI_ItemDefinition* Def_BuyOnlyCoupon = LoadDemoItemDef(TEXT("DA_Demo_BuyOnlyCoupon"));
	UNI_ItemDefinition* Def_SellOnlyGold = LoadDemoItemDef(TEXT("DA_Demo_SellOnlyGold"));

	// 1. PlayerStart at (0, 0, 100, Yaw=90)
	FActorSpawnParameters PSP;
	PSP.Name = FName(TEXT("PlayerStart_SpawnHub"));
	PSP.OverrideLevel = World->PersistentLevel;
	APlayerStart* PS = World->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), FVector(0.f, 0.f, 100.f), FRotator(0.f, 90.f, 0.f), PSP);
	if (PS) PS->MarkPackageDirty();

	// 2. Lighting Actors
	FActorSpawnParameters LightSP;
	LightSP.OverrideLevel = World->PersistentLevel;
	ADirectionalLight* DirLight = World->SpawnActor<ADirectionalLight>(ADirectionalLight::StaticClass(), FVector(0.f, 0.f, 1000.f), FRotator(-45.f, -45.f, 0.f), LightSP);
	if (DirLight && DirLight->GetLightComponent())
	{
		DirLight->GetLightComponent()->SetIntensity(6.0f);
		DirLight->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		DirLight->MarkPackageDirty();
	}
	ASkyLight* SkyLight = World->SpawnActor<ASkyLight>(ASkyLight::StaticClass(), FVector(0.f, 0.f, 1050.f), FRotator::ZeroRotator, LightSP);
	if (SkyLight && SkyLight->GetLightComponent())
	{
		SkyLight->GetLightComponent()->SetIntensity(1.5f);
		SkyLight->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		SkyLight->GetLightComponent()->bRealTimeCapture = true;
		SkyLight->MarkPackageDirty();
	}
	ASkyAtmosphere* SkyAtm = World->SpawnActor<ASkyAtmosphere>(ASkyAtmosphere::StaticClass(), FVector(0.f, 0.f, 1100.f), FRotator::ZeroRotator, LightSP);
	if (SkyAtm) SkyAtm->MarkPackageDirty();
	AExponentialHeightFog* Fog = World->SpawnActor<AExponentialHeightFog>(AExponentialHeightFog::StaticClass(), FVector(0.f, 0.f, 1150.f), FRotator::ZeroRotator, LightSP);
	if (Fog) Fog->MarkPackageDirty();

	// 3. Floor & Corridor & Entrance Plaza
	SpawnStaticMeshBox(World, TEXT("Floor_Main"), FVector(0.f, 4000.f, -10.f), FVector(40.0f, 100.0f, 0.2f), CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Corridor_Runner"), FVector(0.f, 4000.f, 1.f), FVector(12.0f, 100.0f, 0.02f), CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Floor_EntrancePlaza"), FVector(0.f, -300.f, 2.f), FVector(12.0f, 10.0f, 0.03f), CubeMesh);

	// 4. Perimeter Walls (4)
	SpawnStaticMeshBox(World, TEXT("Wall_Perimeter_South"), FVector(0.f, -1000.f, 200.f), FVector(40.4f, 0.4f, 4.0f), CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Wall_Perimeter_North"), FVector(0.f, 9000.f, 200.f), FVector(40.4f, 0.4f, 4.0f), CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Wall_Perimeter_West"), FVector(-2000.f, 4000.f, 200.f), FVector(0.4f, 100.0f, 4.0f), CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Wall_Perimeter_East"), FVector(2000.f, 4000.f, 200.f), FVector(0.4f, 100.0f, 4.0f), CubeMesh);

	// 5. Zone Divider Walls (10)
	const float DividerYs[] = { 0.f, 2000.f, 4000.f, 6000.f, 8000.f };
	for (float DivY : DividerYs)
	{
		SpawnStaticMeshBox(World, FString::Printf(TEXT("Wall_Divider_West_%.0f"), DivY), FVector(-1300.f, DivY, 200.f), FVector(14.0f, 0.4f, 4.0f), CubeMesh);
		SpawnStaticMeshBox(World, FString::Printf(TEXT("Wall_Divider_East_%.0f"), DivY), FVector(1300.f, DivY, 200.f), FVector(14.0f, 0.4f, 4.0f), CubeMesh);
	}

	// 6. Zone Carpets (8)
	SpawnStaticMeshBox(World, TEXT("Carpet_ZoneA"), FVector(-1300.f, 1000.f, 1.f), FVector(14.0f, 18.0f, 0.02f), CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Carpet_ZoneB"), FVector(1300.f, 1000.f, 1.f), FVector(14.0f, 18.0f, 0.02f), CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Carpet_ZoneC"), FVector(-1300.f, 3000.f, 1.f), FVector(14.0f, 18.0f, 0.02f), CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Carpet_ZoneD"), FVector(1300.f, 3000.f, 1.f), FVector(14.0f, 18.0f, 0.02f), CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Carpet_ZoneE"), FVector(-1300.f, 5000.f, 1.f), FVector(14.0f, 18.0f, 0.02f), CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Carpet_ZoneF"), FVector(1300.f, 5000.f, 1.f), FVector(14.0f, 18.0f, 0.02f), CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Carpet_ZoneG"), FVector(-1300.f, 7000.f, 1.f), FVector(14.0f, 18.0f, 0.02f), CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Carpet_ZoneH"), FVector(1300.f, 7000.f, 1.f), FVector(14.0f, 18.0f, 0.02f), CubeMesh);

	// 7. Spawn Hub Welcome Signboard
	SpawnStationSignboard(
		World, TEXT("Sign_SpawnHub"), FVector(0.f, 350.f, 0.f), FRotator(0.f, -90.f, 0.f),
		INVTEXT("【NormalInventory 演示与 QA 边界测试空间】"),
		INVTEXT("欢迎来到 NormalInventory 功能验证中心！\n本场景涵盖展区 A 至 H 八大独立功能测试区。\n请沿着中央走廊向前探索，或按 Tab 随时呼出全局控制中心面板进行各种极限边界与网络同步测试。"),
		INVTEXT("所有展区立牌、物品、箱子、商店均就绪。\n按 B / I 打开背包，按 E / F 交互，按 Tab 打开控制中心。"),
		INVTEXT("QA Checkpoint: NI.QA.SpawnHub.Welcome"),
		FLinearColor(0.2f, 0.7f, 1.0f, 1.0f), SignboardWBPClass);

	// 8. ZONE A
	SpawnStationSignboard(
		World, TEXT("Sign_ZoneA"), FVector(-700.f, 500.f, 0.f), FRotator(0.f, 0.f, 0.f),
		INVTEXT("【展区 A：世界拾取、品质高亮与溢出部分拾取】"),
		INVTEXT("1. 走近 1 号展台，将准星依次对准 6 个种子球体，观察描边颜色与交互提示文本。\n2. 走近 2 号展台左侧重叠物品处按 E 拾取；验证优先拾取哪一个。\n3. 先拾取右侧 12 瓶装的红药水（此时槽位有 12/20），再按 Tab 打开控制面板点击【填满其余空槽（仅留当前红药水槽位 8 个余量）】，然后对 15 瓶装的 Pickup_PartialTest 按 E。\n4. 尝试在背包彻底满载时继续按 E 拾取剩余的 7 瓶药水。"),
		INVTEXT("1. 准星悬停时依次显示白、绿、蓝、紫、橙、红六色动态材质描边；打开 B / I 背包时，世界交互提示（Prompt）自动被抑制隐藏。\n2. 重叠拾取时，必优先选中 InteractionPriority = 10 的红药水。\n3. 对 15 瓶装药水按 E 后，8 瓶入库填满 20/20，地上拾取物不会被销毁，其剩余数量精准更新为 7（并被 UNI_PickupPersistenceSubsystem 记录为 PartialPickup），同时触发 OnItemPickedUp(PickedQuantity=8)。\n4. 背包全满时按 E，触发 NoRoomInInventory 警告，绝不误报“拾取成功”或吞噬地上物品。"),
		INVTEXT("QA Checkpoint: NI.QA.ZoneA.PickupHighlightAndPartial"),
		FLinearColor(0.2f, 0.8f, 0.2f, 1.0f), SignboardWBPClass);

	SpawnStaticMeshBox(World, TEXT("Table_ZoneA_1"), FVector(-1500.f, 700.f, 40.f), FVector(0.8f, 7.5f, 0.8f), CubeMesh);
	const ENI_ItemQuality Qualities[] = { ENI_ItemQuality::Common, ENI_ItemQuality::Uncommon, ENI_ItemQuality::Rare, ENI_ItemQuality::Epic, ENI_ItemQuality::Legendary, ENI_ItemQuality::Mythic };
	const TCHAR* QualityNames[] = { TEXT("Common"), TEXT("Uncommon"), TEXT("Rare"), TEXT("Epic"), TEXT("Legendary"), TEXT("Mythic") };
	for (int32 i = 0; i < 6; ++i)
	{
		SpawnPickupItemActor(World, FString::Printf(TEXT("Item_ZoneA_Quality_%s"), QualityNames[i]), FVector(-1500.f, 400.f + i * 120.f, 90.f), Def_Seed, 1, Qualities[i], 0.0f, FString::Printf(TEXT("%s Seed"), QualityNames[i]), NAME_None, GenericPickupClass);
	}

	SpawnStaticMeshBox(World, TEXT("Table_ZoneA_2"), FVector(-1500.f, 1525.f, 40.f), FVector(0.8f, 5.0f, 0.8f), CubeMesh);
	SpawnPickupItemActor(World, TEXT("Pickup_LowPrio"), FVector(-1500.f, 1320.f, 95.f), Def_Seed, 1, ENI_ItemQuality::Common, 1.0f, TEXT("Low Priority Seed"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_HighPrio"), FVector(-1500.f, 1365.f, 95.f), Def_RedPotionS, 1, ENI_ItemQuality::Common, 10.0f, TEXT("High Priority Potion"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_PartialTest"), FVector(-1500.f, 1520.f, 95.f), Def_RedPotionS, 15, ENI_ItemQuality::Common, 0.0f, TEXT("Large Potion Stack (15)"), FName(TEXT("Demo_PartialPotion_01")), GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_PreStackTest"), FVector(-1500.f, 1680.f, 95.f), Def_RedPotionS, 12, ENI_ItemQuality::Common, 0.0f, TEXT("Pre-Stack Red Potion (12)"), NAME_None, GenericPickupClass);

	// 9. ZONE B
	SpawnStationSignboard(
		World, TEXT("Sign_ZoneB"), FVector(700.f, 500.f, 0.f), FRotator(0.f, 180.f, 0.f),
		INVTEXT("【展区 B：网格操作、实例词条合堆与一键整理】"),
		INVTEXT("1. 拾取 1 号展台上的全部物品，按 B / I 打开背包，将鼠标悬停在物品上等待 0.5s 查看复合描述面板（UNI_ItemDescription）。\n2. 尝试将两个随机出不同主属性数值的“火蕨果”拖拽合并；再按 Tab 在控制面板点击【生成2个相同词条火蕨果】并尝试合并；点击【修改种子动态铭文(FlavorText/Price)】后尝试与普通种子合并。\n3. 右键点击种子堆叠，拖动拆分滑块（UNI_ItemPopUp）拆出 5 个放到空槽位；测试将物品拖回原槽位（同槽位取消）。\n4. 点击背包顶部的 Consumables / Craftables 分类切换页签，观察非当前分类物品的显示状态，并尝试将物品盲拖到灰显槽位上。\n5. 右键丢弃“测试家具”（无 PickupActorClass）和“普通种子”（贴近墙壁站立时丢弃）。\n6. 在快捷栏 Slot 0 放 5 个种子，主背包 Slot 10 放 10 个种子；按 Tab 分别执行【整理背包(保护快捷栏)】与【按价值降序整理】。"),
		INVTEXT("1. 悬停面板显示物品名、描述、主属性与出售价（自动隐藏 BuyPriceFragment）；“无图标植物”虽无图标但格子仍正常渲染、可拖拽点击，绝不串用前一个物品图标。\n2. 随机数值不同的火蕨果严禁合堆；数值相同的火蕨果可合堆；仅修改展示型片段（PriceFragment/TextFragment）的材料依然兼容合堆。\n3. 拆分后新堆叠分配全新 InstanceId；同槽位拖放被 SameSlot 规则安全取消，不会导致预测数量翻倍。\n4. 切换分类页签时，非匹配分类物品保持在原物理槽位并变为半透明灰显（Dimmed 0.35 Opacity），杜绝“假空槽盲目交换（Blind Swap）”。\n5. 丢弃无 PickupActorClass 的“测试家具”时，因 SpawnPickupActor 返回 nullptr，库存扣减自动回滚，物品绝不丢失；贴墙丢弃种子时，射线检测自动修正落点，绝不穿墙到墙后。\n6. 保护快捷栏整理时，主背包的 10 个种子会自动补入快捷栏 Slot 0 合并为 15 个，且快捷栏物品位置不发生重排！"),
		INVTEXT("QA Checkpoint: NI.QA.ZoneB.GridSortingAndStackCompatibility"),
		FLinearColor(0.2f, 0.6f, 1.0f, 1.0f), SignboardWBPClass);

	SpawnStaticMeshBox(World, TEXT("Table_ZoneB_1"), FVector(1500.f, 650.f, 40.f), FVector(0.8f, 8.0f, 0.8f), CubeMesh);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneB_FireFernFruit_1"), FVector(1500.f, 350.f, 95.f), Def_FireFernFruit, 1, ENI_ItemQuality::Common, 0.0f, TEXT("Fire Fern Fruit"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneB_FireFernFruit_2"), FVector(1500.f, 450.f, 95.f), Def_FireFernFruit, 1, ENI_ItemQuality::Common, 0.0f, TEXT("Fire Fern Fruit"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneB_FireFernFruit_3"), FVector(1500.f, 550.f, 95.f), Def_FireFernFruit, 1, ENI_ItemQuality::Common, 0.0f, TEXT("Fire Fern Fruit"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneB_Seed_1"), FVector(1500.f, 660.f, 95.f), Def_Seed, 10, ENI_ItemQuality::Common, 0.0f, TEXT("Seeds (10)"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneB_Seed_2"), FVector(1500.f, 760.f, 95.f), Def_Seed, 10, ENI_ItemQuality::Common, 0.0f, TEXT("Seeds (10)"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneB_NoIconItem"), FVector(1500.f, 870.f, 95.f), Def_NoIconItem, 1, ENI_ItemQuality::Common, 0.0f, TEXT("No Icon Item"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneB_TestFurniture"), FVector(1500.f, 970.f, 95.f), Def_TestFurniture, 1, ENI_ItemQuality::Common, 0.0f, TEXT("Test Furniture"), NAME_None, GenericPickupClass);

	FNI_InventorySaveData SaveData_ChestSort;
	SaveData_ChestSort.InventoryId = FName(TEXT("Demo_Chest_SortTest"));
	SaveData_ChestSort.bUsesExplicitInventoryId = true;
	SaveData_ChestSort.StorageMode = ENI_InventoryStorageMode::Itemized;
	SaveData_ChestSort.InventorySlotCount = 18;
	SaveData_ChestSort.bAllowExternalInteraction = true;
	SaveData_ChestSort.bAllowPlayerInteraction = true;
	auto AddSlotEntry = [&](FNI_InventorySaveData& SData, int32 Slot, UNI_ItemDefinition* Def, int32 Count)
	{
		if (!Def) return;
		FNI_InventoryItemSaveData Entry;
		Entry.SlotIndex = Slot;
		Entry.StackCount = Count;
		Entry.ItemTag = Def->GetItemTag();
		Entry.ItemDefinition = Def;
		Entry.ItemManifest = Def->BuildManifest(Count);
		SData.Items.Add(Entry);
	};
	AddSlotEntry(SaveData_ChestSort, 2, Def_Seed, 15);
	AddSlotEntry(SaveData_ChestSort, 5, Def_RedPotionS, 4);
	AddSlotEntry(SaveData_ChestSort, 9, Def_Seed, 20);
	AddSlotEntry(SaveData_ChestSort, 14, Def_LuminDaisy, 1);
	AddSlotEntry(SaveData_ChestSort, 16, Def_RedPotionS, 6);
	SpawnInventoryInteractableActor(World, TEXT("Chest_SortTest"), FVector(1500.f, 1400.f, 0.f), FRotator(0.f, 180.f, 0.f), nullptr, ChestWidgetClass, SaveData_ChestSort, CubeMesh);

	// 10. ZONE C
	SpawnStationSignboard(
		World, TEXT("Sign_ZoneC"), FVector(-700.f, 2500.f, 0.f), FRotator(0.f, 0.f, 0.f),
		INVTEXT("【展区 C：消耗品修饰器、GAS 桥接与容量动态伸缩预演】"),
		INVTEXT("1. 拾取全部药水。打开背包右键点击“小型生命药水”选择 Consume，再右键点击“普通种子”观察是否有 Consume 按钮。\n2. 连续右键消耗“大型金钱药袋”，观察金钱变化。\n3. 连续消耗“快捷栏扩容秘药”直到快捷栏达到 9 格上限，再尝试消耗第 5 瓶。\n4. 连续消耗“背包扩容秘药”使背包从 20 格扩至 25 格（观察滚动条自动生成），将 1 个种子放到最后的第 24 号格子，然后消耗“背包缩容药水”（-5 格）。\n5. 按 Tab 在控制面板给槽位 0~19 加上“禁止放入种子”过滤规则，或将前 20 格塞满，再次尝试消耗“背包缩容药水”。"),
		INVTEXT("1. 生命药水消耗后堆叠 -1，全屏 UI 日志收到 GAS GameplayEvent（Magnitude=25）；普通种子无 ConsumableFragment，右键菜单自动隐藏 Consume 按钮（即便强行调 RPC 也会被服务端拦截）。\n2. 每次消耗金钱药袋，玩家金币 +100，ServerRevision 自增。\n3. 快捷栏扩至 9 格后，继续消耗扩容药水会因达到 MaxHotbarSlotCount(9) 返回 false，药水不会被扣除！\n4. 当第 24 格有种子且前 20 格有合法空位时，消耗缩容药水会触发 CompactItemsIntoActiveSlots，自动把第 24 格的种子安全前移到前 20 格的空位并完成缩容！\n5. 当溢出物品因前部槽位满载或被槽位过滤器拒绝而无法前移时，缩容预演（Preflight）拒绝执行，槽位数保持不变，缩容药水亦不扣除。"),
		INVTEXT("QA Checkpoint: NI.QA.ZoneC.ConsumablesAndDynamicCapacity"),
		FLinearColor(0.1f, 0.9f, 0.3f, 1.0f), SignboardWBPClass);

	SpawnStaticMeshBox(World, TEXT("Table_ZoneC_1"), FVector(-1500.f, 3000.f, 40.f), FVector(0.8f, 10.0f, 0.8f), CubeMesh);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneC_RedPotion_S"), FVector(-1500.f, 2600.f, 90.f), Def_RedPotionS, 5, ENI_ItemQuality::Common, 0.0f, TEXT("Red Potion Small (5)"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneC_RedPotion_L"), FVector(-1500.f, 2800.f, 90.f), Def_RedPotionL, 5, ENI_ItemQuality::Common, 0.0f, TEXT("Red Potion Large (5)"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneC_BluePotion_S"), FVector(-1500.f, 3000.f, 90.f), Def_BluePotionS, 6, ENI_ItemQuality::Common, 0.0f, TEXT("Blue Potion Small (6)"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneC_BluePotion_L"), FVector(-1500.f, 3200.f, 90.f), Def_BluePotionL, 6, ENI_ItemQuality::Common, 0.0f, TEXT("Blue Potion Large (6)"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneC_ShrinkPotion"), FVector(-1500.f, 3400.f, 90.f), Def_ShrinkPotion, 5, ENI_ItemQuality::Common, 0.0f, TEXT("Shrink Potion (5)"), NAME_None, GenericPickupClass);

	// 11. ZONE D
	SpawnStationSignboard(
		World, TEXT("Sign_ZoneD"), FVector(700.f, 2500.f, 0.f), FRotator(0.f, 180.f, 0.f),
		INVTEXT("【展区 D：耐久度进度条、原子弹匣消耗与自动装填】"),
		INVTEXT("1. 拾取展台上的“战术喷水壶”、“炽焰之刃”与“永恒火把”，按 B/I 打开背包观察满耐久（100%）时耐久条状态。\n2. 将“战术喷水壶”放入快捷栏 1 格并按 1 选中，未拾取备弹前连按左键射击 3 次（初始弹匣 2 发）。\n3. 拾取“小型生命药水(正确备弹)”与“蓝药水(错误备弹)”，按左键自动装填或按 R 手动装填后再射击。\n4. 按 Tab 对“炽焰之刃”连续点击 4 次【选中物品扣除 25 点耐久】。\n5. 手持或装备“永恒火把”，按【鼠标右键】切换点燃/熄灭（或按 Tab 开启后台 OverTime 模拟），观察火把点光源与耐久条。"),
		INVTEXT("1. 满耐久（100%）时耐久条隐藏；受损后立即显示，颜色随百分比由绿->黄->红平滑过渡并实时刷新。\n2. 前 2 次射击成功（弹量 2->1->0，耐久 50->45->40）；第 3 次因空仓返回 EmptyMagazine，原子性保障绝不扣耐久。\n3. 拾取备弹后按左键自动消耗 6 瓶红药水装满 6/6（蓝药水不消耗、装填当次不扣耐久），再按左键正常发射。\n4. 炽焰之刃第 4 次扣减归零后因 bRemoveWhenDepleted=true 立即销毁并清空快捷栏选中态。\n5. 右键点燃火把后亮起暖色点光源并每秒消耗 2 点耐久，再次右键或切换手持自动熄灭停止消耗；耗尽归零（0/60）自动熄灭且保留空壳不销毁！"),
		INVTEXT("QA Checkpoint: NI.QA.ZoneD.DurabilityMagazineAndAutoReload"),
		FLinearColor(1.0f, 0.4f, 0.1f, 1.0f), SignboardWBPClass);

	SpawnStaticMeshBox(World, TEXT("Table_ZoneD_1"), FVector(1500.f, 3000.f, 40.f), FVector(0.8f, 10.0f, 0.8f), CubeMesh);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneD_WateringCan"), FVector(1500.f, 2600.f, 90.f), Def_WateringCan, 1, ENI_ItemQuality::Common, 0.0f, TEXT("Tactical Watering Can"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneD_RedPotion_Ammo"), FVector(1500.f, 2800.f, 90.f), Def_RedPotionS, 10, ENI_ItemQuality::Common, 0.0f, TEXT("Red Potion Ammo x10"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneD_BluePotion_WrongAmmo"), FVector(1500.f, 3000.f, 90.f), Def_BluePotionS, 5, ENI_ItemQuality::Common, 0.0f, TEXT("Blue Potion (Wrong Ammo) x5"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneD_ScorchWeapon"), FVector(1500.f, 3200.f, 90.f), Def_ScorchWeapon, 1, ENI_ItemQuality::Common, 0.0f, TEXT("Scorch Weapon"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneD_Torch"), FVector(1500.f, 3400.f, 90.f), Def_Torch, 1, ENI_ItemQuality::Common, 0.0f, TEXT("Torch"), NAME_None, GenericPickupClass);

	// 12. ZONE E
	SpawnStationSignboard(
		World, TEXT("Sign_ZoneE"), FVector(-700.f, 4500.f, 0.f), FRotator(0.f, 0.f, 0.f),
		INVTEXT("【展区 E】解耦装备系统与手持表现（Static/Skeletal/ChildActor）测试区"),
		INVTEXT("1. 拾取展台物品，切换快捷栏观察角色右手（hand_rSocket）3D 挂载模型切换。\n2. 按 B/I 打开背包，观察左侧主手（MainHand）与副手（OffHand）装备槽。\n3. 尝试将“小型生命药水”拖入 MainHand；再将其（堆叠 5）拖入 OffHand，关闭背包观察角色左手模型并按【鼠标右键】快捷饮用。\n4. 将“炽焰之刃”拖入 MainHand 穿戴，感受移速加成并按【鼠标左键】挥砍前方目标；再用“战术喷水壶”拖入 MainHand 置换，随后右键卸下。\n5. 装备“炽焰之刃”后按 Tab 点击【填满全部背包槽位】再尝试卸下；或点击【将 ExternalSword 加入外部表现列表】后手持该武器。"),
		INVTEXT("1. 主手穿戴武器/工具时赋予角色移速加成（500->650），左键可发动前方 240cm 近战挥砍判定与受击反馈！\n2. 药水拖入 MainHand 被槽位规则拒绝；5 瓶药水拖入 OffHand 自动拆分穿戴 1 瓶，角色左手实时挂载副手药水模型，按右键可直接饮用副手药水恢复生命！\n3. 喷水壶拖入已穿戴炽焰之刃的 MainHand 时，旧装备自动置换回原背包槽位。\n4. 背包已满无法安放旧装备时，事务原子回滚，原装备稳留装备栏绝不丢失。\n5. 标记为 ExternallyPresented 的武器仍同步 HeldItemTag，但自动抑制内部网格生成。"),
		INVTEXT("Tag: NI.QA.ZoneE.EquipmentVisualRollback"),
		FLinearColor(0.6f, 0.2f, 0.9f, 1.0f), SignboardWBPClass);

	SpawnStaticMeshBox(World, TEXT("Table_ZoneE_1"), FVector(-1500.f, 5000.f, 40.f), FVector(1.0f, 10.0f, 0.8f), CubeMesh);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneE_ScorchWeapon"), FVector(-1500.f, 4700.f, 90.f), Def_ScorchWeapon, 1, ENI_ItemQuality::Common, 0.0f, TEXT("Scorch Weapon"), FName(TEXT("ZoneE_Pickup_ScorchWeapon")), GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneE_WateringCan"), FVector(-1500.f, 4900.f, 90.f), Def_WateringCan, 1, ENI_ItemQuality::Common, 0.0f, TEXT("Watering Can"), FName(TEXT("ZoneE_Pickup_WateringCan")), GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneE_Torch"), FVector(-1500.f, 5100.f, 90.f), Def_Torch, 1, ENI_ItemQuality::Common, 0.0f, TEXT("Torch"), FName(TEXT("ZoneE_Pickup_Torch")), GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneE_ExternalSword"), FVector(-1500.f, 5300.f, 90.f), Def_ExternalSword, 1, ENI_ItemQuality::Common, 0.0f, TEXT("External Sword"), FName(TEXT("ZoneE_Pickup_ExternalSword")), GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneE_RedPotion_S"), FVector(-1500.f, 5500.f, 90.f), Def_RedPotionS, 5, ENI_ItemQuality::Common, 0.0f, TEXT("Red Potion Stack (5)"), FName(TEXT("ZoneE_Pickup_RedPotion_Stack5")), GenericPickupClass);

	// 13. ZONE F
	SpawnStationSignboard(
		World, TEXT("Sign_ZoneF"), FVector(700.f, 4500.f, 0.f), FRotator(0.f, 180.f, 0.f),
		INVTEXT("【展区 F】外部容器、黑白名单/槽位过滤、防套娃与空间安全锁测试区"),
		INVTEXT("1. 打开 1 号箱，直接观察各槽位左上角的过滤角标（限:工具 / 限:材料 / 禁:药水）；尝试拖入蓝药水或对普通种子按 Shift+左键 快捷转移。\n2. 按 E/F 拾取小桌上的“空间折叠袋”收入玩家背包，尝试放入 1 号箱；再按 Tab 绑定自嵌套 ID 并开启箱子允许嵌套后重试。\n3. 打开 2 号箱保持界面开启，倒退走出地面 450cm 黄线或躲到阻挡墙后方。\n4. 打开 3 号箱静置 10 秒等待超时释放；或按 Tab 模拟假人占锁后再按 E 测试。\n5. 走到右侧 NPC_LootDummy（APawn 容器）前按 E/F 打开交互并拿取内部 5 个种子。"),
		INVTEXT("1. 受限容器槽位无需悬停即可直接显示【限:工具 / 限:材料 / 禁:...】角标与底色提示；蓝药水被黑名单拦截，Shift+左键 种子自动跳过 0~2 工具格落入 3 号材料格！\n2. 玩家背包默认支持携带折叠袋（可正常拾取），而 1 号箱因禁止嵌套拒绝放入；开启嵌套但触发同 InstanceId 自包含防御时依然精准拦截！\n3. 走出 450cm 或视线遮挡超 0.5 秒，服务端自动终止交互并关闭双端 UI。\n4. 3 号箱静置 10 秒自动释放独占锁；持锁假人销毁后锁立即释放。\n5. 与 NPC_LootDummy 交互无需篡改 Pawn Owner 即可安全读写库存并动态同步复制条件。"),
		INVTEXT("Tag: NI.QA.ZoneF.ContainerSecurity"),
		FLinearColor(0.1f, 0.5f, 1.0f, 1.0f), SignboardWBPClass);

	// Chest 1: Filter & Nesting
	FNI_InventorySaveData SaveData_ChestFilter;
	SaveData_ChestFilter.InventoryId = FName(TEXT("Demo_Chest_Filter"));
	SaveData_ChestFilter.bUsesExplicitInventoryId = true;
	SaveData_ChestFilter.StorageMode = ENI_InventoryStorageMode::Itemized;
	SaveData_ChestFilter.InventorySlotCount = 12;
	SaveData_ChestFilter.bAllowExternalInteraction = true;
	SaveData_ChestFilter.bAllowPlayerInteraction = true;
	SaveData_ChestFilter.bAllowNestedContainers = false;
	SaveData_ChestFilter.ContainerBlockedItemTags.AddTag(GameItems::Consumables::Potions::Blue::Small.GetTag());
	FNI_SlotFilterRule ToolRule;
	ToolRule.StartSlotIndex = 0;
	ToolRule.EndSlotIndex = 2;
	ToolRule.AllowedItemTags.AddTag(GameItems::Tools::Category.GetTag());
	SaveData_ChestFilter.SlotFilterRules.Add(ToolRule);
	FNI_SlotFilterRule MaterialRule;
	MaterialRule.StartSlotIndex = 3;
	MaterialRule.EndSlotIndex = 5;
	MaterialRule.AllowedItemTags.AddTag(GameItems::Materials::Category.GetTag());
	SaveData_ChestFilter.SlotFilterRules.Add(MaterialRule);
	SpawnInventoryInteractableActor(World, TEXT("Chest_FilterAndNesting"), FVector(1300.f, 4400.f, 0.f), FRotator(0.f, -90.f, 0.f), ChestFilterBPClass, ChestWidgetClass, SaveData_ChestFilter, CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Table_ZoneF_Bag"), FVector(1300.f, 4250.f, 40.f), FVector(0.8f, 0.8f, 0.8f), CubeMesh);
	SpawnPickupItemActor(World, TEXT("Pickup_ContainerBag"), FVector(1300.f, 4250.f, 90.f), Def_ContainerBag, 1, ENI_ItemQuality::Common, 0.0f, TEXT("Container Bag"), FName(TEXT("ZoneF_Pickup_ContainerBag")), GenericPickupClass);

	// Chest 2: Spatial Security
	FNI_InventorySaveData SaveData_SpatialSec;
	SaveData_SpatialSec.InventoryId = FName(TEXT("Demo_Chest_SpatialSecurity"));
	SaveData_SpatialSec.bUsesExplicitInventoryId = true;
	SaveData_SpatialSec.StorageMode = ENI_InventoryStorageMode::Itemized;
	SaveData_SpatialSec.InventorySlotCount = 10;
	SaveData_SpatialSec.bAllowExternalInteraction = true;
	SaveData_SpatialSec.bAllowPlayerInteraction = true;
	AddSlotEntry(SaveData_SpatialSec, 0, Def_Seed, 10);
	ANI_InventoryInteractableActor* SpatialChest = SpawnInventoryInteractableActor(World, TEXT("Chest_SpatialSecurity"), FVector(1600.f, 5000.f, 0.f), FRotator(0.f, 180.f, 0.f), nullptr, ChestWidgetClass, SaveData_SpatialSec, CubeMesh);
	if (SpatialChest && SpatialChest->GetInventoryComponent())
	{
		UNI_InventoryBaseComponent* Comp = SpatialChest->GetInventoryComponent();
		SetComponentFloatProperty(Comp, TEXT("MaxInteractionDistance"), 450.0f);
		SetComponentBoolProperty(Comp, TEXT("bRequireInteractionLineOfSight"), true);
		SetComponentFloatProperty(Comp, TEXT("InteractionSpatialValidationIntervalSeconds"), 0.5f);
		SetComponentBoolProperty(Comp, TEXT("bEnableInteractionLockTimeout"), true);
		SetComponentFloatProperty(Comp, TEXT("InteractionLockTimeoutSeconds"), 30.0f);
	}
	SpawnStaticMeshBox(World, TEXT("Wall_ZoneF_LOS"), FVector(1400.f, 5150.f, 125.f), FVector(0.2f, 2.0f, 2.5f), CubeMesh);

	// Chest 3: Lock Timeout
	FNI_InventorySaveData SaveData_LockTimeout;
	SaveData_LockTimeout.InventoryId = FName(TEXT("Demo_Chest_LockTimeout"));
	SaveData_LockTimeout.bUsesExplicitInventoryId = true;
	SaveData_LockTimeout.StorageMode = ENI_InventoryStorageMode::Itemized;
	SaveData_LockTimeout.InventorySlotCount = 8;
	SaveData_LockTimeout.bAllowExternalInteraction = true;
	SaveData_LockTimeout.bAllowPlayerInteraction = true;
	SaveData_LockTimeout.bEnableInteractionLockTimeout = true;
	SaveData_LockTimeout.InteractionLockTimeoutSeconds = 10.0f;
	AddSlotEntry(SaveData_LockTimeout, 0, Def_RedPotionS, 3);
	ANI_InventoryInteractableActor* LockChest = SpawnInventoryInteractableActor(World, TEXT("Chest_LockTimeout"), FVector(1300.f, 5550.f, 0.f), FRotator(0.f, 0.f, 0.f), nullptr, ChestWidgetClass, SaveData_LockTimeout, CubeMesh);
	if (LockChest && LockChest->GetInventoryComponent())
	{
		UNI_InventoryBaseComponent* Comp = LockChest->GetInventoryComponent();
		SetComponentBoolProperty(Comp, TEXT("bEnableInteractionLockTimeout"), true);
		SetComponentFloatProperty(Comp, TEXT("InteractionLockTimeoutSeconds"), 10.0f);
	}

	// NPC Loot Dummy
	SpawnNpcLootDummy(World, TEXT("BP_NI_Demo_NPC_LootDummy"), FVector(1600.f, 5550.f, 0.f), FRotator(0.f, -90.f, 0.f), DummyBPClass, ChestWidgetClass, Def_Seed);

	// 14. ZONE G
	SpawnStationSignboard(
		World, TEXT("Sign_ZoneG"), FVector(-700.f, 6500.f, 0.f), FRotator(0.f, 0.f, 0.f),
		INVTEXT("【展区 G】商店与经济系统（无限/有限库存、回购、单向定价与防作弊）测试区"),
		INVTEXT("1. 打开 1 号店（无限杂货铺），对比商店购买价与背包出售价；观察超过当前金币的昂贵商品状态并尝试直接左键拖拽；购买得起的商品与 Shift+左键 卖种子。\n2. 拾取 2 号店旁样品台上的免费“流光雏菊样品 x2”，打开 2 号店（有限资金典当行，初始 150G），将 2 朵雏菊（单价 100G）依次卖给商店。\n3. 拾取 3 号店旁托盘上的礼券、金块与圣物，打开 3 号店（非对称定价商）测试 0 元买/卖拦截，再按 Tab 开启允许 0 元买/卖后重试。\n4. 打开 4 号店（单向售货亭：仅向玩家出售火把与蓝药水，拒收玩家物品），尝试购买商品与向其出售物品。\n5. 在任意商店内尝试左键拖动商店商品换格/拆分、右键菜单或拖出丢弃。"),
		INVTEXT("1. 买不起或无购买价（0G）的商店商品直接暗化灰显，左键按下即刻拦截并提示金币不足/不可购买，绝不允许拖起空欢喜！\n2. 用免费样品向 2 号店卖第 1 朵雏菊成交，商店余额由 150G 减至 50G 且商品入库；卖第 2 朵时因商店余额不足（50G < 100G）精准触发 MerchantInsufficientFunds 拒收！\n3. 3 号店默认拦截 0 元购买（NoBuyPrice）与 0 元出售（NoSellPrice），非卖品圣物自动灰显；Tab 开启开关后放行。\n4. 4 号店专门演示“单向只售不收（bShopCanBuyFromPlayers=false）”商业规则，可买火把/药水但向其卖货返回 ShopBuyDisabled。\n5. 商店内部槽位间移动、单件拆分、右键菜单与丢弃在 UI 与服务端双端彻底锁死！"),
		INVTEXT("Tag: NI.QA.ZoneG.ShopEconomy"),
		FLinearColor(1.0f, 0.7f, 0.1f, 1.0f), SignboardWBPClass);

	// Shop 1: Infinite General
	FNI_InventorySaveData SaveData_Shop1;
	SaveData_Shop1.InventoryId = FName(TEXT("Shop_InfiniteGeneral"));
	SaveData_Shop1.bUsesExplicitInventoryId = true;
	SaveData_Shop1.StorageMode = ENI_InventoryStorageMode::Itemized;
	SaveData_Shop1.InventorySlotCount = 10;
	SaveData_Shop1.bAllowExternalInteraction = true;
	SaveData_Shop1.bAllowPlayerInteraction = true;
	SaveData_Shop1.bIsShopInventory = true;
	SaveData_Shop1.bShopCanSellToPlayers = true;
	SaveData_Shop1.bShopCanBuyFromPlayers = true;
	SaveData_Shop1.bShopHasInfiniteStock = true;
	SaveData_Shop1.bShopStoresPurchasedItems = false;
	SaveData_Shop1.bShopRequiresMoneyToBuyFromPlayers = false;
	AddSlotEntry(SaveData_Shop1, 0, Def_RedPotionS, 10);
	AddSlotEntry(SaveData_Shop1, 1, Def_ScorchWeapon, 1);
	AddSlotEntry(SaveData_Shop1, 2, Def_Seed, 99);
	SpawnInventoryInteractableActor(World, TEXT("Shop_InfiniteGeneral"), FVector(-1600.f, 6400.f, 0.f), FRotator::ZeroRotator, nullptr, ShopWidgetClass, SaveData_Shop1, CubeMesh);

	// Shop 2: Finite Pawnshop
	FNI_InventorySaveData SaveData_Shop2;
	SaveData_Shop2.InventoryId = FName(TEXT("Shop_FinitePawnshop"));
	SaveData_Shop2.bUsesExplicitInventoryId = true;
	SaveData_Shop2.StorageMode = ENI_InventoryStorageMode::Itemized;
	SaveData_Shop2.InventorySlotCount = 10;
	SaveData_Shop2.Money = 150;
	SaveData_Shop2.bAllowExternalInteraction = true;
	SaveData_Shop2.bAllowPlayerInteraction = true;
	SaveData_Shop2.bIsShopInventory = true;
	SaveData_Shop2.bShopCanSellToPlayers = true;
	SaveData_Shop2.bShopCanBuyFromPlayers = true;
	SaveData_Shop2.bShopHasInfiniteStock = false;
	SaveData_Shop2.bShopStoresPurchasedItems = true;
	SaveData_Shop2.bShopRequiresMoneyToBuyFromPlayers = true;
	AddSlotEntry(SaveData_Shop2, 0, Def_LuminDaisy, 2);
	SpawnInventoryInteractableActor(World, TEXT("Shop_FinitePawnshop"), FVector(-1600.f, 6800.f, 0.f), FRotator::ZeroRotator, nullptr, ShopWidgetClass, SaveData_Shop2, CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Table_ZoneG_Shop2Sample"), FVector(-1350.f, 6800.f, 40.f), FVector(0.8f, 1.0f, 0.8f), CubeMesh);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneG_LuminDaisy"), FVector(-1350.f, 6800.f, 95.f), Def_LuminDaisy, 2, ENI_ItemQuality::Common, 0.0f, TEXT("流光雏菊样品 x2"), NAME_None, GenericPickupClass);

	// Shop 3: Asymmetric Pricing
	FNI_InventorySaveData SaveData_Shop3;
	SaveData_Shop3.InventoryId = FName(TEXT("Shop_AsymmetricPricing"));
	SaveData_Shop3.bUsesExplicitInventoryId = true;
	SaveData_Shop3.StorageMode = ENI_InventoryStorageMode::Itemized;
	SaveData_Shop3.InventorySlotCount = 10;
	SaveData_Shop3.bAllowExternalInteraction = true;
	SaveData_Shop3.bAllowPlayerInteraction = true;
	SaveData_Shop3.bIsShopInventory = true;
	SaveData_Shop3.bShopCanSellToPlayers = true;
	SaveData_Shop3.bShopCanBuyFromPlayers = true;
	SaveData_Shop3.bShopHasInfiniteStock = true;
	SaveData_Shop3.bAllowFreePurchase = false;
	SaveData_Shop3.bAllowZeroPriceSale = false;
	AddSlotEntry(SaveData_Shop3, 0, Def_BuyOnlyCoupon, 5);
	AddSlotEntry(SaveData_Shop3, 1, Def_SellOnlyGold, 5);
	AddSlotEntry(SaveData_Shop3, 2, Def_QuestRelic, 1);
	SpawnInventoryInteractableActor(World, TEXT("Shop_AsymmetricPricing"), FVector(-1600.f, 7200.f, 0.f), FRotator::ZeroRotator, nullptr, ShopWidgetClass, SaveData_Shop3, CubeMesh);
	SpawnStaticMeshBox(World, TEXT("Table_ZoneG_Tray"), FVector(-1350.f, 7200.f, 40.f), FVector(0.8f, 3.0f, 0.8f), CubeMesh);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneG_BuyOnlyCoupon"), FVector(-1350.f, 7100.f, 95.f), Def_BuyOnlyCoupon, 2, ENI_ItemQuality::Common, 0.0f, TEXT("Buy Only Coupon x2"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneG_SellOnlyGold"), FVector(-1350.f, 7200.f, 95.f), Def_SellOnlyGold, 2, ENI_ItemQuality::Common, 0.0f, TEXT("Sell Only Gold x2"), NAME_None, GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_ZoneG_QuestRelic"), FVector(-1350.f, 7300.f, 95.f), Def_QuestRelic, 1, ENI_ItemQuality::Common, 0.0f, TEXT("Quest Relic x1"), NAME_None, GenericPickupClass);

	// Shop 4: Sell Only To Player
	FNI_InventorySaveData SaveData_Shop4;
	SaveData_Shop4.InventoryId = FName(TEXT("Shop_SellOnlyToPlayer"));
	SaveData_Shop4.bUsesExplicitInventoryId = true;
	SaveData_Shop4.StorageMode = ENI_InventoryStorageMode::Itemized;
	SaveData_Shop4.InventorySlotCount = 10;
	SaveData_Shop4.bAllowExternalInteraction = true;
	SaveData_Shop4.bAllowPlayerInteraction = true;
	SaveData_Shop4.bIsShopInventory = true;
	SaveData_Shop4.bShopCanSellToPlayers = true;
	SaveData_Shop4.bShopCanBuyFromPlayers = false;
	SaveData_Shop4.bShopHasInfiniteStock = true;
	AddSlotEntry(SaveData_Shop4, 0, Def_Torch, 1);
	AddSlotEntry(SaveData_Shop4, 1, Def_BluePotionS, 10);
	SpawnInventoryInteractableActor(World, TEXT("Shop_SellOnlyToPlayer"), FVector(-1600.f, 7600.f, 0.f), FRotator::ZeroRotator, nullptr, ShopWidgetClass, SaveData_Shop4, CubeMesh);

	// 15. ZONE H
	SpawnStationSignboard(
		World, TEXT("Sign_ZoneH"), FVector(700.f, 6500.f, 0.f), FRotator(0.f, 180.f, 0.f),
		INVTEXT("【展区 H】全宇宙持久化存档、失物招领与网络预测压测区"),
		INVTEXT("1. 按 Tab 点击【模拟爆炸冲击推动 Pickup_Persist_PhysicsDrift 位移 300cm】，然后走过去按 E 拾取它和旁边的 UniqueLevelKey_01，并修改 Chest_Persistent 中的物品、穿戴好主副手装备、在辅助轻量背包中存入 50 个种子。\n2. 按 Tab 在控制面板点击【保存全场景存档 (SaveWorldInventoriesToSlot)】，随后点击【重置/清空当前世界状态】，再点击【读取全场景存档 (LoadWorldInventoriesFromSlot)】。\n3. 【损坏存档与失物招领测试】：按 Tab 点击【注入损坏物品 Tag 至失物招领箱】，观察恢复报告（FNI_SaveRestoreReport）与失物招领列表（LostAndFoundItems），然后腾出背包空位并点击【认领失物招领条目】。\n4. 【客户端乐观预测与陈旧视图（StaleView）压测】：在 PIE NetMode = Play As Client 下，按 Tab 开启网络延迟模拟或点击【服务端推进 Revision +15】，然后立即在背包中拖拽移动或连续拆分链式拖拽物品；再点击【模拟服务端拒绝预测（触发回滚）】。"),
		INVTEXT("1. 即使拾取物在被捡起前发生了物理位移，UNI_ItemComponent 依然使用 BeginPlay 缓存的 InitialSpawnLocation 生成持久化 ID；读档后，已拾取的静态 Actor 被自动销毁，部分拾取的 Actor 恢复剩余数量，玩家主包、轻量辅助包、已穿戴装备、箱子内容及动态修改的 Fragment 100% 原样恢复！\n2. 资产路径丢失或槽位越界冲突的物品优雅转入 LostAndFoundItems，腾出空位后可一键认领回背包！\n3. 在高延迟客户端下，拖拽/拆分通过 GetEffectiveSlotState 实现 0 延迟本地乐观响应；当 ServerRevision 领先超过 10 但操作目标的 TargetInstanceId 依然完好位于源槽位时，触发智能 StaleView 放行；当服务端拒绝时，客户端预测链无缝回滚至权威状态，零残影、零闪烁！"),
		INVTEXT("Tag: NI.QA.ZoneH.UniversePersistence"),
		FLinearColor(0.1f, 0.8f, 0.3f, 1.0f), SignboardWBPClass);

	SpawnStaticMeshBox(World, TEXT("Table_ZoneH_1"), FVector(1400.f, 6600.f, 40.f), FVector(1.0f, 4.0f, 0.8f), CubeMesh);
	SpawnPickupItemActor(World, TEXT("Pickup_Persist_Explicit"), FVector(1400.f, 6450.f, 90.f), Def_ScorchWeapon, 1, ENI_ItemQuality::Common, 0.0f, TEXT("Unique Persistent Scorch Weapon"), FName(TEXT("UniqueLevelKey_01")), GenericPickupClass);
	SpawnPickupItemActor(World, TEXT("Pickup_Persist_PhysicsDrift"), FVector(1400.f, 6650.f, 90.f), Def_Seed, 20, ENI_ItemQuality::Common, 0.0f, TEXT("Physics Drift Seed x20"), NAME_None, GenericPickupClass);

	FNI_InventorySaveData SaveData_ChestH;
	SaveData_ChestH.InventoryId = FName(TEXT("WorldChest_ZoneH_01"));
	SaveData_ChestH.bUsesExplicitInventoryId = true;
	SaveData_ChestH.StorageMode = ENI_InventoryStorageMode::Itemized;
	SaveData_ChestH.InventorySlotCount = 12;
	SaveData_ChestH.bAllowExternalInteraction = true;
	SaveData_ChestH.bAllowPlayerInteraction = true;
	AddSlotEntry(SaveData_ChestH, 0, Def_RedPotionS, 5);
	SpawnInventoryInteractableActor(World, TEXT("Chest_Persistent"), FVector(1400.f, 7200.f, 0.f), FRotator(0.f, 180.f, 0.f), nullptr, ChestWidgetClass, SaveData_ChestH, CubeMesh);

	// Save Map
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(MapFileName), true);
	if (FPaths::FileExists(MapFileName) && IFileManager::Get().FileSize(*MapFileName) > 50 * 1024)
	{
		TUniquePtr<FArchive> LockProbe(IFileManager::Get().CreateFileWriter(*MapFileName, FILEWRITE_Append | FILEWRITE_Silent));
		if (!LockProbe.IsValid())
		{
			const FString LockErr = FString::Printf(TEXT("GenerateNormalInventoryDemoMap failed: map file is locked on disk: %s"), *MapFileName);
			UE_LOG(LogTemp, Error, TEXT("%s"), *LockErr);
			if (TestRunner) TestRunner->AddError(LockErr);
			return false;
		}
		LockProbe->Close();
	}
	const bool bSaved = UEditorLoadingAndSavingUtils::SaveMap(World, MapPackagePath);
	if (!bSaved)
	{
		const FString SaveErr = FString::Printf(TEXT("GenerateNormalInventoryDemoMap failed to save map: %s"), *MapPackagePath);
		UE_LOG(LogTemp, Error, TEXT("%s"), *SaveErr);
		if (TestRunner) TestRunner->AddError(SaveErr);
	}
	if (TestRunner)
	{
		TestRunner->TestTrue(TEXT("SaveMap should return true"), bSaved);
		TestRunner->TestTrue(TEXT("Map file should exist on disk"), FPaths::FileExists(MapFileName));
		const int64 FileSize = IFileManager::Get().FileSize(*MapFileName);
		TestRunner->TestTrue(FString::Printf(TEXT("Map file size > 50KB (actual: %lld bytes)"), FileSize), FileSize > 50 * 1024);
	}

	return bSaved && FPaths::FileExists(MapFileName);
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_DemoLevelSetupMapTest,
	"NormalInventoryTools.DemoLevel.SetupMap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::Disabled)

bool FNI_DemoLevelSetupMapTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const bool bForceOverwrite = true;
	const bool bSuccess = GenerateNormalInventoryDemoMap(this, bForceOverwrite);
	TestTrue(TEXT("NormalInventoryTools.DemoLevel.SetupMap should succeed"), bSuccess);
	return bSuccess;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_DemoLevelMilestone4ChallengerTest,
	"NormalInventory.DemoLevel.Milestone4Challenger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_DemoLevelMilestone4ChallengerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString MapPackagePath = TEXT("/NormalInventory/NormalInventoryLevel/Maps/L_NI_NormalInventoryMap");
	const FString MapFileName = FPackageName::LongPackageNameToFilename(MapPackagePath, FPackageName::GetMapPackageExtension());

	if (!FPaths::FileExists(MapFileName))
	{
		AddError(FString::Printf(TEXT("L_NI_NormalInventoryMap is missing on disk (%s). Run NormalInventoryTools.DemoLevel.SetupMap manually to generate it."), *MapFileName));
		return false;
	}

	// 1. Verify map file on disk
	TestTrue(TEXT("Map file exists on disk"), FPaths::FileExists(MapFileName));
	const int64 DiskSize = IFileManager::Get().FileSize(*MapFileName);
	TestTrue(FString::Printf(TEXT("Map file size > 50KB (actual: %lld bytes)"), DiskSize), DiskSize > 50 * 1024);

	// 2. Load the map
	UWorld* World = UEditorLoadingAndSavingUtils::LoadMap(MapPackagePath);
	TestNotNull(TEXT("L_NI_NormalInventoryMap should load successfully"), World);
	if (!World) return false;

	// 3. Verify WorldSettings & DefaultGameMode
	AWorldSettings* WS = World->GetWorldSettings();
	TestNotNull(TEXT("WorldSettings should exist"), WS);
	if (WS)
	{
		TestTrue(TEXT("WorldSettings DefaultGameMode should be ANI_DemoGameMode"), WS->DefaultGameMode == ANI_DemoGameMode::StaticClass());
	}

	// 4. Verify PlayerStart at (0, 0, 100, Yaw=90)
	APlayerStart* FoundPS = nullptr;
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		FoundPS = *It;
		break;
	}
	TestNotNull(TEXT("PlayerStart should exist in level"), FoundPS);
	if (FoundPS)
	{
		const FVector Loc = FoundPS->GetActorLocation();
		TestTrue(TEXT("PlayerStart location is (0, 0, 100)"), Loc.Equals(FVector(0.f, 0.f, 100.f), 1.0f));
		TestEqual(TEXT("PlayerStart Yaw is 90"), (int32)FMath::RoundToInt(FoundPS->GetActorRotation().Yaw), 90);
	}

	// 5. Verify Lighting
	ADirectionalLight* FoundDirLight = nullptr;
	ASkyLight* FoundSkyLight = nullptr;
	ASkyAtmosphere* FoundSkyAtm = nullptr;
	AExponentialHeightFog* FoundFog = nullptr;
	for (TActorIterator<ADirectionalLight> It(World); It; ++It) { FoundDirLight = *It; break; }
	for (TActorIterator<ASkyLight> It(World); It; ++It) { FoundSkyLight = *It; break; }
	for (TActorIterator<ASkyAtmosphere> It(World); It; ++It) { FoundSkyAtm = *It; break; }
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It) { FoundFog = *It; break; }
	TestNotNull(TEXT("DirectionalLight should exist"), FoundDirLight);
	TestNotNull(TEXT("SkyLight should exist"), FoundSkyLight);
	TestNotNull(TEXT("SkyAtmosphere should exist"), FoundSkyAtm);
	TestNotNull(TEXT("ExponentialHeightFog should exist"), FoundFog);

	// 6. Verify Static Mesh Actors (Floors, Walls, Dividers, Carpets, Tables)
	int32 StaticMeshCount = 0;
	bool bFoundFloorMain = false;
	bool bFoundCorridor = false;
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		++StaticMeshCount;
		const FString Name = It->GetName();
		if (Name.Contains(TEXT("Floor_Main"))) bFoundFloorMain = true;
		if (Name.Contains(TEXT("Corridor_Runner"))) bFoundCorridor = true;
	}
	TestTrue(TEXT("Map should contain Floor_Main"), bFoundFloorMain);
	TestTrue(TEXT("Map should contain Corridor_Runner"), bFoundCorridor);
	TestTrue(FString::Printf(TEXT("Map should contain >= 34 StaticMeshActors (actual: %d)"), StaticMeshCount), StaticMeshCount >= 34);

	// 7. Verify all 9 Station Signboards
	const FString ExpectedSignNames[] = {
		TEXT("Sign_SpawnHub"),
		TEXT("Sign_ZoneA"),
		TEXT("Sign_ZoneB"),
		TEXT("Sign_ZoneC"),
		TEXT("Sign_ZoneD"),
		TEXT("Sign_ZoneE"),
		TEXT("Sign_ZoneF"),
		TEXT("Sign_ZoneG"),
		TEXT("Sign_ZoneH")
	};
	TMap<FString, ANI_DemoStationSignActor*> FoundSigns;
	for (TActorIterator<ANI_DemoStationSignActor> It(World); It; ++It)
	{
		for (const FString& ExpectedName : ExpectedSignNames)
		{
			if (It->GetName().Contains(ExpectedName))
			{
				FoundSigns.Add(ExpectedName, *It);
			}
		}
	}
	TestEqual(TEXT("Should find all 9 station signboards"), FoundSigns.Num(), 9);
	for (const FString& ExpectedName : ExpectedSignNames)
	{
		ANI_DemoStationSignActor** SignPtr = FoundSigns.Find(ExpectedName);
		TestNotNull(FString::Printf(TEXT("Station sign %s should exist"), *ExpectedName), SignPtr ? *SignPtr : nullptr);
		if (SignPtr && *SignPtr)
		{
			ANI_DemoStationSignActor* Sign = *SignPtr;
			TestFalse(FString::Printf(TEXT("%s ZoneTitle should not be empty"), *ExpectedName), Sign->ZoneTitle.IsEmpty());
			TestFalse(FString::Printf(TEXT("%s PlayerStepsText should not be empty"), *ExpectedName), Sign->PlayerStepsText.IsEmpty());
			TestFalse(FString::Printf(TEXT("%s ExpectedResultText should not be empty"), *ExpectedName), Sign->ExpectedResultText.IsEmpty());
			TestFalse(FString::Printf(TEXT("%s QACheckpointText should not be empty"), *ExpectedName), Sign->QACheckpointText.IsEmpty());
			TestNotNull(FString::Printf(TEXT("%s SignWidgetComponent should exist"), *ExpectedName), Sign->SignWidgetComponent.Get());
			if (Sign->SignWidgetComponent)
			{
				TestNotNull(FString::Printf(TEXT("%s WidgetClass should be set"), *ExpectedName), Sign->SignWidgetComponent->GetWidgetClass().Get());
			}
		}
	}

	// 8. Verify Zone A Actors (Pickups)
	bool bFoundPartialTest = false;
	bool bFoundHighPrio = false;
	for (TActorIterator<ANI_ItemBaseActor> It(World); It; ++It)
	{
		const FString Name = It->GetName();
		if (Name.Contains(TEXT("Pickup_PartialTest")))
		{
			bFoundPartialTest = true;
			if (UNI_ItemComponent* ItemComp = It->GetItemComponent())
			{
				TestEqual(TEXT("Pickup_PartialTest quantity is 15"), ItemComp->GetPickupQuantity(), 15);
				TestEqual(TEXT("Pickup_PartialTest PersistentPickupId is Demo_PartialPotion_01"), ItemComp->GetPersistentPickupId(), FName(TEXT("Demo_PartialPotion_01")));
			}
		}
		if (Name.Contains(TEXT("Pickup_HighPrio"))) bFoundHighPrio = true;
	}
	TestTrue(TEXT("Zone A Pickup_PartialTest found"), bFoundPartialTest);
	TestTrue(TEXT("Zone A Pickup_HighPrio found"), bFoundHighPrio);

	// 9. Verify Zone B Chest_SortTest
	ANI_InventoryInteractableActor* FoundChestSort = nullptr;
	for (TActorIterator<ANI_InventoryInteractableActor> It(World); It; ++It)
	{
		if (It->GetName().Contains(TEXT("Chest_SortTest")))
		{
			FoundChestSort = *It;
			break;
		}
	}
	TestNotNull(TEXT("Zone B Chest_SortTest should exist"), FoundChestSort);
	if (FoundChestSort && FoundChestSort->GetInventoryComponent())
	{
		UNI_InventoryBaseComponent* InvComp = FoundChestSort->GetInventoryComponent();
		FClassProperty* MenuClassProp = CastField<FClassProperty>(UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("InventoryMenuClass")));
		UClass* MenuClass = MenuClassProp ? Cast<UClass>(MenuClassProp->GetObjectPropertyValue_InContainer(InvComp)) : nullptr;
		TestNotNull(TEXT("Chest_SortTest InventoryMenuClass should be set"), MenuClass);
		TestEqual(TEXT("Chest_SortTest slot count is 18"), InvComp->GetInventorySlotCount(), 18);
	}

	// 10. Verify Zone F Chests & Dummy
	bool bFoundChestFilter = false;
	bool bFoundChestSpatial = false;
	bool bFoundChestTimeout = false;
	for (TActorIterator<ANI_InventoryInteractableActor> It(World); It; ++It)
	{
		const FString Name = It->GetName();
		if (Name.Contains(TEXT("Chest_FilterAndNesting"))) bFoundChestFilter = true;
		if (Name.Contains(TEXT("Chest_SpatialSecurity"))) bFoundChestSpatial = true;
		if (Name.Contains(TEXT("Chest_LockTimeout"))) bFoundChestTimeout = true;
	}
	TestTrue(TEXT("Zone F Chest_FilterAndNesting found"), bFoundChestFilter);
	TestTrue(TEXT("Zone F Chest_SpatialSecurity found"), bFoundChestSpatial);
	TestTrue(TEXT("Zone F Chest_LockTimeout found"), bFoundChestTimeout);

	APawn* FoundDummy = nullptr;
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		if (It->GetName().Contains(TEXT("NPC_LootDummy")))
		{
			FoundDummy = *It;
			break;
		}
	}
	TestNotNull(TEXT("Zone F NPC_LootDummy found"), FoundDummy);
	if (FoundDummy)
	{
		UNI_InventoryBaseComponent* DummyInv = FoundDummy->FindComponentByClass<UNI_InventoryBaseComponent>();
		TestNotNull(TEXT("Zone F NPC_LootDummy InventoryComponent found"), DummyInv);
	}

	// 11. Verify Zone G Shops
	int32 ShopCount = 0;
	for (TActorIterator<ANI_InventoryInteractableActor> It(World); It; ++It)
	{
		if (It->GetName().Contains(TEXT("Shop_")))
		{
			++ShopCount;
			if (UNI_InventoryBaseComponent* InvComp = It->GetInventoryComponent())
			{
				FClassProperty* MenuClassProp = CastField<FClassProperty>(UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("InventoryMenuClass")));
				UClass* MenuClass = MenuClassProp ? Cast<UClass>(MenuClassProp->GetObjectPropertyValue_InContainer(InvComp)) : nullptr;
				TestNotNull(FString::Printf(TEXT("%s InventoryMenuClass should be set"), *It->GetName()), MenuClass);
			}
		}
	}
	TestEqual(TEXT("Zone G should contain 4 shops"), ShopCount, 4);

	bool bFoundZoneGLuminDaisySample = false;
	for (TActorIterator<ANI_ItemBaseActor> It(World); It; ++It)
	{
		if (It->GetName().Contains(TEXT("Pickup_ZoneG_LuminDaisy")) || It->GetActorLabel().Contains(TEXT("Pickup_ZoneG_LuminDaisy")))
		{
			bFoundZoneGLuminDaisySample = true;
			if (UNI_ItemComponent* ItemComp = It->GetItemComponent())
			{
				TestEqual(TEXT("Pickup_ZoneG_LuminDaisy quantity is 2"), ItemComp->GetPickupQuantity(), 2);
			}
			break;
		}
	}
	TestTrue(TEXT("Zone G Pickup_ZoneG_LuminDaisy found"), bFoundZoneGLuminDaisySample);

	// 12. Verify Zone H Persistent Chest & Pickups
	bool bFoundChestPersistent = false;
	for (TActorIterator<ANI_InventoryInteractableActor> It(World); It; ++It)
	{
		if (It->GetName().Contains(TEXT("Chest_Persistent")))
		{
			bFoundChestPersistent = true;
			break;
		}
	}
	TestTrue(TEXT("Zone H Chest_Persistent found"), bFoundChestPersistent);

	bool bFoundPersistExplicit = false;
	bool bFoundPersistDrift = false;
	for (TActorIterator<ANI_ItemBaseActor> It(World); It; ++It)
	{
		const FString Name = It->GetName();
		if (Name.Contains(TEXT("Pickup_Persist_Explicit")))
		{
			bFoundPersistExplicit = true;
			if (UNI_ItemComponent* ItemComp = It->GetItemComponent())
			{
				TestEqual(TEXT("Pickup_Persist_Explicit PersistentPickupId is UniqueLevelKey_01"), ItemComp->GetPersistentPickupId(), FName(TEXT("UniqueLevelKey_01")));
			}
		}
		if (Name.Contains(TEXT("Pickup_Persist_PhysicsDrift")))
		{
			bFoundPersistDrift = true;
			if (UNI_ItemComponent* ItemComp = It->GetItemComponent())
			{
				TestEqual(TEXT("Pickup_Persist_PhysicsDrift quantity is 20"), ItemComp->GetPickupQuantity(), 20);
			}
		}
	}
	TestTrue(TEXT("Zone H Pickup_Persist_Explicit found"), bFoundPersistExplicit);
	TestTrue(TEXT("Zone H Pickup_Persist_PhysicsDrift found"), bFoundPersistDrift);

	return true;
}

class FNI_DemoCharacterChallengerAccess : public ANI_DemoCharacter
{
public:
	static void AddReplicatedEquippedEntry(ANI_DemoCharacter* Char, const FNI_DemoEquippedSlotEntry& Entry)
	{
		if (Char)
		{
			static_cast<FNI_DemoCharacterChallengerAccess*>(Char)->ReplicatedEquippedEntries.Add(Entry);
		}
	}

	static void CallOnRep_EquippedEntries(ANI_DemoCharacter* Char)
	{
		if (Char)
		{
			static_cast<FNI_DemoCharacterChallengerAccess*>(Char)->OnRep_EquippedEntries();
		}
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_DemoLevelMilestone2ChallengerTest,
	"NormalInventory.DemoLevel.Milestone2Challenger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_DemoLevelMilestone2ChallengerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("M2ChallengerWorld"));
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.OwningGameInstance = GameInstance;
	World->SetGameInstance(GameInstance);
	WorldContext.SetCurrentWorld(World);
	GameInstance->Init();

	// Load test item definitions
	UNI_ItemDefinition* WeaponDef = LoadObject<UNI_ItemDefinition>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_ScorchWeapon.DA_Demo_ScorchWeapon"));
	UNI_ItemDefinition* TorchDef = LoadObject<UNI_ItemDefinition>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_Torch.DA_Demo_Torch"));
	TestNotNull(TEXT("DA_Demo_ScorchWeapon loaded"), WeaponDef);
	TestNotNull(TEXT("DA_Demo_Torch loaded"), TorchDef);
	if (!WeaponDef || !TorchDef)
	{
		if (World->GetGameInstance()) World->GetGameInstance()->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		return false;
	}

	if (UNI_ItemRegistrySubsystem* Registry = UNI_ItemRegistrySubsystem::Get(World))
	{
		Registry->RegisterItemDefinition(WeaponDef);
		Registry->RegisterItemDefinition(TorchDef);
	}

	// =========================================================================
	// Edge Case 1: Player picks up an item directly into active hotbar slot 0.
	// Does HandleOwnerInventoryViewChanged() trigger SetHeldItemTag()?
	// =========================================================================
	{
		ANI_DemoCharacter* Char = World->SpawnActor<ANI_DemoCharacter>();
		TestNotNull(TEXT("DemoChar spawned for EdgeCase 1"), Char);
		ANI_DemoPlayerController* PC = World->SpawnActor<ANI_DemoPlayerController>();
		TestNotNull(TEXT("DemoPC spawned for EdgeCase 1"), PC);

		if (Char && PC)
		{
			PC->DispatchBeginPlay();
			PC->Possess(Char);
			Char->DispatchBeginPlay();

			UNI_HeldItemVisualComponent* HeldVis = Char->FindComponentByClass<UNI_HeldItemVisualComponent>();
			UNI_InventoryBaseComponent* MainInv = PC->GetMainInventory();
			TestNotNull(TEXT("HeldVis valid on Char"), HeldVis);
			TestNotNull(TEXT("MainInv valid on PC"), MainInv);

			if (HeldVis && MainInv)
			{
				MainInv->SetSelectedHotbarIndex(0);
				TestFalse(TEXT("Initially held item tag is invalid"), HeldVis->GetHeldItemTag().IsValid());

				// Simulate pickup directly into slot 0
				const FNI_ItemManifest WeaponManifest = WeaponDef->BuildManifest(1);
				const FNI_InventoryOperationResult AddRes = MainInv->TryAddItemManifestAtomic(WeaponManifest);
				TestTrue(TEXT("EdgeCase 1: Pickup into active hotbar slot 0 succeeded"), AddRes.bSuccess);

				// Verify that HeldItemTag was updated to WeaponTag without changing hotbar selection
				TestEqual(TEXT("EdgeCase 1: Pickup into active hotbar slot 0 automatically updates HeldItemTag"),
					HeldVis->GetHeldItemTag(), WeaponDef->GetItemTag());

				// Remove item from slot 0 and verify HeldItemTag clears automatically
				const FNI_InventoryOperationResult RemRes = MainInv->TryRemoveItemByTag(WeaponDef->GetItemTag(), 1);
				TestTrue(TEXT("EdgeCase 1: Remove weapon from slot 0 succeeded"), RemRes.bSuccess);
				TestFalse(TEXT("EdgeCase 1: Emptying active slot 0 automatically clears HeldItemTag"),
					HeldVis->GetHeldItemTag().IsValid());
			}
		}

		if (Char) Char->Destroy();
		if (PC) PC->Destroy();
	}

	// =========================================================================
	// Edge Case 2: Simulated proxies receiving OnRep_EquippedEntries().
	// Verify no Server_SetHeldItemTag RPC warning is generated.
	// =========================================================================
	{
		ANI_DemoCharacter* SimChar = World->SpawnActor<ANI_DemoCharacter>();
		TestNotNull(TEXT("SimChar spawned for EdgeCase 2"), SimChar);
		if (SimChar)
		{
			SimChar->SetRole(ROLE_SimulatedProxy);
			TestNull(TEXT("Simulated proxy has no local controller"), SimChar->GetController());

			UNI_HeldItemVisualComponent* SimHeldVis = SimChar->FindComponentByClass<UNI_HeldItemVisualComponent>();
			TestNotNull(TEXT("SimHeldVis valid on SimChar"), SimHeldVis);

			// Populate ReplicatedEquippedEntries and call OnRep
			FNI_DemoEquippedSlotEntry Entry;
			Entry.SlotTag = Equipment::Slot::MainHand.GetTag();
			Entry.Manifest = WeaponDef->BuildManifest(1);
			FNI_DemoCharacterChallengerAccess::AddReplicatedEquippedEntry(SimChar, Entry);
			FNI_DemoCharacterChallengerAccess::CallOnRep_EquippedEntries(SimChar);

			// Verify EquippedItems was populated
			FNI_ItemManifest OutManifest;
			TestTrue(TEXT("Simulated proxy parsed MainHand into EquippedItems"),
				SimChar->GetEquippedItemManifest(SimChar, Equipment::Slot::MainHand.GetTag(), OutManifest));

			// Verify HeldItemTag was NOT modified by OnRep_EquippedEntries (remains empty / no Server RPC)
			if (SimHeldVis)
			{
				TestFalse(TEXT("EdgeCase 2: Simulated proxy OnRep_EquippedEntries does not call SetHeldItemTag"),
					SimHeldVis->GetHeldItemTag().IsValid());
			}

			SimChar->Destroy();
		}
	}

	// =========================================================================
	// Edge Case 3: MainHand unequipped while hotbar slot 0 holds a weapon.
	// Does it keep showing the hotbar weapon?
	// =========================================================================
	{
		ANI_DemoCharacter* Char = World->SpawnActor<ANI_DemoCharacter>();
		TestNotNull(TEXT("DemoChar spawned for EdgeCase 3"), Char);
		ANI_DemoPlayerController* PC = World->SpawnActor<ANI_DemoPlayerController>();
		TestNotNull(TEXT("DemoPC spawned for EdgeCase 3"), PC);

		if (Char && PC)
		{
			PC->DispatchBeginPlay();
			PC->Possess(Char);
			Char->DispatchBeginPlay();

			UNI_HeldItemVisualComponent* HeldVis = Char->FindComponentByClass<UNI_HeldItemVisualComponent>();
			UNI_InventoryBaseComponent* MainInv = PC->GetMainInventory();

			if (HeldVis && MainInv)
			{
				// Place ScorchWeapon in hotbar slot 0
				MainInv->SetSelectedHotbarIndex(0);
				const FNI_ItemManifest WeaponManifest = WeaponDef->BuildManifest(1);
				const FNI_InventoryOperationResult AddRes = MainInv->TryAddItemManifestAtomic(WeaponManifest);
				TestTrue(TEXT("EdgeCase 3: Add weapon to hotbar succeeded"), AddRes.bSuccess);

				TestEqual(TEXT("Pre-condition: Hotbar slot 0 weapon is held"),
					HeldVis->GetHeldItemTag(), WeaponDef->GetItemTag());

				// Equip Torch in MainHand
				const FNI_ItemManifest TorchManifest = TorchDef->BuildManifest(1);
				const FNI_EquipmentOperationResult EquipResult = Char->EquipItem(Char, Equipment::Slot::MainHand.GetTag(), TorchManifest);
				TestTrue(TEXT("Equip Torch in MainHand succeeded"), EquipResult.bSuccess);
				TestEqual(TEXT("MainHand equipped overrides held item with Torch"),
					HeldVis->GetHeldItemTag(), TorchDef->GetItemTag());

				// Unequip MainHand -> must fallback to ScorchWeapon from hotbar slot 0!
				const FNI_EquipmentOperationResult UnequipResult = Char->UnequipItem(Char, Equipment::Slot::MainHand.GetTag());
				TestTrue(TEXT("Unequip MainHand succeeded"), UnequipResult.bSuccess);
				TestEqual(TEXT("EdgeCase 3: Unequipping MainHand falls back to active hotbar slot weapon"),
					HeldVis->GetHeldItemTag(), WeaponDef->GetItemTag());

				// Now empty hotbar slot 0, equip Torch again, and unequip
				const FNI_InventoryOperationResult RemRes = MainInv->TryRemoveItemByTag(WeaponDef->GetItemTag(), 1);
				TestTrue(TEXT("EdgeCase 3: Remove weapon succeeded"), RemRes.bSuccess);

				Char->EquipItem(Char, Equipment::Slot::MainHand.GetTag(), TorchManifest);
				TestEqual(TEXT("Torch re-equipped"), HeldVis->GetHeldItemTag(), TorchDef->GetItemTag());

				Char->UnequipItem(Char, Equipment::Slot::MainHand.GetTag());
				TestFalse(TEXT("EdgeCase 3b: Unequip with empty hotbar slot clears held item"),
					HeldVis->GetHeldItemTag().IsValid());

				// EdgeCase 3c: Real Equip command from Slot 1 when Hotbar Slot 0 is occupied must NOT clobber MainHand HeldItemTag on OnInventoryViewChanged
				MainInv->TryAddItemByTag(WeaponDef->GetItemTag(), 1);
				MainInv->TryAddItemByTag(TorchDef->GetItemTag(), 1);
				MainInv->SetSelectedHotbarIndex(0);
				TestEqual(TEXT("EdgeCase 3c Pre: Hotbar slot 0 weapon is held"), HeldVis->GetHeldItemTag(), WeaponDef->GetItemTag());
				UNI_InventoryItem* Slot1Torch = MainInv->GetItemAtSlot(1);
				FNI_InventoryCommand EquipCmd;
				EquipCmd.CommandId = FNI_InventoryCommandId::GenerateNew();
				EquipCmd.CommandType = ENI_InventoryCommandType::Equip;
				EquipCmd.SourceSlotIndex = 1;
				EquipCmd.TargetInstanceId = Slot1Torch ? Slot1Torch->GetItemInstanceId() : FNI_ItemInstanceId();
				EquipCmd.EquipmentSlotTag = Equipment::Slot::MainHand.GetTag();
				EquipCmd.SourceInventoryId = MainInv->GetPersistentInventoryId();
				const FNI_InventoryTransactionResult SlotEquipRes = MainInv->ExecuteInventoryCommand(EquipCmd);
				TestTrue(TEXT("EdgeCase 3c: ExecuteInventoryCommand(Equip) from Slot 1 succeeded"), SlotEquipRes.bSuccess);
				TestEqual(TEXT("EdgeCase 3c: MainHand Torch visual survives OnInventoryViewChanged when Hotbar Slot 0 is occupied"),
					HeldVis->GetHeldItemTag(), TorchDef->GetItemTag());

				FNI_InventoryCommand UnequipCmd;
				UnequipCmd.CommandId = FNI_InventoryCommandId::GenerateNew();
				UnequipCmd.CommandType = ENI_InventoryCommandType::Unequip;
				UnequipCmd.EquipmentSlotTag = Equipment::Slot::MainHand.GetTag();
				UnequipCmd.SourceInventoryId = MainInv->GetPersistentInventoryId();
				UnequipCmd.TargetInventoryId = MainInv->GetPersistentInventoryId();
				UnequipCmd.TargetInventory = MainInv;
				MainInv->ExecuteInventoryCommand(UnequipCmd);

				// EdgeCase 5: OverTime durability drain in ANI_DemoCharacter::Tick drains Torch in backpack even when unequipped
				Char->bSimulateOverTimeDurabilityDrain = true;
				Char->Tick(1.0f);
				Char->bSimulateOverTimeDurabilityDrain = false;
				UNI_InventoryItem* TorchInBag = MainInv->GetItemAtSlot(1);
				TestNotNull(TEXT("EdgeCase 5: Torch remains in slot 1"), TorchInBag);
				if (TorchInBag)
				{
					const FNI_DurabilityFragment* TorchDur = TorchInBag->GetItemManifest().GetFragment<FNI_DurabilityFragment>();
					TestNotNull(TEXT("EdgeCase 5: Torch has DurabilityFragment"), TorchDur);
					if (TorchDur)
					{
						TestTrue(TEXT("EdgeCase 5: Backpack Torch OverTime durability drained below MaxDurability"),
							TorchDur->GetCurrentDurability() < TorchDur->GetMaxDurability());
					}
				}

				// EdgeCase 6: ApplyDurabilityLoss25 finds Manual durability weapon in Slot 0 even when Slot 1 (OverTime Torch) is selected
				MainInv->SetSelectedHotbarIndex(1);
				PC->Server_ExecuteDemoAction_Implementation(ENI_DemoControlServerAction::ApplyDurabilityLoss25, FGameplayTag::EmptyTag, 0, 0.f, TEXT(""), nullptr);
				UNI_InventoryItem* WeaponInBag = MainInv->GetItemAtSlot(0);
				TestNotNull(TEXT("EdgeCase 6: Weapon remains in slot 0 after -25 durability"), WeaponInBag);
				if (WeaponInBag)
				{
					const FNI_DurabilityFragment* WeaponDur = WeaponInBag->GetItemManifest().GetFragment<FNI_DurabilityFragment>();
					TestNotNull(TEXT("EdgeCase 6: Weapon has DurabilityFragment"), WeaponDur);
					if (WeaponDur)
					{
						TestTrue(TEXT("EdgeCase 6: Manual weapon durability reduced by 25 even when not active hotbar slot"),
							FMath::IsNearlyEqual(WeaponDur->GetCurrentDurability(), WeaponDur->GetMaxDurability() - 25.0f, 0.1f));
					}
				}

				// EdgeCase 7: BindSelfNestingContainerId and SendMaliciousShopCommand with null TargetInv do not crash or drop Slot 0 item
				PC->Server_ExecuteDemoAction_Implementation(ENI_DemoControlServerAction::BindSelfNestingContainerId, FGameplayTag::EmptyTag, 0, 0.f, TEXT(""), nullptr);
				PC->Server_ExecuteDemoAction_Implementation(ENI_DemoControlServerAction::SendMaliciousShopCommand, FGameplayTag::EmptyTag, 0, 0.f, TEXT(""), nullptr);
				TestNotNull(TEXT("EdgeCase 7: SendMaliciousShopCommand did not drop player's Slot 0 item"), MainInv->GetItemAtSlot(0));
			}
		}

		if (Char) Char->Destroy();
		if (PC) PC->Destroy();
	}

	// =========================================================================
	// Edge Case 4: RemoveExternallyPresentedItemTag with invalid or non-present tag.
	// =========================================================================
	{
		AActor* TestActor = World->SpawnActor<AActor>();
		UNI_HeldItemVisualComponent* HeldVis = NewObject<UNI_HeldItemVisualComponent>(TestActor);
		TestActor->AddInstanceComponent(HeldVis);
		HeldVis->RegisterComponent();

		const FGameplayTag ValidTag1 = WeaponDef->GetItemTag();
		const FGameplayTag ValidTag2 = TorchDef->GetItemTag();

		HeldVis->AddExternallyPresentedItemTag(ValidTag1);
		TestTrue(TEXT("ValidTag1 added to externally presented"), HeldVis->IsHeldItemVisualExternallyManaged(ValidTag1));
		TestFalse(TEXT("ValidTag2 not yet in externally presented"), HeldVis->IsHeldItemVisualExternallyManaged(ValidTag2));

		// 4a. Call with Invalid tag (EmptyTag) -> must be a no-op
		HeldVis->RemoveExternallyPresentedItemTag(FGameplayTag::EmptyTag);
		TestTrue(TEXT("EdgeCase 4a: EmptyTag removal is safe no-op"), HeldVis->IsHeldItemVisualExternallyManaged(ValidTag1));

		// 4b. Call with non-present tag (ValidTag2) -> must be a no-op
		HeldVis->RemoveExternallyPresentedItemTag(ValidTag2);
		TestTrue(TEXT("EdgeCase 4b: Non-present tag removal is safe no-op"), HeldVis->IsHeldItemVisualExternallyManaged(ValidTag1));

		// 4c. Call with present tag (ValidTag1) -> removes tag cleanly
		HeldVis->RemoveExternallyPresentedItemTag(ValidTag1);
		TestFalse(TEXT("EdgeCase 4c: Present tag removed cleanly"), HeldVis->IsHeldItemVisualExternallyManaged(ValidTag1));

		TestActor->Destroy();
	}

	if (World->GetGameInstance()) World->GetGameInstance()->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_DemoLevelBugFixesRegressionTest,
	"NormalInventory.DemoLevel.BugFixesRegression",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_DemoLevelBugFixesRegressionTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("DemoBugFixesRegressionWorld"));
	TestNotNull(TEXT("World created for DemoLevel bug fixes test"), World);
	if (!World) return false;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.OwningGameInstance = GameInstance;
	World->SetGameInstance(GameInstance);
	WorldContext.SetCurrentWorld(World);
	GameInstance->Init();

	APawn* PlacedDummyPawn = World->SpawnActor<APawn>(
		APawn::StaticClass(), FTransform(FVector(400.0f, 0.0f, 100.0f)));
	TestNotNull(TEXT("PlacedDummyPawn spawned"), PlacedDummyPawn);
	if (!PlacedDummyPawn)
	{
		if (World->GetGameInstance()) World->GetGameInstance()->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		return false;
	}

	UNI_InventoryBaseComponent* DummyInv = NewObject<UNI_InventoryBaseComponent>(
		PlacedDummyPawn, TEXT("PlacedDummyInventory"));
	DummyInv->SetPersistentInventoryId(TEXT("Demo_NPC_LootDummy"));
	DummyInv->SetAllowExternalInteraction(true);
	DummyInv->RegisterComponent();

	ANI_DemoGameMode* DemoGM = World->SpawnActor<ANI_DemoGameMode>(
		ANI_DemoGameMode::StaticClass(), FTransform::Identity);
	TestNotNull(TEXT("DemoGameMode spawned"), DemoGM);
	if (DemoGM) DemoGM->DispatchBeginPlay();

	UNI_InventoryItem* DummySlot0 = DummyInv->GetItemAtSlot(0);
	TestNotNull(TEXT("Bug #4b: ANI_DemoGameMode::BeginPlay seeds Demo_NPC_LootDummy slot 0"), DummySlot0);
	if (DummySlot0)
	{
		TestEqual(TEXT("Bug #4b: Seeded Dummy loot StackCount == 5"), DummySlot0->GetTotalStackCount(), 5);
		TestEqual(TEXT("Bug #4b: Seeded Dummy loot tag is Seed"),
			DummySlot0->GetItemManifest().GetItemTypeTag(), GameItems::Materials::Seed.GetTag());
	}

	APawn* PlayerPawn = World->SpawnActor<APawn>(
		APawn::StaticClass(), FTransform(FVector(0.0f, 0.0f, 100.0f)));
	ANI_DemoPlayerController* PC = World->SpawnActor<ANI_DemoPlayerController>(
		ANI_DemoPlayerController::StaticClass(), FTransform::Identity);
	TestNotNull(TEXT("PlayerPawn spawned"), PlayerPawn);
	TestNotNull(TEXT("DemoPlayerController spawned"), PC);
	if (!PlayerPawn || !PC)
	{
		if (World->GetGameInstance()) World->GetGameInstance()->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		return false;
	}

	PC->Possess(PlayerPawn);
	PC->DispatchBeginPlay();

	UNI_InventoryBaseComponent* MainInv = PC->GetMainInventory();
	TestNotNull(TEXT("MainInventory initialized on DemoPlayerController"), MainInv);
	if (!MainInv)
	{
		if (World->GetGameInstance()) World->GetGameInstance()->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		return false;
	}

	PC->Server_ExecuteDemoAction_Implementation(ENI_DemoControlServerAction::ClearInventory, FGameplayTag::EmptyTag, 0, 0.0f, TEXT(""), nullptr);
	PC->Server_ExecuteDemoAction_Implementation(ENI_DemoControlServerAction::SpawnIdenticalFireFernFruit, FGameplayTag::EmptyTag, 0, 0.0f, TEXT(""), nullptr);

	TArray<UNI_InventoryItem*> IdenticalItems = MainInv->GetAllInventoryItems();
	TestEqual(TEXT("Bug #2: SpawnIdenticalFireFernFruit spawns 2 items"), IdenticalItems.Num(), 2);
	if (IdenticalItems.Num() == 2)
	{
		UNI_InventoryItem* First = IdenticalItems[0];
		UNI_InventoryItem* Second = IdenticalItems[1];
		TestTrue(TEXT("Bug #2: First FireFern is stackable"), First->IsStackable());
		TestTrue(TEXT("Bug #2: Second FireFern is stackable"), Second->IsStackable());

		const FNI_LabeledNumberFragment* StatA = First->GetItemManifest().GetFragmentByTag<FNI_LabeledNumberFragment>(
			FragmentTags::PrimaryStatFragment.GetTag());
		const FNI_LabeledNumberFragment* StatB = Second->GetItemManifest().GetFragmentByTag<FNI_LabeledNumberFragment>(
			FragmentTags::PrimaryStatFragment.GetTag());
		TestNotNull(TEXT("Bug #2: First FireFern has PrimaryStatFragment"), StatA);
		TestNotNull(TEXT("Bug #2: Second FireFern has PrimaryStatFragment"), StatB);
		if (StatA && StatB)
		{
			TestTrue(TEXT("Bug #2: First PrimaryStat == 35.0"), FMath::IsNearlyEqual(StatA->GetValue(), 35.0f, 0.01f));
			TestTrue(TEXT("Bug #2: Second PrimaryStat == 35.0"), FMath::IsNearlyEqual(StatB->GetValue(), 35.0f, 0.01f));
			TestTrue(TEXT("Bug #2: StatA preserves HasInstanceValue"), StatA->HasInstanceValue());
			TestFalse(TEXT("Bug #2: StatA clears bRandomizeOnManifest"), StatA->GetRandomizeOnManifest());
		}

		TestTrue(TEXT("Bug #2: Identical FireFern items report stack compatible"),
			First->GetItemManifest().IsStackCompatibleWith(Second->GetItemManifest()));
		MainInv->ExecuteSortInventory(ENI_InventorySortRule::CategoryThenTag, false);
		TArray<UNI_InventoryItem*> MergedItems = MainInv->GetAllInventoryItems();
		TestEqual(TEXT("Bug #2: Identical FireFern items merge into 1 stack on sort"), MergedItems.Num(), 1);
		if (MergedItems.Num() == 1)
		{
			TestEqual(TEXT("Bug #2: Merged FireFern stack has count == 2"), MergedItems[0]->GetTotalStackCount(), 2);
		}
	}

	PC->Server_ExecuteDemoAction_Implementation(ENI_DemoControlServerAction::ClearInventory, FGameplayTag::EmptyTag, 0, 0.0f, TEXT(""), nullptr);
	PC->Server_ExecuteDemoAction_Implementation(ENI_DemoControlServerAction::SpawnDifferentFireFernFruit, FGameplayTag::EmptyTag, 0, 0.0f, TEXT(""), nullptr);

	TArray<UNI_InventoryItem*> DiffItems = MainInv->GetAllInventoryItems();
	TestEqual(TEXT("Bug #2: SpawnDifferentFireFernFruit spawns 2 items"), DiffItems.Num(), 2);
	if (DiffItems.Num() == 2)
	{
		TestFalse(TEXT("Bug #2: Different PrimaryStat FireFern items are not stack compatible"),
			DiffItems[0]->GetItemManifest().IsStackCompatibleWith(DiffItems[1]->GetItemManifest()));
		MainInv->ExecuteSortInventory(ENI_InventorySortRule::CategoryThenTag, false);
		TestEqual(TEXT("Bug #2: Different FireFern items stay unmerged (2 stacks)"),
			MainInv->GetAllInventoryItems().Num(), 2);
	}

	PC->Server_ExecuteDemoAction_Implementation(ENI_DemoControlServerAction::ClearInventory, FGameplayTag::EmptyTag, 0, 0.0f, TEXT(""), nullptr);
	FNI_ItemManifest BagManifest;
	BagManifest.SetItemCategory(ENI_ItemCategory::Craftable);
	BagManifest.SetItemTypeTag(GameItems::Container);
	FNI_ContainerFragment ContainerFrag;
	ContainerFrag.SetSlotCount(6);
	ContainerFrag.SetGridColumns(3);
	ContainerFrag.SetAllowNestedContainers(false);
	BagManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_ContainerFragment>(ContainerFrag));
	TestTrue(TEXT("Bug #5: Adding ContainerBag to MainInv succeeds"),
		MainInv->TryAddItemManifestAtomic(BagManifest).bSuccess);

	UNI_InventoryItem* HotbarBag = MainInv->GetItemAtSlot(0);
	TestNotNull(TEXT("Bug #5: ContainerBag placed in Hotbar slot 0"), HotbarBag);
	if (HotbarBag)
	{
		MainInv->SetSelectedHotbarIndex(0);
		PC->Server_CommitItemUse_Implementation();
		UNI_InventoryBaseComponent* OpenedContainer = MainInv->GetActiveInteractionTargetInventory();
		TestNotNull(TEXT("Bug #5: Server_CommitItemUse opens ContainerBag from Hotbar"), OpenedContainer);
		if (OpenedContainer)
		{
			TestEqual(TEXT("Bug #5: Opened container slot count == 6"), OpenedContainer->GetInventorySlotCount(), 6);
			TestEqual(TEXT("Bug #5: Opened container matches HotbarBag InstanceId"),
				OpenedContainer->GetContainerItemInstanceId(), HotbarBag->GetItemInstanceId());
		}
		MainInv->EndInventoryInteraction();
	}

	if (World->GetGameInstance()) World->GetGameInstance()->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_DemoLevelMultiplayerAndControlFixesTest,
	"NormalInventory.DemoLevel.MultiplayerAndControlFixes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_DemoLevelMultiplayerAndControlFixesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("DemoMultiplayerFixesWorld"));
	TestNotNull(TEXT("World created for DemoMultiplayerFixesTest"), World);
	if (!World) return false;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.OwningGameInstance = GameInstance;
	World->SetGameInstance(GameInstance);
	WorldContext.SetCurrentWorld(World);
	GameInstance->Init();
	World->InitializeActorsForPlay(FURL());

	// 1. Bug C/F: Placeholder Text 在 BeginPlay 时自动替换为实际物品名或 Open/Shop
	ANI_ItemBaseActor* PickupActor = World->SpawnActor<ANI_ItemBaseActor>(
		ANI_ItemBaseActor::StaticClass(), FTransform(FVector(150.0f, 0.0f, 50.0f)));
	TestNotNull(TEXT("PickupActor spawned"), PickupActor);
	if (PickupActor)
	{
		UNI_ItemComponent* ItemComp = PickupActor->GetItemComponent();
		UNI_PickupInteractionComponent* PickupInter = Cast<UNI_PickupInteractionComponent>(PickupActor->GetPickupInteractionComponent());
		TestNotNull(TEXT("PickupActor has UNI_PickupInteractionComponent"), PickupInter);
		if (ItemComp && PickupInter)
		{
			FNI_ItemManifest SeedManifest;
			SeedManifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
			SeedManifest.EnsureValidInstanceId();
			ItemComp->InitItemManifest(SeedManifest);
			PickupInter->SetDisplayText(FText::FromString(TEXT("Placeholder Text")));
			PickupActor->DispatchBeginPlay();

			const FString ResolvedPickupText = PickupInter->GetInteractableData().DisplayText.ToString();
			TestFalse(TEXT("Pickup DisplayText must not stay 'Placeholder Text'"),
				ResolvedPickupText.Equals(TEXT("Placeholder Text"), ESearchCase::IgnoreCase));
		}
	}

	ANI_InventoryInteractableActor* ChestActor = World->SpawnActor<ANI_InventoryInteractableActor>(
		ANI_InventoryInteractableActor::StaticClass(), FTransform(FVector(300.0f, 0.0f, 50.0f)));
	TestNotNull(TEXT("ChestActor spawned"), ChestActor);
	if (ChestActor)
	{
		UNI_InventoryInteractionComponent* ChestInter = Cast<UNI_InventoryInteractionComponent>(ChestActor->GetInventoryInteractionComponent());
		UNI_InventoryBaseComponent* ChestInv = ChestActor->GetInventoryComponent();
		TestNotNull(TEXT("ChestActor has UNI_InventoryInteractionComponent"), ChestInter);
		TestNotNull(TEXT("ChestActor has UNI_InventoryBaseComponent"), ChestInv);
		if (ChestInter && ChestInv)
		{
			ChestInter->SetDisplayText(FText::FromString(TEXT("Placeholder Text")));
			ChestActor->DispatchBeginPlay();
			TestEqual(TEXT("Chest placeholder resolves to Open"),
				ChestInter->GetInteractableData().DisplayText.ToString(), FString(TEXT("Open")));
		}
	}

	ANI_InventoryInteractableActor* ShopActor = World->SpawnActor<ANI_InventoryInteractableActor>(
		ANI_InventoryInteractableActor::StaticClass(), FTransform(FVector(450.0f, 0.0f, 50.0f)));
	TestNotNull(TEXT("ShopActor spawned"), ShopActor);
	if (ShopActor)
	{
		UNI_InventoryInteractionComponent* ShopInter = Cast<UNI_InventoryInteractionComponent>(ShopActor->GetInventoryInteractionComponent());
		UNI_InventoryBaseComponent* ShopInv = ShopActor->GetInventoryComponent();
		if (ShopInter && ShopInv)
		{
			ShopInv->SetIsShopInventory(true);
			ShopInter->SetDisplayText(FText::FromString(TEXT("Placeholder Text")));
			ShopActor->DispatchBeginPlay();
			TestEqual(TEXT("Shop placeholder resolves to Shop"),
				ShopInter->GetInteractableData().DisplayText.ToString(), FString(TEXT("Shop")));
		}
	}

	// 2. Bug E: BP_NI_Demo_EquippedTorchActor 初始关闭且 SyncTorchVisualState 保持熄灭
	UClass* TorchBPClass = LoadObject<UClass>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Actors/BP_NI_Demo_EquippedTorchActor.BP_NI_Demo_EquippedTorchActor_C"));
	TestNotNull(TEXT("BP_NI_Demo_EquippedTorchActor class loaded"), TorchBPClass);
	if (TorchBPClass)
	{
		AActor* SpawnedTorch = World->SpawnActor<AActor>(TorchBPClass, FTransform::Identity);
		TestNotNull(TEXT("Spawned BP_NI_Demo_EquippedTorchActor"), SpawnedTorch);
		if (SpawnedTorch)
		{
			UPointLightComponent* TorchLight = SpawnedTorch->FindComponentByClass<UPointLightComponent>();
			TestNotNull(TEXT("BP_NI_Demo_EquippedTorchActor has PointLightComponent"), TorchLight);
			if (TorchLight)
			{
				TestFalse(TEXT("Torch PointLight default visibility is false (no switch flash)"), TorchLight->IsVisible());
			}
			SpawnedTorch->Destroy();
		}
	}

	// 3. Bug G: 多人 PersistentInventoryId 隔离、Host 权威存档闸门与 ResetDemoWorldState 全员重置
	ANI_DemoGameMode* DemoGM = World->SpawnActor<ANI_DemoGameMode>(ANI_DemoGameMode::StaticClass(), FTransform::Identity);
	ANI_DemoPlayerController* HostPC = World->SpawnActor<ANI_DemoPlayerController>(ANI_DemoPlayerController::StaticClass(), FTransform::Identity);
	ANI_DemoPlayerController* RemotePC = World->SpawnActor<ANI_DemoPlayerController>(ANI_DemoPlayerController::StaticClass(), FTransform::Identity);
	APawn* HostPawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform::Identity);
	APawn* RemotePawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform(FVector(200.0f, 0.0f, 0.0f)));
	UDemoNetConnection* FakeRemoteConn = NewObject<UDemoNetConnection>(GetTransientPackage());

	TestNotNull(TEXT("DemoGM spawned"), DemoGM);
	TestNotNull(TEXT("HostPC spawned"), HostPC);
	TestNotNull(TEXT("RemotePC spawned"), RemotePC);
	if (DemoGM && HostPC && RemotePC && HostPawn && RemotePawn && FakeRemoteConn)
	{
		DemoGM->DispatchBeginPlay();
		HostPC->Possess(HostPawn);
		HostPC->DispatchBeginPlay();

		RemotePC->Player = FakeRemoteConn;
		RemotePC->Possess(RemotePawn);
		RemotePC->ReceivedPlayer();
		RemotePC->DispatchBeginPlay();

		UNI_InventoryBaseComponent* HostInv = HostPC->GetMainInventory();
		UNI_InventoryBaseComponent* RemoteInv = RemotePC->GetMainInventory();
		UNI_InventoryBaseComponent* HostLightInv = HostPC->GetBuildingLightweightInventory();
		UNI_InventoryBaseComponent* RemoteLightInv = RemotePC->GetBuildingLightweightInventory();
		TestNotNull(TEXT("Host MainInv valid"), HostInv);
		TestNotNull(TEXT("Remote MainInv valid"), RemoteInv);
		if (HostInv && RemoteInv && HostLightInv && RemoteLightInv)
		{
			TestNotEqual(TEXT("Remote Client gets distinct Main PersistentInventoryId from Host"),
				RemoteInv->GetPersistentInventoryId(), HostInv->GetPersistentInventoryId());
			TestNotEqual(TEXT("Remote Client gets distinct Lightweight PersistentInventoryId from Host"),
				RemoteLightInv->GetPersistentInventoryId(), HostLightInv->GetPersistentInventoryId());
			TestTrue(TEXT("Remote Main PersistentInventoryId uses Demo_Player_Client prefix"),
				RemoteInv->GetPersistentInventoryId().ToString().StartsWith(TEXT("Demo_Player_Client")));

			// 清空 Host，给 Remote 放物品，验证 Remote 调用 Load/Save/Reset 被 Host 闸门拒绝且不污染 Host
			HostPC->Server_ExecuteDemoAction_Implementation(ENI_DemoControlServerAction::ClearInventory, FGameplayTag::EmptyTag, 0, 0.0f, TEXT(""), nullptr);
			FNI_ItemManifest RemoteSeedManifest;
			RemoteSeedManifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
			RemoteSeedManifest.EnsureValidInstanceId();
			RemoteInv->TryAddItemManifestAtomic(RemoteSeedManifest);
			const int32 RemoteBeforeSaveAttempt = RemoteInv->GetAllInventoryItems().Num();
			TestEqual(TEXT("Remote inventory has 1 stack before gated RPCs"), RemoteBeforeSaveAttempt, 1);
			TestEqual(TEXT("Host inventory stays empty"), HostInv->GetAllInventoryItems().Num(), 0);

			// 远端客户端无权触发 World Save/Load/Reset
			RemotePC->Server_ExecuteDemoAction_Implementation(ENI_DemoControlServerAction::SaveWorldInventories, FGameplayTag::EmptyTag, 0, 0.0f, TEXT("UnitTestBlockedSlot"), nullptr);
			RemotePC->Server_ExecuteDemoAction_Implementation(ENI_DemoControlServerAction::ResetWorldState, FGameplayTag::EmptyTag, 0, 0.0f, TEXT(""), nullptr);
			TestEqual(TEXT("Remote Client ResetWorldState rejected; Remote items intact"), RemoteInv->GetAllInventoryItems().Num(), 1);
			TestEqual(TEXT("Remote Client Save/Reset rejected; Host remains empty"), HostInv->GetAllInventoryItems().Num(), 0);

			// Host 调用 ResetDemoWorldState 必须同时清理 Host 与 Remote 所有在线玩家库存
			FNI_ItemManifest HostDaisyManifest;
			HostDaisyManifest.SetItemTypeTag(GameItems::Craftables::LuminDaisy.GetTag());
			HostDaisyManifest.EnsureValidInstanceId();
			HostInv->TryAddItemManifestAtomic(HostDaisyManifest);
			DemoGM->ResetDemoWorldState(HostPC);
			TestEqual(TEXT("Host inventory cleared by ResetDemoWorldState"), HostInv->GetAllInventoryItems().Num(), 0);
			TestEqual(TEXT("Remote inventory also cleared by ResetDemoWorldState"), RemoteInv->GetAllInventoryItems().Num(), 0);

			// 3b. 多人箱子交互生命周期回归验证（Client 开关后 LS 立即打开、取空物品后重开、双向释放锁、焦点抢占清键防异地误开）
			ANI_InventoryInteractableActor* TestChest = World->SpawnActor<ANI_InventoryInteractableActor>(
				ANI_InventoryInteractableActor::StaticClass(),
				FTransform(FVector(100.0f, 0.0f, 0.0f)));
			ANI_InventoryInteractableActor* DistantChest = World->SpawnActor<ANI_InventoryInteractableActor>(
				ANI_InventoryInteractableActor::StaticClass(),
				FTransform(FVector(0.0f, 400.0f, 0.0f)));
			ANI_DemoCharacter* TestInteractorChar = World->SpawnActor<ANI_DemoCharacter>(
				ANI_DemoCharacter::StaticClass(),
				FTransform(FVector(0.0f, 300.0f, 0.0f)));

			UNI_InventoryBaseComponent* ChestInv = TestChest ? TestChest->GetInventoryComponent() : nullptr;
			UNI_InventoryBaseComponent* DistantChestInv = DistantChest ? DistantChest->GetInventoryComponent() : nullptr;
			TestNotNull(TEXT("Multiplayer TestChest inventory component valid"), ChestInv);
			if (TestChest && ChestInv)
			{
				ChestInv->SetAllowExternalInteraction(true);
				ChestInv->SetInteractionPermissions(true, true, true);
				ChestInv->bRequireInteractionLineOfSight = false;
				ChestInv->InteractionLockTimeoutSeconds = 30.0f;
				ChestInv->SetInventorySlotCount(12);

				FNI_ItemManifest ChestSeedManifest;
				ChestSeedManifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
				FNI_StackableFragment SeedStackFrag;
				SeedStackFrag.SetMaxStackSize(20);
				SeedStackFrag.SetStackCount(5);
				ChestSeedManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(SeedStackFrag));
				ChestSeedManifest.EnsureValidInstanceId();
				ChestInv->TryAddItemManifestAtomic(ChestSeedManifest);
				TestEqual(TEXT("Chest seeded with 5 Seeds"), ChestInv->GetItemCountByTag(GameItems::Materials::Seed.GetTag()), 5);

				// Symptom 1: Client 打开箱子 -> 关闭 -> LS 无需等待 30 秒即可立即打开
				TestTrue(TEXT("Client opens TestChest"), RemoteInv->TryBeginInventoryInteraction(TestChest));
				TestEqual(TEXT("Chest locked by Client Pawn"), ChestInv->GetActiveInteractorActor(), static_cast<AActor*>(RemotePawn));
				TestEqual(TEXT("Chest Net Owner overridden to RemotePC while open"), TestChest->GetOwner(), static_cast<AActor*>(RemotePC));
				TestFalse(TEXT("ListenServer blocked while Client actively holds chest lock"), HostInv->TryBeginInventoryInteraction(TestChest));

				RemotePC->SetRole(ROLE_AutonomousProxy);
				RemoteInv->EndInventoryInteraction();
				RemotePC->SetRole(ROLE_Authority);
				RemoteInv->Server_EndInventoryInteraction_Implementation();

				TestNull(TEXT("Chest lock cleared immediately after Client closes"), ChestInv->GetActiveInteractorActor());
				TestNull(TEXT("Chest Net Owner restored to null after Client closes"), TestChest->GetOwner());
				TestFalse(TEXT("Client interaction session cleared after close"), RemoteInv->HasActiveInventoryInteraction());
				TestTrue(TEXT("ListenServer immediately opens TestChest after Client closes without timeout"), HostInv->TryBeginInventoryInteraction(TestChest));
				ChestInv->LocalViewingController = HostPC;
				HostInv->EndInventoryInteraction();
				ChestInv->CloseInventoryMenuForViewer();
				TestFalse(TEXT("External chest clears stale LocalViewingController on close"), ChestInv->LocalViewingController.IsValid());

				// Symptom 2 & 3: Client 打开箱子 -> 取出物品清空箱子 -> 关闭（含容器侧双向解锁 & 同目标重入同步）-> Client 与 LS 均可立即重开
				TestTrue(TEXT("Client re-opens TestChest to take items"), RemoteInv->TryBeginInventoryInteraction(TestChest));
				FNI_InventoryCommand TakeOutCmd;
				TakeOutCmd.CommandType = ENI_InventoryCommandType::Move;
				TakeOutCmd.SourceSide = ENI_InventoryInteractionSide::Target;
				TakeOutCmd.TargetSide = ENI_InventoryInteractionSide::Player;
				TakeOutCmd.SourceSlotIndex = 0;
				TakeOutCmd.TargetSlotIndex = 0;
				TakeOutCmd.Quantity = 5;
				const FNI_InventoryTransactionResult TakeOutRes = RemoteInv->ExecuteInventoryCommand(TakeOutCmd);
				TestTrue(TEXT("Client takes all 5 Seeds out of TestChest"), TakeOutRes.bSuccess);
				TestEqual(TEXT("TestChest is now empty after taking items"), ChestInv->GetItemCountByTag(GameItems::Materials::Seed.GetTag()), 0);
				TestEqual(TEXT("Client received 5 Seeds from TestChest"), RemoteInv->GetItemCountByTag(GameItems::Materials::Seed.GetTag()), 5);

				// 直接在容器侧释放独占锁时，必须双向清理玩家侧 ActiveInteractionTargetActor，杜绝半开死锁
				ChestInv->EndExclusiveInteraction(RemotePawn);
				TestFalse(TEXT("Direct EndExclusiveInteraction on chest also clears RemoteInv active interaction"), RemoteInv->HasActiveInventoryInteraction());
				TestNull(TEXT("Chest ActiveInteractorActor cleared after direct release"), ChestInv->GetActiveInteractorActor());

				TestTrue(TEXT("Client immediately re-opens empty TestChest after taking items and closing"), RemoteInv->TryBeginInventoryInteraction(TestChest));
				TestTrue(TEXT("Same-target TryBeginInventoryInteraction re-entry succeeds cleanly"), RemoteInv->TryBeginInventoryInteraction(TestChest));

				// 验证可靠会话同步 RPC 在客户端本地状态失步时仍能准确驱动开关
				RemotePC->SetRole(ROLE_AutonomousProxy);
				RemoteInv->ActiveInteractionTargetActor = nullptr;
				RemoteInv->Client_SyncInteractionSession_Implementation(TestChest);
				TestEqual(TEXT("Client_SyncInteractionSession restores ActiveInteractionTargetActor on Client"), RemoteInv->GetActiveInteractionTargetActor(), static_cast<AActor*>(TestChest));
				RemoteInv->Client_SyncInteractionSession_Implementation(nullptr);
				TestNull(TEXT("Client_SyncInteractionSession clears ActiveInteractionTargetActor on Client close"), RemoteInv->GetActiveInteractionTargetActor());
				RemotePC->SetRole(ROLE_Authority);
				RemoteInv->EndInventoryInteraction();

				TestTrue(TEXT("ListenServer immediately opens TestChest after Client loot-and-close cycle"), HostInv->TryBeginInventoryInteraction(TestChest));
				HostInv->EndInventoryInteraction();
				RemotePC->Server_ExecuteDemoAction_Implementation(ENI_DemoControlServerAction::ClearInventory, FGameplayTag::EmptyTag, 0, 0.0f, TEXT(""), nullptr);
			}

			// Symptom 4: Slate 抢占焦点导致按键未收到 Released 时，UI 抑制源开启必须清空残留按键，杜绝悬停其他箱子自动隔空打开
			if (TestInteractorChar && TestChest && DistantChest && DistantChestInv)
			{
				DistantChestInv->SetAllowExternalInteraction(true);
				DistantChestInv->SetInteractionPermissions(true, true, true);
				DistantChestInv->bRequireInteractionLineOfSight = false;

				UEI_InteractorComponent* Interactor = Cast<UEI_InteractorComponent>(TestInteractorChar->GetInteractorComponent());
				UEI_InteractableComponent* ChestInteractable = TestChest->FindComponentByClass<UNI_InventoryInteractionComponent>();
				UEI_InteractableComponent* DistantInteractable = DistantChest->FindComponentByClass<UNI_InventoryInteractionComponent>();
				UEI_InteractionKey* SimKey = NewObject<UEI_InteractionKey>(GetTransientPackage());
				TestNotNull(TEXT("TestInteractorChar has UEI_InteractorComponent"), Interactor);
				if (Interactor && ChestInteractable && DistantInteractable && SimKey)
				{
					Interactor->HoveringInteractable = ChestInteractable;
					Interactor->InteractionInput(SimKey, true);
					TestTrue(TEXT("Pressed key recorded in ActiveKeys before UI steals focus"), Interactor->ActiveKeys.Contains(SimKey));

					// 模拟箱子 UI 打开触发交互提示抑制（此时玩家松开按键被 Slate 吞掉，不会触发 Released）
					Interactor->SetInteractionPromptSuppressionSource(TEXT("NIInventoryMenu_TestChest"), true);
					TestTrue(TEXT("Prompt suppression clears stuck ActiveKeys"), Interactor->ActiveKeys.IsEmpty());
					TestTrue(TEXT("Prompt suppression clears stuck TriggeredKeys"), Interactor->TriggeredKeys.IsEmpty());

					// 关闭菜单解除抑制后，玩家走向另一处箱子，绝不能自动触发打开
					Interactor->SetInteractionPromptSuppressionSource(TEXT("NIInventoryMenu_TestChest"), false);
					Interactor->HoveringInteractable = DistantInteractable;
					Interactor->HandleHoveringInteractableChanged(ChestInteractable);
					TestNull(TEXT("Hovering distant chest after closing UI does NOT auto-trigger interaction"), DistantChestInv->GetActiveInteractorActor());
				}
			}

			if (TestInteractorChar) TestInteractorChar->Destroy();
			if (DistantChest) DistantChest->Destroy();
			if (TestChest) TestChest->Destroy();
		}

		// 4. Bug G/B: ControlCenter UI 排序前缀标签 + 非权威客户端禁用存档/重置按钮
		UWidgetBlueprint* WBP_CC = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_ControlCenter.WBP_NI_Demo_ControlCenter"));
		if (WBP_CC && WBP_CC->GeneratedClass)
		{
			if (UWidgetBlueprintGeneratedClass* BPGClass = Cast<UWidgetBlueprintGeneratedClass>(WBP_CC->GeneratedClass.Get()))
			{
				BPGClass->bCanCallInitializedWithoutPlayerContext = true;
			}
			TSubclassOf<UUserWidget> WidgetClass(WBP_CC->GeneratedClass.Get());

			ULocalPlayer* FakeLocalPlayer = NewObject<ULocalPlayer>(GEngine);
			HostPC->SetAsLocalPlayerController();
			HostPC->Player = FakeLocalPlayer;
			if (FakeLocalPlayer) FakeLocalPlayer->PlayerController = HostPC;

			UNI_DemoControlCenterWidget* HostCC = CreateWidget<UNI_DemoControlCenterWidget>(HostPC, WidgetClass);
			TestNotNull(TEXT("Host ControlCenter widget created"), HostCC);
			if (HostCC)
			{
				UTextBlock* PrefixLabel = Cast<UTextBlock>(HostCC->GetWidgetFromName(TEXT("Text_SortRulePrefixLabel")));
				TestNotNull(TEXT("Host ControlCenter adds Text_SortRulePrefixLabel"), PrefixLabel);
				if (PrefixLabel)
				{
					TestEqual(TEXT("Sort prefix label text matches 排序方式:"), PrefixLabel->GetText().ToString(), FString(TEXT("排序方式:")));
				}
				if (HostCC->Btn_SaveWorldInventories)
				{
					TestTrue(TEXT("Host ControlCenter keeps Btn_SaveWorldInventories enabled"), HostCC->Btn_SaveWorldInventories->GetIsEnabled());
				}
				TestNull(TEXT("Host ControlCenter does not show client notice"), HostCC->GetWidgetFromName(TEXT("Text_HostOnlySaveNotice")));
			}

			HostPC->Player = nullptr;
			RemotePC->SetAsLocalPlayerController();
			RemotePC->Player = FakeLocalPlayer;
			if (FakeLocalPlayer) FakeLocalPlayer->PlayerController = RemotePC;
			RemotePC->SetRole(ENetRole::ROLE_AutonomousProxy);
			UNI_DemoControlCenterWidget* ClientCC = CreateWidget<UNI_DemoControlCenterWidget>(RemotePC, WidgetClass);
			TestNotNull(TEXT("Client ControlCenter widget created"), ClientCC);
			if (ClientCC)
			{
				if (ClientCC->Btn_SaveWorldInventories)
				{
					TestFalse(TEXT("Client ControlCenter disables Btn_SaveWorldInventories"), ClientCC->Btn_SaveWorldInventories->GetIsEnabled());
				}
				if (ClientCC->Btn_LoadWorldInventories)
				{
					TestFalse(TEXT("Client ControlCenter disables Btn_LoadWorldInventories"), ClientCC->Btn_LoadWorldInventories->GetIsEnabled());
				}
				if (ClientCC->DynamicBtn_ResetWorldState)
				{
					TestFalse(TEXT("Client ControlCenter disables DynamicBtn_ResetWorldState"), ClientCC->DynamicBtn_ResetWorldState->GetIsEnabled());
				}
				TestNotNull(TEXT("Client ControlCenter shows Text_HostOnlySaveNotice"), ClientCC->GetWidgetFromName(TEXT("Text_HostOnlySaveNotice")));
			}

			HostPC->Player = nullptr;
			RemotePC->Player = nullptr;
			if (FakeLocalPlayer)
			{
				FakeLocalPlayer->PlayerController = nullptr;
				FakeLocalPlayer->MarkAsGarbage();
			}
		}

		HostPC->Player = nullptr;
		RemotePC->Player = nullptr;
		RemotePC->NetConnection = nullptr;
		RemotePC->SetRole(ENetRole::ROLE_Authority);
		// UE 5.9 UNetConnection::CleanUp -> SetClientLoginState(CleanedUp) 会解引用 Driver->GetReplicationSystem()；
		// 测试用 FakeRemoteConn 无 NetDriver，清理前需置为 USOCK_Closed 与 CleanedUp 以跳过空 Driver 解引用。
		FakeRemoteConn->SetConnectionState(EConnectionState::USOCK_Closed);
		FakeRemoteConn->ClientLoginState = EClientLoginState::CleanedUp;
		FakeRemoteConn->OwningActor = nullptr;
		FakeRemoteConn->PlayerController = nullptr;
		FakeRemoteConn->MarkAsGarbage();
	}

	if (World->GetGameInstance()) World->GetGameInstance()->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

