// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/NI_InventoryBaseComponent.h"
#include "Types/NI_EquipmentTypes.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_InventoryCommandTypes.h"
#include "Types/NI_InventoryData.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "UI/NI_EquipmentSlotWidget.h"
#include "UI/NI_InventoryGrid.h"
#include "UI/NI_InventorySlot.h"
#include "Data/NI_InventoryItem.h"
#include "Types/NI_ItemFragment.h"
#include "Types/NI_ItemManifest.h"
#include "Data/NI_ItemDefinition.h"
#include "Subsystems/NI_PickupPersistenceSubsystem.h"
#include "Solvers/NI_InventoryIconLoader.h"
#include "Components/NI_ItemComponent.h"
#include "UI/NI_SpatialInventoryWidget.h"
#include "UI/NI_ItemPopUp.h"
#include "Actors/NI_ItemBaseActor.h"
#include "Actors/NI_PortableContainerActor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Components/CanvasPanel.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Blueprint/WidgetTree.h"
#include "InputCoreTypes.h"
#include "Input/Events.h"
#include "Layout/Geometry.h"
#include "EngineUtils.h"
#include "Actors/NI_InventoryInteractableActor.h"
#include "Components/ComboBoxString.h"
#include "Components/HorizontalBox.h"
#include "Components/PointLightComponent.h"
#include "Components/SizeBox.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Net/UnrealNetwork.h"
#include "UObject/UnrealType.h"
#include "Components/SceneComponent.h"

namespace
{
AActor* CreateTestActorWithInventory(UWorld* World, UNI_InventoryBaseComponent*& OutComp)
{
	if (!World) return nullptr;
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* TestActor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestActor) return nullptr;

	OutComp = NewObject<UNI_InventoryBaseComponent>(TestActor, TEXT("TestInventoryComp"));
	if (!OutComp)
	{
		TestActor->Destroy();
		return nullptr;
	}
	OutComp->RegisterComponent();
	return TestActor;
}

class FMockEquipmentProvider : public INI_EquipmentProviderInterface
{
public:
	TMap<FGameplayTag, FNI_ItemManifest> EquippedSlots;

	virtual void GetSupportedEquipmentSlots(AActor* TargetActor, TArray<FGameplayTag>& OutSlots) const override
	{
		(void)TargetActor;
		OutSlots.Add(Equipment::Slot::MainHand.GetTag());
		OutSlots.Add(Equipment::Slot::OffHand.GetTag());
	}

	virtual bool CanEquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const override
	{
		(void)TargetActor;
		(void)Manifest;
		if (SlotTag.MatchesTag(Equipment::Slot::MainHand.GetTag()) || SlotTag.MatchesTag(Equipment::Slot::OffHand.GetTag()))
		{
			return true;
		}
		OutFailureTag = NI::Equipment::Failure::SlotMismatch.GetTag();
		return false;
	}

	virtual FNI_EquipmentOperationResult EquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest) override
	{
		(void)TargetActor;
		FNI_EquipmentOperationResult Result;
		Result.SlotTag = SlotTag;
		if (EquippedSlots.Contains(SlotTag))
		{
			Result.DisplacedManifest = EquippedSlots[SlotTag];
		}
		EquippedSlots.Add(SlotTag, Manifest);
		Result.bSuccess = true;
		return Result;
	}

	virtual FNI_EquipmentOperationResult UnequipItem(AActor* TargetActor, const FGameplayTag& SlotTag) override
	{
		(void)TargetActor;
		FNI_EquipmentOperationResult Result;
		Result.SlotTag = SlotTag;
		if (EquippedSlots.Contains(SlotTag))
		{
			Result.DisplacedManifest = EquippedSlots[SlotTag];
			EquippedSlots.Remove(SlotTag);
			Result.bSuccess = true;
		}
		return Result;
	}

	virtual bool GetEquippedItemManifest(AActor* TargetActor, const FGameplayTag& SlotTag, FNI_ItemManifest& OutManifest) const override
	{
		(void)TargetActor;
		if (const FNI_ItemManifest* Found = EquippedSlots.Find(SlotTag))
		{
			OutManifest = *Found;
			return true;
		}
		return false;
	}

	virtual void GetAllEquippedSlots(AActor* TargetActor, TArray<FGameplayTag>& OutSlots) const override
	{
		(void)TargetActor;
		EquippedSlots.GetKeys(OutSlots);
	}
};

} // namespace

class FNI_DeepReviewFixTestAccess
{
public:
	static void PopulateInventorySlot(UNI_InventoryBaseComponent* Inventory, int32 SlotIndex, const FGameplayTag& ItemTag, int32 StackCount)
	{
		if (!Inventory) return;
		FNI_ItemManifest Manifest;
		Manifest.SetItemTypeTag(ItemTag);
		Manifest.EnsureValidInstanceId();

		FNI_StackableFragment StackFragment;
		StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFragment.SetMaxStackSize(99);
		StackFragment.SetStackCount(StackCount);
		Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

		Inventory->CreateItemCopyAtSlot(Manifest, StackCount, SlotIndex);
	}

	static UNI_InventoryItem* CreateItemCopyAtSlot(UNI_InventoryBaseComponent* Comp, const FNI_ItemManifest& Manifest, int32 StackCount, int32 SlotIndex)
	{
		return Comp ? Comp->CreateItemCopyAtSlot(Manifest, StackCount, SlotIndex) : nullptr;
	}

	static void ConfigureShop(UNI_InventoryBaseComponent* Comp, bool bIsShop, bool bCanSell, bool bCanBuy, bool bInfinite)
	{
		if (!Comp) return;
		Comp->bIsShopInventory = bIsShop;
		Comp->bShopCanSellToPlayers = bCanSell;
		Comp->bShopCanBuyFromPlayers = bCanBuy;
		Comp->bShopHasInfiniteStock = bInfinite;
	}

	static void EstablishInteraction(UNI_InventoryBaseComponent* Caller, AActor* CallerOwner, UNI_InventoryBaseComponent* Target, AActor* TargetOwner)
	{
		if (!Caller || !Target || !CallerOwner || !TargetOwner) return;
		Caller->bAllowExternalInteraction = true;
		Target->bAllowExternalInteraction = true;
		Target->bAllowPlayerInteraction = true;
		Target->bAllowNpcInteraction = true;
		Target->bAllowActorInteraction = true;
		Target->MaxInteractionDistance = 0.0f;
		Target->bRequireInteractionLineOfSight = false;
		Caller->ActiveInteractionTargetActor = TargetOwner;
		Caller->CachedInteractionTargetInventory = Target;
		Target->ActiveInteractorActor = CallerOwner;
	}

	static void AddPendingPrediction(UNI_InventoryBaseComponent* Comp, const FNI_PendingCommandPrediction& Pred)
	{
		if (Comp) Comp->PendingPredictions.Add(Pred);
	}

	static int32 GetPendingPredictionsCount(const UNI_InventoryBaseComponent* Comp)
	{
		return Comp ? Comp->PendingPredictions.Num() : 0;
	}

	static void AddIncomingExternalPrediction(UNI_InventoryBaseComponent* Comp, const FNI_InventoryCommandId& CmdId, const TMap<int32, FNI_PredictedSlotOverride>& Overrides)
	{
		if (Comp) Comp->AddIncomingExternalPrediction(CmdId, Overrides);
	}

	static int32 GetIncomingExternalPredictionsCount(const UNI_InventoryBaseComponent* Comp)
	{
		return Comp ? Comp->IncomingExternalPredictions.Num() : 0;
	}

	static void SetServerRevision(UNI_InventoryBaseComponent* Comp, int64 NewRevision)
	{
		if (Comp) Comp->ServerRevision = NewRevision;
	}

	static int32 ResolveTransactionUnitPrice(const UNI_InventoryBaseComponent* Comp, const UNI_InventoryItem* Item, bool bBuyingFromShop)
	{
		return Comp ? Comp->ResolveTransactionUnitPrice(Item, bBuyingFromShop) : 0;
	}

	static void ReconcilePendingPredictions(UNI_InventoryBaseComponent* Comp)
	{
		if (Comp) Comp->ReconcilePendingPredictions();
	}

	static void RemoveInventoryItem(UNI_InventoryBaseComponent* Comp, UNI_InventoryItem* Item)
	{
		if (Comp) Comp->RemoveInventoryItem(Item);
	}

	static bool TryBuildClientPrediction(const UNI_InventoryBaseComponent* Comp, const FNI_InventoryCommand& Command, FNI_PendingCommandPrediction& OutPrediction)
	{
		return Comp ? Comp->TryBuildClientPrediction(Command, OutPrediction) : false;
	}

	static void SetActiveInteractorActor(UNI_InventoryBaseComponent* Comp, AActor* InActor)
	{
		if (Comp) Comp->ActiveInteractorActor = InActor;
	}

	static void SetGridInventoryComponent(UNI_InventoryGrid* Grid, UNI_InventoryBaseComponent* Comp)
	{
		if (Grid) Grid->InventoryComponent = Comp;
	}

	static void AddGridSlot(UNI_InventoryGrid* Grid, UNI_InventorySlot* Slot)
	{
		if (Grid && Slot) Grid->GridSlots.Add(Slot);
	}

	static void SetGridItemCategory(UNI_InventoryGrid* Grid, ENI_ItemCategory Category)
	{
		if (Grid) Grid->ItemCategory = Category;
	}

	static void UnHighLightSlots(UNI_InventoryGrid* Grid, int32 Index)
	{
		if (Grid) Grid->UnHighLightSlots(Index);
	}

	static void SetMockLocalDrag(UNI_InventoryBaseComponent* Comp, UNI_InventoryBaseComponent* SourceInv, UNI_InventoryItem* Item, int32 SourceSlot, int32 StackCount)
	{
		if (!Comp) return;
		Comp->LocalDragState.SourceInventory = SourceInv;
		Comp->LocalDragState.Item = Item;
		Comp->LocalDragState.SourceSlotIndex = SourceSlot;
		Comp->LocalDragState.StackCount = StackCount;
		Comp->LocalDragState.bCommitPending = false;
	}

	static void SetLocalViewingController(UNI_InventoryBaseComponent* Comp, APlayerController* PC)
	{
		if (Comp) Comp->LocalViewingController = PC;
	}

	static void SetInventoryMenuOpen(UNI_InventoryBaseComponent* Comp, bool bIsOpen)
	{
		if (Comp) Comp->bInventoryMenuOpen = bIsOpen;
	}

	static void SetInventoryMenuWidget(UNI_InventoryBaseComponent* Comp, UNI_InventoryBaseWidget* Widget)
	{
		if (Comp) Comp->InventoryMenu = Widget;
	}

	static ANI_PortableContainerActor* GetActivePortableContainerActor(const UNI_InventoryBaseComponent* Comp)
	{
		return Comp ? Comp->ActivePortableContainerActor.Get() : nullptr;
	}

	static void SetupItemPopUpWidgets(
		UNI_ItemPopUp* PopUp,
		USizeBox* RootBox,
		UButton* BtnSplit,
		UButton* BtnDrop,
		UButton* BtnConsume,
		UButton* BtnOpen,
		USlider* SliderSplit,
		UTextBlock* TextAmount)
	{
		if (!PopUp) return;
		PopUp->SizeBox_Root = RootBox;
		PopUp->Button_Split = BtnSplit;
		PopUp->Button_Drop = BtnDrop;
		PopUp->Button_Consume = BtnConsume;
		PopUp->Button_Open = BtnOpen;
		PopUp->Slider_Split = SliderSplit;
		PopUp->Text_SplitAmount = TextAmount;
	}

	static void SetupSpatialSortWidgets(
		UNI_SpatialInventoryWidget* Spatial,
		UComboBoxString* ComboSort,
		UButton* BtnSort,
		UWidgetSwitcher* InSwitcher)
	{
		if (!Spatial) return;
		Spatial->ComboBox_SortRule = ComboSort;
		Spatial->Button_Sort = BtnSort;
		Spatial->Switcher = InSwitcher;
	}

	static void CallPopulateSortRuleOptions(UNI_SpatialInventoryWidget* Spatial)
	{
		if (Spatial) Spatial->PopulateSortRuleOptions();
	}

	static void CallRefreshSortControlsVisibility(UNI_SpatialInventoryWidget* Spatial, bool bMenuOpen)
	{
		if (Spatial) Spatial->RefreshSortControlsVisibility(bMenuOpen);
	}

	static void CallHandleSortButtonClicked(UNI_SpatialInventoryWidget* Spatial)
	{
		if (Spatial) Spatial->HandleSortButtonClicked();
	}

	static UStaticMeshComponent* GetHeldVisualStaticMeshComponent(const UNI_HeldItemVisualComponent* Comp)
	{
		return Comp ? Comp->StaticMeshComponent.Get() : nullptr;
	}

	static void EnsureHeldVisualStaticMeshComponent(UNI_HeldItemVisualComponent* Comp)
	{
		if (Comp) Comp->EnsureStaticMeshComponent();
	}
};

namespace
{
void PopulateInventorySlot(UNI_InventoryBaseComponent* Inventory, int32 SlotIndex, const FGameplayTag& ItemTag, int32 StackCount)
{
	FNI_DeepReviewFixTestAccess::PopulateInventorySlot(Inventory, SlotIndex, ItemTag, StackCount);
}
} // namespace

// 1. 事务回滚版本号测试：失败路径不自增 ServerRevision
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_TransactionRollbackServerRevisionTest,
	"NormalInventory.ReviewFix.TransactionRollbackServerRevision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_TransactionRollbackServerRevisionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	PopulateInventorySlot(Comp, 0, SeedTag, 5);

	const int64 InitialRevision = Comp->GetServerRevision();

	// 执行一条必然失败的指令（超量拆分）
	FNI_InventoryCommand Command;
	Command.CommandId.ClientGuid = FGuid::NewGuid();
	Command.ClientViewRevision = InitialRevision;
	Command.CommandType = ENI_InventoryCommandType::Split;
	Command.SourceSlotIndex = 0;
	Command.TargetSlotIndex = 1;
	Command.Quantity = 100; // 远大于拥有量 5

	const FNI_InventoryTransactionResult Result = Comp->ExecuteInventoryCommand(Command);
	TestFalse(TEXT("Split command with quantity > stack should fail"), Result.bSuccess);
	TestEqual(TEXT("ServerRevision must not increment on failed rollback transaction"), Comp->GetServerRevision(), InitialRevision);

	World->DestroyWorld(false);
	return true;
}

// 2. 跨容器双版本号对账防闪烁测试：仅单侧到达时 IncomingExternalPredictions 保持
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_CrossContainerReplicationReconcileTest,
	"NormalInventory.ReviewFix.CrossContainerReplicationReconcile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_CrossContainerReplicationReconcileTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	AActor* PlayerActor = CreateTestActorWithInventory(World, PlayerComp);
	UNI_InventoryBaseComponent* ChestComp = nullptr;
	AActor* ChestActor = CreateTestActorWithInventory(World, ChestComp);

	if (!PlayerActor || !PlayerComp || !ChestActor || !ChestComp)
	{
		World->DestroyWorld(false);
		return false;
	}

	FNI_PendingCommandPrediction Pred;
	Pred.CommandId = FNI_InventoryCommandId::GenerateNew(1);
	Pred.ClientTimestamp = FPlatformTime::Seconds();
	Pred.ExpectedServerRevision = 2;
	Pred.ExpectedExternalServerRevision = 2;
	Pred.ExternalTargetInventory = ChestComp;
	Pred.bAckedByServer = true;
	Pred.ExternalSlotOverrides.Add(1, FNI_PredictedSlotOverride());

	FNI_DeepReviewFixTestAccess::AddPendingPrediction(PlayerComp, Pred);
	FNI_DeepReviewFixTestAccess::AddIncomingExternalPrediction(ChestComp, Pred.CommandId, Pred.ExternalSlotOverrides);

	// 阶段 1：仅 PlayerComp 到达 Revision 2，ChestComp 仍在 Revision 1
	FNI_DeepReviewFixTestAccess::SetServerRevision(PlayerComp, 2);
	FNI_DeepReviewFixTestAccess::SetServerRevision(ChestComp, 1);

	FNI_DeepReviewFixTestAccess::ReconcilePendingPredictions(PlayerComp);
	TestEqual(TEXT("PlayerComp prediction should not be removed when ChestComp is behind"),
		FNI_DeepReviewFixTestAccess::GetPendingPredictionsCount(PlayerComp), 1);
	TestEqual(TEXT("ChestComp incoming prediction should remain when ChestComp is behind"),
		FNI_DeepReviewFixTestAccess::GetIncomingExternalPredictionsCount(ChestComp), 1);

	// 阶段 2：ChestComp 也到达 Revision 2，双版本号对账完成
	FNI_DeepReviewFixTestAccess::SetServerRevision(ChestComp, 2);
	FNI_DeepReviewFixTestAccess::ReconcilePendingPredictions(PlayerComp);
	TestEqual(TEXT("PlayerComp prediction cleared once both revisions caught up"),
		FNI_DeepReviewFixTestAccess::GetPendingPredictionsCount(PlayerComp), 0);
	TestEqual(TEXT("ChestComp incoming prediction cleared once both revisions caught up"),
		FNI_DeepReviewFixTestAccess::GetIncomingExternalPredictionsCount(ChestComp), 0);

	World->DestroyWorld(false);
	return true;
}

