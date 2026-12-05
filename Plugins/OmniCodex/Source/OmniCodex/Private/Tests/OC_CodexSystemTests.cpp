// Copyright Cooker Project. All Rights Reserved.

#include "CoreTypes.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/AOC_CodexPreviewStage.h"
#include "AssetRegistry/AssetBundleData.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/OC_CodexNetworkComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneCaptureComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/OC_CodexEntryData.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Player.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableRenderAsset.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Logging/LogVerbosity.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "SaveGame/OC_CodexSaveGame.h"
#include "Settings/OC_ConfigDataAsset.h"
#include "Settings/OC_DeveloperSettings.h"
#include "Subsystems/OC_CodexSubsystem.h"
#include "Tests/OC_CodexTestTypes.h"
#include "Types/OC_CodexFragments.h"
#include "UI/OC_CodexEntryWidget.h"
#include "UI/OC_CodexListObject.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
#include "UObject/PrimaryAssetId.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Codex_Test_MockEntry, "Codex.Test.MockEntry");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Codex_Test_AuthorizedEntry, "Codex.Test.AuthorizedEntry");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Codex_Test_UnauthorizedEntry, "Codex.Test.UnauthorizedEntry");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Codex_Test_FirstAcquisitionEntry, "Codex.Test.FirstAcquisitionEntry");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Codex_Test_ManualEntry, "Codex.Test.ManualEntry");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Codex_Test_Category, "Codex.Test.Category");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Codex_Test_Category_SubA, "Codex.Test.Category.SubA");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Codex_Test_SortAlpha, "Codex.Test.Sort.Alpha");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Codex_Test_SortBeta, "Codex.Test.Sort.Beta");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Codex_Test_SortGamma, "Codex.Test.Sort.Gamma");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GameItems_Test_CodexItem, "GameItems.Test.CodexItem");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GameItems_Test_OutOfDomain, "GameItems.Test.OutOfDomain");

namespace OC_CodexTestsPrivate
{
	struct FTrackedSaveSlot
	{
		FString SlotName;
		int32 UserIndex = 0;
	};

	FString MakeUniqueTestSaveSlot(const TCHAR* Prefix = TEXT("OmniCodex_AutoTest"))
	{
		return FString::Printf(TEXT("%s_%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	}

	FOC_FeatureConfig MakeCleanTestConfig(const FString& IsolatedSaveSlot)
	{
		FOC_FeatureConfig Config;
		Config.Persistence.bEnableDiskPersistence = false;
		Config.Persistence.bAutoLoadOnInitialize = false;
		Config.Persistence.bEnableDebouncedAutoSave = false;
		Config.Persistence.DefaultSaveSlotName = IsolatedSaveSlot;
		Config.Persistence.DefaultSaveUserIndex = 0;
		return Config;
	}

	/**
	 * RAII 隔离测试夹具：
	 * - 构造前即注入禁自动加载与 GUID 隔离槽位的配置覆写，绝不触碰开发者真实存档 OmniCodexSaveSlot；
	 * - 析构按固定顺序清理 Subsystem 缓存、安全解绑测试 PC/LocalPlayer、关闭 GameInstance、销毁 World 与 WorldContext、重置运行时配置并删除测试槽位。
	 */
	struct FOC_ScopedCodexTestWorld
	{
		UGameInstance* GameInstance = nullptr;
		UWorld* World = nullptr;
		UOC_CodexSubsystem* CodexSubsystem = nullptr;
		FString IsolatedSaveSlot;
		TArray<TWeakObjectPtr<APlayerController>> SpawnedControllers;
		TArray<TWeakObjectPtr<ULocalPlayer>> CreatedLocalPlayers;
		TArray<FTrackedSaveSlot> TrackedSaveSlots;

		explicit FOC_ScopedCodexTestWorld(const FOC_FeatureConfig* OptionalInitialConfig = nullptr)
		{
			IsolatedSaveSlot = MakeUniqueTestSaveSlot();
			FOC_FeatureConfig InitialConfig = OptionalInitialConfig
				? *OptionalInitialConfig
				: MakeCleanTestConfig(IsolatedSaveSlot);

			InitialConfig.Persistence.bAutoLoadOnInitialize = false;
			if (InitialConfig.Persistence.DefaultSaveSlotName.IsEmpty()
				|| InitialConfig.Persistence.DefaultSaveSlotName == TEXT("OmniCodexSaveSlot"))
			{
				InitialConfig.Persistence.DefaultSaveSlotName = IsolatedSaveSlot;
			}
			TrackSaveSlotForCleanup(InitialConfig.Persistence.DefaultSaveSlotName, InitialConfig.Persistence.DefaultSaveUserIndex);
			UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(InitialConfig);

			if (!GEngine) return;

			GameInstance = NewObject<UGameInstance>(GEngine);
			if (!GameInstance) return;

			GameInstance->InitializeStandalone();
			World = GameInstance->GetWorld();
			CodexSubsystem = GameInstance->GetSubsystem<UOC_CodexSubsystem>();
			if (CodexSubsystem) CodexSubsystem->ResetForAutomationTest(true);
		}

		FOC_ScopedCodexTestWorld(const FOC_ScopedCodexTestWorld&) = delete;
		FOC_ScopedCodexTestWorld& operator=(const FOC_ScopedCodexTestWorld&) = delete;

		~FOC_ScopedCodexTestWorld()
		{
			if (CodexSubsystem) CodexSubsystem->ResetForAutomationTest(true);

			// APlayerController::SetPlayer(nullptr) 含 check(InPlayer != NULL)，直接安全断开双向指针避免断言崩溃
			for (const TWeakObjectPtr<APlayerController>& WeakPC : SpawnedControllers)
			{
				if (APlayerController* PC = WeakPC.Get())
				{
					if (PC->Player)
					{
						if (PC->Player->PlayerController == PC) PC->Player->PlayerController = nullptr;
						PC->Player = nullptr;
					}
				}
			}
			SpawnedControllers.Reset();

			// ULocalPlayer 为 UCLASS(Within=Engine)，析构前主动清引用并标脏，确保 GC 立即回收
			for (const TWeakObjectPtr<ULocalPlayer>& WeakLP : CreatedLocalPlayers)
			{
				if (ULocalPlayer* LP = WeakLP.Get())
				{
					LP->PlayerController = nullptr;
					LP->ViewportClient = nullptr;
					LP->MarkAsGarbage();
				}
			}
			CreatedLocalPlayers.Reset();

			if (GameInstance) GameInstance->Shutdown();

			if (World)
			{
				World->DestroyWorld(false);
				if (GEngine && GEngine->GetWorldContextFromWorld(World))
				{
					GEngine->DestroyWorldContext(World);
				}
			}

			CodexSubsystem = nullptr;
			World = nullptr;
			GameInstance = nullptr;

			UOC_DeveloperSettings::ClearRuntimeConfigOverride();

			for (const FTrackedSaveSlot& Slot : TrackedSaveSlots)
			{
				if (!Slot.SlotName.IsEmpty() && UGameplayStatics::DoesSaveGameExist(Slot.SlotName, Slot.UserIndex))
				{
					UGameplayStatics::DeleteGameInSlot(Slot.SlotName, Slot.UserIndex);
				}
			}
			TrackedSaveSlots.Reset();
		}

		bool IsValid() const
		{
			return GameInstance != nullptr && World != nullptr && CodexSubsystem != nullptr;
		}

		void TrackSaveSlotForCleanup(const FString& SlotName, const int32 UserIndex = 0)
		{
			if (SlotName.IsEmpty()) return;
			for (const FTrackedSaveSlot& Existing : TrackedSaveSlots)
			{
				if (Existing.SlotName == SlotName && Existing.UserIndex == UserIndex) return;
			}
			TrackedSaveSlots.Add({ SlotName, UserIndex });
		}

		APlayerController* SpawnTestPlayerController(
			const bool bBindLocalPlayer,
			UOC_CodexNetworkComponent*& OutNetComp,
			const TCHAR* CompName = TEXT("TestCodexNetComp"))
		{
			OutNetComp = nullptr;
			if (!World) return nullptr;

			APlayerController* PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass());
			if (!PC) return nullptr;

			PC->SetRole(ROLE_Authority);
			SpawnedControllers.Add(PC);

			if (bBindLocalPlayer && GEngine)
			{
				// ULocalPlayer 声明为 Within=Engine，必须以 GEngine 为 Outer；生命周期由 CreatedLocalPlayers 托管清理
				ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
				if (LocalPlayer)
				{
					PC->SetPlayer(LocalPlayer);
					CreatedLocalPlayers.Add(LocalPlayer);
				}
			}

			OutNetComp = NewObject<UOC_CodexNetworkComponent>(PC, CompName);
			if (OutNetComp) OutNetComp->RegisterComponent();
			return PC;
		}

		APlayerController* SpawnBarePlayerController()
		{
			if (!World) return nullptr;

			APlayerController* PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass());
			if (!PC) return nullptr;

			PC->SetRole(ROLE_Authority);
			SpawnedControllers.Add(PC);
			return PC;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexStablePrimaryAssetIdTest,
	"OmniCodex.Data.StablePrimaryAssetId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexStablePrimaryAssetIdTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UOC_CodexEntryDataMock* Entry = NewObject<UOC_CodexEntryDataMock>(
		GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UOC_CodexEntryDataMock::StaticClass(), TEXT("DA_OC_StableId")));
	if (!TestNotNull(TEXT("Mock entry created"), Entry)) return false;

	const FPrimaryAssetId AssetId = Entry->GetPrimaryAssetId();
	TestEqual(TEXT("Primary asset type is fixed"), AssetId.PrimaryAssetType.ToString(), FString(TEXT("CodexEntry")));
	TestEqual(TEXT("Primary asset name follows the asset object name"), AssetId.PrimaryAssetName, Entry->GetFName());

	TestFalse(TEXT("Native UOC_CodexEntryData CDO falls back to invalid PrimaryAssetId"),
		GetDefault<UOC_CodexEntryData>()->GetPrimaryAssetId().IsValid());
	TestFalse(TEXT("Native UOC_ConfigDataAsset CDO falls back to invalid PrimaryAssetId"),
		GetDefault<UOC_ConfigDataAsset>()->GetPrimaryAssetId().IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexFirstAcquisitionIndexTest,
	"OmniCodex.Data.FirstAcquisitionIndex",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexFirstAcquisitionIndexTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	OC_CodexTestsPrivate::FOC_ScopedCodexTestWorld Env;
	if (!TestTrue(TEXT("Isolated test world initialized"), Env.IsValid())) return false;

	UOC_CodexEntryDataMock* AutomaticEntry = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	AutomaticEntry->RelatedItemTag = TAG_GameItems_Test_CodexItem;
	AutomaticEntry->bUnlockOnFirstAcquisition = true;
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_FirstAcquisitionEntry, AutomaticEntry);

	UOC_CodexEntryDataMock* ManualEntry = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	ManualEntry->RelatedItemTag = TAG_GameItems_Test_CodexItem;
	ManualEntry->bUnlockOnFirstAcquisition = false;
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_ManualEntry, ManualEntry);

	const TArray<FGameplayTag> ItemTags = Env.CodexSubsystem->GetFirstAcquisitionItemTags();
	const TArray<FGameplayTag> FirstAcqEntryTags = Env.CodexSubsystem->GetFirstAcquisitionEntryTags(TAG_GameItems_Test_CodexItem);
	const TArray<FGameplayTag> AllRelatedEntryTags = Env.CodexSubsystem->GetEntryTagsByRelatedItem(TAG_GameItems_Test_CodexItem);

