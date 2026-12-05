// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/HBT_TemplateParcelActor.h"
#include "Components/HBT_OrderReplicationComponent.h"
#include "Data/HBT_TemplateAssetDefinition.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Ports/IHB_InventoryAdapter.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HBT_TemplateAuthorityService.h"
#include "Subsystems/HBT_TemplateParcelRegistry.h"
#include "Subsystems/HBT_TemplateRegistry.h"
#include "Tests/HB_TestScaffolding.h"
#include "Types/HB_ParcelTypes.h"
#include "Types/HB_Tags.h"
#include "Types/HBT_TemplateTypes.h"

namespace HBT_AuthorityTransactionTests
{
	class FMockFullRefundInventoryAdapter final : public IHB_InventoryAdapter
	{
	public:
		int32 Money = 0;
		int32 RefundItemCount = 1;
		bool bRejectRefund = true;
		TMap<FGameplayTag, int32> Items;
		FSimpleMulticastDelegate OnInventoryChanged;
		FSimpleMulticastDelegate OnMoneyChanged;

		virtual bool HasItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity) const override
		{
			if (!PC || !ItemTag.IsValid() || Quantity <= 0) return false;
			const int32* Found = Items.Find(ItemTag);
			return Found && *Found >= Quantity;
		}

		virtual bool ConsumeItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity) override
		{
			if (!HasItem(PC, ItemTag, Quantity)) return false;
			int32& Count = Items.FindOrAdd(ItemTag);
			Count -= Quantity;
			if (Count <= 0) Items.Remove(ItemTag);
			OnInventoryChanged.Broadcast();
			return true;
		}

		virtual bool GrantItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity) override
		{
			if (!PC || !ItemTag.IsValid() || Quantity <= 0 || bRejectRefund) return false;
			Items.FindOrAdd(ItemTag) += Quantity;
			OnInventoryChanged.Broadcast();
			return true;
		}

		virtual bool CanAddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& InItems) const override
		{
			if (!PC) return false;
			if (InItems.Num() == 0) return true;
			return !bRejectRefund;
		}

		virtual bool AddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& InItems) override
		{
			if (!CanAddItems(PC, InItems)) return false;
			for (const TPair<FGameplayTag, int32>& Pair : InItems)
			{
				if (Pair.Key.IsValid() && Pair.Value > 0) Items.FindOrAdd(Pair.Key) += Pair.Value;
			}
			OnInventoryChanged.Broadcast();
			return true;
		}

		virtual bool CanAffordBuildingPlacement(
			APlayerController* PC,
			const FPrimaryAssetId& AssetId,
			const FGameplayTag& ItemTag) const override
		{
			return CanAffordBuildingPlacementCount(PC, AssetId, ItemTag, 1);
		}

		virtual void OnBuildingPlacementCommitted(
			APlayerController* PC,
			const FPrimaryAssetId& AssetId,
			const FGameplayTag& ItemTag) override
		{
			(void)AssetId;
			if (ItemTag.IsValid()) ConsumeItem(PC, ItemTag, 1);
		}

		virtual void OnBuildingRemovalCommitted(
			APlayerController* PC,
			const FPrimaryAssetId& AssetId,
			const FGameplayTag& ItemTag) override
		{
			(void)AssetId;
			if (ItemTag.IsValid()) GrantItem(PC, ItemTag, 1);
		}

		virtual TArray<FHB_InventoryBackpackEntry> EnumerateOwnedBuildingAssets(APlayerController* PC) const override
		{
			(void)PC;
			return {};
		}

		virtual bool HasTemplateResources(
			APlayerController* PC,
			const TArray<FHB_InventoryResourceRequirement>& Requirements,
			int32 InMoney) const override
		{
			if (!PC || Money < InMoney) return false;
			for (const FHB_InventoryResourceRequirement& Req : Requirements)
			{
				if (Req.ItemTag.IsValid() && Req.Count > 0 && !HasItem(PC, Req.ItemTag, Req.Count)) return false;
			}
			return true;
		}

		virtual bool ConsumeTemplateResources(
			APlayerController* PC,
			const TArray<FHB_InventoryResourceRequirement>& Requirements,
			int32 InMoney) override
		{
			if (!HasTemplateResources(PC, Requirements, InMoney)) return false;
			Money -= InMoney;
			for (const FHB_InventoryResourceRequirement& Req : Requirements)
			{
				if (Req.ItemTag.IsValid() && Req.Count > 0) ConsumeItem(PC, Req.ItemTag, Req.Count);
			}
			if (InMoney > 0) OnMoneyChanged.Broadcast();
			return true;
		}

		virtual int32 GetPlayerMoney(APlayerController* PC) const override
		{
			return PC ? Money : 0;
		}

		virtual bool CanAffordBuildingPlacementCount(
			APlayerController* PC,
			const FPrimaryAssetId& AssetId,
			const FGameplayTag& ItemTag,
			int32 Quantity) const override
		{
			(void)AssetId;
			if (!PC) return false;
			if (!ItemTag.IsValid() || Quantity <= 0) return true;
			return HasItem(PC, ItemTag, Quantity);
		}

		virtual FDelegateHandle BindOnInventoryChanged(APlayerController* PC, const FSimpleDelegate& Callback) override
		{
			(void)PC;
			return OnInventoryChanged.Add(Callback);
		}

		virtual void UnbindOnInventoryChanged(APlayerController* PC, FDelegateHandle Handle) override
		{
			(void)PC;
			OnInventoryChanged.Remove(Handle);
		}

		virtual FDelegateHandle BindOnMoneyChanged(APlayerController* PC, const FSimpleDelegate& Callback) override
		{
			(void)PC;
			return OnMoneyChanged.Add(Callback);
		}

		virtual void UnbindOnMoneyChanged(APlayerController* PC, FDelegateHandle Handle) override
		{
			(void)PC;
			OnMoneyChanged.Remove(Handle);
		}

		virtual bool RefundTemplateResources(
			APlayerController* PC,
			const TArray<FHB_InventoryResourceRequirement>& Requirements,
			int32 InMoney,
			float RefundRatio) override
		{
			if (!PC || bRejectRefund) return false;
			const float ClampedRatio = FMath::Clamp(RefundRatio, 0.f, 1.f);
			Money += FMath::FloorToInt(InMoney * ClampedRatio);
			for (const FHB_InventoryResourceRequirement& Req : Requirements)
			{
				RefundItemCount += FMath::FloorToInt(Req.Count * ClampedRatio);
			}
			return true;
		}
	};

	static UWorld* CreateTestWorld(UGameInstance*& OutGameInstance)
	{
		OutGameInstance = NewObject<UGameInstance>(GEngine);
		if (!OutGameInstance) return nullptr;
		OutGameInstance->InitializeStandalone(TEXT("HBTAuthorityTransactionWorld"));
		return OutGameInstance->GetWorld();
	}

	static void DestroyTestWorld(UGameInstance* GameInstance)
	{
		if (GameInstance) GameInstance->Shutdown();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBT_CancelOrderRefundFailureKeepsOrderTest,
	"HomelandBuilder.Template.Authority.CancelRefundFailureKeepsOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBT_CancelOrderRefundFailureKeepsOrderTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = nullptr;
	UWorld* World = HBT_AuthorityTransactionTests::CreateTestWorld(GameInstance);
	if (!TestNotNull(TEXT("World"), World))
	{
		HBT_AuthorityTransactionTests::DestroyTestWorld(GameInstance);
		return false;
	}

	TSharedRef<HBT_AuthorityTransactionTests::FMockFullRefundInventoryAdapter> MockAdapter =
		MakeShared<HBT_AuthorityTransactionTests::FMockFullRefundInventoryAdapter>();
	MockAdapter->Money = 0;
	MockAdapter->RefundItemCount = 1;
	MockAdapter->bRejectRefund = true;
	FHB_ScopedInventoryAdapter ScopedAdapter(MockAdapter, World);

	const FGameplayTag RefundTag = HB_Tags::Surface::Table;

	UHBT_TemplateRegistry* TemplateRegistry = GameInstance->GetSubsystem<UHBT_TemplateRegistry>();
	UHBT_TemplateAuthorityService* AuthorityService = World->GetSubsystem<UHBT_TemplateAuthorityService>();
	UHBT_TemplateParcelRegistry* ParcelRegistry = UHBT_TemplateParcelRegistry::Get(World);
	if (!TestNotNull(TEXT("TemplateRegistry"), TemplateRegistry) ||
		!TestNotNull(TEXT("AuthorityService"), AuthorityService) ||
		!TestNotNull(TEXT("ParcelRegistry"), ParcelRegistry))
	{
		HBT_AuthorityTransactionTests::DestroyTestWorld(GameInstance);
		return false;
	}

	UHBT_TemplateAssetDefinition* TemplateDef =
		NewObject<UHBT_TemplateAssetDefinition>(TemplateRegistry, TEXT("DA_HBTRefundFailureTemplate"));
	TemplateDef->PriceMoney = 100;
	TemplateDef->RefundRatio = 1.f;
	FHBT_ResourceRequirement Resource;
	Resource.ItemTag = RefundTag;
	Resource.Count = 1;
	TemplateDef->Resources.Add(Resource);

	const FPrimaryAssetId TemplateId(
		FName(TEXT("HBT_TemplateAssetDefinition")),
		FName(TEXT("DA_HBTRefundFailureTemplate")));
	TemplateRegistry->AssetIdToDefinition.Add(TemplateId, TemplateDef);

	APlayerController* PC = World->SpawnActor<APlayerController>();
	APawn* Pawn = World->SpawnActor<APawn>();
	if (PC && Pawn) PC->Possess(Pawn);

	const FParcelId ParcelId(FGuid::NewGuid());
	AHBT_TemplateParcelActor* Parcel = World->SpawnActor<AHBT_TemplateParcelActor>();
	FParcelDefinition ParcelDef;
	ParcelDef.ParcelId = ParcelId;
	Parcel->SetParcelDefinition(ParcelDef);
	ParcelRegistry->RegisterParcel(Parcel);

	UHBT_OrderReplicationComponent* OrderComp = Parcel->GetTemplateOrderReplicationComponent();
	if (!TestNotNull(TEXT("OrderComp"), OrderComp))
	{
		HBT_AuthorityTransactionTests::DestroyTestWorld(GameInstance);
		return false;
	}

	FHBT_TemplateOrder Order;
	Order.ParcelId = ParcelId;
	Order.TemplateAssetId = TemplateId;
	Order.State = EHBT_OrderState::Building;
	Order.DaysTotal = 2;
	Order.DaysRemaining = 2;
	TestTrue(TEXT("Seed active order"), OrderComp->ServerSetOrder(Order));

	const FHBT_TemplateResult CancelResult = AuthorityService->TryCancelOrder(ParcelId, PC);
	TestFalse(TEXT("Cancel fails when refund cannot fit"), CancelResult.bSuccess);
	TestTrue(TEXT("Order remains active after refund failure"), OrderComp->HasActiveOrder());
	TestEqual(TEXT("Order state unchanged"),
		static_cast<uint8>(OrderComp->GetOrder().State),
		static_cast<uint8>(EHBT_OrderState::Building));
	TestEqual(TEXT("Days remaining unchanged"), OrderComp->GetOrder().DaysRemaining, 2);
	TestEqual(TEXT("Money was not refunded on failed cancel"), MockAdapter->Money, 0);
	TestEqual(TEXT("No partial item refund was added"), MockAdapter->RefundItemCount, 1);

	HBT_AuthorityTransactionTests::DestroyTestWorld(GameInstance);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