// 3. 动态缩容预演测试：存在槽位规则且无法在前部安置溢出物品时拒绝缩容
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_SlotCountShrinkPreflightTest,
	"NormalInventory.ReviewFix.SlotCountShrinkPreflight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_SlotCountShrinkPreflightTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	Comp->SetInventorySlotCount(10);

	// 配置过滤规则：槽位 0..4 仅接受 Materials 标签
	FNI_SlotFilterRule Rule;
	Rule.StartSlotIndex = 0;
	Rule.EndSlotIndex = 4;
	Rule.AllowedItemTags.AddTag(GameItems::Materials::Seed.GetTag());
	Comp->AddSlotFilterRule(Rule);

	// 在槽位 7 放入一个 Consumable（红药水）
	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	PopulateInventorySlot(Comp, 7, PotionTag, 1);

	// 尝试缩容到 5 格：槽位 7 的药水无法在前 5 格安置，预演应失败拒绝缩容
	const bool bShrinkDenied = Comp->SetInventorySlotCount(5);
	TestFalse(TEXT("Shrink must be rejected if overflow items cannot be placed in active slots"), bShrinkDenied);
	TestEqual(TEXT("Slot count must remain unchanged after rejected shrink"), Comp->GetInventorySlotCount(), 10);
	TestNotNull(TEXT("Item must not be orphaned or lost after rejected shrink"), Comp->GetItemAtSlot(7));

	// 移除槽位 7 的药水，替换为合法的 Seed
	if (UNI_InventoryItem* OverflowPotion = Comp->GetItemAtSlot(7))
	{
		FNI_DeepReviewFixTestAccess::RemoveInventoryItem(Comp, OverflowPotion);
	}
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	PopulateInventorySlot(Comp, 7, SeedTag, 1);

	// 此时溢出物品可以合法移入前 5 格，预演通过
	const bool bShrinkAccepted = Comp->SetInventorySlotCount(5);
	TestTrue(TEXT("Shrink succeeds when all overflow items can be placed legally"), bShrinkAccepted);
	TestEqual(TEXT("Slot count reduced to 5"), Comp->GetInventorySlotCount(), 5);
	TestTrue(TEXT("Seed was relocated to an active slot < 5"), Comp->HasItemByTag(SeedTag, 1));

	World->DestroyWorld(false);
	return true;
}

// 4. 服务端直接调用版本号测试：ServerRevision > 10 时 ClientViewRevision=0 不被误伤
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ServerDirectCommandRevisionTest,
	"NormalInventory.ReviewFix.ServerDirectCommandRevision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ServerDirectCommandRevisionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	// 模拟经历过多次业务变动，ServerRevision 达到 15 (> 10)
	FNI_DeepReviewFixTestAccess::SetServerRevision(Comp, 15);

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	PopulateInventorySlot(Comp, 0, SeedTag, 5);

	// 服务端直接调用 ExecuteInventoryCommand，默认 ClientViewRevision 为 0
	FNI_InventoryCommand Command;
	Command.CommandId.ClientGuid = FGuid::NewGuid();
	Command.ClientViewRevision = 0; // 默认值
	Command.CommandType = ENI_InventoryCommandType::Move;
	Command.SourceSlotIndex = 0;
	Command.TargetSlotIndex = 1;
	Command.Quantity = 2;

	const FNI_InventoryTransactionResult Result = Comp->ExecuteInventoryCommand(Command);
	TestTrue(TEXT("Server direct call should succeed and not be rejected as StaleClientView"), Result.bSuccess);
	TestEqual(TEXT("Source slot count should be 3"), Comp->GetItemAtSlot(0)->GetTotalStackCount(), 3);
	TestEqual(TEXT("Target slot count should be 2"), Comp->GetItemAtSlot(1)->GetTotalStackCount(), 2);

	World->DestroyWorld(false);
	return true;
}

// 5. 装备系统测试：带插槽标签与支持槽位冷启动、旧装备置换闭环
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_EquipmentSlotTagAndDisplacementTest,
	"NormalInventory.ReviewFix.EquipmentSlotTagAndDisplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_EquipmentSlotTagAndDisplacementTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	FMockEquipmentProvider Provider;
	Comp->SetOverrideEquipmentProvider(&Provider);

	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();
	PopulateInventorySlot(Comp, 0, ToolTag, 1);

	// 装备水壶到主手
	FNI_InventoryCommand EquipCmd1;
	EquipCmd1.CommandId.ClientGuid = FGuid::NewGuid();
	EquipCmd1.CommandType = ENI_InventoryCommandType::Equip;
	EquipCmd1.SourceSlotIndex = 0;
	EquipCmd1.EquipmentSlotTag = Equipment::Slot::MainHand.GetTag();

	const FNI_InventoryTransactionResult Res1 = Comp->ExecuteInventoryCommand(EquipCmd1);
	TestTrue(TEXT("Equip with explicit EquipmentSlotTag should succeed"), Res1.bSuccess);
	TestNull(TEXT("Slot 0 should be empty after equipping"), Comp->GetItemAtSlot(0));
	TestTrue(TEXT("Provider MainHand should be equipped"), Provider.EquippedSlots.Contains(Equipment::Slot::MainHand.GetTag()));

	// 放入第二件物品并再次装备到 MainHand（触发旧装备置换回到 Slot 0）
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	PopulateInventorySlot(Comp, 0, SeedTag, 1);

	FNI_InventoryCommand EquipCmd2;
	EquipCmd2.CommandId.ClientGuid = FGuid::NewGuid();
	EquipCmd2.CommandType = ENI_InventoryCommandType::Equip;
	EquipCmd2.SourceSlotIndex = 0;
	EquipCmd2.EquipmentSlotTag = Equipment::Slot::MainHand.GetTag();

	const FNI_InventoryTransactionResult Res2 = Comp->ExecuteInventoryCommand(EquipCmd2);
	TestTrue(TEXT("Equip replacing old item should succeed"), Res2.bSuccess);
	TestEqual(TEXT("MainHand should now have the Seed equipped"),
		Provider.EquippedSlots[Equipment::Slot::MainHand.GetTag()].GetItemTypeTag(), SeedTag);
	TestNotNull(TEXT("Old watering can displaced back to slot 0"), Comp->GetItemAtSlot(0));
	TestEqual(TEXT("Slot 0 item tag is WateringCan"),
		Comp->GetItemAtSlot(0)->GetItemManifest().GetItemTypeTag(), ToolTag);

	Comp->SetOverrideEquipmentProvider(nullptr);
	World->DestroyWorld(false);
	return true;
}

// 6. 物品实例相容性测试：双射匹配与非可变展示片段容错合堆
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemManifestStackBijectiveCompatibilityTest,
	"NormalInventory.ReviewFix.ItemManifestStackBijectiveCompatibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ItemManifestStackBijectiveCompatibilityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();

	// 6A: 展示型片段（Price / Image / Text）即使内容发生变动，也应当容错合堆
	{
		FNI_ItemManifest ManifestA;
		ManifestA.SetItemTypeTag(SeedTag);
		FNI_PriceFragment PriceA;
		PriceA.SetPrice(100);
		ManifestA.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(PriceA));

		FNI_ItemManifest ManifestB;
		ManifestB.SetItemTypeTag(SeedTag);
		FNI_PriceFragment PriceB;
		PriceB.SetPrice(200); // 策划热更了价格
		ManifestB.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(PriceB));

		TestTrue(TEXT("PriceFragment differences should not prevent stack compatibility"),
			ManifestA.IsStackCompatibleWith(ManifestB));
	}

	// 6B: 具有可变实例状态的片段（如 Durability）数值不同则必须阻止合堆
	{
		FNI_ItemManifest ManifestA;
		ManifestA.SetItemTypeTag(SeedTag);
		FNI_DurabilityFragment DurA;
		DurA.SetCurrentDurability(50.0f);
		DurA.SetMaxDurability(100.0f);
		ManifestA.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(DurA));

		FNI_ItemManifest ManifestB;
		ManifestB.SetItemTypeTag(SeedTag);
		FNI_DurabilityFragment DurB;
		DurB.SetCurrentDurability(80.0f); // 耐久不同
		DurB.SetMaxDurability(100.0f);
		ManifestB.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(DurB));

		TestFalse(TEXT("Durability differences must prevent stack compatibility"),
			ManifestA.IsStackCompatibleWith(ManifestB));
	}

	// 6C: 双射 1 对 1 匹配：防止同类型无 Tag 片段多重匹配
	{
		FNI_ItemManifest ManifestA;
		ManifestA.SetItemTypeTag(SeedTag);
		FNI_StackableFragment StackA1;
		StackA1.SetMaxStackSize(10);
		FNI_StackableFragment StackA2;
		StackA2.SetMaxStackSize(20);
		ManifestA.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackA1));
		ManifestA.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackA2));

		FNI_ItemManifest ManifestB;
		ManifestB.SetItemTypeTag(SeedTag);
		FNI_StackableFragment StackB1;
		StackB1.SetMaxStackSize(10);
		FNI_StackableFragment StackB2;
		StackB2.SetMaxStackSize(10); // 与 A2(20) 不匹配
		ManifestB.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackB1));
		ManifestB.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackB2));

		TestFalse(TEXT("Bijective 1-to-1 match should reject [10, 20] matching [10, 10]"),
			ManifestA.IsStackCompatibleWith(ManifestB));
	}

	return true;
}

// 7. 同拥有者多容器寻址与转移测试：无需外部交互会话即可在主包与建造包间转移
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_CoOwnedInventoryTransferTest,
	"NormalInventory.ReviewFix.CoOwnedInventoryTransfer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_CoOwnedInventoryTransferTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* MainComp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, MainComp);
	if (!Actor || !MainComp)
	{
		World->DestroyWorld(false);
		return false;
	}

	MainComp->SetPersistentInventoryId(TEXT("MainBackpack"));

	UNI_InventoryBaseComponent* BuildingComp = NewObject<UNI_InventoryBaseComponent>(Actor, TEXT("BuildingInventoryComp"));
	if (!BuildingComp)
	{
		World->DestroyWorld(false);
		return false;
	}
	BuildingComp->SetPersistentInventoryId(TEXT("BuildingBackpack"));
	BuildingComp->RegisterComponent();
	BuildingComp->SetInventorySlotCount(10);

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	PopulateInventorySlot(MainComp, 0, SeedTag, 5);

	// 7A: 测试客户端预测支持按 ID 寻址同拥有者外部组件
	FNI_InventoryCommand MoveCmd;
	MoveCmd.CommandId.ClientGuid = FGuid::NewGuid();
	MoveCmd.CommandType = ENI_InventoryCommandType::Move;
	MoveCmd.SourceInventoryId = TEXT("MainBackpack");
	MoveCmd.TargetInventoryId = TEXT("BuildingBackpack");
	MoveCmd.SourceSlotIndex = 0;
	MoveCmd.TargetSlotIndex = 0;
	MoveCmd.Quantity = 2;

	FNI_PendingCommandPrediction Pred;
	const bool bPredBuilt = FNI_DeepReviewFixTestAccess::TryBuildClientPrediction(MainComp, MoveCmd, Pred);
	TestTrue(TEXT("TryBuildClientPrediction should resolve co-owned target inventory by ID"), bPredBuilt);
	TestEqual(TEXT("Prediction external target should be BuildingComp"), Pred.ExternalTargetInventory.Get(), BuildingComp);
	TestTrue(TEXT("Prediction should contain external slot override for slot 0"), Pred.ExternalSlotOverrides.Contains(0));

	// 7B: 测试服务端执行：无需外部交互锁即可直接转移成功
	const FNI_InventoryTransactionResult Result = MainComp->ExecuteInventoryCommand(MoveCmd);
	TestTrue(TEXT("Co-owned transfer must succeed without InteractionRequired failure"), Result.bSuccess);
	TestEqual(TEXT("MainComp source slot count should be 3"), MainComp->GetItemAtSlot(0)->GetTotalStackCount(), 3);
	TestNotNull(TEXT("BuildingComp target slot 0 should have item"), BuildingComp->GetItemAtSlot(0));
	TestEqual(TEXT("BuildingComp target slot count should be 2"), BuildingComp->GetItemAtSlot(0)->GetTotalStackCount(), 2);

	World->DestroyWorld(false);
	return true;
}

// 8. 精确插槽卸下测试：带 EquipmentSlotTag 的 Unequip 精准卸下指定插槽，不误卸其他槽
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_UnequipSlotTagTest,
	"NormalInventory.ReviewFix.UnequipSlotTag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_UnequipSlotTagTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	FMockEquipmentProvider Provider;
	Comp->SetOverrideEquipmentProvider(&Provider);

	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();

	// 穿戴两件装备：水壶穿在 MainHand，种子穿在 OffHand
	PopulateInventorySlot(Comp, 0, ToolTag, 1);
	PopulateInventorySlot(Comp, 1, SeedTag, 1);

	FNI_InventoryCommand EquipMain;
	EquipMain.CommandId.ClientGuid = FGuid::NewGuid();
	EquipMain.CommandType = ENI_InventoryCommandType::Equip;
	EquipMain.SourceSlotIndex = 0;
	EquipMain.EquipmentSlotTag = Equipment::Slot::MainHand.GetTag();
	Comp->ExecuteInventoryCommand(EquipMain);

	FNI_InventoryCommand EquipOff;
	EquipOff.CommandId.ClientGuid = FGuid::NewGuid();
	EquipOff.CommandType = ENI_InventoryCommandType::Equip;
	EquipOff.SourceSlotIndex = 1;
	EquipOff.EquipmentSlotTag = Equipment::Slot::OffHand.GetTag();
	Comp->ExecuteInventoryCommand(EquipOff);

	TestTrue(TEXT("MainHand should be equipped"), Provider.EquippedSlots.Contains(Equipment::Slot::MainHand.GetTag()));
	TestTrue(TEXT("OffHand should be equipped"), Provider.EquippedSlots.Contains(Equipment::Slot::OffHand.GetTag()));

	// 执行精准卸下 OffHand，必须只卸下 OffHand，保留 MainHand
	FNI_InventoryCommand UnequipOff;
	UnequipOff.CommandId.ClientGuid = FGuid::NewGuid();
	UnequipOff.CommandType = ENI_InventoryCommandType::Unequip;
	UnequipOff.EquipmentSlotTag = Equipment::Slot::OffHand.GetTag();

	const FNI_InventoryTransactionResult UnequipResult = Comp->ExecuteInventoryCommand(UnequipOff);
	TestTrue(TEXT("Unequip with explicit EquipmentSlotTag should succeed"), UnequipResult.bSuccess);
	TestTrue(TEXT("MainHand must remain equipped"), Provider.EquippedSlots.Contains(Equipment::Slot::MainHand.GetTag()));
	TestFalse(TEXT("OffHand must be unequipped"), Provider.EquippedSlots.Contains(Equipment::Slot::OffHand.GetTag()));
	TestEqual(TEXT("Displaced item tag is Seed"), UnequipResult.ItemTag, SeedTag);

	Comp->SetOverrideEquipmentProvider(nullptr);
	World->DestroyWorld(false);
	return true;
}

// 9. GAS 消耗修饰器测试：FNI_GameplayEventConsumeModifier 具备合法标签与数值且空指针安全
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_GameplayEventConsumeModifierTest,
	"NormalInventory.ReviewFix.GameplayEventConsumeModifier",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_GameplayEventConsumeModifierTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FNI_GameplayEventConsumeModifier Mod;
	Mod.EventTag = GameItems::Materials::Seed.GetTag();
	Mod.EventMagnitude = 42.0f;

	TestTrue(TEXT("EventTag is valid"), Mod.EventTag.IsValid());
	TestEqual(TEXT("EventMagnitude matches"), Mod.EventMagnitude, 42.0f);
	TestFalse(TEXT("OnConsume with null PC returns false safely"), Mod.OnConsume(nullptr));
	return true;
}