	TestTrue(TEXT("Related Item tag is indexed for first acquisition"), ItemTags.Contains(TAG_GameItems_Test_CodexItem));
	TestTrue(TEXT("Automatic entry is indexed for first acquisition"), FirstAcqEntryTags.Contains(TAG_Codex_Test_FirstAcquisitionEntry));
	TestFalse(TEXT("Manual-only entry is excluded from first acquisition index"), FirstAcqEntryTags.Contains(TAG_Codex_Test_ManualEntry));
	TestTrue(TEXT("GetEntryTagsByRelatedItem includes automatic entry"), AllRelatedEntryTags.Contains(TAG_Codex_Test_FirstAcquisitionEntry));
	TestTrue(TEXT("GetEntryTagsByRelatedItem includes manual-only entry"), AllRelatedEntryTags.Contains(TAG_Codex_Test_ManualEntry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexSystemUnlockTest,
	"OmniCodex.System.UnlockLogic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexSystemUnlockTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	OC_CodexTestsPrivate::FOC_ScopedCodexTestWorld Env;
	if (!TestTrue(TEXT("Isolated test world initialized"), Env.IsValid())) return false;

	UOC_CodexTestDelegateSink* Sink = NewObject<UOC_CodexTestDelegateSink>(GetTransientPackage());
	if (!TestNotNull(TEXT("Delegate sink created"), Sink)) return false;
	Env.CodexSubsystem->OnCodexEntryStateChanged.AddDynamic(Sink, &UOC_CodexTestDelegateSink::HandleEntryStateChanged);
	Env.CodexSubsystem->OnCodexEntryStateUpdated.AddDynamic(Sink, &UOC_CodexTestDelegateSink::HandleEntryStateUpdated);

	const FGameplayTag InvalidTag;
	TestFalse(TEXT("UnlockEntryLocal rejects invalid tag"), Env.CodexSubsystem->UnlockEntryLocal(InvalidTag));
	TestFalse(TEXT("UnlockEntryLocal rejects out-of-domain tag"), Env.CodexSubsystem->UnlockEntryLocal(TAG_GameItems_Test_OutOfDomain));
	TestFalse(TEXT("UnlockEntryLocal rejects unregistered codex tag"), Env.CodexSubsystem->UnlockEntryLocal(TAG_Codex_Test_UnauthorizedEntry));
	TestEqual(TEXT("Rejected unlocks do not broadcast state changed"), Sink->StateChangedCount, 0);
	TestEqual(TEXT("Rejected unlocks do not broadcast state updated"), Sink->StateUpdatedCount, 0);

	const FGameplayTag MockTag = TAG_Codex_Test_MockEntry;
	UOC_CodexEntryDataMock* MockEntry = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	Env.CodexSubsystem->AddTestEntry(MockTag, MockEntry);

	TestFalse(TEXT("Entry is locked initially"), Env.CodexSubsystem->IsEntryUnlocked(MockTag));

	TestTrue(TEXT("First unlock succeeds"), Env.CodexSubsystem->UnlockEntryLocal(MockTag));
	TestTrue(TEXT("Entry is marked unlocked"), Env.CodexSubsystem->IsEntryUnlocked(MockTag));
	TestEqual(TEXT("First unlock broadcasts OnCodexEntryStateChanged once"), Sink->StateChangedCount, 1);
	TestEqual(TEXT("First unlock broadcasts OnCodexEntryStateUpdated once"), Sink->StateUpdatedCount, 1);
	if (Sink->UpdatedTags.Num() == 1 && Sink->UpdatedStates.Num() == 1)
	{
		TestEqual(TEXT("Updated delegate payload matches unlocked tag"), Sink->UpdatedTags[0], MockTag);
		TestTrue(TEXT("Updated delegate payload reports unlocked=true"), Sink->UpdatedStates[0]);
	}

	TestFalse(TEXT("Duplicate unlock returns false"), Env.CodexSubsystem->UnlockEntryLocal(MockTag));
	TestEqual(TEXT("Duplicate unlock does not rebroadcast OnCodexEntryStateChanged"), Sink->StateChangedCount, 1);
	TestEqual(TEXT("Duplicate unlock does not rebroadcast OnCodexEntryStateUpdated"), Sink->StateUpdatedCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexNetworkUnlockTest,
	"OmniCodex.Network.UnlockLogic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexNetworkUnlockTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	OC_CodexTestsPrivate::FOC_ScopedCodexTestWorld Env;
	if (!TestTrue(TEXT("Isolated test world initialized"), Env.IsValid())) return false;

	UOC_CodexNetworkComponent* NetComp = nullptr;
	APlayerController* PC = Env.SpawnTestPlayerController(true, NetComp, TEXT("TestNetComp"));
	if (!TestNotNull(TEXT("PlayerController spawned"), PC) || !TestNotNull(TEXT("Network component registered"), NetComp)) return false;

	UOC_CodexEntryDataMock* MockEntry = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_AuthorizedEntry, MockEntry);

	TestFalse(TEXT("GrantEntryToPlayer rejects unregistered tag"),
		Env.CodexSubsystem->GrantEntryToPlayer(PC, TAG_Codex_Test_UnauthorizedEntry));
	TestFalse(TEXT("Unregistered tag absent from authoritative component"),
		NetComp->HasUnlockedEntry(TAG_Codex_Test_UnauthorizedEntry));

	TestTrue(TEXT("GrantEntryToPlayer succeeds for registered tag"),
		Env.CodexSubsystem->GrantEntryToPlayer(PC, TAG_Codex_Test_AuthorizedEntry));
	TestTrue(TEXT("Registered tag present in authoritative component"),
		NetComp->HasUnlockedEntry(TAG_Codex_Test_AuthorizedEntry));
	TestEqual(TEXT("Authoritative entry count is 1"), NetComp->GetUnlockedEntries().Num(), 1);

	// 清除本地缓存后再触发 OnRep_UnlockedEntries，验证由 false -> true 的真实同步路径（避免空转假阳性）
	Env.CodexSubsystem->ClearUnlockedFactsForTest();
	TestFalse(TEXT("Local subsystem cleared prior to OnRep verification"),
		Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_AuthorizedEntry));

	NetComp->OnRep_UnlockedEntries();
	TestTrue(TEXT("OnRep_UnlockedEntries genuinely syncs authorized entry to local subsystem"),
		Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_AuthorizedEntry));

