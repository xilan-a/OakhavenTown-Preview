// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/GameModeBase.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "Materials/Material.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Framework/SDQ_ShowcaseGameMode.h"
#include "Actors/SDQ_ShowcaseLevelBuilder.h"
#include "Actors/SDQ_ShowcaseBoothSign.h"
#include "Actors/SDQ_ShowcaseNPC.h"
#include "Actors/SDQ_ShowcaseLocationZone.h"
#include "Actors/SDQ_ShowcaseActionPedestal.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PassiveDialogueComponent.h"
#include "Utils/SDQ_ShowcaseFontUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_ShowcaseMapSetupTest,
	"SimpleDialogue_Quest.Showcase.SetupProvingGroundMap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_ShowcaseMapSetupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 复用 ShowcaseFontUtils 确保 M_SDQ_Master 材质资产含 Color 参数并落盘
	UMaterial* MasterMat = FSDQ_ShowcaseFontUtils::EnsureMasterMaterialAssetSaved();
	TestNotNull(TEXT("M_SDQ_Master should exist and save with Color parameter"), MasterMat);

	// 2. 加载或创建 L_SDQ_ProvingGround 测试地图
	const FString MapAssetPath = TEXT("/SimpleDialogue_Quest/SimpleDialogue_QuestLevel/Maps/L_SDQ_ProvingGround");
	UWorld* World = nullptr;
	if (FPackageName::DoesPackageExist(MapAssetPath))
	{
		World = UEditorLoadingAndSavingUtils::LoadMap(MapAssetPath);
	}
	else
	{
		World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	}
	TestNotNull(TEXT("L_SDQ_ProvingGround map should load or create successfully"), World);
	if (!World) return false;

	AWorldSettings* WS = World->GetWorldSettings();
	TestNotNull(TEXT("WorldSettings should exist"), WS);
	if (!WS) return false;

	UClass* GameModeClass = ASDQ_ShowcaseGameMode::StaticClass();
	TestNotNull(TEXT("SDQ_ShowcaseGameMode class should resolve"), GameModeClass);
	if (GameModeClass)
	{
		WS->Modify();
		WS->DefaultGameMode = GameModeClass;
	}

	UClass* BuilderClass = ASDQ_ShowcaseLevelBuilder::StaticClass();
	TestNotNull(TEXT("SDQ_ShowcaseLevelBuilder class should resolve"), BuilderClass);
	if (!BuilderClass) return false;

	UClass* SignClass = ASDQ_ShowcaseBoothSign::StaticClass();
	TestNotNull(TEXT("SDQ_ShowcaseBoothSign class should resolve"), SignClass);

	UClass* NPCClass = ASDQ_ShowcaseNPC::StaticClass();
	TestNotNull(TEXT("SDQ_ShowcaseNPC class should resolve"), NPCClass);

	UClass* ZoneClass = ASDQ_ShowcaseLocationZone::StaticClass();
	TestNotNull(TEXT("SDQ_ShowcaseLocationZone class should resolve"), ZoneClass);

	UClass* PedestalClass = ASDQ_ShowcaseActionPedestal::StaticClass();
	TestNotNull(TEXT("SDQ_ShowcaseActionPedestal class should resolve"), PedestalClass);

	AActor* BuilderActor = nullptr;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->GetClass() == BuilderClass)
		{
			BuilderActor = *It;
			break;
		}
	}

	if (!BuilderActor)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		BuilderActor = World->SpawnActor<AActor>(BuilderClass, FVector(0.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
		TestNotNull(TEXT("Spawned SDQ_ShowcaseLevelBuilder"), BuilderActor);
	}
	if (!BuilderActor) return false;

	bool bHasPlayerStart = false;
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		bHasPlayerStart = true;
		break;
	}

	if (!bHasPlayerStart)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		APlayerStart* Start = World->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), FVector(0.f, 0.f, 100.f), FRotator(0.f, -90.f, 0.f), SpawnParams);
		TestNotNull(TEXT("Spawned APlayerStart"), Start);
	}

	// [BugFix] 在重建前彻底清理关卡中历史残留的所有旧展示 Actor（排除 Builder、PlayerStart、WorldSettings），确保全量重建零冗余零双份
	TArray<AActor*> StaleShowcaseActors;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor) || Actor == BuilderActor || Actor->IsA<APlayerStart>() || Actor->IsA<AWorldSettings>()) continue;
		const bool bIsShowcase = (SignClass && Actor->IsA(SignClass))
			|| (NPCClass && Actor->IsA(NPCClass))
			|| (ZoneClass && Actor->IsA(ZoneClass))
			|| (PedestalClass && Actor->IsA(PedestalClass))
			|| Actor->ActorHasTag(FName(TEXT("SDQ_ShowcaseStaticMesh")));
		if (bIsShowcase) StaleShowcaseActors.Add(Actor);
	}
	for (AActor* StaleActor : StaleShowcaseActors) World->EditorDestroyActor(StaleActor, true);

	// [BugFix] 触发全场景重新构建，将全图展示 Actor 刷新到最新规范（统一 Z=125.f、权威无孤儿）
	UFunction* BuildFunc = BuilderActor->FindFunction(TEXT("BuildShowcaseLevel"));
	TestNotNull(TEXT("BuildShowcaseLevel function should exist on SDQ_ShowcaseLevelBuilder"), BuildFunc);
	if (BuildFunc) BuilderActor->ProcessEvent(BuildFunc, nullptr);

	// [BugFix] 保存前断言验证：确认地图中展示对象数量、高度、立牌编号连续性与 NPC Tag 唯一性完全符合规格
	int32 SignCount = 0;
	int32 NPCCount = 0;
	int32 ZoneCount = 0;
	int32 PedestalCount = 0;
	int32 Zone09PassiveNPCCount = 0;
	bool bFoundZone09Sign = false;
	bool bAllSignsAtHeight125 = true;
	TSet<int32> SeenBoothNumbers;
	TSet<FGameplayTag> SeenNPCTags;

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor)) continue;

		if (SignClass && Actor->IsA(SignClass))
		{
			++SignCount;
			const float SignZ = Actor->GetActorLocation().Z;
			if (!FMath::IsNearlyEqual(SignZ, 125.f, 1.f))
			{
				bAllSignsAtHeight125 = false;
				AddError(FString::Printf(TEXT("Sign '%s' is at Z=%.1f, expected 125.0"), *Actor->GetName(), SignZ));
			}
			if (const ASDQ_ShowcaseBoothSign* BoothSign = Cast<ASDQ_ShowcaseBoothSign>(Actor))
			{
				for (int32 BoothIdx = 0; BoothIdx <= 9; ++BoothIdx)
				{
					const FString ExpectedPrefix = FString::Printf(TEXT("展区 %02d"), BoothIdx);
					if (BoothSign->Title.Contains(ExpectedPrefix))
					{
						TestFalse(FString::Printf(TEXT("Booth sign number %02d should not be duplicated"), BoothIdx),
							SeenBoothNumbers.Contains(BoothIdx));
						SeenBoothNumbers.Add(BoothIdx);
					}
				}

				if (BoothSign->Title.Contains(TEXT("展区 09")))
				{
					bFoundZone09Sign = true;
					TestTrue(TEXT("Zone 09 sign should be placed at (+3400, 0, 125)"),
						FVector::DistSquared(BoothSign->GetActorLocation(), FVector(3400.f, 0.f, 125.f)) <= 4.f);
				}
			}
		}
		else if (NPCClass && Actor->IsA(NPCClass))
		{
			++NPCCount;
			TestTrue(FString::Printf(TEXT("NPC '%s' must replicate"), *Actor->GetName()), Actor->GetIsReplicated());

			if (const ASDQ_ShowcaseNPC* ShowcaseNPC = Cast<ASDQ_ShowcaseNPC>(Actor))
			{
				const USDQ_DialogueComponent* ActiveComp = ShowcaseNPC->GetDialogueComponent();
				TestNotNull(FString::Printf(TEXT("NPC '%s' must own DialogueComponent"), *Actor->GetName()), ActiveComp);
				if (ActiveComp)
				{
					TestTrue(FString::Printf(TEXT("NPC '%s' must have a valid NPCTag"), *Actor->GetName()),
						ActiveComp->NPCTag.IsValid());
					if (ActiveComp->NPCTag.IsValid())
					{
						TestFalse(FString::Printf(TEXT("NPC '%s' NPCTag '%s' must be unique across all showcase NPCs"),
							*Actor->GetName(), *ActiveComp->NPCTag.ToString()),
							SeenNPCTags.Contains(ActiveComp->NPCTag));
						SeenNPCTags.Add(ActiveComp->NPCTag);
					}
				}

				USDQ_PassiveDialogueComponent* PassiveComp = ShowcaseNPC->GetPassiveDialogueComponent();
				TestNotNull(FString::Printf(TEXT("NPC '%s' must own PassiveDialogueComponent"), *Actor->GetName()), PassiveComp);
				if (PassiveComp && PassiveComp->PassiveDialogues.Num() > 0)
				{
					++Zone09PassiveNPCCount;
					if (ActiveComp)
					{
						for (const USDQ_DialogueAsset* PassiveDA : PassiveComp->PassiveDialogues)
						{
							TestNotNull(FString::Printf(TEXT("Zone 09 NPC '%s' passive asset must be valid"), *Actor->GetName()), PassiveDA);
							TestFalse(FString::Printf(TEXT("Zone 09 NPC '%s' PassiveDialogues must be isolated from AvailableDialogues"), *Actor->GetName()),
								ActiveComp->AvailableDialogues.Contains(PassiveDA));
						}
					}
				}
			}

			TArray<UStaticMeshComponent*> Meshes;
			Actor->GetComponents<UStaticMeshComponent>(Meshes);
			for (UStaticMeshComponent* Mesh : Meshes)
			{
				if (Mesh && Mesh->GetName().Contains(TEXT("VisualBody")))
				{
					TestEqual(FString::Printf(TEXT("NPC '%s' VisualBody must block ECC_Visibility"), *Actor->GetName()),
						Mesh->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
				}
			}

			TArray<UWidgetComponent*> Widgets;
			Actor->GetComponents<UWidgetComponent>(Widgets);
			for (UWidgetComponent* Widget : Widgets)
			{
				if (Widget)
				{
					TestEqual(FString::Printf(TEXT("NPC '%s' Widget '%s' must have NoCollision"), *Actor->GetName(), *Widget->GetName()),
						Widget->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
				}
			}
		}
		else if (PedestalClass && Actor->IsA(PedestalClass))
		{
			++PedestalCount;
			TestTrue(FString::Printf(TEXT("Pedestal '%s' must replicate"), *Actor->GetName()), Actor->GetIsReplicated());

			TArray<UStaticMeshComponent*> Meshes;
			Actor->GetComponents<UStaticMeshComponent>(Meshes);
			for (UStaticMeshComponent* Mesh : Meshes)
			{
				if (Mesh && (Mesh->GetName().Contains(TEXT("PedestalMesh")) || Mesh->GetName().Contains(TEXT("TopOrbMesh"))))
				{
					TestEqual(FString::Printf(TEXT("Pedestal '%s' mesh '%s' must block ECC_Visibility"), *Actor->GetName(), *Mesh->GetName()),
						Mesh->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
				}
			}

			TArray<UWidgetComponent*> Widgets;
			Actor->GetComponents<UWidgetComponent>(Widgets);
			for (UWidgetComponent* Widget : Widgets)
			{
				if (Widget)
				{
					TestEqual(FString::Printf(TEXT("Pedestal '%s' Widget '%s' must have NoCollision"), *Actor->GetName(), *Widget->GetName()),
						Widget->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
				}
			}
		}
		else if (ZoneClass && Actor->IsA(ZoneClass))
		{
			++ZoneCount;
		}
	}

	TestEqual(TEXT("Map should contain exactly 10 ASDQ_ShowcaseBoothSign actors"), SignCount, 10);
	TestEqual(TEXT("Map should contain exactly 16 ASDQ_ShowcaseNPC actors"), NPCCount, 16);
	TestEqual(TEXT("All 16 Showcase NPCs should have mutually distinct valid NPCTags"), SeenNPCTags.Num(), 16);
	TestEqual(TEXT("Booth signs should continuously cover zones 00 through 09"), SeenBoothNumbers.Num(), 10);
	for (int32 BoothIdx = 0; BoothIdx <= 9; ++BoothIdx)
	{
		TestTrue(FString::Printf(TEXT("Booth sign for zone %02d should exist with no gaps"), BoothIdx),
			SeenBoothNumbers.Contains(BoothIdx));
	}
	TestEqual(TEXT("Map should contain exactly 2 ASDQ_ShowcaseLocationZone actors"), ZoneCount, 2);
	TestTrue(TEXT("Map should contain ASDQ_ShowcaseActionPedestal actors"), PedestalCount > 0);
	TestTrue(TEXT("All ASDQ_ShowcaseBoothSign actors should be at Z=125.0"), bAllSignsAtHeight125);
	TestTrue(TEXT("Map should contain Zone 09 Passive Dialogue ASDQ_ShowcaseBoothSign"), bFoundZone09Sign);
	TestEqual(TEXT("Zone 09 should contain exactly 3 NPCs with PassiveDialogues.Num() > 0"), Zone09PassiveNPCCount, 3);

	const FString MapFilename = FPackageName::LongPackageNameToFilename(
		MapAssetPath, FPackageName::GetMapPackageExtension());
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(MapFilename), true);
	const bool bSaved = UEditorLoadingAndSavingUtils::SaveMap(World, MapAssetPath);
	TestTrue(TEXT("L_SDQ_ProvingGround should save successfully"), bSaved);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