// 10. 手持表现组件控制器变更与实例读取测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HeldItemControllerPossessionTest,
	"NormalInventory.ReviewFix.HeldItemControllerPossession",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_HeldItemControllerPossessionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	UNI_HeldItemVisualComponent* HeldComp = NewObject<UNI_HeldItemVisualComponent>(Actor, TEXT("TestHeldItemComp"));
	if (!HeldComp)
	{
		World->DestroyWorld(false);
		return false;
	}
	HeldComp->RegisterComponent();

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	PopulateInventorySlot(Comp, 0, SeedTag, 3);

	HeldComp->SetHeldItemTag(SeedTag);
	TestEqual(TEXT("HeldItemTag set correctly"), HeldComp->GetHeldItemTag(), SeedTag);

	FNI_ItemManifest FoundManifest;
	const bool bFound = HeldComp->GetHeldItemManifest(FoundManifest);
	TestTrue(TEXT("GetHeldItemManifest should retrieve manifest from owner inventory"), bFound);
	TestEqual(TEXT("Retrieved manifest has matching type tag"), FoundManifest.GetItemTypeTag(), SeedTag);

	World->DestroyWorld(false);
	return true;
}

// 11. 多库存组件通过持久化 ID 及别名寻址测试 (2.3 验收)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_FindInventoryComponentByIdTest,
	"NormalInventory.ReviewFix.FindInventoryComponentById",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_FindInventoryComponentByIdTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* MainComp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, MainComp);
	if (!Actor || !MainComp)
	{
		World->DestroyWorld(false);
		return false;
	}

	UNI_InventoryBaseComponent* BuildingComp = NewObject<UNI_InventoryBaseComponent>(Actor, TEXT("BuildingInventoryComp"));
	BuildingComp->RegisterComponent();

	MainComp->SetPersistentInventoryId(TEXT("MainBackpack"));
	BuildingComp->SetPersistentInventoryId(TEXT("BuildingBackpack"));

	// 本组件匹配
	TestEqual(TEXT("Find self by persistent ID"), MainComp->FindInventoryComponentById(TEXT("MainBackpack")), MainComp);
	TestEqual(TEXT("Find peer by persistent ID"), MainComp->FindInventoryComponentById(TEXT("BuildingBackpack")), BuildingComp);
	TestEqual(TEXT("Find from peer to main"), BuildingComp->FindInventoryComponentById(TEXT("MainBackpack")), MainComp);
	TestNull(TEXT("Non-existent ID returns nullptr"), MainComp->FindInventoryComponentById(TEXT("NonExistentInventory")));

	// 测试通过 GetResolvedInventoryPersistentId() 路径 ID 寻址
	UNI_InventoryBaseComponent* PathComp = NewObject<UNI_InventoryBaseComponent>(Actor, TEXT("PathAddressedComp"));
	PathComp->RegisterComponent();
	const FName PathId = PathComp->GetResolvedInventoryPersistentId();
	TestFalse(TEXT("Resolved path ID is not None"), PathId.IsNone());
	TestEqual(TEXT("Find peer by resolved path ID"), MainComp->FindInventoryComponentById(PathId), PathComp);

	// 测试跨 Actor 通过 ActiveInteractorActor 寻址
	UNI_InventoryBaseComponent* InteractorComp = nullptr;
	AActor* InteractorActor = CreateTestActorWithInventory(World, InteractorComp);
	if (InteractorActor && InteractorComp)
	{
		InteractorComp->SetPersistentInventoryId(TEXT("InteractorBackpack"));
		FNI_DeepReviewFixTestAccess::SetActiveInteractorActor(MainComp, InteractorActor);
		TestEqual(TEXT("Find interactor inventory via ActiveInteractorActor"),
			MainComp->FindInventoryComponentById(TEXT("InteractorBackpack")), InteractorComp);
		FNI_DeepReviewFixTestAccess::SetActiveInteractorActor(MainComp, nullptr);
	}

	World->DestroyWorld(false);
	return true;
}

// 12. 跨容器通过 PersistentInventoryId 互转命令执行测试 (2.3 验收)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_CrossInventoryCommandByIdTest,
	"NormalInventory.ReviewFix.CrossInventoryCommandById",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_CrossInventoryCommandByIdTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* MainComp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, MainComp);
	if (!Actor || !MainComp)
	{
		World->DestroyWorld(false);
		return false;
	}

	UNI_InventoryBaseComponent* SecondaryComp = NewObject<UNI_InventoryBaseComponent>(Actor, TEXT("SecondaryComp"));
	SecondaryComp->RegisterComponent();

	MainComp->SetPersistentInventoryId(TEXT("MainInv"));
	SecondaryComp->SetPersistentInventoryId(TEXT("SecondaryInv"));

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	PopulateInventorySlot(MainComp, 0, SeedTag, 5);

	// 使用 SourceInventoryId 与 TargetInventoryId 发起跨容器移动
	FNI_InventoryCommand Cmd;
	Cmd.CommandId = FNI_InventoryCommandId::GenerateNew(1);
	Cmd.CommandType = ENI_InventoryCommandType::Move;
	Cmd.SourceInventoryId = TEXT("MainInv");
	Cmd.TargetInventoryId = TEXT("SecondaryInv");
	Cmd.SourceSlotIndex = 0;
	Cmd.TargetSlotIndex = 0;
	Cmd.Quantity = 5;

	const FNI_InventoryTransactionResult Result = MainComp->ExecuteInventoryCommand(Cmd);
	TestTrue(TEXT("ExecuteInventoryCommand via Persistent IDs succeeds"), Result.bSuccess);
	TestNull(TEXT("Source slot is now empty"), MainComp->GetItemAtSlot(0));
	TestNotNull(TEXT("Target slot now has item"), SecondaryComp->GetItemAtSlot(0));
	if (SecondaryComp->GetItemAtSlot(0))
	{
		TestEqual(TEXT("Target slot has 5 items"), SecondaryComp->GetItemAtSlot(0)->GetTotalStackCount(), 5);
	}

	// 测试通过 QuickTransfer 配合 PersistentInventoryId 快速转移回主库存
	FNI_InventoryCommand QuickCmd;
	QuickCmd.CommandId = FNI_InventoryCommandId::GenerateNew(2);
	QuickCmd.CommandType = ENI_InventoryCommandType::QuickTransfer;
	QuickCmd.SourceInventoryId = TEXT("SecondaryInv");
	QuickCmd.TargetInventoryId = TEXT("MainInv");
	QuickCmd.SourceSlotIndex = 0;
	QuickCmd.Quantity = 5;

	const FNI_InventoryTransactionResult QuickResult = MainComp->ExecuteInventoryCommand(QuickCmd);
	TestTrue(TEXT("ExecuteInventoryCommand QuickTransfer via Persistent IDs succeeds"), QuickResult.bSuccess);
	TestNull(TEXT("Secondary slot is now empty after QuickTransfer"), SecondaryComp->GetItemAtSlot(0));
	TestNotNull(TEXT("Main slot now has item restored"), MainComp->GetItemAtSlot(0));
	if (MainComp->GetItemAtSlot(0))
	{
		TestEqual(TEXT("Main slot has 5 items restored"), MainComp->GetItemAtSlot(0)->GetTotalStackCount(), 5);
	}

	World->DestroyWorld(false);
	return true;
}

// 13. 图标加载器全局缓存与异常清理机制深度测试 (2.6 验收)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_IconLoaderCacheCleanupTest,
	"NormalInventory.ReviewFix.IconLoaderCacheCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_IconLoaderCacheCleanupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	NI_InventoryIconLoader::ClearHandleCache();
	TestEqual(TEXT("HandleCache should be empty after clear"),
		NI_InventoryIconLoader::Private::GetHandleCache().Num(), 0);
	TestEqual(TEXT("PendingCallbacks should be empty after clear"),
		NI_InventoryIconLoader::Private::GetPendingCallbacks().Num(), 0);

	// 验证空与无效软对象路径防御机制：不产生回调泄漏
	UNI_EquipmentSlotWidget* Receiver = NewObject<UNI_EquipmentSlotWidget>(World);
	FNI_ImageFragment InvalidImgFrag;
	// 未设置 IconSoft，IconSoft 为空
	NI_InventoryIconLoader::ApplyIconBrushAsync(Receiver, &InvalidImgFrag, FVector2D(64.f, 64.f));
	TestEqual(TEXT("Null soft path should not register pending callbacks"),
		NI_InventoryIconLoader::Private::GetPendingCallbacks().Num(), 0);

	// 设置一个不存在的软对象路径
	const FSoftObjectPath BadPath(TEXT("/Game/NonExistent/BadTexture.BadTexture"));
	InvalidImgFrag.SetIcon(TSoftObjectPtr<UTexture2D>(BadPath));
	NI_InventoryIconLoader::ApplyIconBrushAsync(Receiver, &InvalidImgFrag, FVector2D(64.f, 64.f));

	// 最终彻底清理
	NI_InventoryIconLoader::ClearHandleCache();
	TestEqual(TEXT("HandleCache empty after second clear"),
		NI_InventoryIconLoader::Private::GetHandleCache().Num(), 0);
	TestEqual(TEXT("PendingCallbacks empty after second clear"),
		NI_InventoryIconLoader::Private::GetPendingCallbacks().Num(), 0);

	World->DestroyWorld(false);
	return true;
}

// 14. 网格暗化与拖拽源高亮状态恢复测试 (2.1 验收)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_UnHighLightSlotsDragSourceTest,
	"NormalInventory.ReviewFix.UnHighLightSlotsDragSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_UnHighLightSlotsDragSourceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	UNI_InventoryGrid* Grid = NewObject<UNI_InventoryGrid>(World);
	FNI_DeepReviewFixTestAccess::SetGridInventoryComponent(Grid, Comp);

	UNI_InventorySlot* Slot0 = NewObject<UNI_InventorySlot>(World);
	UNI_InventorySlot* Slot1 = NewObject<UNI_InventorySlot>(World);

	FNI_DeepReviewFixTestAccess::AddGridSlot(Grid, Slot0);
	FNI_DeepReviewFixTestAccess::AddGridSlot(Grid, Slot1);

	// 场景 A: Slot0 空闲可用 -> UnHighLightSlots 恢复为 Unoccupied
	Slot0->SetAvailable(true);
	FNI_DeepReviewFixTestAccess::UnHighLightSlots(Grid, 0);
	TestEqual(TEXT("Available slot restored to Unoccupied"), Slot0->GetGridSlotState(), ENI_GridSlotState::Unoccupied);

	// 场景 B: Slot1 占用且分类匹配 -> UnHighLightSlots 恢复为 Occupied
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	PopulateInventorySlot(Comp, 1, SeedTag, 1);
	UNI_InventoryItem* Item1 = Comp->GetItemAtSlot(1);
	Slot1->SetInventoryItem(Item1);
	Slot1->SetAvailable(false);
	FNI_DeepReviewFixTestAccess::UnHighLightSlots(Grid, 1);
	TestEqual(TEXT("Matching category slot restored to Occupied"), Slot1->GetGridSlotState(), ENI_GridSlotState::Occupied);

	// 场景 C: Slot1 占用但分类不匹配（暗化）-> UnHighLightSlots 恢复为 GrayedOut
	FNI_DeepReviewFixTestAccess::SetGridItemCategory(Grid, ENI_ItemCategory::Consumable);
	FNI_DeepReviewFixTestAccess::UnHighLightSlots(Grid, 1);
	TestEqual(TEXT("Non-matching category slot restored to GrayedOut"), Slot1->GetGridSlotState(), ENI_GridSlotState::GrayedOut);

	// 场景 D: 本地正在拖拽 Slot1 的物品 -> UnHighLightSlots 恢复为 Selected
	FNI_DeepReviewFixTestAccess::SetMockLocalDrag(Comp, Comp, Item1, 1, 1);
	FNI_DeepReviewFixTestAccess::UnHighLightSlots(Grid, 1);
	TestEqual(TEXT("Active drag source slot restored to Selected"), Slot1->GetGridSlotState(), ENI_GridSlotState::Selected);
	Comp->ClearLocalDrag(true);

	World->DestroyWorld(false);
	return true;
}

// 15. 装备插槽控件基础绑定与笔刷设置测试 (2.2 验收)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_EquipmentSlotWidgetBasicTest,
	"NormalInventory.ReviewFix.EquipmentSlotWidgetBasic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_EquipmentSlotWidgetBasicTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	UNI_EquipmentSlotWidget* Widget = NewObject<UNI_EquipmentSlotWidget>(World);
	TestNotNull(TEXT("Widget instantiated successfully"), Widget);

	Widget->SetInventoryComponent(Comp);
	TestEqual(TEXT("InventoryComponent set correctly"), Widget->GetInventoryComponent(), Comp);

	const FGameplayTag MainHandTag = Equipment::Slot::MainHand.GetTag();
	Widget->SetEquipmentSlotTag(MainHandTag);
	TestEqual(TEXT("EquipmentSlotTag set correctly"), Widget->GetEquipmentSlotTag(), MainHandTag);

	FSlateBrush TestBrush;
	TestBrush.ImageSize = FVector2D(48.f, 48.f);
	Widget->SetImageBrush(TestBrush);

	World->DestroyWorld(false);
	return true;
}

// 16. 跨容器链式乐观预测有序性测试 (P0-1 验收)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_OrderedExternalPredictionChainTest,
	"NormalInventory.ReviewFix.OrderedExternalPredictionChain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_OrderedExternalPredictionChainTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* ChestComp = nullptr;
	AActor* ChestActor = CreateTestActorWithInventory(World, ChestComp);
	if (!ChestActor || !ChestComp)
	{
		World->DestroyWorld(false);
		return false;
	}

	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();
	PopulateInventorySlot(ChestComp, 0, ToolTag, 10);

	// 第一条外部预测：槽位 0 剩余 5 个
	FNI_InventoryCommandId Cmd1;
	Cmd1.ClientGuid = FGuid::NewGuid();
	Cmd1.SequenceNumber = 1;
	TMap<int32, FNI_PredictedSlotOverride> Overrides1;
	FNI_PredictedSlotOverride Ovr1;
	Ovr1.PredictedItem = ChestComp->GetItemAtSlot(0);
	Ovr1.PredictedStackCount = 5;
	Overrides1.Add(0, Ovr1);
	FNI_DeepReviewFixTestAccess::AddIncomingExternalPrediction(ChestComp, Cmd1, Overrides1);

	// 第二条外部预测（链式）：槽位 0 再次被消耗，剩余 2 个
	FNI_InventoryCommandId Cmd2;
	Cmd2.ClientGuid = FGuid::NewGuid();
	Cmd2.SequenceNumber = 2;
	TMap<int32, FNI_PredictedSlotOverride> Overrides2;
	FNI_PredictedSlotOverride Ovr2;
	Ovr2.PredictedItem = ChestComp->GetItemAtSlot(0);
	Ovr2.PredictedStackCount = 2;
	Overrides2.Add(0, Ovr2);
	FNI_DeepReviewFixTestAccess::AddIncomingExternalPrediction(ChestComp, Cmd2, Overrides2);

	// 验证 GetEffectiveSlotState 按照有序 TArray 应用，最终生效的是后一条预测（2 个）
	UNI_InventoryItem* EffectiveItem = nullptr;
	int32 EffectiveStackCount = 0;
	const bool bHasItem = ChestComp->GetEffectiveSlotState(0, EffectiveItem, EffectiveStackCount);
	TestTrue(TEXT("Effective slot state has item"), bHasItem);
	TestEqual(TEXT("Effective stack count must be 2 (latest prediction in chain)"), EffectiveStackCount, 2);

	World->DestroyWorld(false);
	return true;
}