	// 验证缺失网络组件时 GrantEntryToPlayer 返回 false 并输出预期 Warning
	APlayerController* BarePC = Env.SpawnBarePlayerController();
	if (!TestNotNull(TEXT("Bare PlayerController spawned"), BarePC)) return false;
	AddExpectedMessage(TEXT("missing UOC_CodexNetworkComponent"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestFalse(TEXT("GrantEntryToPlayer returns false when UOC_CodexNetworkComponent is missing"),
		Env.CodexSubsystem->GrantEntryToPlayer(BarePC, TAG_Codex_Test_AuthorizedEntry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexSaveLoadTest,
	"OmniCodex.System.SaveLoadCache",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexSaveLoadTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	OC_CodexTestsPrivate::FOC_ScopedCodexTestWorld Env;
	if (!TestTrue(TEXT("Isolated test world initialized"), Env.IsValid())) return false;

	const FString TestSaveSlot = Env.IsolatedSaveSlot;
	const FString TempSaveSlot = OC_CodexTestsPrivate::MakeUniqueTestSaveSlot(TEXT("OmniCodex_TempSlot"));
	Env.TrackSaveSlotForCleanup(TempSaveSlot, 0);

	FOC_FeatureConfig PersistConfig = OC_CodexTestsPrivate::MakeCleanTestConfig(TestSaveSlot);
	PersistConfig.Persistence.bEnableDiskPersistence = true;
	PersistConfig.Persistence.bEnableDebouncedAutoSave = false;
	UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(PersistConfig);

	const FGameplayTag TestTag = TAG_Codex_Test_MockEntry;
	UOC_CodexEntryDataMock* MockEntry = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	Env.CodexSubsystem->AddTestEntry(TestTag, MockEntry);

	TestTrue(TEXT("Unlock registered tag before saving"), Env.CodexSubsystem->UnlockEntryLocal(TestTag));
	Env.CodexSubsystem->SaveCodexToDisk(TestSaveSlot);
	TestTrue(TEXT("Save slot exists on disk after SaveCodexToDisk"),
		UGameplayStatics::DoesSaveGameExist(TestSaveSlot, PersistConfig.Persistence.DefaultSaveUserIndex));

	// 核查 SaveVersion 并向存档注入未注册与跨域脏标签，验证读盘严格过滤
	UOC_CodexSaveGame* RawSave = Cast<UOC_CodexSaveGame>(
		UGameplayStatics::LoadGameFromSlot(TestSaveSlot, PersistConfig.Persistence.DefaultSaveUserIndex));
	if (!TestNotNull(TEXT("Saved UOC_CodexSaveGame deserialized"), RawSave)) return false;
	TestEqual(TEXT("SaveVersion matches CurrentSaveVersion"), RawSave->SaveVersion, UOC_CodexSaveGame::CurrentSaveVersion);
	RawSave->UnlockedFactsContainer.AddTag(TAG_Codex_Test_UnauthorizedEntry);
	RawSave->UnlockedFactsContainer.AddTag(TAG_GameItems_Test_OutOfDomain);
	TestTrue(TEXT("Re-saved augmented save file"),
		UGameplayStatics::SaveGameToSlot(RawSave, TestSaveSlot, PersistConfig.Persistence.DefaultSaveUserIndex));

	Env.CodexSubsystem->ClearUnlockedFactsForTest();
	TestFalse(TEXT("Container is empty after clear"), Env.CodexSubsystem->IsEntryUnlocked(TestTag));

	UOC_CodexTestDelegateSink* Sink = NewObject<UOC_CodexTestDelegateSink>(GetTransientPackage());
	if (!TestNotNull(TEXT("Delegate sink created"), Sink)) return false;
	Env.CodexSubsystem->OnCodexStateReset.AddDynamic(Sink, &UOC_CodexTestDelegateSink::HandleStateReset);
	Env.CodexSubsystem->OnCodexEntryStateChanged.AddDynamic(Sink, &UOC_CodexTestDelegateSink::HandleEntryStateChanged);
	Env.CodexSubsystem->OnCodexEntryStateUpdated.AddDynamic(Sink, &UOC_CodexTestDelegateSink::HandleEntryStateUpdated);

	Env.CodexSubsystem->LoadCodexFromDisk(TestSaveSlot);
	TestTrue(TEXT("Registered tag restored from disk"), Env.CodexSubsystem->IsEntryUnlocked(TestTag));
	TestFalse(TEXT("Unregistered tag filtered during LoadCodexFromDisk"), Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_UnauthorizedEntry));
	TestFalse(TEXT("Out-of-domain tag filtered during LoadCodexFromDisk"), Env.CodexSubsystem->IsEntryUnlocked(TAG_GameItems_Test_OutOfDomain));
	TestEqual(TEXT("LoadCodexFromDisk broadcasts OnCodexStateReset exactly once"), Sink->StateResetCount, 1);
	TestEqual(TEXT("LoadCodexFromDisk does not fire per-tag OnCodexEntryStateChanged"), Sink->StateChangedCount, 0);
	TestEqual(TEXT("LoadCodexFromDisk does not fire per-tag OnCodexEntryStateUpdated"), Sink->StateUpdatedCount, 0);

	// 临时槽位读取不得劫持默认槽位（H-03）
	Env.CodexSubsystem->LoadCodexFromDisk(TempSaveSlot);
	TestFalse(TEXT("Missing temporary slot clears local state"), Env.CodexSubsystem->IsEntryUnlocked(TestTag));
	Env.CodexSubsystem->LoadCodexFromDisk();
	TestTrue(TEXT("Empty-arg LoadCodexFromDisk still resolves configured default slot"), Env.CodexSubsystem->IsEntryUnlocked(TestTag));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexClientSyncDenialTest,
	"OmniCodex.Network.ClientSyncDenial",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexClientSyncDenialTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	OC_CodexTestsPrivate::FOC_ScopedCodexTestWorld Env;
	if (!TestTrue(TEXT("Isolated test world initialized"), Env.IsValid())) return false;

	UOC_CodexNetworkComponent* NetComp1 = nullptr;
	APlayerController* PC1 = Env.SpawnTestPlayerController(true, NetComp1, TEXT("TestNetComp1"));
	if (!TestNotNull(TEXT("PC1 spawned"), PC1) || !TestNotNull(TEXT("NetComp1 registered"), NetComp1)) return false;

	UOC_CodexEntryDataMock* AuthorizedData = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_AuthorizedEntry, AuthorizedData);

	// 未注册与跨域 Tag 在合法批次上限内不触发 _Validate 断线踢人，而是在 _Implementation 内过滤并记录告警
	const TArray<FGameplayTag> MixedBadList = { TAG_GameItems_Test_OutOfDomain.GetTag(), TAG_Codex_Test_UnauthorizedEntry.GetTag() };
	TestTrue(TEXT("Validate permits batch within MaxClientSyncBatchSize without false-positive kick"),
		NetComp1->Server_SyncInitialUnlockedEntries_Validate(MixedBadList));

	AddExpectedMessage(TEXT("Ignored 1 invalid/out-of-domain and 1 unregistered tag(s)"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	NetComp1->Server_SyncInitialUnlockedEntries_Implementation(MixedBadList);
	TestFalse(TEXT("Unregistered tag not unlocked on component"), NetComp1->HasUnlockedEntry(TAG_Codex_Test_UnauthorizedEntry));
	TestFalse(TEXT("Unregistered tag not unlocked in subsystem"), Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_UnauthorizedEntry));

	// 验证单次首包防重放守卫（H-01）
	const uint32 VersionAfterFirstSync = NetComp1->GetReplicatedStateVersion();
	AddExpectedMessage(TEXT("Duplicate initial sync request ignored"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	NetComp1->Server_SyncInitialUnlockedEntries_Implementation(MixedBadList);
	TestEqual(TEXT("Duplicate initial sync does not advance ReplicatedStateVersion"),
		NetComp1->GetReplicatedStateVersion(), VersionAfterFirstSync);

	// 已注册但服务端未授权的条目同样必须被拒绝
	UOC_CodexEntryDataMock* UnauthorizedData = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_UnauthorizedEntry, UnauthorizedData);

	UOC_CodexNetworkComponent* NetComp2 = nullptr;
	APlayerController* PC2 = Env.SpawnTestPlayerController(true, NetComp2, TEXT("TestNetComp2"));
	if (!TestNotNull(TEXT("PC2 spawned"), PC2) || !TestNotNull(TEXT("NetComp2 registered"), NetComp2)) return false;

	const TArray<FGameplayTag> RegisteredUnauthorizedList = { TAG_Codex_Test_UnauthorizedEntry.GetTag() };
	TestTrue(TEXT("Validate passes for registered tag within batch size"),
		NetComp2->Server_SyncInitialUnlockedEntries_Validate(RegisteredUnauthorizedList));

	AddExpectedMessage(TEXT("attempted to sync unauthorized codex entry tag(s)"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	NetComp2->Server_SyncInitialUnlockedEntries_Implementation(RegisteredUnauthorizedList);
	TestFalse(TEXT("Unauthorized registered tag denied on component"), NetComp2->HasUnlockedEntry(TAG_Codex_Test_UnauthorizedEntry));
	TestFalse(TEXT("Unauthorized registered tag denied in subsystem"), Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_UnauthorizedEntry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexIntegrationInteractionTest,
	"OmniCodex.Integration.InteractionGrant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexIntegrationInteractionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	OC_CodexTestsPrivate::FOC_ScopedCodexTestWorld Env;
	if (!TestTrue(TEXT("Isolated test world initialized"), Env.IsValid())) return false;

	UOC_CodexNetworkComponent* NetComp = nullptr;
	APlayerController* PC = Env.SpawnTestPlayerController(true, NetComp, TEXT("TestNetComp"));
	if (!TestNotNull(TEXT("PlayerController spawned"), PC) || !TestNotNull(TEXT("Network component registered"), NetComp)) return false;

	UOC_CodexEntryDataMock* AuthorizedData = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_AuthorizedEntry, AuthorizedData);

	UOC_CodexEntryDataMock* UnauthorizedData = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_UnauthorizedEntry, UnauthorizedData);

	AOC_TestDisplayableActor* DisplayableActor = Env.World->SpawnActor<AOC_TestDisplayableActor>(AOC_TestDisplayableActor::StaticClass());
	if (!TestNotNull(TEXT("DisplayableActor spawned"), DisplayableActor)) return false;

	DisplayableActor->SetRole(ROLE_Authority);
	DisplayableActor->CodexMetadata = AuthorizedData;

	NetComp->NotifyActorInteracted(DisplayableActor);
	TestTrue(TEXT("Authoritative component holds interacted entry"), NetComp->HasUnlockedEntry(TAG_Codex_Test_AuthorizedEntry));

	// 清空本地缓存再触发 OnRep，验证非空转真实复制恢复
	Env.CodexSubsystem->ClearUnlockedFactsForTest();
	TestFalse(TEXT("Local subsystem cleared before OnRep"), Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_AuthorizedEntry));
	NetComp->OnRep_UnlockedEntries();
	TestTrue(TEXT("Local subsystem marks authorized entry unlocked after OnRep"),
		Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_AuthorizedEntry));

	const TArray<FGameplayTag> UnauthorizedSyncTags = { TAG_Codex_Test_UnauthorizedEntry.GetTag() };
	AddExpectedMessage(TEXT("attempted to sync unauthorized codex entry tag(s)"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	NetComp->Server_SyncInitialUnlockedEntries_Implementation(UnauthorizedSyncTags);
	TestFalse(TEXT("Unauthorized client sync does not modify server UnlockedEntries"),
		NetComp->HasUnlockedEntry(TAG_Codex_Test_UnauthorizedEntry));
	TestFalse(TEXT("Unauthorized client sync does not unlock locally"),
		Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_UnauthorizedEntry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexOnRepPrunesLocalPollutionTest,
	"OmniCodex.Network.OnRepPrunesLocalPollution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexOnRepPrunesLocalPollutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	OC_CodexTestsPrivate::FOC_ScopedCodexTestWorld Env;
	if (!TestTrue(TEXT("Isolated test world initialized"), Env.IsValid())) return false;

	UOC_CodexEntryDataMock* AuthorizedData = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_AuthorizedEntry, AuthorizedData);

	UOC_CodexEntryDataMock* UnauthorizedData = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_UnauthorizedEntry, UnauthorizedData);

	UOC_CodexNetworkComponent* NetComp = nullptr;
	APlayerController* PC = Env.SpawnTestPlayerController(true, NetComp, TEXT("TestNetComp"));
	if (!TestNotNull(TEXT("PlayerController spawned"), PC) || !TestNotNull(TEXT("Network component registered"), NetComp)) return false;

	// 通过公开 ServerRestoreUnlockedEntries 建立服务端权威快照 [AuthorizedEntry]
	const TArray<FGameplayTag> AuthoritativeSnapshot = { TAG_Codex_Test_AuthorizedEntry.GetTag() };
	NetComp->ServerRestoreUnlockedEntries(AuthoritativeSnapshot);
	TestTrue(TEXT("Authoritative snapshot contains authorized tag"), NetComp->HasUnlockedEntry(TAG_Codex_Test_AuthorizedEntry));

	// 在本地 Subsystem 注入污染标签，确认此时本地含脏数据而权威组件不含
	TestTrue(TEXT("Local pollution setup unlocks unauthorized tag locally"),
		Env.CodexSubsystem->UnlockEntryLocal(TAG_Codex_Test_UnauthorizedEntry));
	TestTrue(TEXT("Polluted tag exists in subsystem before OnRep"),
		Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_UnauthorizedEntry));
	TestFalse(TEXT("Polluted tag absent from authoritative component"),
		NetComp->HasUnlockedEntry(TAG_Codex_Test_UnauthorizedEntry));

	NetComp->OnRep_UnlockedEntries();
	TestTrue(TEXT("Authorized server tag preserved after OnRep replace"),
		Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_AuthorizedEntry));
	TestFalse(TEXT("Local polluted tag pruned after OnRep replace"),
		Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_UnauthorizedEntry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexFirstAcquisitionInventoryTest,
	"OmniCodex.Network.FirstAcquisitionItemAcquired",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexFirstAcquisitionInventoryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	OC_CodexTestsPrivate::FOC_ScopedCodexTestWorld Env;
	if (!TestTrue(TEXT("Isolated test world initialized"), Env.IsValid())) return false;

	UOC_CodexEntryDataMock* Entry = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	Entry->RelatedItemTag = TAG_GameItems_Test_CodexItem;
	Entry->bUnlockOnFirstAcquisition = true;
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_FirstAcquisitionEntry, Entry);

	UOC_CodexNetworkComponent* NetComp = nullptr;
	APlayerController* PC = Env.SpawnTestPlayerController(false, NetComp, TEXT("TestNetComp"));
	if (!TestNotNull(TEXT("PlayerController spawned"), PC) || !TestNotNull(TEXT("Network component registered"), NetComp)) return false;

	// 验证可重入嵌套恢复守卫（M-03）：嵌套两次 true 后，单次 false 仍应保持拦截
	NetComp->SetInventoryRestoreInProgress(true);
	NetComp->SetInventoryRestoreInProgress(true);
	TestTrue(TEXT("Restore guard active at depth 2"), NetComp->IsInventoryRestoreInProgress());

	NetComp->SetInventoryRestoreInProgress(false);
	TestTrue(TEXT("Restore guard still active at depth 1"), NetComp->IsInventoryRestoreInProgress());
	NetComp->NotifyItemAcquired(TAG_GameItems_Test_CodexItem, 1);
	TestFalse(TEXT("Entry is not unlocked while nested restore guard is active"),
		NetComp->HasUnlockedEntry(TAG_Codex_Test_FirstAcquisitionEntry));

	NetComp->SetInventoryRestoreInProgress(false);
	TestFalse(TEXT("Restore guard cleared at depth 0"), NetComp->IsInventoryRestoreInProgress());
	TestFalse(TEXT("Entry remains locked before normal acquisition"),
		NetComp->HasUnlockedEntry(TAG_Codex_Test_FirstAcquisitionEntry));

	NetComp->NotifyItemAcquired(TAG_GameItems_Test_CodexItem, 1);
	TestTrue(TEXT("Normal item acquisition unlocks mapped entry"),
		NetComp->HasUnlockedEntry(TAG_Codex_Test_FirstAcquisitionEntry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexFragmentsTest,
	"OmniCodex.Data.Fragments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexFragmentsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UOC_CodexEntryDataMock* Entry = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	if (!TestNotNull(TEXT("Mock entry valid"), Entry)) return false;

	TestNull(TEXT("Initially no 3D preview fragment"), Entry->FindFragment<FOC_CodexFragment_3DPreview>());
	TestNull(TEXT("Initially no mutable 3D preview fragment"), Entry->FindMutableFragment<FOC_CodexFragment_3DPreview>());
	TestNull(TEXT("Initially no lore fragment"), Entry->FindFragment<FOC_CodexFragment_Lore>());

	FOC_CodexFragment_3DPreview PreviewFrag;
	PreviewFrag.DefaultCameraDistanceMultiplier = 1.5f;
	PreviewFrag.InitialRotation = FRotator(0.0f, 90.0f, 0.0f);
	Entry->Fragments.Add(TInstancedStruct<FOC_CodexEntryFragment>::Make<FOC_CodexFragment_3DPreview>(PreviewFrag));

	FOC_CodexFragment_Lore LoreFrag;
	LoreFrag.ExtendedLoreText = FText::FromString(TEXT("Ancient relics found deep underground."));
	LoreFrag.UnlockMasteryStage = 3;
	Entry->Fragments.Add(TInstancedStruct<FOC_CodexEntryFragment>::Make<FOC_CodexFragment_Lore>(LoreFrag));

	const FOC_CodexFragment_3DPreview* FoundPreview = Entry->FindFragment<FOC_CodexFragment_3DPreview>();
	if (TestNotNull(TEXT("Found 3D preview fragment"), FoundPreview))
	{
		TestNearlyEqual(TEXT("Camera distance multiplier preserved"), FoundPreview->DefaultCameraDistanceMultiplier, 1.5f);
		TestNearlyEqual(TEXT("Initial rotation preserved"), FoundPreview->InitialRotation, FRotator(0.0f, 90.0f, 0.0f));
	}

	FOC_CodexFragment_Lore* MutableLore = Entry->FindMutableFragment<FOC_CodexFragment_Lore>();
	if (TestNotNull(TEXT("Found mutable Lore fragment"), MutableLore))
	{
		TestEqual(TEXT("Lore text preserved"), MutableLore->ExtendedLoreText.ToString(), FString(TEXT("Ancient relics found deep underground.")));
		TestEqual(TEXT("Unlock mastery stage preserved"), MutableLore->UnlockMasteryStage, 3);
		MutableLore->UnlockMasteryStage = 5;
	}

	const FOC_CodexFragment_Lore* FoundLoreAfterEdit = Entry->FindFragment<FOC_CodexFragment_Lore>();
	if (TestNotNull(TEXT("Const query reflects mutable fragment edit"), FoundLoreAfterEdit))
	{
		TestEqual(TEXT("Updated UnlockMasteryStage visible through FindFragment"), FoundLoreAfterEdit->UnlockMasteryStage, 5);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexPreviewStageAutoFramingTest,
	"OmniCodex.Preview.AutoFraming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexPreviewStageAutoFramingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	OC_CodexTestsPrivate::FOC_ScopedCodexTestWorld Env;
	if (!TestTrue(TEXT("Isolated test world initialized"), Env.IsValid())) return false;

	AOC_CodexPreviewStage* Stage = Env.World->SpawnActor<AOC_CodexPreviewStage>(AOC_CodexPreviewStage::StaticClass());
	if (!TestNotNull(TEXT("Preview stage actor spawned"), Stage)) return false;

	if (!TestNotNull(TEXT("StageRoot valid"), Stage->StageRoot.Get())
		|| !TestNotNull(TEXT("CameraPivot valid"), Stage->GetCameraPivot())
		|| !TestNotNull(TEXT("CaptureComponent valid"), Stage->CaptureComponent.Get())
		|| !TestNotNull(TEXT("PreviewStaticMesh valid"), Stage->PreviewStaticMesh.Get())
		|| !TestNotNull(TEXT("PreviewSkeletalMesh valid"), Stage->PreviewSkeletalMesh.Get())
		|| !TestNotNull(TEXT("KeyLight valid"), Stage->KeyLight.Get())
		|| !TestNotNull(TEXT("FillLight valid"), Stage->FillLight.Get())
		|| !TestNotNull(TEXT("RimLight valid"), Stage->RimLight.Get()))
	{
		return false;
	}

	// 验证 CaptureComponent 与网格体隔离配置（C-05）
	TestEqual(TEXT("PrimitiveRenderMode is PRM_UseShowOnlyList"),
		Stage->CaptureComponent->PrimitiveRenderMode, ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList);
	TestFalse(TEXT("bCaptureEveryFrame is false"), Stage->CaptureComponent->bCaptureEveryFrame != 0);
	TestFalse(TEXT("bCaptureOnMovement is false"), Stage->CaptureComponent->bCaptureOnMovement != 0);
	TestTrue(TEXT("bExcludeFromSceneTextureExtents is true"), Stage->CaptureComponent->bExcludeFromSceneTextureExtents != 0);
	TestFalse(TEXT("CaptureComponent ViewChannel0 disabled"), Stage->CaptureComponent->ViewLightingChannels.bViewChannel0 != 0);
	TestTrue(TEXT("CaptureComponent ViewChannel1 enabled"), Stage->CaptureComponent->ViewLightingChannels.bViewChannel1 != 0);
	TestFalse(TEXT("CaptureComponent ViewChannel2 disabled"), Stage->CaptureComponent->ViewLightingChannels.bViewChannel2 != 0);

	TestTrue(TEXT("PreviewStaticMesh uses LightingChannel 2"), Stage->PreviewStaticMesh->LightingChannels.bChannel2 != 0);
	TestFalse(TEXT("PreviewStaticMesh disables LightingChannel 0"), Stage->PreviewStaticMesh->LightingChannels.bChannel0 != 0);
	TestTrue(TEXT("PreviewStaticMesh bVisibleInSceneCaptureOnly enabled"), Stage->PreviewStaticMesh->bVisibleInSceneCaptureOnly != 0);
	TestTrue(TEXT("PreviewSkeletalMesh uses LightingChannel 2"), Stage->PreviewSkeletalMesh->LightingChannels.bChannel2 != 0);
	TestTrue(TEXT("PreviewSkeletalMesh bVisibleInSceneCaptureOnly enabled"), Stage->PreviewSkeletalMesh->bVisibleInSceneCaptureOnly != 0);

	// 验证三点布光隔离属性（非大气太阳光、仅 Channel 2 + ViewChannel 1、初始隐藏）
	const UDirectionalLightComponent* StageLights[3] = { Stage->KeyLight.Get(), Stage->FillLight.Get(), Stage->RimLight.Get() };
	for (const UDirectionalLightComponent* Light : StageLights)
	{
		TestFalse(TEXT("Stage light bAtmosphereSunLight is false"), Light->bAtmosphereSunLight != 0);
		TestFalse(TEXT("Stage light IsUsedAsAtmosphereSunLight is false"), Light->IsUsedAsAtmosphereSunLight());
		TestFalse(TEXT("Stage light disables LightingChannel 0"), Light->LightingChannels.bChannel0 != 0);
		TestFalse(TEXT("Stage light disables LightingChannel 1"), Light->LightingChannels.bChannel1 != 0);
		TestTrue(TEXT("Stage light enables LightingChannel 2"), Light->LightingChannels.bChannel2 != 0);
		TestFalse(TEXT("Stage light disables ViewChannel 0"), Light->ViewLightingChannels.bViewChannel0 != 0);
		TestTrue(TEXT("Stage light enables ViewChannel 1"), Light->ViewLightingChannels.bViewChannel1 != 0);
		TestFalse(TEXT("Stage light disables ViewChannel 2"), Light->ViewLightingChannels.bViewChannel2 != 0);
		TestFalse(TEXT("Stage light starts hidden before preview entry"), Light->IsVisible());
	}

	// 加载引擎内置 Cube 网格体，真实执行 SetPreviewEntry -> UpdateAutoFraming（H-19）
	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("Built-in Cube mesh loaded for auto-framing"), CubeMesh)) return false;

	UOC_CodexEntryDataMock* Entry = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	FOC_CodexFragment_3DPreview Frag;
	Frag.PreviewMesh = CubeMesh;
	Frag.DefaultCameraDistanceMultiplier = 1.5f;
	Frag.RelativeTransformOffset = FTransform(FVector(0.0f, 0.0f, 50.0f));
	Entry->Fragments.Add(TInstancedStruct<FOC_CodexEntryFragment>::Make<FOC_CodexFragment_3DPreview>(Frag));

	Stage->SetPreviewEntry(Entry);
	TestSamePtr(TEXT("Active mesh switches to PreviewStaticMesh"),
		Stage->GetActiveMeshComponent(), static_cast<UPrimitiveComponent*>(Stage->PreviewStaticMesh.Get()));
	TestTrue(TEXT("ShowOnlyComponents registers PreviewStaticMesh"),
		Stage->CaptureComponent->ShowOnlyComponents.Contains(TWeakObjectPtr<UPrimitiveComponent>(Stage->PreviewStaticMesh.Get())));
	TestTrue(TEXT("KeyLight becomes visible with active mesh"), Stage->KeyLight->IsVisible());
	TestTrue(TEXT("FillLight becomes visible with active mesh"), Stage->FillLight->IsVisible());
	TestTrue(TEXT("RimLight becomes visible with active mesh"), Stage->RimLight->IsVisible());

	const float FramedArmLength = Stage->GetCurrentArmLength();
	TestGreaterThan(TEXT("Auto-framed arm length exceeds MinArmLength"), FramedArmLength, Stage->MinArmLength);
	TestLessThan(TEXT("Auto-framed arm length is below MaxArmLength"), FramedArmLength, Stage->MaxArmLength);
	TestNotEqual(TEXT("Auto-framing calculates distance from Cube bounds rather than untouched default"),
		FramedArmLength, Stage->DefaultArmLength, 1.0f);
	TestNearlyEqual(TEXT("CaptureComponent relative X immediately syncs to -FramedArmLength"),
		Stage->CaptureComponent->GetRelativeLocation().X, -static_cast<double>(FramedArmLength), 0.1);
	TestNearlyEqual(TEXT("CameraPivot Z centers on offset Cube bounds"),
		Stage->GetCameraPivot()->GetRelativeLocation().Z, 50.0, 1.0);

	// 验证 RotatePreview 同时更新 Pitch & Yaw 且 Pitch 严格夹紧 [-85, 85]
	const FRotator InitialRot = Stage->GetCameraPivotRotation();
	Stage->RotatePreview(10.0f, 25.0f);
	const FRotator Rotated = Stage->GetCameraPivotRotation();
	TestNearlyEqual(TEXT("RotatePreview updates Pitch"), Rotated.Pitch, InitialRot.Pitch + 10.0, 0.01);
	TestNearlyEqual(TEXT("RotatePreview updates Yaw"), Rotated.Yaw, FRotator::NormalizeAxis(InitialRot.Yaw + 25.0), 0.01);
	TestNearlyEqual(TEXT("RotatePreview keeps Roll zero"), Rotated.Roll, 0.0, 0.01);

	Stage->RotatePreview(200.0f, 0.0f);
	TestNearlyEqual(TEXT("RotatePreview clamps Pitch to +85"), Stage->GetCameraPivotRotation().Pitch, 85.0, 0.01);
	Stage->RotatePreview(-300.0f, 0.0f);
	TestNearlyEqual(TEXT("RotatePreview clamps Pitch to -85"), Stage->GetCameraPivotRotation().Pitch, -85.0, 0.01);

	// 验证 ZoomPreview 立即同步修改 CaptureComponent 相对 X 坐标并受 Min/MaxArmLength 夹紧
	const float ArmBeforeZoom = Stage->GetCurrentArmLength();
	Stage->ZoomPreview(50.0f);
	TestNearlyEqual(TEXT("ZoomPreview adjusts CurrentArmLength"), Stage->GetCurrentArmLength(), ArmBeforeZoom + 50.0f, 0.01f);
	TestNearlyEqual(TEXT("ZoomPreview immediately syncs CaptureComponent X"),
		Stage->CaptureComponent->GetRelativeLocation().X, -static_cast<double>(ArmBeforeZoom + 50.0f), 0.1);

	Stage->ZoomPreview(-10000.0f);
	TestNearlyEqual(TEXT("ZoomPreview clamps to MinArmLength"), Stage->GetCurrentArmLength(), Stage->MinArmLength, 0.01f);
	TestNearlyEqual(TEXT("CaptureComponent X clamped to -MinArmLength"),
		Stage->CaptureComponent->GetRelativeLocation().X, -static_cast<double>(Stage->MinArmLength), 0.1);

	Stage->ZoomPreview(10000.0f);
	TestNearlyEqual(TEXT("ZoomPreview clamps to MaxArmLength"), Stage->GetCurrentArmLength(), Stage->MaxArmLength, 0.01f);
	TestNearlyEqual(TEXT("CaptureComponent X clamped to -MaxArmLength"),
		Stage->CaptureComponent->GetRelativeLocation().X, -static_cast<double>(Stage->MaxArmLength), 0.1);

	// 验证 ClearPreview 完整回收网格、ShowOnly 列表与三盏展台灯
	Stage->ClearPreview();
	TestNull(TEXT("After ClearPreview, GetActiveMeshComponent is null"), Stage->GetActiveMeshComponent());
	TestTrue(TEXT("After ClearPreview, ShowOnlyComponents is empty"), Stage->CaptureComponent->ShowOnlyComponents.IsEmpty());
	TestFalse(TEXT("After ClearPreview, KeyLight is turned off"), Stage->KeyLight->IsVisible());
	TestFalse(TEXT("After ClearPreview, FillLight is turned off"), Stage->FillLight->IsVisible());
	TestFalse(TEXT("After ClearPreview, RimLight is turned off"), Stage->RimLight->IsVisible());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexSettingsHubAndGatesTest,
	"OmniCodex.Settings.DualCoreAndFeatureGates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexSettingsHubAndGatesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UOC_DeveloperSettings* MutableSettings = GetMutableDefault<UOC_DeveloperSettings>();
	if (!TestNotNull(TEXT("UOC_DeveloperSettings CDO exists"), MutableSettings)) return false;

	const TSoftObjectPtr<UOC_ConfigDataAsset> SavedCdoOverrideAsset = MutableSettings->OverrideConfigAsset;
	const FOC_FeatureConfig SavedCdoDefaultConfig = MutableSettings->DefaultConfig;
	ON_SCOPE_EXIT
	{
		UOC_DeveloperSettings::ClearRuntimeConfigOverride();
		MutableSettings->OverrideConfigAsset = SavedCdoOverrideAsset;
		MutableSettings->DefaultConfig = SavedCdoDefaultConfig;
		MutableSettings->RefreshCachedConfig();
	};

	TestEqual(TEXT("ContainerName is Project"), MutableSettings->GetContainerName(), FName(TEXT("Project")));
	TestEqual(TEXT("CategoryName is Plugins"), MutableSettings->GetCategoryName(), FName(TEXT("Plugins")));
	TestEqual(TEXT("SectionName is OmniCodex"), MutableSettings->GetSectionName(), FName(TEXT("OmniCodex")));

	UOC_ConfigDataAsset* RealisticPreset = UOC_ConfigDataAsset::MakeRealisticPreset(GetTransientPackage());
	UOC_ConfigDataAsset* ArcadePreset = UOC_ConfigDataAsset::MakeArcadePreset(GetTransientPackage());
	UOC_ConfigDataAsset* MinimalPreset = UOC_ConfigDataAsset::MakeMinimalPerformancePreset(GetTransientPackage());
	if (!TestNotNull(TEXT("Realistic preset created"), RealisticPreset)
		|| !TestNotNull(TEXT("Arcade preset created"), ArcadePreset)
		|| !TestNotNull(TEXT("Minimal preset created"), MinimalPreset))
	{
		return false;
	}

	TestEqual(TEXT("ConfigDataAsset PrimaryAssetType"),
		RealisticPreset->GetPrimaryAssetId().PrimaryAssetType, FPrimaryAssetType(TEXT("OC_ConfigDataAsset")));

	// 对齐 MakeMinimalPerformancePreset 最新字段契约（#24）
	TestTrue(TEXT("Minimal preset keeps 3D preview stage enabled"), MinimalPreset->Config.PreviewStage.bEnable3DPreviewStage);
	TestTrue(TEXT("Minimal preset keeps locked entries visible in UI"), MinimalPreset->Config.UIPresentation.bShowLockedEntriesInUI);
	TestFalse(TEXT("Minimal preset disables preview shadows"), MinimalPreset->Config.PreviewStage.bEnablePreviewShadows);
	TestFalse(TEXT("Minimal preset disables preview idle animation"), MinimalPreset->Config.PreviewStage.bEnablePreviewIdleAnimation);
	TestEqual(TEXT("Minimal preset MaxUnlockedEntriesLimit is 2048"), MinimalPreset->Config.RegistryAndUnlock.MaxUnlockedEntriesLimit, 2048);
	TestEqual(TEXT("Minimal preset MaxClientSyncBatchSize is 2048"), MinimalPreset->Config.NetworkAndAntiCheat.MaxClientSyncBatchSize, 2048);
	TestNearlyEqual(TEXT("Minimal preset AutoSaveDebounceSeconds is 5.0"), MinimalPreset->Config.Persistence.AutoSaveDebounceSeconds, 5.0f);
	TestNearlyEqual(TEXT("Minimal preset GlobalLightIntensityScale is 0.8"), MinimalPreset->Config.PreviewStage.GlobalLightIntensityScale, 0.8f);

	// 验证 GetActiveConfig() 四级覆写优先级：RuntimeStruct > RuntimeAsset > CDO OverrideConfigAsset > DefaultConfig
	UOC_DeveloperSettings::ClearRuntimeConfigOverride();
	MutableSettings->OverrideConfigAsset.Reset();
	MutableSettings->DefaultConfig.PreviewStage.GlobalRotationSpeedScale = 1.15f;
	MutableSettings->RefreshCachedConfig();
	TestNearlyEqual(TEXT("Tier 4: DefaultConfig active when no overrides set"),
		UOC_DeveloperSettings::GetActiveConfig().PreviewStage.GlobalRotationSpeedScale, 1.15f);

	TStrongObjectPtr<UOC_ConfigDataAsset> CdoOverrideAsset(NewObject<UOC_ConfigDataAsset>(
		GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UOC_ConfigDataAsset::StaticClass(), TEXT("DA_OC_CdoPriorityTest"))));
	CdoOverrideAsset->Config.PreviewStage.GlobalRotationSpeedScale = 1.35f;
	MutableSettings->OverrideConfigAsset = CdoOverrideAsset.Get();
	MutableSettings->RefreshCachedConfig();
	TestNearlyEqual(TEXT("Tier 3: CDO OverrideConfigAsset overrides DefaultConfig"),
		UOC_DeveloperSettings::GetActiveConfig().PreviewStage.GlobalRotationSpeedScale, 1.35f);

	UOC_DeveloperSettings::SetRuntimeConfigOverride(ArcadePreset);
	TestNearlyEqual(TEXT("Tier 2: RuntimeConfigOverride asset overrides CDO OverrideConfigAsset"),
		UOC_DeveloperSettings::GetActiveConfig().PreviewStage.GlobalRotationSpeedScale, 1.5f);

	FOC_FeatureConfig StructPriorityConfig;
	StructPriorityConfig.PreviewStage.GlobalRotationSpeedScale = 2.25f;
	UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(StructPriorityConfig);
	TestNearlyEqual(TEXT("Tier 1: RuntimeFeatureConfigOverride struct overrides all lower tiers"),
		UOC_DeveloperSettings::GetActiveConfig().PreviewStage.GlobalRotationSpeedScale, 2.25f);

	// 验证 RuntimeOverrideAsset 强引用保活，经 GC 回收后不悬空（M-08）
	UOC_ConfigDataAsset* UnrootedPreset = UOC_ConfigDataAsset::MakeArcadePreset(nullptr);
	if (!TestNotNull(TEXT("Unrooted preset created"), UnrootedPreset)) return false;
	UnrootedPreset->Config.PreviewStage.GlobalRotationSpeedScale = 1.75f;
	TWeakObjectPtr<UOC_ConfigDataAsset> WeakUnrootedPreset(UnrootedPreset);
	UOC_DeveloperSettings::SetRuntimeConfigOverride(UnrootedPreset);
	UnrootedPreset = nullptr;
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, true);
	TestTrue(TEXT("RuntimeConfigOverride strongly keeps unrooted preset alive across GC"), WeakUnrootedPreset.IsValid());
	TestNearlyEqual(TEXT("Active config still reads GC-protected preset value"),
		UOC_DeveloperSettings::GetActiveConfig().PreviewStage.GlobalRotationSpeedScale, 1.75f);

	// 清除运行时覆盖后回退至 Tier 3，再清空 CDO 覆盖后回退至 Tier 4
	UOC_DeveloperSettings::ClearRuntimeConfigOverride();
	TestNearlyEqual(TEXT("ClearRuntimeConfigOverride falls back to Tier 3 CDO OverrideConfigAsset"),
		UOC_DeveloperSettings::GetActiveConfig().PreviewStage.GlobalRotationSpeedScale, 1.35f);
	MutableSettings->OverrideConfigAsset = SavedCdoOverrideAsset;
	MutableSettings->DefaultConfig = SavedCdoDefaultConfig;
	MutableSettings->RefreshCachedConfig();
	CdoOverrideAsset.Reset();

	// 开始隔离世界中的运行时功能开关与门控测试
	OC_CodexTestsPrivate::FOC_ScopedCodexTestWorld Env;
	if (!TestTrue(TEXT("Isolated test world initialized"), Env.IsValid())) return false;

	UOC_CodexEntryDataMock* EntryA = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_MockEntry, EntryA);

