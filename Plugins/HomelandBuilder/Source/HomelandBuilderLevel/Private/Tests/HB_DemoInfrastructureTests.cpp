// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Utils/HB_DemoTags.h"
#include "Framework/HB_DemoStatefulAdapter.h"
#include "Actors/HB_DemoSignboardActor.h"
#include "Actors/HB_DemoStatefulGadgetActor.h"
#include "Engine/World.h"
#include "Serialization/MemoryWriter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_DemoTagsAndAdapterTest,
	"HomelandBuilder.Demo.Infrastructure.TagsAndAdapter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_DemoTagsAndAdapterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Verify GameplayTag registration integrity
	TestTrue(TEXT("Tools::WateringCan tag is valid"), HB_DemoTags::Tools::WateringCan.GetTag().IsValid());
	TestTrue(TEXT("Tools::GoldenWateringCan tag is valid"), HB_DemoTags::Tools::GoldenWateringCan.GetTag().IsValid());
	TestTrue(TEXT("Seed::Carrot tag is valid"), HB_DemoTags::Seed::Carrot.GetTag().IsValid());
	TestTrue(TEXT("Fertilizer::Speed tag is valid"), HB_DemoTags::Fertilizer::Speed.GetTag().IsValid());
	TestTrue(TEXT("Fertilizer::Quality tag is valid"), HB_DemoTags::Fertilizer::Quality.GetTag().IsValid());
	TestTrue(TEXT("Fertilizer::WaterRetention tag is valid"), HB_DemoTags::Fertilizer::WaterRetention.GetTag().IsValid());
	TestTrue(TEXT("Build::Floor tag is valid"), HB_DemoTags::Build::Floor.GetTag().IsValid());
	TestTrue(TEXT("Mat::Wood tag is valid"), HB_DemoTags::Mat::Wood.GetTag().IsValid());
	TestTrue(TEXT("Template::Type::Shop tag is valid"), HB_DemoTags::Template::Type::Shop.GetTag().IsValid());

	// 2. Adapter in-memory state testing
	TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Create();
	TestNotNull(TEXT("Adapter created"), Adapter.Get());

	// Money operations
	Adapter->SetPlayerMoney(100);
	TestEqual(TEXT("GetPlayerMoney is 100"), Adapter->GetPlayerMoney(nullptr), 100);

	Adapter->AddPlayerMoney(50);
	TestEqual(TEXT("AddPlayerMoney gives 150"), Adapter->GetPlayerMoney(nullptr), 150);

	const bool bSpent = Adapter->SpendPlayerMoney(60);
	TestTrue(TEXT("SpendPlayerMoney succeeded"), bSpent);
	TestEqual(TEXT("Remaining money is 90"), Adapter->GetPlayerMoney(nullptr), 90);

	const bool bOverspent = Adapter->SpendPlayerMoney(200);
	TestFalse(TEXT("Overspending rejected"), bOverspent);
	TestEqual(TEXT("Money unchanged after failed spend"), Adapter->GetPlayerMoney(nullptr), 90);

	// Item operations
	Adapter->ClearAllItems();
	TestEqual(TEXT("ItemCounts empty after clear"), Adapter->GetAllItemCounts().Num(), 0);

	Adapter->SetItemCount(HB_DemoTags::Mat::Wood, 20);
	TestEqual(TEXT("Wood count is 20"), Adapter->GetItemCount(HB_DemoTags::Mat::Wood), 20);
	TestTrue(TEXT("HasItem 15 Wood"), Adapter->HasItem(nullptr, HB_DemoTags::Mat::Wood, 15));
	TestFalse(TEXT("HasItem 25 Wood is false"), Adapter->HasItem(nullptr, HB_DemoTags::Mat::Wood, 25));

	const bool bConsumed = Adapter->ConsumeItem(nullptr, HB_DemoTags::Mat::Wood, 5);
	TestTrue(TEXT("ConsumeItem succeeded"), bConsumed);
	TestEqual(TEXT("Wood count is 15"), Adapter->GetItemCount(HB_DemoTags::Mat::Wood), 15);

	// Capacity simulation
	Adapter->SetSimulateInventoryFull(true);
	TestFalse(TEXT("GrantItem rejected when simulate full"), Adapter->GrantItem(nullptr, HB_DemoTags::Mat::Wood, 5));
	TestEqual(TEXT("GrantItemCount is 0 when simulate full"), Adapter->GrantItemCount(nullptr, HB_DemoTags::Mat::Wood, 5), 0);

	TMap<FGameplayTag, int32> TestItems;
	TestItems.Add(HB_DemoTags::Mat::Stone.GetTag(), 5);
	TestFalse(TEXT("CanAddItems rejected when simulate full"), Adapter->CanAddItems(nullptr, TestItems));

	Adapter->SetSimulateInventoryFull(false);
	Adapter->SetSimulateRestrictedCapacity(true, 2);
	const int32 Granted = Adapter->GrantItemCount(nullptr, HB_DemoTags::Mat::Stone, 10);
	TestEqual(TEXT("GrantItemCount clamped to restricted capacity 2"), Granted, 2);

	// Fertilizer resolution
	FGameplayTag ResolvedType;
	int32 Duration = 0;
	const bool bFertilizerOk = Adapter->ResolveFertilizerItem(nullptr, HB_DemoTags::Fertilizer::Item::Speed, ResolvedType, Duration);
	TestTrue(TEXT("ResolveFertilizerItem succeeded"), bFertilizerOk);
	TestEqual(TEXT("Resolved fertilizer type matches"), ResolvedType, HB_DemoTags::Fertilizer::Speed.GetTag());
	TestEqual(TEXT("Fertilizer duration is 3 days"), Duration, 3);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_DemoGadgetSerializationTest,
	"HomelandBuilder.Demo.Infrastructure.GadgetSerialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_DemoGadgetSerializationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("Created test world"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	AHB_DemoStatefulGadgetActor* Gadget = World->SpawnActor<AHB_DemoStatefulGadgetActor>(SpawnParams);
	TestNotNull(TEXT("Spawned Gadget"), Gadget);

	if (Gadget)
	{
		TestEqual(TEXT("Initial Counter is 0"), Gadget->GetCounter(), (uint8)0);

		// Pack a custom counter value
		const uint8 NewCounterValue = 7;
		TArray<uint8> TestBytes;
		FMemoryWriter Writer(TestBytes);
		Writer << const_cast<uint8&>(NewCounterValue);

		// Deliver via OnRuntimeStateChanged
		Gadget->OnRuntimeStateChanged_Implementation(TestBytes);
		TestEqual(TEXT("Counter updated to 7"), Gadget->GetCounter(), (uint8)7);

		// Test save state capture
		const TArray<uint8> CapturedBytes = Gadget->CaptureRuntimeStateForSave_Implementation();
		TestTrue(TEXT("Captured bytes not empty"), CapturedBytes.Num() >= (int32)sizeof(uint8));
		if (CapturedBytes.Num() >= (int32)sizeof(uint8))
		{
			TestEqual(TEXT("Captured counter matches 7"), CapturedBytes[0], (uint8)7);
		}

		// Interaction prompt verification
		FText Prompt;
		const bool bCanInteract = Gadget->CanInteractWithTarget(nullptr, FGameplayTag(), Prompt);
		TestTrue(TEXT("CanInteractWithTarget is true"), bCanInteract);
		TestFalse(TEXT("Prompt text is not empty"), Prompt.IsEmpty());

		Gadget->Destroy();
	}

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_DemoGadgetSerializationStressTest,
	"HomelandBuilder.Demo.Infrastructure.GadgetSerializationStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_DemoGadgetSerializationStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("Created test world"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	AHB_DemoStatefulGadgetActor* Gadget = World->SpawnActor<AHB_DemoStatefulGadgetActor>(SpawnParams);
	TestNotNull(TEXT("Spawned Gadget for stress testing"), Gadget);

	if (Gadget)
	{
		// 1. Boundary: 0 bytes payload (empty array)
		Gadget->SetCounter(42);
		TArray<uint8> EmptyBytes;
		Gadget->OnRuntimeStateChanged_Implementation(EmptyBytes);
		TestEqual(TEXT("Counter unchanged on 0 bytes payload"), Gadget->GetCounter(), (uint8)42);

		// 2. Boundary: 1 byte payload
		TArray<uint8> OneByte;
		OneByte.Add(123);
		Gadget->OnRuntimeStateChanged_Implementation(OneByte);
		TestEqual(TEXT("Counter set to 123 on 1 byte payload"), Gadget->GetCounter(), (uint8)123);

		// 3. Boundary: multi-byte payloads (64 bytes)
		TArray<uint8> MultiBytes;
		MultiBytes.Add(77);
		for (int32 i = 1; i < 64; ++i) MultiBytes.Add((uint8)(i * 3));
		Gadget->OnRuntimeStateChanged_Implementation(MultiBytes);
		TestEqual(TEXT("Counter set to first byte 77 on multi-byte payload"), Gadget->GetCounter(), (uint8)77);

		// 4. Boundary: Rapid state transitions (all 256 uint8 values)
		bool bRapidTransitionsOk = true;
		for (int32 i = 0; i <= 255; ++i)
		{
			TArray<uint8> StepBytes;
			StepBytes.Add((uint8)i);
			Gadget->OnRuntimeStateChanged_Implementation(StepBytes);
			if (Gadget->GetCounter() != (uint8)i)
			{
				bRapidTransitionsOk = false;
				break;
			}
		}
		TestTrue(TEXT("Rapid state transitions for all 256 uint8 values succeeded"), bRapidTransitionsOk);

		// 5. Wrap-around behavior
		Gadget->SetCounter(255);
		const uint8 NextCounter = (uint8)(Gadget->GetCounter() + 1);
		TestEqual(TEXT("Counter wrap-around 255+1 == 0"), NextCounter, (uint8)0);

		// 6. Save state capture round-trip
		Gadget->SetCounter(199);
		const TArray<uint8> Saved = Gadget->CaptureRuntimeStateForSave_Implementation();
		TestTrue(TEXT("Saved state has at least 1 byte"), Saved.Num() >= 1);
		if (Saved.Num() >= 1)
		{
			TestEqual(TEXT("Saved state byte matches counter"), Saved[0], (uint8)199);
		}

		// 7. OnPlacedFromLayout_Implementation
		TArray<uint8> LayoutBytes;
		LayoutBytes.Add(88);
		Gadget->OnPlacedFromLayout_Implementation(FGuid::NewGuid(), 0, LayoutBytes);
		TestEqual(TEXT("Counter initialized from layout bytes"), Gadget->GetCounter(), (uint8)88);

		// 8. ExecuteInteraction null safety
		FText PromptText;
		TestTrue(TEXT("CanInteractWithTarget without PC returns true"), Gadget->CanInteractWithTarget(nullptr, FGameplayTag(), PromptText));
		Gadget->ExecuteInteraction(nullptr, FGameplayTag());

		Gadget->Destroy();
	}

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_DemoAdapterStressTest,
	"HomelandBuilder.Demo.Infrastructure.AdapterStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_DemoAdapterStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Create();
	TestNotNull(TEXT("Adapter created"), Adapter.Get());
	if (!Adapter) return false;

	// ==========================================
	// 1. Inventory Full Simulation Stress
	// ==========================================
	Adapter->ClearAllItems();
	Adapter->SetSimulateInventoryFull(true);

	TMap<FGameplayTag, int32> AddBatch;
	AddBatch.Add(HB_DemoTags::Mat::Wood.GetTag(), 5);

	TestFalse(TEXT("CanAddItems rejected when full"), Adapter->CanAddItems(nullptr, AddBatch));
	TestFalse(TEXT("AddItems rejected when full"), Adapter->AddItems(nullptr, AddBatch));
	TestEqual(TEXT("Wood count remains 0 after rejected AddItems"), Adapter->GetItemCount(HB_DemoTags::Mat::Wood), 0);

	TestFalse(TEXT("GrantItem rejected when full"), Adapter->GrantItem(nullptr, HB_DemoTags::Mat::Wood, 5));
	TestEqual(TEXT("Wood count remains 0 after rejected GrantItem"), Adapter->GetItemCount(HB_DemoTags::Mat::Wood), 0);

	TestEqual(TEXT("GrantItemCount returns 0 when full"), Adapter->GrantItemCount(nullptr, HB_DemoTags::Mat::Wood, 5), 0);
	TestEqual(TEXT("Wood count remains 0 after GrantItemCount"), Adapter->GetItemCount(HB_DemoTags::Mat::Wood), 0);

	TArray<FHB_InventoryResourceRequirement> ReqList;
	FHB_InventoryResourceRequirement Req;
	Req.ItemTag = HB_DemoTags::Mat::Wood.GetTag();
	Req.Count = 10;
	ReqList.Add(Req);
	TestFalse(TEXT("RefundTemplateResources rejected when full"), Adapter->RefundTemplateResources(nullptr, ReqList, 100, 1.0f));

	Adapter->SetSimulateInventoryFull(false);

	// ==========================================
	// 2. Restricted Capacity Simulation Stress
	// ==========================================
	// Requirement: max 2 distinct item slots allowed. Adding a 3rd distinct item must fail safely.
	Adapter->ClearAllItems();
	Adapter->SetSimulateRestrictedCapacity(true, 2);

	const bool bAddedWood = Adapter->GrantItem(nullptr, HB_DemoTags::Mat::Wood, 1);
	TestTrue(TEXT("Added 1st distinct item (Wood)"), bAddedWood);

	const bool bAddedStone = Adapter->GrantItem(nullptr, HB_DemoTags::Mat::Stone, 1);
	TestTrue(TEXT("Added 2nd distinct item (Stone)"), bAddedStone);

	const bool bGranted3rdSlot = Adapter->GrantItem(nullptr, HB_DemoTags::Seed::Carrot, 1);
	TestFalse(TEXT("Adding 3rd distinct item slot (Carrot) is rejected safely"), bGranted3rdSlot);
	TestEqual(TEXT("Distinct slot count strictly remains 2"), Adapter->GetAllItemCounts().Num(), 2);

	// Partial pickup clamping & slot rejection via GrantItemCount
	const int32 RejectedCount = Adapter->GrantItemCount(nullptr, HB_DemoTags::Seed::Carrot, 5);
	TestEqual(TEXT("GrantItemCount for 3rd distinct slot (Carrot) returns 0"), RejectedCount, 0);
	TestEqual(TEXT("Distinct slot count strictly remains 2 after rejected GrantItemCount"), Adapter->GetAllItemCounts().Num(), 2);

	const int32 ClampedExisting = Adapter->GrantItemCount(nullptr, HB_DemoTags::Mat::Stone, 10);
	TestEqual(TEXT("GrantItemCount on existing slot clamped to RestrictedCapacityMaxSlots (2)"), ClampedExisting, 2);
	TestEqual(TEXT("Stone count updated to 1 + 2 = 3"), Adapter->GetItemCount(HB_DemoTags::Mat::Stone), 3);
	TestEqual(TEXT("Distinct slot count strictly remains 2 after clamping"), Adapter->GetAllItemCounts().Num(), 2);

	// Batch addition rejected when new distinct items exceed capacity
	TMap<FGameplayTag, int32> BatchThree;
	BatchThree.Add(HB_DemoTags::Mat::Wood.GetTag(), 1);
	BatchThree.Add(HB_DemoTags::Mat::Stone.GetTag(), 1);
	BatchThree.Add(HB_DemoTags::Seed::Carrot.GetTag(), 1);
	TestFalse(TEXT("CanAddItems with total distinct slots > restricted capacity is rejected"), Adapter->CanAddItems(nullptr, BatchThree));

	// Zero-count purging verification via ConsumeItem
	const bool bConsumedAllWood = Adapter->ConsumeItem(nullptr, HB_DemoTags::Mat::Wood, 1);
	TestTrue(TEXT("ConsumeItem consumed all Wood"), bConsumedAllWood);
	TestFalse(TEXT("Wood key completely purged from ItemCounts upon reaching 0"), Adapter->GetAllItemCounts().Contains(HB_DemoTags::Mat::Wood));
	TestEqual(TEXT("Distinct slot count reduced to 1 after Wood purged"), Adapter->GetAllItemCounts().Num(), 1);

	// Adding Carrot now succeeds because a distinct slot was freed
	const bool bCarrotAddedAfterPurge = Adapter->GrantItem(nullptr, HB_DemoTags::Seed::Carrot, 1);
	TestTrue(TEXT("Adding Carrot succeeds after Wood slot purged"), bCarrotAddedAfterPurge);
	TestEqual(TEXT("Distinct slot count restored to 2"), Adapter->GetAllItemCounts().Num(), 2);

	// Zero-count purging verification via SetItemCount
	Adapter->SetItemCount(HB_DemoTags::Mat::Stone, 0);
	TestFalse(TEXT("Stone key completely purged via SetItemCount(0)"), Adapter->GetAllItemCounts().Contains(HB_DemoTags::Mat::Stone));
	TestEqual(TEXT("Distinct slot count reduced to 1 after SetItemCount(0)"), Adapter->GetAllItemCounts().Num(), 1);

	Adapter->SetItemCount(HB_DemoTags::Seed::Carrot, -10);
	TestFalse(TEXT("Carrot key completely purged via SetItemCount(-10)"), Adapter->GetAllItemCounts().Contains(HB_DemoTags::Seed::Carrot));
	TestEqual(TEXT("ItemCounts empty after all keys purged"), Adapter->GetAllItemCounts().Num(), 0);

	// Empirical Check: ConsumeTemplateResources zero-count key purge behavior
	Adapter->SetItemCount(HB_DemoTags::Mat::Wood, 5);
	Adapter->SetItemCount(HB_DemoTags::Mat::Stone, 5);
	TArray<FHB_InventoryResourceRequirement> TplReqs;
	FHB_InventoryResourceRequirement ReqWood;
	ReqWood.ItemTag = HB_DemoTags::Mat::Wood.GetTag();
	ReqWood.Count = 5;
	TplReqs.Add(ReqWood);
	const bool bConsumedTpl = Adapter->ConsumeTemplateResources(nullptr, TplReqs, 0);
	TestTrue(TEXT("ConsumeTemplateResources succeeded"), bConsumedTpl);
	TestEqual(TEXT("Wood count is 0 after template consume"), Adapter->GetItemCount(HB_DemoTags::Mat::Wood), 0);
	const bool bWoodKeyPurgedInTemplate = !Adapter->GetAllItemCounts().Contains(HB_DemoTags::Mat::Wood);
	TestTrue(TEXT("ConsumeTemplateResources purges zero-count key from ItemCounts"), bWoodKeyPurgedInTemplate);

	Adapter->SetSimulateRestrictedCapacity(false);

	// ==========================================
	// 3. Money Boundaries Stress
	// ==========================================
	Adapter->SetPlayerMoney(0);
	TestEqual(TEXT("PlayerMoney is 0"), Adapter->GetPlayerMoney(nullptr), 0);
	TestFalse(TEXT("SpendPlayerMoney 1 fails at 0 money"), Adapter->SpendPlayerMoney(1));
	TestTrue(TEXT("SpendPlayerMoney 0 succeeds at 0 money"), Adapter->SpendPlayerMoney(0));
	TestEqual(TEXT("PlayerMoney remains 0"), Adapter->GetPlayerMoney(nullptr), 0);

	const int32 MoneyBeforeNegativeSpend = Adapter->GetPlayerMoney(nullptr);
	const bool bNegSpend = Adapter->SpendPlayerMoney(-50);
	TestEqual(TEXT("Money does not increase or change on negative spend"), Adapter->GetPlayerMoney(nullptr), MoneyBeforeNegativeSpend);
	if (bNegSpend)
	{
		AddInfo(TEXT("SpendPlayerMoney(-50) returned true (no-op guard Amount <= 0), money unchanged."));
	}

	Adapter->SetPlayerMoney(-100);
	TestEqual(TEXT("SetPlayerMoney(-100) clamped to 0"), Adapter->GetPlayerMoney(nullptr), 0);
	Adapter->AddPlayerMoney(-50);
	TestEqual(TEXT("AddPlayerMoney(-50) clamped to 0"), Adapter->GetPlayerMoney(nullptr), 0);

	Adapter->SetPlayerMoney(99999);
	TestEqual(TEXT("PlayerMoney set to 99999"), Adapter->GetPlayerMoney(nullptr), 99999);
	TestTrue(TEXT("SpendPlayerMoney 99999 succeeds"), Adapter->SpendPlayerMoney(99999));
	TestEqual(TEXT("PlayerMoney is 0 after spending 99999"), Adapter->GetPlayerMoney(nullptr), 0);

	// ==========================================
	// 4. Fertilizer Resolution Stress
	// ==========================================
	FGameplayTag ResolvedTag;
	int32 Duration = 0;

	TestTrue(TEXT("Fertilizer Item::Speed resolves"), Adapter->ResolveFertilizerItem(nullptr, HB_DemoTags::Fertilizer::Item::Speed, ResolvedTag, Duration));
	TestEqual(TEXT("Fertilizer Speed tag matches"), ResolvedTag, HB_DemoTags::Fertilizer::Speed.GetTag());
	TestEqual(TEXT("Fertilizer Speed duration is 3 days"), Duration, 3);

	TestTrue(TEXT("Fertilizer Item::Yield resolves"), Adapter->ResolveFertilizerItem(nullptr, HB_DemoTags::Fertilizer::Item::Yield, ResolvedTag, Duration));
	TestEqual(TEXT("Fertilizer Yield tag matches"), ResolvedTag, HB_DemoTags::Fertilizer::Yield.GetTag());
	TestEqual(TEXT("Fertilizer Yield duration is 3 days"), Duration, 3);

	TestTrue(TEXT("Fertilizer Item::Luck resolves"), Adapter->ResolveFertilizerItem(nullptr, HB_DemoTags::Fertilizer::Item::Luck, ResolvedTag, Duration));
	TestEqual(TEXT("Fertilizer Luck tag matches"), ResolvedTag, HB_DemoTags::Fertilizer::Luck.GetTag());
	TestEqual(TEXT("Fertilizer Luck duration is 3 days"), Duration, 3);

	TestTrue(TEXT("Fertilizer Speed rule tag resolves"), Adapter->ResolveFertilizerItem(nullptr, HB_DemoTags::Fertilizer::Speed, ResolvedTag, Duration));
	TestEqual(TEXT("Fertilizer Speed rule tag duration is 3 days"), Duration, 3);

	TestTrue(TEXT("Fertilizer Yield rule tag resolves"), Adapter->ResolveFertilizerItem(nullptr, HB_DemoTags::Fertilizer::Yield, ResolvedTag, Duration));
	TestEqual(TEXT("Fertilizer Yield rule tag duration is 3 days"), Duration, 3);

	TestTrue(TEXT("Fertilizer Luck rule tag resolves"), Adapter->ResolveFertilizerItem(nullptr, HB_DemoTags::Fertilizer::Luck, ResolvedTag, Duration));
	TestEqual(TEXT("Fertilizer Luck rule tag duration is 3 days"), Duration, 3);

	FGameplayTag QualityResolvedTag;
	int32 QualityDuration = 0;
	TestTrue(TEXT("Fertilizer Item::Quality resolves"), Adapter->ResolveFertilizerItem(nullptr, HB_DemoTags::Fertilizer::Item::Quality, QualityResolvedTag, QualityDuration));
	TestEqual(TEXT("Fertilizer Quality tag matches"), QualityResolvedTag, HB_DemoTags::Fertilizer::Quality.GetTag());
	TestEqual(TEXT("Fertilizer Quality duration is 3 days"), QualityDuration, 3);

	TestTrue(TEXT("Fertilizer Quality rule tag resolves"), Adapter->ResolveFertilizerItem(nullptr, HB_DemoTags::Fertilizer::Quality, QualityResolvedTag, QualityDuration));
	TestEqual(TEXT("Fertilizer Quality rule tag duration is 3 days"), QualityDuration, 3);

	FGameplayTag WaterRetentionResolvedTag;
	int32 WaterRetentionDuration = 0;
	TestTrue(TEXT("Fertilizer Item::WaterRetention resolves"), Adapter->ResolveFertilizerItem(nullptr, HB_DemoTags::Fertilizer::Item::WaterRetention, WaterRetentionResolvedTag, WaterRetentionDuration));
	TestEqual(TEXT("Fertilizer WaterRetention tag matches"), WaterRetentionResolvedTag, HB_DemoTags::Fertilizer::WaterRetention.GetTag());
	TestEqual(TEXT("Fertilizer WaterRetention duration is 3 days"), WaterRetentionDuration, 3);

	TestTrue(TEXT("Fertilizer WaterRetention rule tag resolves"), Adapter->ResolveFertilizerItem(nullptr, HB_DemoTags::Fertilizer::WaterRetention, WaterRetentionResolvedTag, WaterRetentionDuration));
	TestEqual(TEXT("Fertilizer WaterRetention rule tag duration is 3 days"), WaterRetentionDuration, 3);

	// Negative tests: non-fertilizer item and empty tag fail to resolve
	FGameplayTag NonFertilizerTag;
	int32 NonFertilizerDuration = 0;
	TestFalse(TEXT("Wood item tag fails to resolve as fertilizer"), Adapter->ResolveFertilizerItem(nullptr, HB_DemoTags::Mat::Wood, NonFertilizerTag, NonFertilizerDuration));
	TestFalse(TEXT("Empty tag fails to resolve as fertilizer"), Adapter->ResolveFertilizerItem(nullptr, FGameplayTag(), NonFertilizerTag, NonFertilizerDuration));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