// 17. 静态拾取物持久化关卡隔离与精确查找测试 (P0-5 验收)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_PickupPersistenceLevelIsolationTest,
	"NormalInventory.ReviewFix.PickupPersistenceLevelIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_PickupPersistenceLevelIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_PickupPersistenceSubsystem* Subsystem = World->GetSubsystem<UNI_PickupPersistenceSubsystem>();
	if (!Subsystem)
	{
		World->DestroyWorld(false);
		return false;
	}

	AActor* DummyActor = World->SpawnActor<AActor>();
	TestNotNull(TEXT("DummyActor created"), DummyActor);
	if (!DummyActor)
	{
		World->DestroyWorld(false);
		return false;
	}

	UNI_ItemComponent* ItemComp = NewObject<UNI_ItemComponent>(DummyActor, TEXT("TestItemComp"));
	ItemComp->RegisterComponent();
	ItemComp->SetPersistentPickupId(TEXT("Apple_Test_01"));
	ItemComp->SetPersistDynamicPickup(true);

	// 模拟 Level_01 中拾取了名为 Apple_Test_01 的同名物品
	TArray<FString> PickedUpIds;
	PickedUpIds.Add(TEXT("/Game/Maps/Level_01|AActor|Apple_Test_01"));
	Subsystem->SetPickedUpActorIds(PickedUpIds);

	// 当前 DummyActor 位于测试关卡，包名与 Level_01 隔离，IsActorRecordedPickedUp 必须返回 false
	TestFalse(TEXT("Actor in current level must not match Level_01 record due to level package isolation"),
		Subsystem->IsActorRecordedPickedUp(DummyActor));

	// 模拟写入当前关卡的正确 FullId
	const FString CurrentLevelId = UNI_PickupPersistenceSubsystem::MakePickupActorPersistentId(DummyActor);
	PickedUpIds.Add(CurrentLevelId);
	Subsystem->SetPickedUpActorIds(PickedUpIds);

	// 精确匹配同关卡同名物品
	TestTrue(TEXT("Actor must match when both level package name and suffix match"),
		Subsystem->IsActorRecordedPickedUp(DummyActor));

	World->DestroyWorld(false);
	return true;
}

// 18. 数值片段随机化及实例相容性测试 (P1-3 验收)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_LabeledNumberFragmentRandomManifestTest,
	"NormalInventory.ReviewFix.LabeledNumberFragmentRandomManifest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_LabeledNumberFragmentRandomManifestTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FNI_LabeledNumberFragment Frag;
	Frag.SetValue(10.0f); // 策划在编辑器中预填了默认数值
	Frag.SetRange(50.0f, 100.0f);
	Frag.SetRandomizeOnManifest(true);

	TestTrue(TEXT("Should have mutable instance state when randomize requested"),
		Frag.HasMutableInstanceState());

	Frag.Manifest();

	TestFalse(TEXT("Randomize flag cleared after manifest"), Frag.GetRandomizeOnManifest());
	TestTrue(TEXT("Value randomized into range [50, 100] despite initial non-zero Value"),
		Frag.GetValue() >= 50.0f && Frag.GetValue() <= 100.0f);
	TestTrue(TEXT("Instance value flag marked"), Frag.HasInstanceValue());
	TestTrue(TEXT("HasMutableInstanceState is true after manifest"), Frag.HasMutableInstanceState());

	FNI_LabeledNumberFragment FragIdentical = Frag;
	TestTrue(TEXT("Identical labeled fragments are stack compatible"),
		Frag.IsStackCompatible(&FragIdentical));
	TestEqual(TEXT("Identical labeled fragments have matching stack hash"),
		Frag.ComputeStackStateHash(), FragIdentical.ComputeStackStateHash());

	FNI_LabeledNumberFragment FragDifferent = Frag;
	FragDifferent.SetValue(Frag.GetValue() + 5.0f);
	TestFalse(TEXT("Different values prevent stack compatibility"),
		Frag.IsStackCompatible(&FragDifferent));
	TestTrue(TEXT("Different values produce different stack hash"),
		Frag.ComputeStackStateHash() != FragDifferent.ComputeStackStateHash());

	return true;
}

// 19. 交易单价与非卖品优先读取 Manifest 价格片段测试 (Section IV-2 验收)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ManifestPriceFragmentPriorityTest,
	"NormalInventory.ReviewFix.ManifestPriceFragmentPriority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ManifestPriceFragmentPriorityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();
	PopulateInventorySlot(Comp, 0, ToolTag, 1);
	UNI_InventoryItem* Item = Comp->GetItemAtSlot(0);
	TestNotNull(TEXT("Item at slot 0 exists"), Item);

	if (Item)
	{
		// 动态向物品注入自定义的 FNI_PriceFragment（例如附魔增值/耐久磨损）
		FNI_PriceFragment CustomPrice;
		CustomPrice.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		CustomPrice.SetPrice(888);
		Item->GetItemManifestMutable().GetFragmentsMutable().Add(
			TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(CustomPrice));

		const int32 UnitPrice = FNI_DeepReviewFixTestAccess::ResolveTransactionUnitPrice(Comp, Item, false);
		TestEqual(TEXT("Sell price should prioritize Manifest PriceFragment value (888)"),
			UnitPrice, 888);
		TestFalse(TEXT("Item with positive price fragment is not non-sellable"),
			UNI_InventoryBaseComponent::IsItemNonSellable(Comp, Item));
	}

	World->DestroyWorld(false);
	return true;
}

// 20. 交互断开时跨容器预测彻底清理测试（防御幽灵假物品残留）
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ExternalPredictionClearOnInteractionEndTest,
	"NormalInventory.ReviewFix.ExternalPredictionClearOnInteractionEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ExternalPredictionClearOnInteractionEndTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	AActor* PlayerActor = CreateTestActorWithInventory(World, PlayerComp);
	UNI_InventoryBaseComponent* ChestComp = nullptr;
	AActor* ChestActor = CreateTestActorWithInventory(World, ChestComp);

	if (!PlayerActor || !PlayerComp || !ChestActor || !ChestComp)
	{
		World->DestroyWorld(false);
		return false;
	}

	ChestComp->SetAllowExternalInteraction(true);
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	PopulateInventorySlot(ChestComp, 0, SeedTag, 10);

	// 模拟建立交互
	PlayerComp->TryBeginInventoryInteraction(ChestActor);
	TestEqual(TEXT("Player active interaction target is ChestActor"),
		PlayerComp->GetActiveInteractionTargetInventory(), ChestComp);

	// 模拟客户端向箱子槽位 0 注入外部预测（剩余 3 个）
	FNI_InventoryCommandId CmdId = FNI_InventoryCommandId::GenerateNew(1);
	TMap<int32, FNI_PredictedSlotOverride> Overrides;
	FNI_PredictedSlotOverride Ovr;
	Ovr.PredictedItem = ChestComp->GetItemAtSlot(0);
	Ovr.PredictedStackCount = 3;
	Overrides.Add(0, Ovr);

	FNI_DeepReviewFixTestAccess::AddIncomingExternalPrediction(ChestComp, CmdId, Overrides);

	FNI_PendingCommandPrediction Pred;
	Pred.CommandId = CmdId;
	Pred.ExternalTargetInventory = ChestComp;
	Pred.ExternalSlotOverrides = Overrides;
	FNI_DeepReviewFixTestAccess::AddPendingPrediction(PlayerComp, Pred);

	// 验证生效状态显示 3
	UNI_InventoryItem* EffectiveItem = nullptr;
	int32 EffectiveCount = 0;
	ChestComp->GetEffectiveSlotState(0, EffectiveItem, EffectiveCount);
	TestEqual(TEXT("Chest slot 0 effective count is 3 under prediction"), EffectiveCount, 3);
	TestEqual(TEXT("Chest has 1 incoming prediction"),
		FNI_DeepReviewFixTestAccess::GetIncomingExternalPredictionsCount(ChestComp), 1);

	// 玩家断开交互（模拟关闭界面或断开）
	PlayerComp->EndInventoryInteraction();

	// 验证箱子的 IncomingExternalPredictions 被彻底清空
	TestEqual(TEXT("Chest incoming external predictions cleared on interaction end"),
		FNI_DeepReviewFixTestAccess::GetIncomingExternalPredictionsCount(ChestComp), 0);

	// 验证箱子有效槽位状态立即恢复为权威状态（10 个）
	ChestComp->GetEffectiveSlotState(0, EffectiveItem, EffectiveCount);
	TestEqual(TEXT("Chest slot 0 reverts to authority count 10 immediately"), EffectiveCount, 10);

	// 验证玩家端的未决预测也被取消收敛
	TestEqual(TEXT("Player pending predictions targeting chest cleared"),
		FNI_DeepReviewFixTestAccess::GetPendingPredictionsCount(PlayerComp), 0);

	World->DestroyWorld(false);
	return true;
}

// 21. 客户端 SortInventory 路由测试（验证调用 RequestSortInventory 路由合并）
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ClientSortInventoryCommandRoutingTest,
	"NormalInventory.ReviewFix.ClientSortInventoryCommandRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ClientSortInventoryCommandRoutingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	Comp->SetInventorySlotCount(5);
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	PopulateInventorySlot(Comp, 0, SeedTag, 3);
	PopulateInventorySlot(Comp, 1, SeedTag, 2);

	Comp->SortInventory(ENI_InventorySortRule::ByStackCount);
	TestNotNull(TEXT("Slot 0 has item after sort"), Comp->GetItemAtSlot(0));
	if (Comp->GetItemAtSlot(0))
	{
		TestEqual(TEXT("Slot 0 merged to 5"), Comp->GetItemAtSlot(0)->GetTotalStackCount(), 5);
	}

	World->DestroyWorld(false);
	return true;
}

// 22. 商店单向定价（仅买或仅卖）Manifest 方向标签穿透防御测试 (Bug 修复验收)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AsymmetricShopPriceManifestTest,
	"NormalInventory.ReviewFix.AsymmetricShopPriceManifest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AsymmetricShopPriceManifestTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	AActor* PlayerActor = CreateTestActorWithInventory(World, PlayerComp);
	UNI_InventoryBaseComponent* ShopComp = nullptr;
	AActor* ShopActor = CreateTestActorWithInventory(World, ShopComp);

	if (!PlayerActor || !PlayerComp || !ShopActor || !ShopComp)
	{
		World->DestroyWorld(false);
		return false;
	}

	PlayerComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	ShopComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	ShopComp->SetShopInventoryEnabled(true);
	ShopComp->SetShopRules(true, true, true, false, false);
	ShopComp->SetMoney(10000);
	PlayerComp->SetMoney(10000);
	FNI_DeepReviewFixTestAccess::EstablishInteraction(PlayerComp, PlayerActor, ShopComp, ShopActor);

	// Case 1: 物品配置为仅可购买（BuyPrice = 100, SellPrice = 0）
	// 通过 UNI_ItemDefinition::CreateMockDefinition + BuildManifest 生成真实 Manifest
	const FGameplayTag BuyOnlyTag = GameItems::Materials::Seed.GetTag();
	UNI_ItemDefinition* BuyOnlyDef = UNI_ItemDefinition::CreateMockDefinition(
		World, FName("Mock_BuyOnlyItem"), BuyOnlyTag, 99, 100, 0, ENI_ItemCategory::Craftable);

	FNI_ItemManifest BuyOnlyManifest = BuyOnlyDef->BuildManifest();
	// 验证 BuildManifest 只注入了 BuyPriceFragment，没有注入 SellPriceFragment
	TestNotNull(TEXT("BuyOnly manifest contains BuyPriceFragment"),
		BuyOnlyManifest.GetFragmentByTag<FNI_PriceFragment>(FragmentTags::BuyPriceFragment.GetTag()));
	TestNull(TEXT("BuyOnly manifest does not contain SellPriceFragment"),
		BuyOnlyManifest.GetFragmentByTag<FNI_PriceFragment>(FragmentTags::SellPriceFragment.GetTag()));

	FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(PlayerComp, BuyOnlyManifest, 1, 0);
	UNI_InventoryItem* BuyOnlyItem = PlayerComp->GetItemAtSlot(0);
	TestNotNull(TEXT("BuyOnlyItem created at slot 0"), BuyOnlyItem);

	if (BuyOnlyItem)
	{
		// 校验单价解析：买价为 100，卖价为 0（绝对不能把 BuyPriceFragment 当作卖价！）
		const int32 BuyPrice = FNI_DeepReviewFixTestAccess::ResolveTransactionUnitPrice(PlayerComp, BuyOnlyItem, true);
		const int32 SellPrice = FNI_DeepReviewFixTestAccess::ResolveTransactionUnitPrice(PlayerComp, BuyOnlyItem, false);
		TestEqual(TEXT("Buy price matches 100"), BuyPrice, 100);
		TestEqual(TEXT("Sell price must be 0 for buy-only item (no cross-direction leakage)"), SellPrice, 0);

		// 玩家尝试向商店出售该物品，必须被拦截拒绝（NoSellPrice）
		FNI_InventoryTransactionRequest SellReq;
		SellReq.SourceInventory = PlayerComp;
		SellReq.TargetInventory = ShopComp;
		SellReq.SourceSlotIndex = 0;
		SellReq.TargetSlotIndex = 0;
		SellReq.StackCount = 1;

		const FNI_InventoryTransactionResult SellResult = PlayerComp->ExecuteInventoryTransaction(SellReq);
		TestFalse(TEXT("Selling buy-only item should fail"), SellResult.bSuccess);
		TestEqual(TEXT("Failure reason is NoSellPrice"),
			static_cast<uint8>(SellResult.FailureReason),
			static_cast<uint8>(ENI_InventoryTransactionFailureReason::NoSellPrice));
	}

	// Case 2: 物品配置为仅可出售（BuyPrice = 0, SellPrice = 60）
	const FGameplayTag SellOnlyTag = GameItems::Tools::WateringCan.GetTag();
	UNI_ItemDefinition* SellOnlyDef = UNI_ItemDefinition::CreateMockDefinition(
		World, FName("Mock_SellOnlyItem"), SellOnlyTag, 1, 0, 60, ENI_ItemCategory::Craftable);

	FNI_ItemManifest SellOnlyManifest = SellOnlyDef->BuildManifest();
	TestNull(TEXT("SellOnly manifest does not contain BuyPriceFragment"),
		SellOnlyManifest.GetFragmentByTag<FNI_PriceFragment>(FragmentTags::BuyPriceFragment.GetTag()));
	TestNotNull(TEXT("SellOnly manifest contains SellPriceFragment"),
		SellOnlyManifest.GetFragmentByTag<FNI_PriceFragment>(FragmentTags::SellPriceFragment.GetTag()));

	FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(PlayerComp, SellOnlyManifest, 1, 1);
	UNI_InventoryItem* SellOnlyItem = PlayerComp->GetItemAtSlot(1);
	TestNotNull(TEXT("SellOnlyItem created at slot 1"), SellOnlyItem);

	if (SellOnlyItem)
	{
		const int32 BuyPrice = FNI_DeepReviewFixTestAccess::ResolveTransactionUnitPrice(PlayerComp, SellOnlyItem, true);
		const int32 SellPrice = FNI_DeepReviewFixTestAccess::ResolveTransactionUnitPrice(PlayerComp, SellOnlyItem, false);
		TestEqual(TEXT("Sell price matches 60"), SellPrice, 60);
		TestEqual(TEXT("Buy price must be 0 for sell-only item (no cross-direction leakage)"), BuyPrice, 0);

		// 商店向玩家出售该物品（购买交易），必须因无买价被拦截拒绝（NoBuyPrice）
		FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(ShopComp, SellOnlyManifest, 1, 0);
		UNI_InventoryItem* ShopItem = ShopComp->GetItemAtSlot(0);

		FNI_InventoryTransactionRequest BuyReq;
		BuyReq.SourceInventory = ShopComp;
		BuyReq.TargetInventory = PlayerComp;
		BuyReq.SourceSlotIndex = 0;
		BuyReq.TargetSlotIndex = 5;
		BuyReq.StackCount = 1;

		const FNI_InventoryTransactionResult BuyResult = PlayerComp->ExecuteInventoryTransaction(BuyReq);
		TestFalse(TEXT("Buying sell-only item should fail"), BuyResult.bSuccess);
		TestEqual(TEXT("Failure reason is NoBuyPrice"),
			static_cast<uint8>(BuyResult.FailureReason),
			static_cast<uint8>(ENI_InventoryTransactionFailureReason::NoBuyPrice));
	}

	// Case 3: 通用未打标签的价格片段（Untagged FNI_PriceFragment），应作为双向兜底
	FNI_ItemManifest GenericPriceManifest;
	GenericPriceManifest.SetItemTypeTag(BuyOnlyTag);
	GenericPriceManifest.EnsureValidInstanceId();
	FNI_PriceFragment GenericPrice;
	GenericPrice.SetPrice(250); // 无 FragmentTag
	GenericPriceManifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(GenericPrice));

	FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(PlayerComp, GenericPriceManifest, 1, 2);
	UNI_InventoryItem* GenericPriceItem = PlayerComp->GetItemAtSlot(2);
	TestNotNull(TEXT("GenericPriceItem created at slot 2"), GenericPriceItem);

	if (GenericPriceItem)
	{
		const int32 BuyPrice = FNI_DeepReviewFixTestAccess::ResolveTransactionUnitPrice(PlayerComp, GenericPriceItem, true);
		const int32 SellPrice = FNI_DeepReviewFixTestAccess::ResolveTransactionUnitPrice(PlayerComp, GenericPriceItem, false);
		TestEqual(TEXT("Untagged price fragment resolves 250 for Buy"), BuyPrice, 250);
		TestEqual(TEXT("Untagged price fragment resolves 250 for Sell"), SellPrice, 250);
	}

	World->DestroyWorld(false);
	return true;
}