	UOC_CodexEntryDataMock* EntryB = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_AuthorizedEntry, EntryB);

	UOC_CodexEntryDataMock* EntryFirstAcq = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	EntryFirstAcq->RelatedItemTag = TAG_GameItems_Test_CodexItem;
	EntryFirstAcq->bUnlockOnFirstAcquisition = true;
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_FirstAcquisitionEntry, EntryFirstAcq);

	// 1. bEnableCodexSystem = false 阻断解锁与查询
	FOC_FeatureConfig CustomConfig = OC_CodexTestsPrivate::MakeCleanTestConfig(Env.IsolatedSaveSlot);
	CustomConfig.RegistryAndUnlock.bEnableCodexSystem = false;
	UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomConfig);
	TestFalse(TEXT("UnlockEntryLocal rejected when bEnableCodexSystem is false"),
		Env.CodexSubsystem->UnlockEntryLocal(TAG_Codex_Test_MockEntry));

	// 2. MaxUnlockedEntriesLimit = 1 强制上限
	CustomConfig = OC_CodexTestsPrivate::MakeCleanTestConfig(Env.IsolatedSaveSlot);
	CustomConfig.RegistryAndUnlock.MaxUnlockedEntriesLimit = 1;
	UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomConfig);
	TestTrue(TEXT("First unlock succeeds under limit=1"), Env.CodexSubsystem->UnlockEntryLocal(TAG_Codex_Test_MockEntry));
	TestFalse(TEXT("Second unlock blocked by MaxUnlockedEntriesLimit=1"), Env.CodexSubsystem->UnlockEntryLocal(TAG_Codex_Test_AuthorizedEntry));

	// 3. bEnableDiskPersistence = false 跳过写盘（使用 GUID 隔离槽位）
	const FString DisabledSaveSlot = OC_CodexTestsPrivate::MakeUniqueTestSaveSlot(TEXT("OmniCodex_DisabledPersistence"));
	Env.TrackSaveSlotForCleanup(DisabledSaveSlot, 0);
	Env.CodexSubsystem->SaveCodexToDisk(DisabledSaveSlot);
	TestFalse(TEXT("Disk save slot not created when bEnableDiskPersistence is false"),
		UGameplayStatics::DoesSaveGameExist(DisabledSaveSlot, 0));

	// 4. 消除两处假阳性（H-18）：重置状态、使用未解锁条目测首获门控、补测交互门控、全注册条目测批次上限
	Env.CodexSubsystem->ClearUnlockedFactsForTest();

	CustomConfig = OC_CodexTestsPrivate::MakeCleanTestConfig(Env.IsolatedSaveSlot);
	CustomConfig.RegistryAndUnlock.bEnableFirstAcquisitionUnlock = false;
	CustomConfig.RegistryAndUnlock.bEnableInteractionUnlock = false;
	CustomConfig.NetworkAndAntiCheat.MaxClientSyncBatchSize = 2;
	UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomConfig);

	TestTrue(TEXT("GetFirstAcquisitionItemTags empty when disabled"), Env.CodexSubsystem->GetFirstAcquisitionItemTags().IsEmpty());

	UOC_CodexNetworkComponent* NetComp = nullptr;
	APlayerController* PC = Env.SpawnTestPlayerController(false, NetComp, TEXT("TestGateNetComp"));
	if (!TestNotNull(TEXT("PlayerController spawned for gate tests"), PC)
		|| !TestNotNull(TEXT("NetComp registered for gate tests"), NetComp))
	{
		return false;
	}

	TestFalse(TEXT("First-acquisition test entry starts locked"),
		NetComp->HasUnlockedEntry(TAG_Codex_Test_FirstAcquisitionEntry));
	NetComp->NotifyItemAcquired(TAG_GameItems_Test_CodexItem, 1);
	TestFalse(TEXT("NotifyItemAcquired blocked when bEnableFirstAcquisitionUnlock is false"),
		NetComp->HasUnlockedEntry(TAG_Codex_Test_FirstAcquisitionEntry));

	AOC_TestDisplayableActor* DisplayActor = Env.World->SpawnActor<AOC_TestDisplayableActor>(AOC_TestDisplayableActor::StaticClass());
	if (!TestNotNull(TEXT("DisplayableActor spawned for interaction gate test"), DisplayActor)) return false;
	DisplayActor->SetRole(ROLE_Authority);
	DisplayActor->CodexMetadata = EntryB;

	NetComp->NotifyActorInteracted(DisplayActor);
	TestFalse(TEXT("NotifyActorInteracted blocked when bEnableInteractionUnlock is false"),
		NetComp->HasUnlockedEntry(TAG_Codex_Test_AuthorizedEntry));

	// 三个测试 Tag 均已提前注册，消除未注册 Tag 掩盖批次上限的假阳性
	const TArray<FGameplayTag> WithinBatch = { TAG_Codex_Test_MockEntry.GetTag(), TAG_Codex_Test_AuthorizedEntry.GetTag() };
	const TArray<FGameplayTag> OversizedBatch = { TAG_Codex_Test_MockEntry.GetTag(), TAG_Codex_Test_AuthorizedEntry.GetTag(), TAG_Codex_Test_FirstAcquisitionEntry.GetTag() };
	TestTrue(TEXT("RPC validation accepts registered batch within MaxClientSyncBatchSize=2"),
		NetComp->Server_SyncInitialUnlockedEntries_Validate(WithinBatch));
	TestFalse(TEXT("RPC validation rejects registered batch exceeding MaxClientSyncBatchSize=2"),
		NetComp->Server_SyncInitialUnlockedEntries_Validate(OversizedBatch));

	// 打开门控后正向验证首获与交互均可真实解锁
	CustomConfig.RegistryAndUnlock.bEnableFirstAcquisitionUnlock = true;
	CustomConfig.RegistryAndUnlock.bEnableInteractionUnlock = true;
	UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomConfig);
	NetComp->NotifyItemAcquired(TAG_GameItems_Test_CodexItem, 1);
	TestTrue(TEXT("NotifyItemAcquired succeeds once bEnableFirstAcquisitionUnlock is re-enabled"),
		NetComp->HasUnlockedEntry(TAG_Codex_Test_FirstAcquisitionEntry));
	NetComp->NotifyActorInteracted(DisplayActor);
	TestTrue(TEXT("NotifyActorInteracted succeeds once bEnableInteractionUnlock is re-enabled"),
		NetComp->HasUnlockedEntry(TAG_Codex_Test_AuthorizedEntry));

	// 5. PreviewStage 开关与倍率验证（通过 CameraPivot 与 CurrentArmLength 公开 API）
	CustomConfig = OC_CodexTestsPrivate::MakeCleanTestConfig(Env.IsolatedSaveSlot);
	CustomConfig.PreviewStage.GlobalRotationSpeedScale = 2.0f;
	CustomConfig.PreviewStage.GlobalZoomSpeedScale = 3.0f;
	CustomConfig.PreviewStage.GlobalLightIntensityScale = 2.0f;
	CustomConfig.PreviewStage.bEnablePreviewShadows = false;
	CustomConfig.PreviewStage.bEnable3DPreviewStage = true;
	UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomConfig);

	AOC_CodexPreviewStage* Stage = Env.World->SpawnActor<AOC_CodexPreviewStage>(AOC_CodexPreviewStage::StaticClass());
	if (!TestNotNull(TEXT("Stage spawned for config test"), Stage)) return false;

	Stage->ApplyStageSettings();
	TestNearlyEqual(TEXT("KeyLight intensity scaled by 2.0x"), Stage->KeyLight->Intensity, 6.0f, 0.01f);
	TestNearlyEqual(TEXT("FillLight intensity scaled by 2.0x"), Stage->FillLight->Intensity, 2.4f, 0.01f);
	TestNearlyEqual(TEXT("RimLight intensity scaled by 2.0x"), Stage->RimLight->Intensity, 5.0f, 0.01f);
	TestFalse(TEXT("PreviewStaticMesh CastShadow disabled by config"), Stage->PreviewStaticMesh->CastShadow != 0);
	TestFalse(TEXT("PreviewSkeletalMesh CastShadow disabled by config"), Stage->PreviewSkeletalMesh->CastShadow != 0);
	TestFalse(TEXT("KeyLight CastShadows disabled by config"), Stage->KeyLight->CastShadows != 0);
	TestFalse(TEXT("FillLight CastShadows remains false"), Stage->FillLight->CastShadows != 0);
	TestFalse(TEXT("RimLight CastShadows remains false"), Stage->RimLight->CastShadows != 0);

	const float StartArm = Stage->GetCurrentArmLength();
	Stage->ZoomPreview(20.0f);
	TestNearlyEqual(TEXT("ZoomPreview scaled by GlobalZoomSpeedScale=3.0"), Stage->GetCurrentArmLength(), StartArm + 60.0f, 0.01f);
	TestNearlyEqual(TEXT("CaptureComponent X immediately reflects scaled ZoomPreview"),
		Stage->CaptureComponent->GetRelativeLocation().X, -static_cast<double>(StartArm + 60.0f), 0.1);

	const FRotator StartRot = Stage->GetCameraPivotRotation();
	Stage->RotatePreview(10.0f, 15.0f);
	TestNearlyEqual(TEXT("RotatePreview Pitch scaled by GlobalRotationSpeedScale=2.0"),
		Stage->GetCameraPivotRotation().Pitch, StartRot.Pitch + 20.0, 0.01);
	TestNearlyEqual(TEXT("RotatePreview Yaw scaled by GlobalRotationSpeedScale=2.0"),
		Stage->GetCameraPivotRotation().Yaw, FRotator::NormalizeAxis(StartRot.Yaw + 30.0), 0.01);

	if (UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		UOC_CodexEntryDataMock* PreviewEntry = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
		FOC_CodexFragment_3DPreview PreviewFrag;
		PreviewFrag.PreviewMesh = CubeMesh;
		PreviewEntry->Fragments.Add(TInstancedStruct<FOC_CodexEntryFragment>::Make<FOC_CodexFragment_3DPreview>(PreviewFrag));
		Stage->SetPreviewEntry(PreviewEntry);
		TestNotNull(TEXT("Preview active before disabling 3D preview gate"), Stage->GetActiveMeshComponent());

		CustomConfig.PreviewStage.bEnable3DPreviewStage = false;
		UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomConfig);
		Stage->ApplyStageSettings();
		TestNull(TEXT("ApplyStageSettings clears active preview when bEnable3DPreviewStage is false"), Stage->GetActiveMeshComponent());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexListenServerRemoteFirstAcqIsolationTest,
	"OmniCodex.Network.ListenServerRemoteFirstAcqIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexListenServerRemoteFirstAcqIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	OC_CodexTestsPrivate::FOC_ScopedCodexTestWorld Env;
	if (!TestTrue(TEXT("Isolated test world initialized"), Env.IsValid())) return false;

	UOC_CodexEntryDataMock* SharedItemEntry = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	SharedItemEntry->RelatedItemTag = TAG_GameItems_Test_CodexItem;
	SharedItemEntry->bUnlockOnFirstAcquisition = true;
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_FirstAcquisitionEntry, SharedItemEntry);

	UOC_CodexEntryDataMock* RemoteOnlyEntry = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_AuthorizedEntry, RemoteOnlyEntry);

	// PC1 模拟 ListenServer 房主（绑定 LocalPlayer），PC2 模拟远端客户端（无 LocalPlayer）
	UOC_CodexNetworkComponent* HostNetComp = nullptr;
	APlayerController* HostPC = Env.SpawnTestPlayerController(true, HostNetComp, TEXT("HostCodexNetComp"));
	UOC_CodexNetworkComponent* RemoteNetComp = nullptr;
	APlayerController* RemotePC = Env.SpawnTestPlayerController(false, RemoteNetComp, TEXT("RemoteCodexNetComp"));
	if (!TestNotNull(TEXT("HostPC spawned"), HostPC)
		|| !TestNotNull(TEXT("HostNetComp registered"), HostNetComp)
		|| !TestNotNull(TEXT("RemotePC spawned"), RemotePC)
		|| !TestNotNull(TEXT("RemoteNetComp registered"), RemoteNetComp))
	{
		return false;
	}

	TestTrue(TEXT("HostPC classified as local controller"), HostPC->IsLocalController());
	TestFalse(TEXT("RemotePC classified as remote controller"), RemotePC->IsLocalController());

	// 房主先解锁条目 A，使共享 GameInstance 下的本地 CodexSubsystem 已标记该条目已解锁
	HostNetComp->NotifyItemAcquired(TAG_GameItems_Test_CodexItem, 1);
	TestTrue(TEXT("Host authoritative component unlocked entry A"), HostNetComp->HasUnlockedEntry(TAG_Codex_Test_FirstAcquisitionEntry));
	TestTrue(TEXT("Host local CodexSubsystem mirrors unlocked entry A"), Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_FirstAcquisitionEntry));
	TestFalse(TEXT("Remote player has not unlocked entry A yet"), RemoteNetComp->HasUnlockedEntry(TAG_Codex_Test_FirstAcquisitionEntry));

	// 回归锁死 C-01：远端玩家首获同一物品时，绝不能被房主本地 CodexSubsystem 的进度阻断
	RemoteNetComp->NotifyItemAcquired(TAG_GameItems_Test_CodexItem, 1);
	TestTrue(TEXT("Remote player unlocks entry A independently of host CodexSubsystem progress"),
		RemoteNetComp->HasUnlockedEntry(TAG_Codex_Test_FirstAcquisitionEntry));

	// 反向隔离验证：远端玩家单独解锁条目 B 不得污染房主本地 CodexSubsystem
	RemoteNetComp->ServerUnlockEntry(TAG_Codex_Test_AuthorizedEntry);
	TestTrue(TEXT("Remote player holds entry B"), RemoteNetComp->HasUnlockedEntry(TAG_Codex_Test_AuthorizedEntry));
	TestFalse(TEXT("Host CodexSubsystem unaffected by remote player unlock"),
		Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_AuthorizedEntry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexServerRestoreEmptyAndVersionTest,
	"OmniCodex.Network.ServerRestoreEmptyAndVersion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexServerRestoreEmptyAndVersionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	OC_CodexTestsPrivate::FOC_ScopedCodexTestWorld Env;
	if (!TestTrue(TEXT("Isolated test world initialized"), Env.IsValid())) return false;

	UOC_CodexEntryDataMock* EntryA = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	EntryA->RelatedItemTag = TAG_GameItems_Test_CodexItem;
	EntryA->bUnlockOnFirstAcquisition = true;
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_FirstAcquisitionEntry, EntryA);

	UOC_CodexEntryDataMock* PollutedEntry = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_UnauthorizedEntry, PollutedEntry);

	// 1. 验证远端控制器 BeginPlay 主动递增 ReplicatedStateVersion，确保空集也可驱动首包对账（C-02）
	UOC_CodexNetworkComponent* RemoteNetComp = nullptr;
	APlayerController* RemotePC = Env.SpawnTestPlayerController(false, RemoteNetComp, TEXT("RemoteRestoreNetComp"));
	if (!TestNotNull(TEXT("RemotePC spawned"), RemotePC) || !TestNotNull(TEXT("RemoteNetComp registered"), RemoteNetComp)) return false;

	if (!RemoteNetComp->HasBegunPlay()) RemoteNetComp->BeginPlay();
	TestGreaterEqual(TEXT("Remote BeginPlay advances ReplicatedStateVersion to >= 1"),
		static_cast<int32>(RemoteNetComp->GetReplicatedStateVersion()), 1);

	// 2. 验证空数组 ServerRestoreUnlockedEntries 递增版本号、裁剪本地污染且默认不触发二次写盘（C-02 / C-04）
	UOC_CodexNetworkComponent* LocalNetComp = nullptr;
	APlayerController* LocalPC = Env.SpawnTestPlayerController(true, LocalNetComp, TEXT("LocalRestoreNetComp"));
	if (!TestNotNull(TEXT("LocalPC spawned"), LocalPC) || !TestNotNull(TEXT("LocalNetComp registered"), LocalNetComp)) return false;

	const FString SuppressCheckSlot = OC_CodexTestsPrivate::MakeUniqueTestSaveSlot(TEXT("OmniCodex_RestoreNoWrite"));
	Env.TrackSaveSlotForCleanup(SuppressCheckSlot, 0);

	TestTrue(TEXT("Inject local pollution before empty restore"),
		Env.CodexSubsystem->UnlockEntryLocal(TAG_Codex_Test_UnauthorizedEntry));
	TestTrue(TEXT("Local pollution active"), Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_UnauthorizedEntry));

	FOC_FeatureConfig ImmediatePersistConfig = OC_CodexTestsPrivate::MakeCleanTestConfig(SuppressCheckSlot);
	ImmediatePersistConfig.Persistence.bEnableDiskPersistence = true;
	ImmediatePersistConfig.Persistence.bEnableDebouncedAutoSave = false;
	UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(ImmediatePersistConfig);

	const uint32 VersionBeforeRestore = LocalNetComp->GetReplicatedStateVersion();
	LocalNetComp->ServerRestoreUnlockedEntries(TArray<FGameplayTag>());
	TestGreaterThan(TEXT("Empty ServerRestoreUnlockedEntries increments ReplicatedStateVersion"),
		static_cast<int32>(LocalNetComp->GetReplicatedStateVersion()), static_cast<int32>(VersionBeforeRestore));
	TestTrue(TEXT("Authoritative UnlockedEntries is empty"), LocalNetComp->GetUnlockedEntries().IsEmpty());
	TestFalse(TEXT("Empty authoritative restore prunes local subsystem pollution"),
		Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_UnauthorizedEntry));
	TestFalse(TEXT("Default ServerRestoreUnlockedEntries (bAllowDiskAutoSave=false) suppresses secondary disk write"),
		UGameplayStatics::DoesSaveGameExist(SuppressCheckSlot, 0));

	// 3. 验证 OnRep_ReplicatedStateVersion 在空数组场景下同样驱动本地对账裁剪（C-02）
	UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(OC_CodexTestsPrivate::MakeCleanTestConfig(Env.IsolatedSaveSlot));
	TestTrue(TEXT("Re-inject local pollution before OnRep_ReplicatedStateVersion"),
		Env.CodexSubsystem->UnlockEntryLocal(TAG_Codex_Test_UnauthorizedEntry));
	TestTrue(TEXT("Local pollution present prior to version OnRep"),
		Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_UnauthorizedEntry));
	LocalNetComp->OnRep_ReplicatedStateVersion();
	TestFalse(TEXT("OnRep_ReplicatedStateVersion prunes local pollution against empty snapshot"),
		Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_UnauthorizedEntry));

	// 4. 验证 SetInventoryRestoreInProgress 可重入嵌套计数及深度归零越界告警（M-03）
	LocalNetComp->SetInventoryRestoreInProgress(true);
	LocalNetComp->SetInventoryRestoreInProgress(true);
	LocalNetComp->SetInventoryRestoreInProgress(false);
	TestTrue(TEXT("Nested restore depth remains > 0 after first false"), LocalNetComp->IsInventoryRestoreInProgress());
	LocalNetComp->NotifyItemAcquired(TAG_GameItems_Test_CodexItem, 1);
	TestFalse(TEXT("First-acquisition suppressed while depth is 1"),
		LocalNetComp->HasUnlockedEntry(TAG_Codex_Test_FirstAcquisitionEntry));

	LocalNetComp->SetInventoryRestoreInProgress(false);
	TestFalse(TEXT("Nested restore depth returns to 0 after matching second false"), LocalNetComp->IsInventoryRestoreInProgress());

	AddExpectedMessage(TEXT("SetInventoryRestoreInProgress(false) called with depth already 0"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	LocalNetComp->SetInventoryRestoreInProgress(false);
	TestFalse(TEXT("Depth stays safely clamped at 0 on unmatched false"), LocalNetComp->IsInventoryRestoreInProgress());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexDataMetadataAndMigrationTest,
	"OmniCodex.Data.MetadataAndPostLoadMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexDataMetadataAndMigrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 验证 GetAssetRegistryTags 输出全部 4 个 OC_* 键（M-01）
	UOC_CodexEntryDataMock* Entry = NewObject<UOC_CodexEntryDataMock>(
		GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UOC_CodexEntryDataMock::StaticClass(), TEXT("DA_OC_MetadataTags")));
	if (!TestNotNull(TEXT("Metadata test entry created"), Entry)) return false;

	Entry->EntryTag = TAG_Codex_Test_ManualEntry;
	Entry->CategoryTag = TAG_Codex_Test_Category_SubA;
	Entry->RelatedItemTag = TAG_GameItems_Test_CodexItem;
	Entry->bUnlockOnFirstAcquisition = false;

	auto ReadRegistryTagValue = [](const UOC_CodexEntryData* Data, const FName Key, FString& OutValue) -> bool
	{
		FAssetRegistryTagsContextData TagsData(Data, EAssetRegistryTagsCaller::Uncategorized);
		FAssetRegistryTagsContext TagsContext(TagsData);
		Data->GetAssetRegistryTags(TagsContext);
		if (const UObject::FAssetRegistryTag* FoundTag = TagsData.Tags.Find(Key))
		{
			OutValue = FoundTag->Value;
			return true;
		}
		return false;
	};

	FString Value;
	TestTrue(TEXT("OC_EntryTag emitted"), ReadRegistryTagValue(Entry, UOC_CodexEntryData::EntryTagAssetRegistryTag, Value));
	TestEqual(TEXT("OC_EntryTag value matches"), Value, TAG_Codex_Test_ManualEntry.GetTag().ToString());

	TestTrue(TEXT("OC_CategoryTag emitted"), ReadRegistryTagValue(Entry, UOC_CodexEntryData::CategoryTagAssetRegistryTag, Value));
	TestEqual(TEXT("OC_CategoryTag value matches"), Value, TAG_Codex_Test_Category_SubA.GetTag().ToString());

	TestTrue(TEXT("OC_RelatedItemTag emitted"), ReadRegistryTagValue(Entry, UOC_CodexEntryData::RelatedItemTagAssetRegistryTag, Value));
	TestEqual(TEXT("OC_RelatedItemTag value matches"), Value, TAG_GameItems_Test_CodexItem.GetTag().ToString());

	TestTrue(TEXT("OC_UnlockOnFirstAcquisition emitted"),
		ReadRegistryTagValue(Entry, UOC_CodexEntryData::UnlockOnFirstAcquisitionAssetRegistryTag, Value));
	TestEqual(TEXT("OC_UnlockOnFirstAcquisition reports False"), Value, FString(TEXT("False")));

	Entry->bUnlockOnFirstAcquisition = true;
	TestTrue(TEXT("OC_UnlockOnFirstAcquisition re-emitted"),
		ReadRegistryTagValue(Entry, UOC_CodexEntryData::UnlockOnFirstAcquisitionAssetRegistryTag, Value));
	TestEqual(TEXT("OC_UnlockOnFirstAcquisition reports True"), Value, FString(TEXT("True")));

	// 2. 验证 CDO GetPrimaryAssetId 安全回退（M-02）
	TestFalse(TEXT("UOC_CodexEntryData CDO PrimaryAssetId is invalid"),
		GetDefault<UOC_CodexEntryData>()->GetPrimaryAssetId().IsValid());
	TestFalse(TEXT("UOC_ConfigDataAsset CDO PrimaryAssetId is invalid"),
		GetDefault<UOC_ConfigDataAsset>()->GetPrimaryAssetId().IsValid());

	// 3. 验证 PostLoad 旧版 IconTexture -> IconThumbnail 迁移与 AssetBundle 更新且不污染 Transient 包
#if WITH_EDITORONLY_DATA
	UTexture2D* SampleTexture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	if (!SampleTexture) SampleTexture = UTexture2D::CreateTransient(4, 4);
	if (TestNotNull(TEXT("Sample texture available for PostLoad migration"), SampleTexture))
	{
		UOC_CodexEntryDataMock* MigrateEntry = NewObject<UOC_CodexEntryDataMock>(
			GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UOC_CodexEntryDataMock::StaticClass(), TEXT("DA_OC_PostLoadMigrate")));
		MigrateEntry->IconTexture = SampleTexture;
		MigrateEntry->IconThumbnail.Reset();

		const bool bTransientDirtyBefore = GetTransientPackage()->IsDirty();
		MigrateEntry->PostLoad();

		TestNull(TEXT("PostLoad clears deprecated IconTexture after migration"), MigrateEntry->IconTexture.Get());
		TestEqual(TEXT("PostLoad migrates IconTexture path into IconThumbnail"),
			MigrateEntry->IconThumbnail.ToSoftObjectPath(), FSoftObjectPath(SampleTexture));
		TestEqual(TEXT("PostLoad does not dirty transient package"),
			GetTransientPackage()->IsDirty(), bTransientDirtyBefore);

		if (UAssetManager::IsInitialized() && SampleTexture->GetOutermost() != GetTransientPackage())
		{
			const FTopLevelAssetPath ExpectedTopLevelPath = FSoftObjectPath(SampleTexture).GetAssetPath();
			bool bFoundInUIBundle = false;
			for (const FAssetBundleEntry& Bundle : MigrateEntry->GetAssetBundleDataForTest().Bundles)
			{
				if (Bundle.BundleName == FName(TEXT("UI")) && Bundle.AssetPaths.Contains(ExpectedTopLevelPath))
				{
					bFoundInUIBundle = true;
					break;
				}
			}
			TestTrue(TEXT("PostLoad migrates IconThumbnail before UpdateAssetBundleData so UI bundle captures it"), bFoundInUIBundle);
		}
	}