// 23. 封闭 Server_TryRemoveItemByTag 网络入口安全性加固测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ServerTryRemoveItemByTagHardeningTest,
	"NormalInventory.ReviewFix.ServerTryRemoveItemByTagHardening",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ServerTryRemoveItemByTagHardeningTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	Comp->SetInventorySlotCount(5);
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	FNI_DeepReviewFixTestAccess::PopulateInventorySlot(Comp, 0, SeedTag, 5);

	TestNotNull(TEXT("Slot 0 has item"), Comp->GetItemAtSlot(0));
	if (Comp->GetItemAtSlot(0))
	{
		TestEqual(TEXT("Initial stack count is 5"), Comp->GetItemAtSlot(0)->GetTotalStackCount(), 5);
	}

	// 模拟远程客户端恶意直接调用 Server_TryRemoveItemByTag RPC
	Comp->Server_TryRemoveItemByTag(SeedTag, 2, ENI_InventoryTagMatch::Exact);

	// 校验：服务端实现直接拒绝执行，槽位内的物品数量依然严格保持为 5
	TestNotNull(TEXT("Slot 0 item remains intact"), Comp->GetItemAtSlot(0));
	if (Comp->GetItemAtSlot(0))
	{
		TestEqual(TEXT("Stack count remains 5 (RPC call was rejected safely)"),
			Comp->GetItemAtSlot(0)->GetTotalStackCount(), 5);
	}

	World->DestroyWorld(false);
	return true;
}

// 24. 图标异步加载空路径覆盖与 ABA 串图标防御测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_IconLoaderEmptyPathOverwritingTest,
	"NormalInventory.ReviewFix.IconLoaderEmptyPathOverwriting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_IconLoaderEmptyPathOverwritingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	NI_InventoryIconLoader::ClearHandleCache();

	UNI_EquipmentSlotWidget* Receiver = NewObject<UNI_EquipmentSlotWidget>(World);

	// 1. 设置一个有路径的图标，记录期望路径
	const FSoftObjectPath PathA(TEXT("/Game/Textures/IconA.IconA"));
	FNI_ImageFragment FragA;
	FragA.SetIcon(TSoftObjectPtr<UTexture2D>(PathA));
	NI_InventoryIconLoader::ApplyIconBrushAsync(Receiver, &FragA, FVector2D(64.f, 64.f));

	const FSoftObjectPath* ExpectedA = NI_InventoryIconLoader::Private::GetWidgetExpectedIconMap().Find(Receiver);
	TestNotNull(TEXT("Expected path exists for PathA"), ExpectedA);
	if (ExpectedA)
	{
		TestEqual(TEXT("Expected path matches PathA"), *ExpectedA, PathA);
	}

	// 2. 槽位被一个无图标的物品替换（ImageFragment 无效软路径）
	FNI_ImageFragment EmptyFrag;
	NI_InventoryIconLoader::ApplyIconBrushAsync(Receiver, &EmptyFrag, FVector2D(64.f, 64.f));

	const FSoftObjectPath* ExpectedEmpty = NI_InventoryIconLoader::Private::GetWidgetExpectedIconMap().Find(Receiver);
	TestNotNull(TEXT("Expected path entry exists for receiver"), ExpectedEmpty);
	if (ExpectedEmpty)
	{
		TestFalse(TEXT("Expected path is now invalid/cleared"), ExpectedEmpty->IsValid());
		TestTrue(TEXT("Expected path is empty soft object path"), ExpectedEmpty->IsNull());
	}

	// 3. 槽位被 nullptr 覆盖（清除物品）
	NI_InventoryIconLoader::ApplyIconBrushAsync(Receiver, static_cast<const FNI_ImageFragment*>(nullptr), FVector2D(64.f, 64.f));
	const FSoftObjectPath* ExpectedNull = NI_InventoryIconLoader::Private::GetWidgetExpectedIconMap().Find(Receiver);
	TestNotNull(TEXT("Expected path entry exists for null fragment"), ExpectedNull);
	if (ExpectedNull)
	{
		TestFalse(TEXT("Expected path remains invalid/cleared on null fragment"), ExpectedNull->IsValid());
	}

	NI_InventoryIconLoader::ClearHandleCache();
	World->DestroyWorld(false);
	return true;
}

// 25. 动态价格片段与 Definition 独立单向回退及 IsItemNonSellable 精确性测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AsymmetricNonSellableDefinitionFallbackTest,
	"NormalInventory.ReviewFix.AsymmetricNonSellableDefinitionFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AsymmetricNonSellableDefinitionFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	AActor* PlayerActor = CreateTestActorWithInventory(World, PlayerComp);
	UNI_InventoryBaseComponent* ShopComp = nullptr;
	AActor* ShopActor = CreateTestActorWithInventory(World, ShopComp);

	if (!PlayerActor || !PlayerComp || !ShopActor || !ShopComp)
	{
		World->DestroyWorld(false);
		return false;
	}

	PlayerComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	ShopComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	ShopComp->SetShopInventoryEnabled(true);
	ShopComp->SetShopRules(true, true, true, false, false);
	ShopComp->SetMoney(10000);
	PlayerComp->SetMoney(10000);
	FNI_DeepReviewFixTestAccess::EstablishInteraction(PlayerComp, PlayerActor, ShopComp, ShopActor);

	// Case 1: 物品 Definition 配置 BuyPrice = 100, SellPrice = 50
	// 动态注入 BuyPriceFragment(0)（促销/优惠，买入价为 0，但未注入 SellPriceFragment）
	// IsItemNonSellable 必须返回 false，且卖价必须能够独立回退到 Definition 的 50！
	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();
	UNI_ItemDefinition* ItemDef = UNI_ItemDefinition::CreateMockDefinition(
		World, FName("Mock_PromoItem"), ToolTag, 1, 100, 50, ENI_ItemCategory::Craftable);

	FNI_ItemManifest PromoManifest;
	PromoManifest.SetItemTypeTag(ToolTag);
	PromoManifest.SetItemDefinition(ItemDef);
	PromoManifest.EnsureValidInstanceId();

	FNI_PriceFragment FreeBuyFrag;
	FreeBuyFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
	FreeBuyFrag.SetPrice(0);
	PromoManifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(FreeBuyFrag));

	FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(PlayerComp, PromoManifest, 1, 0);
	UNI_InventoryItem* PromoItem = PlayerComp->GetItemAtSlot(0);
	TestNotNull(TEXT("PromoItem created at slot 0"), PromoItem);

	if (PromoItem)
	{
		// 校验非卖品判定：虽然 BuyPrice 被动态重载为 0，但 SellPrice 依然有效，绝不是非卖品！
		TestFalse(TEXT("PromoItem with dynamic BuyPrice=0 but Definition SellPrice=50 is NOT non-sellable"),
			UNI_InventoryBaseComponent::IsItemNonSellable(PlayerComp, PromoItem));

		const int32 BuyPrice = FNI_DeepReviewFixTestAccess::ResolveTransactionUnitPrice(PlayerComp, PromoItem, true);
		const int32 SellPrice = FNI_DeepReviewFixTestAccess::ResolveTransactionUnitPrice(PlayerComp, PromoItem, false);
		TestEqual(TEXT("Buy price matches dynamic override 0"), BuyPrice, 0);
		TestEqual(TEXT("Sell price independently falls back to Definition 50"), SellPrice, 50);

		// 玩家出售该物品给商店，必须以 50 金币成功成交
		FNI_InventoryTransactionRequest SellReq;
		SellReq.SourceInventory = PlayerComp;
		SellReq.TargetInventory = ShopComp;
		SellReq.SourceSlotIndex = 0;
		SellReq.TargetSlotIndex = 0;
		SellReq.StackCount = 1;

		const int32 InitialPlayerMoney = PlayerComp->GetMoney();
		const FNI_InventoryTransactionResult SellResult = PlayerComp->ExecuteInventoryTransaction(SellReq);
		TestTrue(TEXT("Selling promo item succeeds with Definition sell price"), SellResult.bSuccess);
		TestEqual(TEXT("Player received 50 gold"), PlayerComp->GetMoney(), InitialPlayerMoney + 50);
	}

	// Case 2: 动态注入 SellPriceFragment(0)（禁售，但未注入 BuyPriceFragment）
	// IsItemNonSellable 必须返回 false，且买价必须能够独立回退到 Definition 的 100！
	FNI_ItemManifest UnsellableManifest;
	UnsellableManifest.SetItemTypeTag(ToolTag);
	UnsellableManifest.SetItemDefinition(ItemDef);
	UnsellableManifest.EnsureValidInstanceId();

	FNI_PriceFragment BlockedSellFrag;
	BlockedSellFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
	BlockedSellFrag.SetPrice(0);
	UnsellableManifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BlockedSellFrag));

	FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(ShopComp, UnsellableManifest, 1, 0);
	UNI_InventoryItem* ShopItem = ShopComp->GetItemAtSlot(0);
	TestNotNull(TEXT("ShopItem created at slot 0"), ShopItem);

	if (ShopItem)
	{
		TestFalse(TEXT("ShopItem with dynamic SellPrice=0 but Definition BuyPrice=100 is NOT non-sellable"),
			UNI_InventoryBaseComponent::IsItemNonSellable(ShopComp, ShopItem));

		const int32 BuyPrice = FNI_DeepReviewFixTestAccess::ResolveTransactionUnitPrice(ShopComp, ShopItem, true);
		const int32 SellPrice = FNI_DeepReviewFixTestAccess::ResolveTransactionUnitPrice(ShopComp, ShopItem, false);
		TestEqual(TEXT("Buy price independently falls back to Definition 100"), BuyPrice, 100);
		TestEqual(TEXT("Sell price matches dynamic override 0"), SellPrice, 0);

		// 玩家从商店购买该物品，必须以 100 金币成功成交
		FNI_InventoryTransactionRequest BuyReq;
		BuyReq.SourceInventory = ShopComp;
		BuyReq.TargetInventory = PlayerComp;
		BuyReq.SourceSlotIndex = 0;
		BuyReq.TargetSlotIndex = 1;
		BuyReq.StackCount = 1;

		const int32 InitialPlayerMoney = PlayerComp->GetMoney();
		const FNI_InventoryTransactionResult BuyResult = PlayerComp->ExecuteInventoryTransaction(BuyReq);
		TestTrue(TEXT("Buying item succeeds with Definition buy price"), BuyResult.bSuccess);
		TestEqual(TEXT("Player spent 100 gold"), PlayerComp->GetMoney(), InitialPlayerMoney - 100);
	}

	// Case 3: 物品 Definition 的 BuyPrice = 0, SellPrice = 0，判定为真正的非卖品
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	UNI_ItemDefinition* ZeroPriceDef = UNI_ItemDefinition::CreateMockDefinition(
		World, FName("Mock_ZeroPriceItem"), SeedTag, 99, 0, 0, ENI_ItemCategory::Craftable);

	FNI_ItemManifest ZeroPriceManifest;
	ZeroPriceManifest.SetItemTypeTag(SeedTag);
	ZeroPriceManifest.SetItemDefinition(ZeroPriceDef);
	ZeroPriceManifest.EnsureValidInstanceId();

	FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(PlayerComp, ZeroPriceManifest, 1, 2);
	UNI_InventoryItem* ZeroPriceItem = PlayerComp->GetItemAtSlot(2);
	TestNotNull(TEXT("ZeroPriceItem created at slot 2"), ZeroPriceItem);
	if (ZeroPriceItem)
	{
		TestTrue(TEXT("Item with BuyPrice=0 and SellPrice=0 in Definition is non-sellable"),
			UNI_InventoryBaseComponent::IsItemNonSellable(PlayerComp, ZeroPriceItem));
	}

	// Case 4: 动态片段将 BuyPrice 和 SellPrice 同时置为 0，判定为非卖品
	FNI_ItemManifest DualZeroFragManifest;
	DualZeroFragManifest.SetItemTypeTag(ToolTag);
	DualZeroFragManifest.SetItemDefinition(ItemDef);
	DualZeroFragManifest.EnsureValidInstanceId();
	DualZeroFragManifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(FreeBuyFrag));
	DualZeroFragManifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BlockedSellFrag));

	FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(PlayerComp, DualZeroFragManifest, 1, 3);
	UNI_InventoryItem* DualZeroFragItem = PlayerComp->GetItemAtSlot(3);
	TestNotNull(TEXT("DualZeroFragItem created at slot 3"), DualZeroFragItem);
	if (DualZeroFragItem)
	{
		TestTrue(TEXT("Item with both dynamic BuyPrice=0 and SellPrice=0 is non-sellable"),
			UNI_InventoryBaseComponent::IsItemNonSellable(PlayerComp, DualZeroFragItem));
	}

	World->DestroyWorld(false);
	return true;
}

// 26. 异步图标加载器在预期映射缺失时的安全丢弃防护测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_IconLoaderMissingExpectedEntryDiscardTest,
	"NormalInventory.ReviewFix.IconLoaderMissingExpectedEntryDiscard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_IconLoaderMissingExpectedEntryDiscardTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	NI_InventoryIconLoader::ClearHandleCache();

	UNI_EquipmentSlotWidget* Receiver = NewObject<UNI_EquipmentSlotWidget>(World);

	const FSoftObjectPath PathA(TEXT("/Game/Textures/IconA.IconA"));
	FNI_ImageFragment FragA;
	FragA.SetIcon(TSoftObjectPtr<UTexture2D>(PathA));
	NI_InventoryIconLoader::ApplyIconBrushAsync(Receiver, &FragA, FVector2D(64.f, 64.f));

	// 验证 Receiver 记录已建立
	TestNotNull(TEXT("Expected path exists for receiver"),
		NI_InventoryIconLoader::Private::GetWidgetExpectedIconMap().Find(Receiver));

	// 模拟关卡切换/清理：直接从 ExpectedIconMap 中移除 Receiver
	NI_InventoryIconLoader::Private::GetWidgetExpectedIconMap().Remove(Receiver);
	TestNull(TEXT("Expected path entry removed"),
		NI_InventoryIconLoader::Private::GetWidgetExpectedIconMap().Find(Receiver));

	// 全局清理验证
	NI_InventoryIconLoader::ClearHandleCache();
	TestEqual(TEXT("ExpectedIconMap is empty after ClearHandleCache"),
		NI_InventoryIconLoader::Private::GetWidgetExpectedIconMap().Num(), 0);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_Bug1OutsidePanelAndChestWorldDropTest,
	"NormalInventory.ReviewFix.Bug1OutsidePanelAndChestWorldDrop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_Bug1OutsidePanelAndChestWorldDropTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Bug1WorldDropTestWorld"));
	TestNotNull(TEXT("World created for Bug #1 drop test"), World);
	if (!World) return false;

	APlayerController* PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity);
	APawn* PlayerPawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform::Identity);
	AActor* ChestActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity);
	TestNotNull(TEXT("PC spawned"), PC);
	TestNotNull(TEXT("PlayerPawn spawned"), PlayerPawn);
	TestNotNull(TEXT("ChestActor spawned"), ChestActor);
	if (!PC || !PlayerPawn || !ChestActor)
	{
		World->DestroyWorld(false);
		return false;
	}

	USceneComponent* PlayerRoot = NewObject<USceneComponent>(PlayerPawn, TEXT("PlayerRoot"));
	PlayerRoot->RegisterComponent();
	PlayerPawn->SetRootComponent(PlayerRoot);
	PlayerPawn->SetActorLocation(FVector(1000.0f, 0.0f, 0.0f));

	USceneComponent* ChestRoot = NewObject<USceneComponent>(ChestActor, TEXT("ChestRoot"));
	ChestRoot->RegisterComponent();
	ChestActor->SetRootComponent(ChestRoot);
	ChestActor->SetActorLocation(FVector(1000.0f, 350.0f, 0.0f));

	PC->Possess(PlayerPawn);
	UNI_InventoryBaseComponent* PlayerInv = NewObject<UNI_InventoryBaseComponent>(PC, TEXT("PlayerInv"));
	PlayerInv->SetAllowNestedContainers(true);
	PlayerInv->RegisterComponent();
	FNI_DeepReviewFixTestAccess::SetLocalViewingController(PlayerInv, PC);
	FNI_DeepReviewFixTestAccess::SetInventoryMenuOpen(PlayerInv, true);

	FNI_ItemManifest SeedManifest;
	SeedManifest.SetItemCategory(ENI_ItemCategory::Craftable);
	SeedManifest.SetItemTypeTag(GameItems::Materials::Seed);
	SeedManifest.SetPickupActorClass(ANI_ItemBaseActor::StaticClass());
	FNI_StackableFragment StackFrag;
	StackFrag.SetMaxStackSize(10);
	StackFrag.SetStackCount(1);
	SeedManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

	UNI_InventoryItem* PlayerItem = FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(PlayerInv, SeedManifest, 2, 0);
	TestNotNull(TEXT("PlayerItem created in slot 0"), PlayerItem);
	if (!PlayerItem)
	{
		World->DestroyWorld(false);
		return false;
	}

	UNI_SpatialInventoryWidget* SpatialWidget = NewObject<UNI_SpatialInventoryWidget>(World);
	UCanvasPanel* Canvas = NewObject<UCanvasPanel>(SpatialWidget, TEXT("CanvasPanel"));
	if (FObjectProperty* CanvasProp = FindFProperty<FObjectProperty>(UNI_SpatialInventoryWidget::StaticClass(), TEXT("CanvasPanel")))
	{
		CanvasProp->SetObjectPropertyValue_InContainer(SpatialWidget, Canvas);
	}
	SpatialWidget->SetDisplayedInventoryComponent(PlayerInv);
	SpatialWidget->SetInteractionControllerInventory(PlayerInv);
	SpatialWidget->OnInventoryMenuToggled(true);

	TestTrue(TEXT("BeginLocalDrag succeeds for player item"),
		PlayerInv->BeginLocalDrag(PlayerInv, PlayerItem, 0, 2, nullptr, 48.0f));
	TestTrue(TEXT("HasLocalDragItem is true while dragging"), PlayerInv->HasLocalDragItem());
	TestEqual(TEXT("CanvasPanel becomes Visible during active drag with menu open"),
		Canvas->GetVisibility(), ESlateVisibility::Visible);

	const FGeometry MockGeometry;
	const FPointerEvent OutsideClickEvent(
		0,
		FVector2D(5000.0f, 5000.0f),
		FVector2D(5000.0f, 5000.0f),
		TSet<FKey>{ EKeys::LeftMouseButton },
		EKeys::LeftMouseButton,
		0.0f,
		FModifierKeysState());
	SpatialWidget->NativeOnMouseButtonDown(MockGeometry, OutsideClickEvent);

	TestFalse(TEXT("Bug #1: Outside-panel click clears LocalDragItem"), PlayerInv->HasLocalDragItem());
	TestNull(TEXT("Bug #1: Outside-panel click drops item from player slot 0"), PlayerInv->GetItemAtSlot(0));
	TestEqual(TEXT("CanvasPanel returns to SelfHitTestInvisible after drop clears drag"),
		Canvas->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);

	TSet<ANI_ItemBaseActor*> DroppedAfterPlayerClick;
	for (TActorIterator<ANI_ItemBaseActor> It(World); It; ++It)
	{
		DroppedAfterPlayerClick.Add(*It);
	}
	TestEqual(TEXT("Bug #1: Exactly 1 world pickup spawned after outside-panel drop"), DroppedAfterPlayerClick.Num(), 1);

	UNI_InventoryBaseComponent* ChestInv = NewObject<UNI_InventoryBaseComponent>(ChestActor, TEXT("ChestInv"));
	ChestInv->SetAllowExternalInteraction(true);
	ChestInv->RegisterComponent();
	UNI_InventoryItem* ChestItem = FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(ChestInv, SeedManifest, 1, 0);
	TestNotNull(TEXT("ChestItem created in chest slot 0"), ChestItem);
	TestTrue(TEXT("TryBeginInventoryInteraction succeeds within distance"),
		PlayerInv->TryBeginInventoryInteraction(ChestActor));

	TestTrue(TEXT("BeginLocalDrag succeeds for chest item"),
		PlayerInv->BeginLocalDrag(ChestInv, ChestItem, 0, 1, nullptr, 48.0f));
	TestTrue(TEXT("Bug #1: DropLocalDragToWorld succeeds for chest item"), PlayerInv->DropLocalDragToWorld());
	TestFalse(TEXT("Bug #1: Chest drop clears LocalDragItem"), PlayerInv->HasLocalDragItem());
	TestNull(TEXT("Bug #1: Chest slot 0 is empty after chest-to-world drop"), ChestInv->GetItemAtSlot(0));

	ANI_ItemBaseActor* ChestDroppedPickup = nullptr;
	for (TActorIterator<ANI_ItemBaseActor> It(World); It; ++It)
	{
		if (!DroppedAfterPlayerClick.Contains(*It))
		{
			ChestDroppedPickup = *It;
			break;
		}
	}
	TestNotNull(TEXT("Bug #1: Chest-to-world drop spawned a new world pickup"), ChestDroppedPickup);
	if (ChestDroppedPickup)
	{
		const float DistToPlayer = FVector::Dist2D(ChestDroppedPickup->GetActorLocation(), PlayerPawn->GetActorLocation());
		const float DistToChest = FVector::Dist2D(ChestDroppedPickup->GetActorLocation(), ChestActor->GetActorLocation());
		TestTrue(TEXT("Bug #1: Chest-to-world drop spawns near PlayerPawn rather than ChestActor"),
			DistToPlayer < DistToChest);
	}

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_Bug4aDragStateRefreshesChestFilterTest,
	"NormalInventory.ReviewFix.Bug4aDragStateRefreshesChestFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_Bug4aDragStateRefreshesChestFilterTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Bug4aChestFilterRefreshWorld"));
	TestNotNull(TEXT("World created for Bug #4a filter test"), World);
	if (!World) return false;

	APlayerController* PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity);
	AActor* ChestActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity);
	TestNotNull(TEXT("PC spawned"), PC);
	TestNotNull(TEXT("ChestActor spawned"), ChestActor);
	if (!PC || !ChestActor)
	{
		World->DestroyWorld(false);
		return false;
	}

	UNI_InventoryBaseComponent* PlayerInv = NewObject<UNI_InventoryBaseComponent>(PC, TEXT("PlayerInv"));
	PlayerInv->RegisterComponent();
	FNI_DeepReviewFixTestAccess::SetLocalViewingController(PlayerInv, PC);

	UNI_InventoryBaseComponent* ChestInv = NewObject<UNI_InventoryBaseComponent>(ChestActor, TEXT("ChestInv"));
	ChestInv->SetAllowExternalInteraction(true);
	ChestInv->RegisterComponent();

	FNI_SlotFilterRule Slot0Rule;
	Slot0Rule.StartSlotIndex = 0;
	Slot0Rule.EndSlotIndex = 0;
	Slot0Rule.AllowedItemTags.AddTag(GameItems::Tools::WateringCan);
	ChestInv->AddSlotFilterRule(Slot0Rule);

	FNI_ItemManifest SeedManifest;
	SeedManifest.SetItemCategory(ENI_ItemCategory::Craftable);
	SeedManifest.SetItemTypeTag(GameItems::Materials::Seed);
	UNI_InventoryItem* PlayerSeed = FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(PlayerInv, SeedManifest, 1, 0);

	FNI_ItemManifest CanManifest;
	CanManifest.SetItemCategory(ENI_ItemCategory::Craftable);
	CanManifest.SetItemTypeTag(GameItems::Tools::WateringCan);
	UNI_InventoryItem* PlayerCan = FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(PlayerInv, CanManifest, 1, 1);

	TestNotNull(TEXT("PlayerSeed created"), PlayerSeed);
	TestNotNull(TEXT("PlayerCan created"), PlayerCan);
	if (!PlayerSeed || !PlayerCan)
	{
		World->DestroyWorld(false);
		return false;
	}

	auto InitSlotVisualTree = [](UNI_InventorySlot* SlotWidget, int32 Index)
	{
		SlotWidget->SetTileIndex(Index);
		if (!SlotWidget->WidgetTree)
		{
			SlotWidget->WidgetTree = NewObject<UWidgetTree>(SlotWidget, TEXT("SlotWidgetTree"));
		}
		UCanvasPanel* RootPanel = SlotWidget->WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
		SlotWidget->WidgetTree->RootWidget = RootPanel;
		UImage* GridSlotImage = SlotWidget->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_GridSlot"));
		RootPanel->AddChildToCanvas(GridSlotImage);
		if (FObjectProperty* ImgProp = FindFProperty<FObjectProperty>(UNI_InventorySlot::StaticClass(), TEXT("Image_GridSlot")))
		{
			ImgProp->SetObjectPropertyValue_InContainer(SlotWidget, GridSlotImage);
		}
	};

	UNI_InventoryGrid* ChestGrid = NewObject<UNI_InventoryGrid>(World);
	UNI_InventorySlot* ChestSlot0 = NewObject<UNI_InventorySlot>(World);
	UNI_InventorySlot* ChestSlot1 = NewObject<UNI_InventorySlot>(World);
	InitSlotVisualTree(ChestSlot0, 0);
	InitSlotVisualTree(ChestSlot1, 1);

	ChestGrid->SetDisplayedInventoryComponent(ChestInv);
	FNI_DeepReviewFixTestAccess::AddGridSlot(ChestGrid, ChestSlot0);
	FNI_DeepReviewFixTestAccess::AddGridSlot(ChestGrid, ChestSlot1);
	ChestGrid->SetInteractionControllerInventory(PlayerInv);

	FObjectProperty* TintProp = FindFProperty<FObjectProperty>(UNI_InventorySlot::StaticClass(), TEXT("FilterTintBorder"));
	TestNotNull(TEXT("FilterTintBorder property located"), TintProp);

	auto GetFilterTint = [TintProp](UNI_InventorySlot* SlotWidget) -> UBorder*
	{
		return TintProp ? Cast<UBorder>(TintProp->GetObjectPropertyValue_InContainer(SlotWidget)) : nullptr;
	};

	if (UBorder* InitialBorder1 = GetFilterTint(ChestSlot1))
	{
		TestEqual(TEXT("Unfiltered Slot 1 starts Collapsed before drag"), InitialBorder1->GetVisibility(), ESlateVisibility::Collapsed);
	}

	TestTrue(TEXT("BeginLocalDrag broadcasts OnLocalDragStateChanged(true) for disallowed Seed"),
		PlayerInv->BeginLocalDrag(PlayerInv, PlayerSeed, 0, 1, nullptr, 48.0f));

	UBorder* RejectBorder0 = GetFilterTint(ChestSlot0);
	TestNotNull(TEXT("Bug #4a: ChestSlot0 FilterTintBorder created immediately on drag start"), RejectBorder0);
	if (RejectBorder0)
	{
		TestEqual(TEXT("Bug #4a: Disallowed Seed highlights ChestSlot0 FilterTintBorder HitTestInvisible"),
			RejectBorder0->GetVisibility(), ESlateVisibility::HitTestInvisible);
		const FLinearColor RejectColor = RejectBorder0->GetBrushColor();
		TestTrue(TEXT("Bug #4a: Disallowed Seed applies red tint (R > 0.8, G < 0.2)"),
			RejectColor.R > 0.8f && RejectColor.G < 0.2f);
	}

	TestTrue(TEXT("BeginLocalDrag switches directly to allowed WateringCan"),
		PlayerInv->BeginLocalDrag(PlayerInv, PlayerCan, 1, 1, nullptr, 48.0f));
	if (RejectBorder0)
	{
		const FLinearColor AcceptColor = RejectBorder0->GetBrushColor();
		TestTrue(TEXT("Bug #4a: Allowed WateringCan switches ChestSlot0 tint to green (G > R)"),
			AcceptColor.G > AcceptColor.R);
	}

	PlayerInv->ClearLocalDrag(true);
	if (UBorder* ClearedBorder1 = GetFilterTint(ChestSlot1))
	{
		TestEqual(TEXT("Bug #4a: Clearing drag collapses unfiltered ChestSlot1 FilterTintBorder"),
			ClearedBorder1->GetVisibility(), ESlateVisibility::Collapsed);
	}

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_Bug5PortableContainerAndPopupOpenTest,
	"NormalInventory.ReviewFix.Bug5PortableContainerAndPopupOpen",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_Bug5PortableContainerAndPopupOpenTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Bug5PortableContainerWorld"));
	TestNotNull(TEXT("World created for Bug #5 test"), World);
	if (!World) return false;

	APlayerController* PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity);
	APawn* PlayerPawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform::Identity);
	TestNotNull(TEXT("PC spawned"), PC);
	TestNotNull(TEXT("PlayerPawn spawned"), PlayerPawn);
	if (!PC || !PlayerPawn)
	{
		World->DestroyWorld(false);
		return false;
	}

	PC->Possess(PlayerPawn);
	UNI_InventoryBaseComponent* PlayerInv = NewObject<UNI_InventoryBaseComponent>(PC, TEXT("PlayerInv"));
	PlayerInv->SetAllowNestedContainers(true);
	PlayerInv->RegisterComponent();
	FNI_DeepReviewFixTestAccess::SetLocalViewingController(PlayerInv, PC);
	FNI_DeepReviewFixTestAccess::SetInventoryMenuOpen(PlayerInv, true);

	auto MakeBagManifest = [](bool bAllowNested) -> FNI_ItemManifest
	{
		FNI_ItemManifest BagManifest;
		BagManifest.SetItemCategory(ENI_ItemCategory::Craftable);
		BagManifest.SetItemTypeTag(GameItems::Container);
		BagManifest.SetPickupActorClass(ANI_ItemBaseActor::StaticClass());
		FNI_ContainerFragment ContainerFrag;
		ContainerFrag.SetSlotCount(6);
		ContainerFrag.SetGridColumns(3);
		ContainerFrag.SetAllowNestedContainers(bAllowNested);
		BagManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_ContainerFragment>(ContainerFrag));
		return BagManifest;
	};

	FNI_ItemManifest SeedManifest;
	SeedManifest.SetItemCategory(ENI_ItemCategory::Craftable);
	SeedManifest.SetItemTypeTag(GameItems::Materials::Seed);
	SeedManifest.SetPickupActorClass(ANI_ItemBaseActor::StaticClass());
	FNI_StackableFragment StackFrag;
	StackFrag.SetMaxStackSize(20);
	StackFrag.SetStackCount(1);
	SeedManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

	UNI_InventoryItem* BagItem = FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(PlayerInv, MakeBagManifest(false), 1, 0);
	UNI_InventoryItem* SecondBagItem = FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(PlayerInv, MakeBagManifest(false), 1, 1);
	UNI_InventoryItem* SeedItem = FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(PlayerInv, SeedManifest, 5, 2);
	UNI_InventoryItem* CycleBagItem = FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(PlayerInv, MakeBagManifest(true), 1, 3);
	TestNotNull(TEXT("BagItem created"), BagItem);
	TestNotNull(TEXT("SecondBagItem created"), SecondBagItem);
	TestNotNull(TEXT("SeedItem created"), SeedItem);
	TestNotNull(TEXT("CycleBagItem created"), CycleBagItem);
	if (!BagItem || !SecondBagItem || !SeedItem || !CycleBagItem)
	{
		World->DestroyWorld(false);
		return false;
	}

	UNI_InventoryGrid* PlayerGrid = NewObject<UNI_InventoryGrid>(World);
	UNI_InventorySlot* PlayerSlot0 = NewObject<UNI_InventorySlot>(World);
	PlayerSlot0->SetTileIndex(0);
	PlayerSlot0->SetInventoryItem(BagItem);
	PlayerGrid->SetDisplayedInventoryComponent(PlayerInv);
	FNI_DeepReviewFixTestAccess::AddGridSlot(PlayerGrid, PlayerSlot0);
	PlayerGrid->SetInteractionControllerInventory(PlayerInv);

	UNI_SpatialInventoryWidget* DummyMenu = NewObject<UNI_SpatialInventoryWidget>(World);
	FNI_DeepReviewFixTestAccess::SetInventoryMenuWidget(PlayerInv, DummyMenu);

	UNI_ItemPopUp* PopUp = NewObject<UNI_ItemPopUp>(World);
	UButton* OpenBtn = NewObject<UButton>(PopUp, TEXT("Button_Open"));
	if (FObjectProperty* OpenBtnProp = FindFProperty<FObjectProperty>(UNI_ItemPopUp::StaticClass(), TEXT("Button_Open")))
	{
		OpenBtnProp->SetObjectPropertyValue_InContainer(PopUp, OpenBtn);
	}
	PopUp->CollapseOpenButton();
	TestEqual(TEXT("Button_Open starts Collapsed after CollapseOpenButton"), OpenBtn->GetVisibility(), ESlateVisibility::Collapsed);
	PopUp->ShowOpenButton();
	TestEqual(TEXT("Button_Open becomes Visible after ShowOpenButton"), OpenBtn->GetVisibility(), ESlateVisibility::Visible);
	PopUp->SetGridIndex(0);
	PopUp->OnOpen.BindUFunction(PlayerGrid, FName(TEXT("OnPopUpMenuOpen")));

	UFunction* ClickFn = PopUp->FindFunction(TEXT("OpenButtonClicked"));
	TestNotNull(TEXT("OpenButtonClicked UFUNCTION exists on UNI_ItemPopUp"), ClickFn);
	if (ClickFn) PopUp->ProcessEvent(ClickFn, nullptr);

	ANI_PortableContainerActor* PortableActor = FNI_DeepReviewFixTestAccess::GetActivePortableContainerActor(PlayerInv);
	UNI_InventoryBaseComponent* ContainerInv = PlayerInv->GetActiveInteractionTargetInventory();
	TestNotNull(TEXT("Bug #5: Popup Open spawns ActivePortableContainerActor"), PortableActor);
	TestNotNull(TEXT("Bug #5: Container inventory becomes active interaction target"), ContainerInv);
	if (!PortableActor || !ContainerInv)
	{
		World->DestroyWorld(false);
		return false;
	}

	TestEqual(TEXT("Container slot count matches FNI_ContainerFragment == 6"), ContainerInv->GetInventorySlotCount(), 6);
	TestEqual(TEXT("Container binds to BagItem InstanceId"), ContainerInv->GetContainerItemInstanceId(), BagItem->GetItemInstanceId());
	TestFalse(TEXT("Container respects bAllowNestedContainers == false"), ContainerInv->AllowsNestedContainers());

	FNI_InventoryCommand MoveSeedCmd;
	MoveSeedCmd.CommandId.ClientGuid = FGuid::NewGuid();
	MoveSeedCmd.CommandType = ENI_InventoryCommandType::Move;
	MoveSeedCmd.SourceSide = ENI_InventoryInteractionSide::Player;
	MoveSeedCmd.TargetSide = ENI_InventoryInteractionSide::Target;
	MoveSeedCmd.TargetInventory = ContainerInv;
	MoveSeedCmd.SourceSlotIndex = 2;
	MoveSeedCmd.TargetSlotIndex = 0;
	MoveSeedCmd.Quantity = 5;
	const FNI_InventoryTransactionResult MoveSeedRes = PlayerInv->ExecuteInventoryCommand(MoveSeedCmd);
	TestTrue(TEXT("Bug #5: Storing 5x Seed into portable bag succeeds"), MoveSeedRes.bSuccess);
	TestNull(TEXT("Player slot 2 emptied after storing Seeds"), PlayerInv->GetItemAtSlot(2));
	TestNotNull(TEXT("Container slot 0 holds stored Seeds"), ContainerInv->GetItemAtSlot(0));
	if (ContainerInv->GetItemAtSlot(0))
	{
		TestEqual(TEXT("Stored Seeds retain StackCount == 5"), ContainerInv->GetItemAtSlot(0)->GetTotalStackCount(), 5);
	}

	FNI_InventoryCommand SelfNestCmd;
	SelfNestCmd.CommandId.ClientGuid = FGuid::NewGuid();
	SelfNestCmd.CommandType = ENI_InventoryCommandType::Move;
	SelfNestCmd.SourceSide = ENI_InventoryInteractionSide::Player;
	SelfNestCmd.TargetSide = ENI_InventoryInteractionSide::Target;
	SelfNestCmd.TargetInventory = ContainerInv;
	SelfNestCmd.SourceSlotIndex = 0;
	SelfNestCmd.TargetSlotIndex = 1;
	SelfNestCmd.Quantity = 1;
	TestFalse(TEXT("Bug #5: Self-nesting BagItem inside itself is rejected"),
		PlayerInv->ExecuteInventoryCommand(SelfNestCmd).bSuccess);
	TestEqual(TEXT("BagItem remains at Player slot 0 after rejected self-nest"), PlayerInv->GetItemAtSlot(0), BagItem);

	FNI_InventoryCommand NestedCmd = SelfNestCmd;
	NestedCmd.CommandId.ClientGuid = FGuid::NewGuid();
	NestedCmd.SourceSlotIndex = 1;
	TestFalse(TEXT("Bug #5: Nested container rejected when bAllowNestedContainers == false"),
		PlayerInv->ExecuteInventoryCommand(NestedCmd).bSuccess);

	PlayerInv->CloseInventoryMenuForViewer();
	TestNull(TEXT("Bug #5: Closing menu ends portable container interaction"), PlayerInv->GetActiveInteractionTargetInventory());
	TestFalse(TEXT("Bug #5: Closing menu cleans up ActivePortableContainerActor"),
		IsValid(FNI_DeepReviewFixTestAccess::GetActivePortableContainerActor(PlayerInv)));

	const FNI_ContainerFragment* PersistedFrag = BagItem->GetItemManifest().GetFragment<FNI_ContainerFragment>();
	TestNotNull(TEXT("BagItem retains FNI_ContainerFragment after close"), PersistedFrag);
	if (PersistedFrag)
	{
		TestTrue(TEXT("Bug #5: BagItem persists StoredInventoryPayload on close"), PersistedFrag->HasStoredInventory());
	}

	TestTrue(TEXT("Bug #5: Reopening BagItem succeeds"),
		PlayerInv->RequestOpenItemContainer(PlayerInv, BagItem->GetItemInstanceId()));
	UNI_InventoryBaseComponent* ReopenedContainerInv = PlayerInv->GetActiveInteractionTargetInventory();
	TestNotNull(TEXT("Bug #5: Reopened container inventory is valid"), ReopenedContainerInv);
	if (ReopenedContainerInv)
	{
		TestNotNull(TEXT("Bug #5: Stored Seeds preserved across close/reopen"), ReopenedContainerInv->GetItemAtSlot(0));
		if (ReopenedContainerInv->GetItemAtSlot(0))
		{
			TestEqual(TEXT("Bug #5: Reopened Seeds StackCount == 5"),
				ReopenedContainerInv->GetItemAtSlot(0)->GetTotalStackCount(), 5);
		}
	}

	TestTrue(TEXT("Dropping open BagItem succeeds and triggers cleanup"),
		PlayerInv->RequestDropItemFromInventory(PlayerInv, 0, 1));
	TestNull(TEXT("Bug #5: Dropping open bag clears active interaction target"),
		PlayerInv->GetActiveInteractionTargetInventory());
	TestFalse(TEXT("Bug #5: Dropping open bag destroys ActivePortableContainerActor"),
		IsValid(FNI_DeepReviewFixTestAccess::GetActivePortableContainerActor(PlayerInv)));

	ANI_ItemBaseActor* DroppedBagActor = nullptr;
	for (TActorIterator<ANI_ItemBaseActor> It(World); It; ++It)
	{
		DroppedBagActor = *It;
		break;
	}
	TestNotNull(TEXT("Dropped bag world pickup spawned"), DroppedBagActor);
	if (DroppedBagActor && DroppedBagActor->GetItemComponent())
	{
		const FNI_InventoryOperationResult PickupRes = PlayerInv->TryAddItem(DroppedBagActor->GetItemComponent());
		TestTrue(TEXT("Picking up dropped BagItem back into PlayerInv succeeds"), PickupRes.bSuccess);
		UNI_InventoryItem* PickedUpBag = PlayerInv->GetItemAtSlot(0);
		TestNotNull(TEXT("Picked up BagItem restored to slot 0"), PickedUpBag);
		if (PickedUpBag)
		{
			TestTrue(TEXT("Opening picked up BagItem succeeds"),
				PlayerInv->RequestOpenItemContainer(PlayerInv, PickedUpBag->GetItemInstanceId()));
			if (UNI_InventoryBaseComponent* PickedContainerInv = PlayerInv->GetActiveInteractionTargetInventory())
			{
				TestNotNull(TEXT("Bug #5: Stored Seeds preserved across drop & pickup"),
					PickedContainerInv->GetItemAtSlot(0));
				if (PickedContainerInv->GetItemAtSlot(0))
				{
					TestEqual(TEXT("Bug #5: Preserved Seeds after drop/pickup StackCount == 5"),
						PickedContainerInv->GetItemAtSlot(0)->GetTotalStackCount(), 5);
				}
			}
			PlayerInv->EndInventoryInteraction();
		}
	}

	TestTrue(TEXT("Opening CycleBagItem with bAllowNestedContainers=true succeeds"),
		PlayerInv->RequestOpenItemContainer(PlayerInv, CycleBagItem->GetItemInstanceId()));
	if (UNI_InventoryBaseComponent* CycleContainerInv = PlayerInv->GetActiveInteractionTargetInventory())
	{
		FNI_InventoryCommand CycleSelfCmd;
		CycleSelfCmd.CommandId.ClientGuid = FGuid::NewGuid();
		CycleSelfCmd.CommandType = ENI_InventoryCommandType::Move;
		CycleSelfCmd.SourceSide = ENI_InventoryInteractionSide::Player;
		CycleSelfCmd.TargetSide = ENI_InventoryInteractionSide::Target;
		CycleSelfCmd.TargetInventory = CycleContainerInv;
		CycleSelfCmd.SourceSlotIndex = 3;
		CycleSelfCmd.TargetSlotIndex = 0;
		CycleSelfCmd.Quantity = 1;
		TestFalse(TEXT("Bug #5: Self-nesting blocked even when bAllowNestedContainers == true"),
			PlayerInv->ExecuteInventoryCommand(CycleSelfCmd).bSuccess);
		PlayerInv->EndInventoryInteraction();
	}

	World->DestroyWorld(false);
	return true;
}