#endif

	// 4. 验证 FindMutableFragment、FindEntryDataByTag、FindOrLoadEntryDataByTag、ReleaseLoadedEntryCache 与 GetEntryTagsByRelatedItem（H-20）
	FOC_CodexFragment_Lore LoreFrag;
	LoreFrag.UnlockMasteryStage = 1;
	Entry->Fragments.Add(TInstancedStruct<FOC_CodexEntryFragment>::Make<FOC_CodexFragment_Lore>(LoreFrag));
	if (FOC_CodexFragment_Lore* MutableLore = Entry->FindMutableFragment<FOC_CodexFragment_Lore>())
	{
		MutableLore->UnlockMasteryStage = 4;
	}
	const FOC_CodexFragment_Lore* ConstLore = Entry->FindFragment<FOC_CodexFragment_Lore>();
	if (TestNotNull(TEXT("Lore fragment present"), ConstLore))
	{
		TestEqual(TEXT("FindMutableFragment updates fragment in place"), ConstLore->UnlockMasteryStage, 4);
	}

	OC_CodexTestsPrivate::FOC_ScopedCodexTestWorld Env;
	if (!TestTrue(TEXT("Isolated test world initialized"), Env.IsValid())) return false;

	UOC_CodexEntryDataMock* AutoEntry = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	AutoEntry->RelatedItemTag = TAG_GameItems_Test_CodexItem;
	AutoEntry->bUnlockOnFirstAcquisition = true;
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_FirstAcquisitionEntry, AutoEntry);

	UOC_CodexEntryDataMock* ManualEntry = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	ManualEntry->RelatedItemTag = TAG_GameItems_Test_CodexItem;
	ManualEntry->bUnlockOnFirstAcquisition = false;
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_ManualEntry, ManualEntry);

	TestSamePtr(TEXT("FindEntryDataByTag locates cached manual entry"),
		Env.CodexSubsystem->FindEntryDataByTag(TAG_Codex_Test_ManualEntry), static_cast<UOC_CodexEntryData*>(ManualEntry));
	TestSamePtr(TEXT("FindOrLoadEntryDataByTag returns cached manual entry"),
		Env.CodexSubsystem->FindOrLoadEntryDataByTag(TAG_Codex_Test_ManualEntry), static_cast<UOC_CodexEntryData*>(ManualEntry));
	TestNull(TEXT("FindOrLoadEntryDataByTag returns nullptr for unknown tag"),
		Env.CodexSubsystem->FindOrLoadEntryDataByTag(TAG_Codex_Test_UnauthorizedEntry));

	const TArray<FGameplayTag> RelatedTags = Env.CodexSubsystem->GetEntryTagsByRelatedItem(TAG_GameItems_Test_CodexItem);
	TestEqual(TEXT("GetEntryTagsByRelatedItem returns both automatic and manual entries"), RelatedTags.Num(), 2);
	TestTrue(TEXT("GetEntryTagsByRelatedItem contains automatic entry"), RelatedTags.Contains(TAG_Codex_Test_FirstAcquisitionEntry));
	TestTrue(TEXT("GetEntryTagsByRelatedItem contains manual non-first-acquisition entry"), RelatedTags.Contains(TAG_Codex_Test_ManualEntry));

	Env.CodexSubsystem->ReleaseLoadedEntryCache();
	TestNull(TEXT("ReleaseLoadedEntryCache clears loaded UOC_CodexEntryData map"),
		Env.CodexSubsystem->FindEntryDataByTag(TAG_Codex_Test_ManualEntry));
	TestEqual(TEXT("ReleaseLoadedEntryCache retains lightweight RelatedItem metadata index"),
		Env.CodexSubsystem->GetEntryTagsByRelatedItem(TAG_GameItems_Test_CodexItem).Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexListObjectAndFilterTest,
	"OmniCodex.UI.ListObjectAndVisibilityFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexListObjectAndFilterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	ON_SCOPE_EXIT
	{
		UOC_DeveloperSettings::ClearRuntimeConfigOverride();
	};

	UOC_CodexEntryDataMock* EntryA = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	EntryA->EntryTag = TAG_Codex_Test_AuthorizedEntry;

	UOC_CodexEntryDataMock* EntryB = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	EntryB->EntryTag = TAG_Codex_Test_ManualEntry;

	UOC_CodexListObject* UnlockedObj = UOC_CodexListObject::CreateCodexListObject(GetTransientPackage(), EntryA, true);
	UOC_CodexListObject* LockedObj = UOC_CodexListObject::CreateCodexListObject(GetTransientPackage(), EntryB, false);
	UOC_CodexListObject* MissingDataObj = UOC_CodexListObject::CreateCodexListObject(GetTransientPackage(), nullptr, true);
	if (!TestNotNull(TEXT("Unlocked list object created"), UnlockedObj)
		|| !TestNotNull(TEXT("Locked list object created"), LockedObj)
		|| !TestNotNull(TEXT("MissingData list object created"), MissingDataObj))
	{
		return false;
	}

	TestSamePtr(TEXT("Factory assigns CodexEntryData"), UnlockedObj->CodexEntryData.Get(), static_cast<const UOC_CodexEntryData*>(EntryA));
	TestTrue(TEXT("Factory assigns bIsUnlocked=true"), UnlockedObj->bIsUnlocked);
	TestFalse(TEXT("Factory assigns bIsUnlocked=false"), LockedObj->bIsUnlocked);

	LockedObj->SetIsUnlocked(true);
	TestTrue(TEXT("SetIsUnlocked updates flag to true"), LockedObj->bIsUnlocked);
	LockedObj->SetIsUnlocked(false);
	LockedObj->SetCodexEntryData(EntryA);
	TestSamePtr(TEXT("SetCodexEntryData updates reference"), LockedObj->CodexEntryData.Get(), static_cast<const UOC_CodexEntryData*>(EntryA));
	LockedObj->SetCodexEntryData(EntryB);

	const TArray<UOC_CodexListObject*> RawItems = { nullptr, MissingDataObj, UnlockedObj, LockedObj };

	// bShowLockedEntriesInUI = true：保留已解锁和未解锁有效条目，过滤空指针与缺失 DataAsset 条目
	FOC_FeatureConfig UIConfig;
	UIConfig.UIPresentation.bShowLockedEntriesInUI = true;
	UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(UIConfig);

	const TArray<UOC_CodexListObject*> VisibleWithLocked = UOC_CodexEntryWidget::FilterVisibleListObjects(RawItems);
	TestEqual(TEXT("FilterVisibleListObjects keeps both unlocked and locked valid entries when bShowLockedEntriesInUI=true"),
		VisibleWithLocked.Num(), 2);
	if (VisibleWithLocked.Num() == 2)
	{
		TestSamePtr(TEXT("First visible entry is UnlockedObj"), VisibleWithLocked[0], UnlockedObj);
		TestSamePtr(TEXT("Second visible entry is LockedObj"), VisibleWithLocked[1], LockedObj);
	}

	// bShowLockedEntriesInUI = false：前置剔除未解锁条目避免 TileView 空洞（H-14）
	UIConfig.UIPresentation.bShowLockedEntriesInUI = false;
	UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(UIConfig);

	const TArray<UOC_CodexListObject*> VisibleUnlockedOnly = UOC_CodexEntryWidget::FilterVisibleListObjects(RawItems);
	TestEqual(TEXT("FilterVisibleListObjects filters out locked entries when bShowLockedEntriesInUI=false"),
		VisibleUnlockedOnly.Num(), 1);
	if (VisibleUnlockedOnly.Num() == 1)
	{
		TestSamePtr(TEXT("Only UnlockedObj survives filtering"), VisibleUnlockedOnly[0], UnlockedObj);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_CodexCategorySortAndResetBroadcastTest,
	"OmniCodex.System.CategorySortAndResetBroadcast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_CodexCategorySortAndResetBroadcastTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	OC_CodexTestsPrivate::FOC_ScopedCodexTestWorld Env;
	if (!TestTrue(TEXT("Isolated test world initialized"), Env.IsValid())) return false;

	// 逆序注册 3 个跨父子分类条目，验证 QueryEntriesByCategory 确定性字典序（H-04）
	UOC_CodexEntryDataMock* EntryGamma = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	EntryGamma->CategoryTag = TAG_Codex_Test_Category_SubA;
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_SortGamma, EntryGamma);

	UOC_CodexEntryDataMock* EntryAlpha = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	EntryAlpha->CategoryTag = TAG_Codex_Test_Category;
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_SortAlpha, EntryAlpha);

	UOC_CodexEntryDataMock* EntryBeta = NewObject<UOC_CodexEntryDataMock>(GetTransientPackage());
	EntryBeta->CategoryTag = TAG_Codex_Test_Category_SubA;
	Env.CodexSubsystem->AddTestEntry(TAG_Codex_Test_SortBeta, EntryBeta);

	const TArray<UOC_CodexEntryData*> SortedResults = Env.CodexSubsystem->QueryEntriesByCategory(TAG_Codex_Test_Category);
	TestEqual(TEXT("Parent category query collects all 3 entries across hierarchy"), SortedResults.Num(), 3);
	if (SortedResults.Num() == 3)
	{
		TestEqual(TEXT("Sorted index 0 is Alpha"), SortedResults[0]->EntryTag, TAG_Codex_Test_SortAlpha.GetTag());
		TestEqual(TEXT("Sorted index 1 is Beta"), SortedResults[1]->EntryTag, TAG_Codex_Test_SortBeta.GetTag());
		TestEqual(TEXT("Sorted index 2 is Gamma"), SortedResults[2]->EntryTag, TAG_Codex_Test_SortGamma.GetTag());
	}

	// 验证读盘恢复多条记录仅触发单次 OnCodexStateReset 广播，消除逐条 O(N) UI 广播风暴（H-05）
	const FString IsolatedSlot = Env.IsolatedSaveSlot;
	FOC_FeatureConfig PersistConfig = OC_CodexTestsPrivate::MakeCleanTestConfig(IsolatedSlot);
	PersistConfig.Persistence.bEnableDiskPersistence = true;
	PersistConfig.Persistence.bEnableDebouncedAutoSave = false;
	UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(PersistConfig);

	TestTrue(TEXT("Unlock Alpha"), Env.CodexSubsystem->UnlockEntryLocal(TAG_Codex_Test_SortAlpha));
	TestTrue(TEXT("Unlock Beta"), Env.CodexSubsystem->UnlockEntryLocal(TAG_Codex_Test_SortBeta));
	TestTrue(TEXT("Unlock Gamma"), Env.CodexSubsystem->UnlockEntryLocal(TAG_Codex_Test_SortGamma));
	Env.CodexSubsystem->SaveCodexToDisk(IsolatedSlot);

	Env.CodexSubsystem->ClearUnlockedFactsForTest();

	UOC_CodexTestDelegateSink* Sink = NewObject<UOC_CodexTestDelegateSink>(GetTransientPackage());
	if (!TestNotNull(TEXT("Delegate sink created"), Sink)) return false;
	Env.CodexSubsystem->OnCodexStateReset.AddDynamic(Sink, &UOC_CodexTestDelegateSink::HandleStateReset);
	Env.CodexSubsystem->OnCodexEntryStateChanged.AddDynamic(Sink, &UOC_CodexTestDelegateSink::HandleEntryStateChanged);
	Env.CodexSubsystem->OnCodexEntryStateUpdated.AddDynamic(Sink, &UOC_CodexTestDelegateSink::HandleEntryStateUpdated);

	Env.CodexSubsystem->LoadCodexFromDisk(IsolatedSlot);
	TestEqual(TEXT("Loading 3 entries fires OnCodexStateReset exactly once"), Sink->StateResetCount, 1);
	TestEqual(TEXT("Loading 3 entries fires zero OnCodexEntryStateChanged broadcasts"), Sink->StateChangedCount, 0);
	TestEqual(TEXT("Loading 3 entries fires zero OnCodexEntryStateUpdated broadcasts"), Sink->StateUpdatedCount, 0);
	TestTrue(TEXT("Alpha restored after LoadCodexFromDisk"), Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_SortAlpha));
	TestTrue(TEXT("Beta restored after LoadCodexFromDisk"), Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_SortBeta));
	TestTrue(TEXT("Gamma restored after LoadCodexFromDisk"), Env.CodexSubsystem->IsEntryUnlocked(TAG_Codex_Test_SortGamma));

	// 验证总开关关闭时 QueryEntriesByCategory 返回空集
	PersistConfig.RegistryAndUnlock.bEnableCodexSystem = false;
	UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(PersistConfig);
	TestTrue(TEXT("QueryEntriesByCategory returns empty when bEnableCodexSystem is false"),
		Env.CodexSubsystem->QueryEntriesByCategory(TAG_Codex_Test_Category).IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