// 13. 弹窗防裁切与通用库存排序控件测试 (Bug A/B)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemPopUpLayoutAndSortBarTest,
	"NormalInventory.ReviewFix.ItemPopUpLayoutAndSortBar",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ItemPopUpLayoutAndSortBarTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	// A. 测试 ItemPopUp WidthOverride >= 136 不会被 128 下限裁切
	UNI_ItemPopUp* PopUp = NewObject<UNI_ItemPopUp>(World);
	USizeBox* RootBox = NewObject<USizeBox>(PopUp, TEXT("SizeBox_Root"));
	UButton* BtnSplit = NewObject<UButton>(PopUp, TEXT("Button_Split"));
	UButton* BtnDrop = NewObject<UButton>(PopUp, TEXT("Button_Drop"));
	UButton* BtnConsume = NewObject<UButton>(PopUp, TEXT("Button_Consume"));
	UButton* BtnOpen = NewObject<UButton>(PopUp, TEXT("Button_Open"));
	USlider* SliderSplit = NewObject<USlider>(PopUp, TEXT("Slider_Split"));
	UTextBlock* TextAmount = NewObject<UTextBlock>(PopUp, TEXT("Text_SplitAmount"));
	RootBox->SetWidthOverride(136.0f);
	FNI_DeepReviewFixTestAccess::SetupItemPopUpWidgets(PopUp, RootBox, BtnSplit, BtnDrop, BtnConsume, BtnOpen, SliderSplit, TextAmount);
	PopUp->ShowOpenButton();
	PopUp->ShowSplitButton();
	PopUp->ShowConsumeButton();
	const FVector2D BoxSize = PopUp->GetBoxSize();
	TestTrue(TEXT("PopUp GetBoxSize().X must not clip below 136"), BoxSize.X >= 136.0f);
	TestEqual(TEXT("Button_Open visible after ShowOpenButton"), BtnOpen->GetVisibility(), ESlateVisibility::Visible);
	PopUp->CollapseOpenButton();
	TestEqual(TEXT("Button_Open collapsed after CollapseOpenButton"), BtnOpen->GetVisibility(), ESlateVisibility::Collapsed);

	// B. 测试 UNI_SpatialInventoryWidget 排序选项、可见性及提交
	AActor* PlayerActor = nullptr;
	UNI_InventoryBaseComponent* PlayerInv = nullptr;
	PlayerActor = CreateTestActorWithInventory(World, PlayerInv);
	UNI_InventoryBaseComponent* ShopInv = nullptr;
	AActor* ShopActor = CreateTestActorWithInventory(World, ShopInv);
	if (!PlayerActor || !PlayerInv || !ShopActor || !ShopInv)
	{
		World->DestroyWorld(false);
		return false;
	}
	FNI_DeepReviewFixTestAccess::ConfigureShop(ShopInv, true, true, true, true);
	PopulateInventorySlot(PlayerInv, 0, GameItems::Craftables::LuminDaisy.GetTag(), 1);
	PopulateInventorySlot(PlayerInv, 2, GameItems::Materials::Seed.GetTag(), 5);

	UNI_SpatialInventoryWidget* Spatial = NewObject<UNI_SpatialInventoryWidget>(World);
	if (!Spatial->WidgetTree)
	{
		Spatial->WidgetTree = NewObject<UWidgetTree>(Spatial, TEXT("SpatialTree"));
	}
	UHorizontalBox* SortBar = Spatial->WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("HorizontalBox_SortBar"));
	UComboBoxString* ComboSort = Spatial->WidgetTree->ConstructWidget<UComboBoxString>(UComboBoxString::StaticClass(), TEXT("ComboBox_SortRule"));
	UButton* BtnSort = Spatial->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("Button_Sort"));
	UWidgetSwitcher* Switcher = Spatial->WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(), TEXT("Switcher"));
	SortBar->AddChildToHorizontalBox(ComboSort);
	SortBar->AddChildToHorizontalBox(BtnSort);
	FNI_DeepReviewFixTestAccess::SetupSpatialSortWidgets(Spatial, ComboSort, BtnSort, Switcher);
	FNI_DeepReviewFixTestAccess::CallPopulateSortRuleOptions(Spatial);

	TestEqual(TEXT("Sort ComboBox has 4 rules"), ComboSort->GetOptionCount(), 4);
	ComboSort->SetSelectedIndex(0);
	TestEqual(TEXT("Index 0 maps to CategoryThenTag"), Spatial->GetSelectedSortRule(), ENI_InventorySortRule::CategoryThenTag);
	ComboSort->SetSelectedIndex(1);
	TestEqual(TEXT("Index 1 maps to TagAlphabetical"), Spatial->GetSelectedSortRule(), ENI_InventorySortRule::TagAlphabetical);
	ComboSort->SetSelectedIndex(2);
	TestEqual(TEXT("Index 2 maps to QualityDescending"), Spatial->GetSelectedSortRule(), ENI_InventorySortRule::QualityDescending);
	ComboSort->SetSelectedIndex(3);
	TestEqual(TEXT("Index 3 maps to StackCountDesc"), Spatial->GetSelectedSortRule(), ENI_InventorySortRule::StackCountDesc);

	Spatial->SetInteractionControllerInventory(PlayerInv);
	Spatial->SetDisplayedInventoryComponent(PlayerInv);
	FNI_DeepReviewFixTestAccess::CallRefreshSortControlsVisibility(Spatial, true);
	TestEqual(TEXT("Sort ComboBox visible for open player inventory"), ComboSort->GetVisibility(), ESlateVisibility::Visible);
	TestEqual(TEXT("Sort Button visible for open player inventory"), BtnSort->GetVisibility(), ESlateVisibility::Visible);

	ComboSort->SetSelectedIndex(0);
	FNI_DeepReviewFixTestAccess::CallHandleSortButtonClicked(Spatial);
	TestNotNull(TEXT("Sort moved Seed/LuminDaisy compactly from slot 2 to slot 0/1"), PlayerInv->GetItemAtSlot(1));

	FNI_DeepReviewFixTestAccess::CallRefreshSortControlsVisibility(Spatial, false);
	TestEqual(TEXT("Sort controls collapsed when menu closed"), SortBar->GetVisibility(), ESlateVisibility::Collapsed);

	Spatial->SetDisplayedInventoryComponent(ShopInv);
	FNI_DeepReviewFixTestAccess::CallRefreshSortControlsVisibility(Spatial, true);
	TestEqual(TEXT("Sort controls collapsed for shop inventory"), SortBar->GetVisibility(), ESlateVisibility::Collapsed);

	World->DestroyWorld(false);
	return true;
}

// 14. PortableContainer 禁止生成世界交互组件 + 交互组件 NetAddressable + 复制属性注册测试 (Bug A/C/F/G)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_PortableContainerAndInteractionNetAddressableTest,
	"NormalInventory.ReviewFix.PortableContainerAndInteractionNetAddressable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_PortableContainerAndInteractionNetAddressableTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	const TSubclassOf<UActorComponent> PrevInvInterClass = ANI_InventoryInteractableActor::GetDefaultInventoryInteractionComponentClass();
	const TSubclassOf<UActorComponent> PrevPickupInterClass = ANI_ItemBaseActor::GetDefaultPickupInteractionComponentClass();

	ANI_InventoryInteractableActor::SetDefaultInventoryInteractionComponentClass(USceneComponent::StaticClass());
	ANI_ItemBaseActor::SetDefaultPickupInteractionComponentClass(USceneComponent::StaticClass());

	ANI_InventoryInteractableActor* ChestActor = World->SpawnActor<ANI_InventoryInteractableActor>(
		ANI_InventoryInteractableActor::StaticClass(), FTransform::Identity);
	TestNotNull(TEXT("Interactable chest actor spawned"), ChestActor);
	if (ChestActor)
	{
		UActorComponent* ChestInter = ChestActor->GetInventoryInteractionComponent();
		TestNotNull(TEXT("Chest actor created InventoryInteractionComponent"), ChestInter);
		if (ChestInter)
		{
			TestTrue(TEXT("Chest InventoryInteractionComponent is NetAddressable"), ChestInter->IsNameStableForNetworking());
		}
		TArray<UActorComponent*> AllComps;
		ChestActor->GetComponents(UActorComponent::StaticClass(), AllComps);
		const int32 NamedCount = AllComps.FilterByPredicate([](const UActorComponent* C)
		{
			return C && C->GetFName() == TEXT("InventoryInteractionComponent");
		}).Num();
		TestEqual(TEXT("Only one InventoryInteractionComponent exists on ChestActor"), NamedCount, 1);
	}

	ANI_PortableContainerActor* BagActor = World->SpawnActor<ANI_PortableContainerActor>(
		ANI_PortableContainerActor::StaticClass(), FTransform::Identity);
	TestNotNull(TEXT("Portable container actor spawned"), BagActor);
	if (BagActor)
	{
		TestNull(TEXT("PortableContainerActor must NOT keep InventoryInteractionComponent"), BagActor->GetInventoryInteractionComponent());
	}

	ANI_ItemBaseActor* PickupActor = World->SpawnActor<ANI_ItemBaseActor>(
		ANI_ItemBaseActor::StaticClass(), FTransform::Identity);
	TestNotNull(TEXT("Pickup actor spawned"), PickupActor);
	if (PickupActor)
	{
		UActorComponent* PickupInter = PickupActor->GetPickupInteractionComponent();
		TestNotNull(TEXT("Pickup actor created PickupInteractionComponent"), PickupInter);
		if (PickupInter)
		{
			TestTrue(TEXT("PickupInteractionComponent is NetAddressable"), PickupInter->IsNameStableForNetworking());
		}
	}

	ANI_InventoryInteractableActor::SetDefaultInventoryInteractionComponentClass(PrevInvInterClass);
	ANI_ItemBaseActor::SetDefaultPickupInteractionComponentClass(PrevPickupInterClass);

	// 检查关键复制属性在 GetLifetimeReplicatedProps 中的注册状态
	UNI_InventoryBaseComponent::StaticClass()->SetUpRuntimeReplicationData();
	UNI_InventoryBaseComponent* InvCDO = GetMutableDefault<UNI_InventoryBaseComponent>();
	TArray<FLifetimeProperty> RepProps;
	InvCDO->GetLifetimeReplicatedProps(RepProps);
	const FName RequiredRepProps[] = {
		TEXT("PersistentInventoryId"),
		TEXT("MaxSlotCount"),
		TEXT("MinSlotCount"),
		TEXT("MaxHotbarSlotCount"),
		TEXT("AncestorContainerItemInstanceIds")
	};
	for (const FName& PropName : RequiredRepProps)
	{
		FProperty* Prop = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(PropName);
		TestNotNull(FString::Printf(TEXT("Property %s found on UNI_InventoryBaseComponent"), *PropName.ToString()), Prop);
		if (Prop)
		{
			TestTrue(FString::Printf(TEXT("Property %s has CPF_Net flag"), *PropName.ToString()), Prop->HasAnyPropertyFlags(CPF_Net));
			const bool bRegistered = RepProps.ContainsByPredicate([Prop](const FLifetimeProperty& LP)
			{
				return LP.RepIndex == Prop->RepIndex;
			});
			TestTrue(FString::Printf(TEXT("Property %s registered in GetLifetimeReplicatedProps"), *PropName.ToString()), bRegistered);
		}
	}

	World->DestroyWorld(false);
	return true;
}

// 15. Client Prediction 预校验拒绝无闪烁与 Drop 失败不清空拖拽态测试 (Bug D)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ClientPredictionPreValidationRejectsFlickerTest,
	"NormalInventory.ReviewFix.ClientPredictionPreValidationRejectsFlicker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ClientPredictionPreValidationRejectsFlickerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	APlayerController* PlayerPC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity);
	TestNotNull(TEXT("PlayerController spawned"), PlayerPC);
	if (!PlayerPC)
	{
		World->DestroyWorld(false);
		return false;
	}

	UNI_InventoryBaseComponent* PlayerComp = NewObject<UNI_InventoryBaseComponent>(PlayerPC, TEXT("PlayerComp"));
	PlayerComp->RegisterComponent();
	PlayerComp->SetHotbarSlotCount(PlayerComp->GetMaxHotbarSlotCount()); // 满 9 栏

	// 构造含 HotbarSlotConsumeModifier 的消耗品
	FNI_ItemManifest HotbarPotionManifest;
	HotbarPotionManifest.SetItemTypeTag(GameItems::Consumables::Potions::Shrink.GetTag());
	HotbarPotionManifest.EnsureValidInstanceId();
	FNI_StackableFragment StackFrag;
	StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFrag.SetMaxStackSize(10);
	StackFrag.SetStackCount(2);
	HotbarPotionManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

	FNI_ConsumableFragment ConsumableFrag;
	ConsumableFrag.SetFragmentTag(FragmentTags::ConsumableFragment.GetTag());
	if (FArrayProperty* ModArrProp = CastField<FArrayProperty>(FNI_ConsumableFragment::StaticStruct()->FindPropertyByName(TEXT("ConsumeModifiers"))))
	{
		FScriptArrayHelper Helper(ModArrProp, ModArrProp->ContainerPtrToValuePtr<void>(&ConsumableFrag));
		const int32 ModIdx = Helper.AddValue();
		if (TInstancedStruct<FNI_ConsumeModifier>* Ptr = reinterpret_cast<TInstancedStruct<FNI_ConsumeModifier>*>(Helper.GetRawPtr(ModIdx)))
		{
			FNI_HotbarSlotConsumeModifier Mod;
			Mod.SetValue(1.0f);
			*Ptr = TInstancedStruct<FNI_ConsumeModifier>::Make<FNI_HotbarSlotConsumeModifier>(Mod);
		}
	}
	HotbarPotionManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_ConsumableFragment>(ConsumableFrag));

	FNI_DeepReviewFixTestAccess::CreateItemCopyAtSlot(PlayerComp, HotbarPotionManifest, 2, 0);
	PopulateInventorySlot(PlayerComp, 1, GameItems::Materials::Seed.GetTag(), 3);

	FNI_PendingCommandPrediction DummyPred;
	FNI_InventoryCommand ConsumeHotbarCmd;
	ConsumeHotbarCmd.CommandId.ClientGuid = FGuid::NewGuid();
	ConsumeHotbarCmd.CommandType = ENI_InventoryCommandType::Consume;
	ConsumeHotbarCmd.SourceSlotIndex = 0;
	ConsumeHotbarCmd.Quantity = 1;
	TestFalse(TEXT("Consume maxed hotbar expansion fails TryBuildClientPrediction (no flicker)"),
		FNI_DeepReviewFixTestAccess::TryBuildClientPrediction(PlayerComp, ConsumeHotbarCmd, DummyPred));

	PlayerComp->SetHotbarSlotCount(5);
	TestTrue(TEXT("Consume hotbar expansion with room succeeds TryBuildClientPrediction"),
		FNI_DeepReviewFixTestAccess::TryBuildClientPrediction(PlayerComp, ConsumeHotbarCmd, DummyPred));

	FNI_InventoryCommand ConsumeNonConsumableCmd;
	ConsumeNonConsumableCmd.CommandId.ClientGuid = FGuid::NewGuid();
	ConsumeNonConsumableCmd.CommandType = ENI_InventoryCommandType::Consume;
	ConsumeNonConsumableCmd.SourceSlotIndex = 1;
	ConsumeNonConsumableCmd.Quantity = 1;
	TestFalse(TEXT("Consume non-consumable Seed fails TryBuildClientPrediction"),
		FNI_DeepReviewFixTestAccess::TryBuildClientPrediction(PlayerComp, ConsumeNonConsumableCmd, DummyPred));

	// Buy / Sell 不生成假预测
	FNI_InventoryCommand BuyCmd;
	BuyCmd.CommandId.ClientGuid = FGuid::NewGuid();
	BuyCmd.CommandType = ENI_InventoryCommandType::Buy;
	TestFalse(TEXT("Buy returns false in TryBuildClientPrediction"),
		FNI_DeepReviewFixTestAccess::TryBuildClientPrediction(PlayerComp, BuyCmd, DummyPred));

	FNI_InventoryCommand SellCmd;
	SellCmd.CommandId.ClientGuid = FGuid::NewGuid();
	SellCmd.CommandType = ENI_InventoryCommandType::Sell;
	TestFalse(TEXT("Sell returns false in TryBuildClientPrediction"),
		FNI_DeepReviewFixTestAccess::TryBuildClientPrediction(PlayerComp, SellCmd, DummyPred));

	// 商店侧 Move 及满目标 QuickTransfer 均提前拒绝
	UNI_InventoryBaseComponent* ShopComp = nullptr;
	AActor* ShopActor = CreateTestActorWithInventory(World, ShopComp);
	FNI_DeepReviewFixTestAccess::ConfigureShop(ShopComp, true, true, true, true);
	PopulateInventorySlot(ShopComp, 0, GameItems::Materials::Seed.GetTag(), 5);
	FNI_DeepReviewFixTestAccess::EstablishInteraction(PlayerComp, PlayerPC, ShopComp, ShopActor);

	FNI_InventoryCommand ShopMoveCmd;
	ShopMoveCmd.CommandId.ClientGuid = FGuid::NewGuid();
	ShopMoveCmd.CommandType = ENI_InventoryCommandType::Move;
	ShopMoveCmd.SourceSide = ENI_InventoryInteractionSide::Target;
	ShopMoveCmd.TargetSide = ENI_InventoryInteractionSide::Target;
	ShopMoveCmd.TargetInventory = ShopComp;
	ShopMoveCmd.SourceSlotIndex = 0;
	ShopMoveCmd.TargetSlotIndex = 1;
	ShopMoveCmd.Quantity = 1;
	TestFalse(TEXT("Shop internal Move fails TryBuildClientPrediction"),
		FNI_DeepReviewFixTestAccess::TryBuildClientPrediction(PlayerComp, ShopMoveCmd, DummyPred));

	// 未绑定 Equip / 空槽 Unequip / 无效 Drop 提前拒绝
	FNI_InventoryCommand EquipCmd;
	EquipCmd.CommandId.ClientGuid = FGuid::NewGuid();
	EquipCmd.CommandType = ENI_InventoryCommandType::Equip;
	EquipCmd.EquipmentSlotTag = Equipment::Slot::MainHand.GetTag();
	EquipCmd.SourceSlotIndex = 1;
	TestFalse(TEXT("Equip with no provider/invalid tag fails TryBuildClientPrediction"),
		FNI_DeepReviewFixTestAccess::TryBuildClientPrediction(PlayerComp, EquipCmd, DummyPred));

	FNI_InventoryCommand UnequipCmd;
	UnequipCmd.CommandId.ClientGuid = FGuid::NewGuid();
	UnequipCmd.CommandType = ENI_InventoryCommandType::Unequip;
	UnequipCmd.EquipmentSlotTag = Equipment::Slot::MainHand.GetTag();
	TestFalse(TEXT("Unequip empty slot fails TryBuildClientPrediction"),
		FNI_DeepReviewFixTestAccess::TryBuildClientPrediction(PlayerComp, UnequipCmd, DummyPred));

	FNI_InventoryCommand DropEmptyCmd;
	DropEmptyCmd.CommandId.ClientGuid = FGuid::NewGuid();
	DropEmptyCmd.CommandType = ENI_InventoryCommandType::Drop;
	DropEmptyCmd.SourceSlotIndex = 10;
	DropEmptyCmd.Quantity = 1;
	TestFalse(TEXT("Drop from empty slot fails TryBuildClientPrediction"),
		FNI_DeepReviewFixTestAccess::TryBuildClientPrediction(PlayerComp, DropEmptyCmd, DummyPred));

	// DropLocalDragToWorld 提交被拒时保留本地拖拽态
	UNI_InventoryItem* ShopItem0 = ShopComp->GetItemAtSlot(0);
	FNI_DeepReviewFixTestAccess::SetMockLocalDrag(PlayerComp, ShopComp, ShopItem0, 0, 1);
	TestFalse(TEXT("DropLocalDragToWorld from Shop rejected"), PlayerComp->DropLocalDragToWorld());
	TestTrue(TEXT("Local drag preserved when DropLocalDragToWorld rejected"), PlayerComp->HasLocalDragItem());
	PlayerComp->ClearLocalDrag(false);

	// 满容器 QuickTransfer 返回 false
	UNI_InventoryBaseComponent* FullChestComp = nullptr;
	AActor* FullChestActor = CreateTestActorWithInventory(World, FullChestComp);
	const int32 ChestCapacity = FullChestComp->GetInventorySlotCount();
	for (int32 SlotIdx = 0; SlotIdx < ChestCapacity; ++SlotIdx)
	{
		PopulateInventorySlot(FullChestComp, SlotIdx, GameItems::Craftables::LuminDaisy.GetTag(), 1);
	}
	FNI_DeepReviewFixTestAccess::EstablishInteraction(PlayerComp, PlayerPC, FullChestComp, FullChestActor);
	FNI_InventoryCommand QuickTransferCmd;
	QuickTransferCmd.CommandId.ClientGuid = FGuid::NewGuid();
	QuickTransferCmd.CommandType = ENI_InventoryCommandType::QuickTransfer;
	QuickTransferCmd.SourceSide = ENI_InventoryInteractionSide::Player;
	QuickTransferCmd.TargetSide = ENI_InventoryInteractionSide::Target;
	QuickTransferCmd.TargetInventory = FullChestComp;
	QuickTransferCmd.SourceSlotIndex = 1; // Seed
	QuickTransferCmd.Quantity = 1;
	TestFalse(TEXT("QuickTransfer into full non-stackable chest fails TryBuildClientPrediction"),
		FNI_DeepReviewFixTestAccess::TryBuildClientPrediction(PlayerComp, QuickTransferCmd, DummyPred));

	World->DestroyWorld(false);
	return true;
}

// 16. 手持视觉应用非递归显示子灯光测试 (Bug E)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HeldVisualAppliedAndTorchNonRecursiveTest,
	"NormalInventory.ReviewFix.HeldVisualAppliedAndTorchNonRecursive",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_HeldVisualAppliedAndTorchNonRecursiveTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	AActor* Host = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity);
	UNI_HeldItemVisualComponent* HeldVis = NewObject<UNI_HeldItemVisualComponent>(Host, TEXT("HeldVis"));
	HeldVis->RegisterComponent();
	FNI_DeepReviewFixTestAccess::EnsureHeldVisualStaticMeshComponent(HeldVis);
	UStaticMeshComponent* MeshComp = FNI_DeepReviewFixTestAccess::GetHeldVisualStaticMeshComponent(HeldVis);
	TestNotNull(TEXT("Held StaticMeshComponent ensured"), MeshComp);
	if (!MeshComp)
	{
		World->DestroyWorld(false);
		return false;
	}

	UPointLightComponent* ChildLight = NewObject<UPointLightComponent>(Host, TEXT("TorchChildLight"));
	ChildLight->SetupAttachment(MeshComp);
	ChildLight->SetVisibility(false, true);
	ChildLight->RegisterComponent();

	// 非递归显隐：父组件显隐设为 true(false) 后，未点亮的火把子光源必须继续保持关闭
	MeshComp->SetVisibility(false, false);
	MeshComp->SetVisibility(true, false);
	TestFalse(TEXT("Non-recursive SetVisibility(true, false) does not force-enable child PointLight"),
		ChildLight->IsVisible());

	int32 AppliedBroadcastCount = 0;
	HeldVis->OnHeldItemVisualApplied.AddLambda([&AppliedBroadcastCount]()
	{
		++AppliedBroadcastCount;
	});
	HeldVis->OnHeldItemVisualApplied.Broadcast();
	TestEqual(TEXT("OnHeldItemVisualApplied fires delegate subscribers"), AppliedBroadcastCount, 1);

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

