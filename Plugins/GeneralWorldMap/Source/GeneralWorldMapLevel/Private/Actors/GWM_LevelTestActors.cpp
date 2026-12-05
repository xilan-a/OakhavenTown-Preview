// Copyright @Xilan. Showcase Level & QA Testbed Interactive Actors.

#include "Actors/GWM_LevelTestActors.h"
#include "Framework/GWM_LevelPlayerController.h"
#include "UI/GWM_LevelControlCenterWidget.h"
#include "Utils/GWM_LevelFontUtils.h"
#include "Utils/GWM_LevelTags.h"
#include "Actors/GWM_LevelArenaBuilder.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Types/GWM_Tags.h"
#include "SaveGame/GWM_SaveGame.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Components/BoxComponent.h"
#include "Components/TextRenderComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "GWM_Showcase"

namespace GWM_TestActorsInternal
{
	static void ApplyShapeColorCached(
		UStaticMeshComponent* MeshComp,
		UObject* Outer,
		UMaterialInterface* BaseMat,
		TObjectPtr<UMaterialInstanceDynamic>& CachedMID,
		const FLinearColor& Color)
	{
		if (!MeshComp || !Outer) return;
		if (!IsValid(CachedMID))
		{
			UMaterialInterface* MatToUse = BaseMat ? BaseMat : MeshComp->GetMaterial(0);
			if (!MatToUse) return;
			CachedMID = UMaterialInstanceDynamic::Create(MatToUse, Outer);
			if (CachedMID) MeshComp->SetMaterial(0, CachedMID);
		}
		if (IsValid(CachedMID))
		{
			CachedMID->SetVectorParameterValue(TEXT("Color"), Color);
			CachedMID->SetVectorParameterValue(TEXT("BaseColor"), Color);
		}
	}
}

// ============================================================================
// AGWM_LevelInteractPedestal
// ============================================================================
AGWM_LevelInteractPedestal::AGWM_LevelInteractPedestal(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SceneRoot->SetMobility(EComponentMobility::Movable);
	RootComponent = SceneRoot;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded()) CubeMeshAsset = CubeFinder.Object;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderFinder.Succeeded()) CylinderMeshAsset = CylinderFinder.Object;

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (MatFinder.Succeeded()) BasicShapeMaterialAsset = MatFinder.Object;

	BaseMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BaseMesh"));
	BaseMesh->SetupAttachment(RootComponent);
	BaseMesh->SetMobility(EComponentMobility::Movable);
	BaseMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 55.0f));
	BaseMesh->SetRelativeScale3D(FVector(0.9f, 0.9f, 1.1f));
	if (CylinderMeshAsset) BaseMesh->SetStaticMesh(CylinderMeshAsset);

	InteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionBox"));
	InteractionBox->SetupAttachment(RootComponent);
	InteractionBox->InitBoxExtent(FVector(100.0f, 100.0f, 100.0f));
	InteractionBox->SetCollisionProfileName(TEXT("Trigger"));

	TitleLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleLabel"));
	TitleLabel->SetupAttachment(RootComponent);
	TitleLabel->SetRelativeLocation(FVector(0.0f, 0.0f, 110.0f));
	TitleLabel->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	TitleLabel->SetWorldSize(26.0f);
	TitleLabel->SetTextRenderColor(FColor(255, 220, 100, 255));

	InstructionLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("InstructionLabel"));
	InstructionLabel->SetupAttachment(RootComponent);
	InstructionLabel->SetRelativeLocation(FVector(0.0f, 0.0f, 85.0f));
	InstructionLabel->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	InstructionLabel->SetWorldSize(18.0f);
	InstructionLabel->SetTextRenderColor(FColor(180, 220, 255, 255));
	InstructionLabel->SetText(LOCTEXT("DefaultPedestalInteract", "[按 F 键交互 / Interact]"));

	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(2.0f);
	SetMinNetUpdateFrequency(0.5f);
}

void AGWM_LevelInteractPedestal::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AGWM_LevelInteractPedestal, RepSetup, COND_InitialOnly);
	DOREPLIFETIME(AGWM_LevelInteractPedestal, bLateBossQuestActive);
}

void AGWM_LevelInteractPedestal::SetupPedestal(
	EGWM_PedestalActionType InActionType,
	const FText& InTitle,
	const FText& InInstructionText,
	const FLinearColor& InColor,
	bool bInUseCubeBase,
	const FVector& InBaseScale)
{
	ActionType = InActionType;
	PedestalTitle = InTitle;
	InstructionText = InInstructionText;
	PedestalColor = InColor;

	RepSetup.ActionType = InActionType;
	RepSetup.PedestalTitle = InTitle;
	RepSetup.InstructionText = InInstructionText;
	RepSetup.PedestalColor = InColor;
	RepSetup.bUseCubeBase = bInUseCubeBase;
	RepSetup.BaseScale = InBaseScale;
	RepSetup.bHasRepSetup = true;

	OnRep_Setup();
}

void AGWM_LevelInteractPedestal::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority() && !RepSetup.bHasRepSetup)
	{
		RepSetup.ActionType = ActionType;
		RepSetup.PedestalTitle = PedestalTitle;
		RepSetup.InstructionText = InstructionText;
		RepSetup.PedestalColor = PedestalColor;
		RepSetup.bHasRepSetup = true;
	}

	OnRep_Setup();
	if (bLateBossQuestActive) SyncLateBossQuestSource();

	// 除需动态同步 bLateBossQuestActive 的延迟刷怪台外，静态基座进入休眠以节省复制开销
	if (HasAuthority() && ActionType != EGWM_PedestalActionType::TriggerLateBossSpawn)
	{
		SetNetDormancy(DORM_DormantAll);
	}
}

void AGWM_LevelInteractPedestal::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LateBossTimerHandle);
		if (UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>())
		{
			QuestSub->RemoveQuestSources(this);
		}
	}
	if (HasAuthority() && SpawnedLateBoss.IsValid())
	{
		SpawnedLateBoss->Destroy();
		SpawnedLateBoss.Reset();
	}

	Super::EndPlay(EndPlayReason);
}

void AGWM_LevelInteractPedestal::OnRep_Setup()
{
	if (RepSetup.bHasRepSetup)
	{
		ActionType = RepSetup.ActionType;
		PedestalTitle = RepSetup.PedestalTitle;
		InstructionText = RepSetup.InstructionText;
		PedestalColor = RepSetup.PedestalColor;
	}

	if (TitleLabel && !PedestalTitle.IsEmpty()) TitleLabel->SetText(PedestalTitle);
	if (InstructionLabel && !InstructionText.IsEmpty()) InstructionLabel->SetText(InstructionText);
	if (BaseMesh)
	{
		UStaticMesh* TargetMesh = (RepSetup.bHasRepSetup && RepSetup.bUseCubeBase) ? CubeMeshAsset.Get() : CylinderMeshAsset.Get();
		if (TargetMesh && BaseMesh->GetStaticMesh() != TargetMesh) BaseMesh->SetStaticMesh(TargetMesh);
		if (RepSetup.bHasRepSetup) BaseMesh->SetRelativeScale3D(RepSetup.BaseScale);
		GWM_TestActorsInternal::ApplyShapeColorCached(BaseMesh, this, BasicShapeMaterialAsset, CachedBaseMID, PedestalColor);
	}
	FGWM_LevelFontUtils::ApplyChineseFont(TitleLabel, 26.0f, EHorizTextAligment::EHTA_Center, FColor(255, 220, 100, 255));
	FGWM_LevelFontUtils::ApplyChineseFont(InstructionLabel, 18.0f, EHorizTextAligment::EHTA_Center, FColor(180, 220, 255, 255));
}

void AGWM_LevelInteractPedestal::OnRep_LateBossQuestActive()
{
	SyncLateBossQuestSource();
}

void AGWM_LevelInteractPedestal::SyncLateBossQuestSource()
{
	UWorld* World = GetWorld();
	if (!World) return;

	UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!QuestSub) return;

	if (!bLateBossQuestActive)
	{
		QuestSub->RemoveQuestSources(this);
		return;
	}

	FGWM_QuestSourceData BossSource;
	BossSource.QuestTag = GWM_LevelTags::Map::POI::LateBossStage.GetTag();
	BossSource.DynamicTargetTags.Add(GWM_Tags::Map::POI::QuestGiver.GetTag());
	BossSource.StageOrdinal = 1;
	BossSource.QuestTitle = LOCTEXT("LateBossTitle", "延迟刷怪追踪 / Late Boss Tracking");
	BossSource.ObjectiveText = LOCTEXT("LateBossDesc", "目标正在潜伏生成，2秒后自动接入动态坐标 / Spawning in 2s, auto-binds to dynamic coordinates");

	// 使用独立 LateBossStage Tag 与 this 作为 SourceOwner，避免与基础 QuestTracking 任务冲突或覆盖全局任务源
	QuestSub->UpdateQuestSources(this, { BossSource });
}

void AGWM_LevelInteractPedestal::Multicast_OnLateBossTriggered_Implementation()
{
	bLateBossQuestActive = true;
	SyncLateBossQuestSource();
}

void AGWM_LevelInteractPedestal::OnInteract(AController* Interactor)
{
	OnPedestalInteracted.Broadcast(Interactor);

	if (ActionType != EGWM_PedestalActionType::OpenControlCenter && !HasAuthority()) return;

	AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(Interactor);
	UWorld* World = GetWorld();
	if (!World) return;

	switch (ActionType)
	{
	case EGWM_PedestalActionType::OpenControlCenter:
		if (PC) PC->ToggleControlCenter();
		break;

	case EGWM_PedestalActionType::TriggerLateBossSpawn:
		FlushNetDormancy();
		bLateBossQuestActive = true;
		Multicast_OnLateBossTriggered();

		World->GetTimerManager().ClearTimer(LateBossTimerHandle);
		if (SpawnedLateBoss.IsValid())
		{
			SpawnedLateBoss->Destroy();
			SpawnedLateBoss.Reset();
		}

		{
			TWeakObjectPtr<AGWM_LevelInteractPedestal> WeakThis(this);
			const FVector SpawnLoc = GetActorLocation() + (GetActorForwardVector() * 500.0f) + FVector(0.0f, 0.0f, 50.0f);
			World->GetTimerManager().SetTimer(LateBossTimerHandle, [WeakThis, SpawnLoc]()
			{
				if (!WeakThis.IsValid() || !WeakThis->HasAuthority()) return;
				UWorld* TimerWorld = WeakThis->GetWorld();
				if (!TimerWorld) return;

				if (WeakThis->SpawnedLateBoss.IsValid())
				{
					WeakThis->SpawnedLateBoss->Destroy();
					WeakThis->SpawnedLateBoss.Reset();
				}

				const FTransform SpawnTransform(FRotator::ZeroRotator, SpawnLoc);
				AGWM_LevelTargetDummy* BossActor = TimerWorld->SpawnActorDeferred<AGWM_LevelTargetDummy>(
					AGWM_LevelTargetDummy::StaticClass(),
					SpawnTransform,
					nullptr,
					nullptr,
					ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
				if (BossActor)
				{
					const FGameplayTag QuestGiverTag = GWM_Tags::Map::POI::QuestGiver.GetTag();
					BossActor->SetupDummy(
						QuestGiverTag,
						QuestGiverTag,
						LOCTEXT("LateSpawnedBossTitle", "延迟刷出首领 (Late-Spawned Boss)").ToString(),
						true,
						true,
						true,
						true,
						true,
						FVector(1.0f, 1.0f, 1.8f));
					BossActor->Tags.AddUnique(QuestGiverTag.GetTagName());
					BossActor->Tags.AddUnique(FName(TEXT("GWM_ArenaSpawned")));
					BossActor->bTargetActive = true;
					BossActor->FinishSpawning(SpawnTransform);
					WeakThis->SpawnedLateBoss = BossActor;
				}
			}, 2.0f, false);
		}
		{
			const FString NotifyMsg = LOCTEXT("LateBossScheduledMsg", "已预约动态首领任务：2.0 秒后首领刷出并自动消除 5s 负缓存绑定坐标！").ToString();
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				if (AGWM_LevelPlayerController* LevelPC = Cast<AGWM_LevelPlayerController>(It->Get()))
				{
					LevelPC->Client_NotifyStatusMessage(NotifyMsg);
				}
			}
		}
		break;

	case EGWM_PedestalActionType::FSM_Unresolved:
	case EGWM_PedestalActionType::FSM_Hidden:
	case EGWM_PedestalActionType::FSM_Active45m:
	case EGWM_PedestalActionType::FSM_Far1500m:
	case EGWM_PedestalActionType::FSM_Complete:
		if (ActionType == EGWM_PedestalActionType::FSM_Hidden && PC)
		{
			const FGameplayTag SnowMountainTag = GWM_Tags::Map::Region::SnowMountain.GetTag();
			if (UGWM_MapPlayerProxyComponent* Proxy = PC->GetPlayerProxyComponent())
			{
				TArray<FGameplayTag> UpdatedRegions = Proxy->GetUnlockedRegions();
				if (UpdatedRegions.Remove(SnowMountainTag) > 0)
				{
					Proxy->ReplaceUnlockedRegionsAuthority(UpdatedRegions, true);
				}
			}
		}
		if (PC)
		{
			PC->Client_ExecuteTrackingAction(ActionType);
			PC->Client_NotifyStatusMessage(FText::Format(
				LOCTEXT("PedestalFSMExecutedFmt", "Pedestal FSM state executed: {0}"),
				FText::AsNumber(static_cast<int32>(ActionType))).ToString());
		}
		break;

	case EGWM_PedestalActionType::ToggleBakedPOIActor:
	{
		if (Tags.Contains(FName(TEXT("LatentFloorPedestal"))))
		{
			for (TActorIterator<AGWM_LevelLatentFloor> It(World); It; ++It)
			{
				const bool bNewState = !It->bFloorCollisionActive;
				It->SetFloorActive(bNewState);
				if (PC)
				{
					PC->Client_NotifyStatusMessage(bNewState
						? LOCTEXT("LatentFloorLoadedMsg", "延时流式地板已加载 (Collision Enabled) — 悬停角色已安全贴地恢复行走").ToString()
						: LOCTEXT("LatentFloorUnloadedMsg", "延时流式地板已卸载 (Collision Disabled) — 传送至高台将触发 MOVE_None 悬停保护").ToString());
				}
				break;
			}
			break;
		}

		const FGuid BakedShrineId(0xBA5E0001, 0, 0, 1);
		const FVector TargetLoc(8000.0f, -5500.0f, 0.0f);

		AGWM_LevelPOIActor* FoundActor = nullptr;
		for (TActorIterator<AGWM_LevelPOIActor> It(World); It; ++It)
		{
			if (It->POIComponent && It->POIComponent->GetStablePOIId() == BakedShrineId)
			{
				FoundActor = *It;
				break;
			}
		}

		if (FoundActor)
		{
			FoundActor->Destroy();
			if (PC) PC->Client_NotifyStatusMessage(LOCTEXT("UnloadedBakedPOIMsg", "Unloaded Baked POI Actor (Simulated WP unload)").ToString());
		}
		else
		{
			const FTransform SpawnTransform(FRotator::ZeroRotator, TargetLoc);
			AGWM_LevelPOIActor* NewPOIActor = World->SpawnActorDeferred<AGWM_LevelPOIActor>(
				AGWM_LevelPOIActor::StaticClass(),
				SpawnTransform,
				nullptr,
				nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (NewPOIActor)
			{
				NewPOIActor->SetupPOI(
					GWM_Tags::Map::POI::Town,
					LOCTEXT("AncientShrineName", "远古圣殿 (Ancient Shrine)"),
					GWM_Tags::Map::Region::MainIsland,
					0,
					true,
					true,
					500.0f,
					0.0f,
					0.0f,
					BakedShrineId);

				NewPOIActor->SetVisualMesh(CubeMeshAsset, FVector(1.0f, 1.0f, 1.0f), FLinearColor(0.2f, 0.7f, 1.0f, 1.0f));
				NewPOIActor->Tags.AddUnique(FName(TEXT("GWM_ArenaSpawned")));
				NewPOIActor->FinishSpawning(SpawnTransform);

				if (PC) PC->Client_NotifyStatusMessage(LOCTEXT("RestoredBakedPOIMsg", "Restored Baked POI Actor (Simulated WP stream-in)").ToString());
			}
		}
		break;
	}

	case EGWM_PedestalActionType::SaveSlot:
	{
		const bool bSaved = UGWM_SaveGame::SaveWorldMapToSlot(World, TEXT("GWM_QASlot"));
		if (!bSaved)
		{
			const FString FailMsg = LOCTEXT("SaveSlotFailedMsg", "【保存失败 GWM_QASlot】存档写入失败或当前无有效玩家代理可保存！").ToString();
			if (PC) PC->Client_NotifyStatusMessage(FailMsg);
			break;
		}

		FVector SavedBotLoc = FVector::ZeroVector;
		bool bSnapshottedBot = false;
		for (TActorIterator<AGWM_LevelRemoteBotPawn> BotIt(World); BotIt; ++BotIt)
		{
			if (!IsValid(*BotIt)) continue;
			BotIt->SaveSnapshot();
			SavedBotLoc = BotIt->GetSavedSnapshotLocation();
			bSnapshottedBot = true;
		}
		const FString SaveMsg = bSnapshottedBot
			? FText::Format(
				LOCTEXT("SaveSlotBotSuccessFmt", "【已保存进度 GWM_QASlot】已保存当前迷雾状态，并在巡航假人脚下 (X:{0}, Y:{1}) 立起金色存档信标！"),
				FText::AsNumber(FMath::RoundToInt(SavedBotLoc.X)),
				FText::AsNumber(FMath::RoundToInt(SavedBotLoc.Y))).ToString()
			: LOCTEXT("SaveSlotSuccessMsg", "【已保存进度 GWM_QASlot】已保存当前迷雾与自定义标记进度！").ToString();
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (AGWM_LevelPlayerController* LevelPC = Cast<AGWM_LevelPlayerController>(It->Get()))
			{
				LevelPC->Client_NotifyStatusMessage(SaveMsg);
			}
		}
		break;
	}

	case EGWM_PedestalActionType::DirtyState:
	{
		const FGameplayTag SnowMountainTag = GWM_Tags::Map::Region::SnowMountain.GetTag();
		UGWM_MapPlayerProxyComponent* InteractorProxy = PC ? PC->GetPlayerProxyComponent() : nullptr;
		if (InteractorProxy && !InteractorProxy->IsBotProxy())
		{
			// 仅污染当前交互玩家自身的迷雾状态，避免波及联机房间内其他玩家
			InteractorProxy->UnlockRegionForOwner(SnowMountainTag);
		}
		else if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			MapSub->UnlockRegion(SnowMountainTag);
		}

		for (TActorIterator<AGWM_LevelRemoteBotPawn> BotIt(World); BotIt; ++BotIt)
		{
			if (IsValid(*BotIt)) BotIt->ApplyDirtyOffset();
		}
		const FString DirtyMsg = LOCTEXT("DirtyStateAppliedMsg", "【已制造脏状态】已污染解锁东北雪山迷雾，并将前方巡航假人瞬移偏移且切换为橙红警告态！").ToString();
		if (PC)
		{
			PC->Client_NotifyStatusMessage(DirtyMsg);
		}
		else
		{
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				if (AGWM_LevelPlayerController* LevelPC = Cast<AGWM_LevelPlayerController>(It->Get()))
				{
					LevelPC->Client_NotifyStatusMessage(DirtyMsg);
				}
			}
		}
		break;
	}

	case EGWM_PedestalActionType::LoadSlot:
	{
		const int32 RestoredCount = UGWM_SaveGame::LoadWorldMapFromSlot(World, TEXT("GWM_QASlot"));
		if (RestoredCount <= 0)
		{
			const FString FailMsg = LOCTEXT("LoadSlotFailedMsg", "【读档失败 GWM_QASlot】未找到有效存档或未匹配到当前玩家数据，请先执行保存！").ToString();
			if (PC) PC->Client_NotifyStatusMessage(FailMsg);
			break;
		}

		if (World->GetNetMode() == NM_Standalone)
		{
			if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
			{
				UGWM_MapPlayerProxyComponent* TargetProxy = PC ? PC->GetPlayerProxyComponent() : MapSub->GetLocalPlayerProxy();
				if (TargetProxy && TargetProxy->IsBotProxy()) TargetProxy = nullptr;
				if (TargetProxy)
				{
					MapSub->ReplaceUnlockedRegions(TargetProxy->GetUnlockedRegions());
				}
			}
		}
		bool bRestoredBot = false;
		for (TActorIterator<AGWM_LevelRemoteBotPawn> BotIt(World); BotIt; ++BotIt)
		{
			if (IsValid(*BotIt) && BotIt->RestoreSnapshot()) bRestoredBot = true;
		}
		const FString LoadMsg = bRestoredBot
			? LOCTEXT("LoadSlotBotSuccessMsg", "【已读档恢复 GWM_QASlot】前方巡航假人已瞬移还原至金色存档信标，且迷雾已通过 Epoch 静默还原！").ToString()
			: LOCTEXT("LoadSlotSuccessMsg", "【已读档恢复 GWM_QASlot】迷雾与标记状态已通过 Epoch 静默还原！").ToString();
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (AGWM_LevelPlayerController* LevelPC = Cast<AGWM_LevelPlayerController>(It->Get()))
			{
				LevelPC->Client_NotifyStatusMessage(LoadMsg);
			}
		}
		break;
	}
	}
}

void AGWM_LevelInteractPedestal::SetPedestalTitle(const FText& InTitle)
{
	PedestalTitle = InTitle;
	RepSetup.PedestalTitle = InTitle;
	RepSetup.bHasRepSetup = true;
	if (TitleLabel) TitleLabel->SetText(PedestalTitle);
	FGWM_LevelFontUtils::ApplyChineseFont(TitleLabel, 26.0f, EHorizTextAligment::EHTA_Center, FColor(255, 220, 100, 255));
}

void AGWM_LevelInteractPedestal::SetInstructionText(const FText& InText)
{
	InstructionText = InText;
	RepSetup.InstructionText = InText;
	RepSetup.bHasRepSetup = true;
	if (InstructionLabel) InstructionLabel->SetText(InstructionText);
	FGWM_LevelFontUtils::ApplyChineseFont(InstructionLabel, 18.0f, EHorizTextAligment::EHTA_Center, FColor(180, 220, 255, 255));
}

void AGWM_LevelInteractPedestal::SetActionType(EGWM_PedestalActionType InActionType)
{
	ActionType = InActionType;
	RepSetup.ActionType = InActionType;
	RepSetup.bHasRepSetup = true;
}

FString AGWM_LevelInteractPedestal::GetInteractionPrompt() const
{
	const FString TitleStr = PedestalTitle.IsEmpty()
		? LOCTEXT("DefaultPedestalTitle", "交互控制台").ToString()
		: PedestalTitle.ToString().Replace(TEXT("\n"), TEXT(" "));
	const FString DescStr = InstructionText.IsEmpty() ? TEXT("") : InstructionText.ToString().Replace(TEXT("\n"), TEXT(" "));
	if (DescStr.IsEmpty()) return FText::Format(LOCTEXT("PedestalPromptShortFmt", "按 [F] 交互：{0}"), FText::FromString(TitleStr)).ToString();
	return FText::Format(LOCTEXT("PedestalPromptFullFmt", "按 [F] 交互：{0}  {1}"), FText::FromString(TitleStr), FText::FromString(DescStr)).ToString();
}

// ============================================================================
// AGWM_LevelTeleportPillar
// ============================================================================
AGWM_LevelTeleportPillar::AGWM_LevelTeleportPillar(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SceneRoot->SetMobility(EComponentMobility::Movable);
	RootComponent = SceneRoot;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderFinder.Succeeded()) CylinderMeshAsset = CylinderFinder.Object;

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (MatFinder.Succeeded()) BasicShapeMaterialAsset = MatFinder.Object;

	PillarMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PillarMesh"));
	PillarMesh->SetupAttachment(RootComponent);
	PillarMesh->SetMobility(EComponentMobility::Movable);
	PillarMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 110.0f));
	PillarMesh->SetRelativeScale3D(FVector(1.2f, 1.2f, 2.2f));
	if (CylinderMeshAsset) PillarMesh->SetStaticMesh(CylinderMeshAsset);

	TriggerBox = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerBox"));
	TriggerBox->SetupAttachment(RootComponent);
	TriggerBox->InitBoxExtent(FVector(80.0f, 80.0f, 120.0f));
	TriggerBox->SetCollisionProfileName(TEXT("Trigger"));

	DestinationLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("DestinationLabel"));
	DestinationLabel->SetupAttachment(RootComponent);
	DestinationLabel->SetRelativeLocation(FVector(0.0f, 0.0f, 180.0f));
	DestinationLabel->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	DestinationLabel->SetWorldSize(24.0f);
	DestinationLabel->SetTextRenderColor(FColor(100, 220, 255, 255));

	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(2.0f);
	SetMinNetUpdateFrequency(0.5f);
}

void AGWM_LevelTeleportPillar::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AGWM_LevelTeleportPillar, RepSetup, COND_InitialOnly);
}

void AGWM_LevelTeleportPillar::SetupPillar(
	const FVector& InDestinationLocation,
	float InDestinationYaw,
	const FText& InDisplayName,
	const FLinearColor& InPillarColor,
	const FVector& InPillarScale)
{
	DestinationLocation = InDestinationLocation;
	DestinationYaw = InDestinationYaw;
	DisplayName = InDisplayName;
	PillarColor = InPillarColor;
	bHasValidDestination = true;

	RepSetup.DestinationLocation = InDestinationLocation;
	RepSetup.DestinationYaw = InDestinationYaw;
	RepSetup.DisplayName = InDisplayName;
	RepSetup.PillarColor = InPillarColor;
	RepSetup.PillarScale = InPillarScale;
	RepSetup.bHasValidDestination = true;
	RepSetup.bHasRepSetup = true;

	OnRep_Setup();
}

void AGWM_LevelTeleportPillar::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority() && !RepSetup.bHasRepSetup)
	{
		RepSetup.DestinationLocation = DestinationLocation;
		RepSetup.DestinationYaw = DestinationYaw;
		RepSetup.DisplayName = DisplayName;
		RepSetup.PillarColor = PillarColor;
		RepSetup.bHasValidDestination = bHasValidDestination || !DestinationLocation.IsZero();
		RepSetup.bHasRepSetup = true;
	}

	TriggerBox->OnComponentBeginOverlap.AddUniqueDynamic(this, &AGWM_LevelTeleportPillar::HandleTriggerOverlap);

	OnRep_Setup();
	if (HasAuthority()) SetNetDormancy(DORM_DormantAll);
}

void AGWM_LevelTeleportPillar::OnRep_Setup()
{
	if (RepSetup.bHasRepSetup)
	{
		DestinationLocation = RepSetup.DestinationLocation;
		DestinationYaw = RepSetup.DestinationYaw;
		DisplayName = RepSetup.DisplayName;
		PillarColor = RepSetup.PillarColor;
		bHasValidDestination = RepSetup.bHasValidDestination;
	}

	if (DestinationLabel && !DisplayName.IsEmpty()) DestinationLabel->SetText(DisplayName);
	if (PillarMesh)
	{
		if (!PillarMesh->GetStaticMesh() && CylinderMeshAsset) PillarMesh->SetStaticMesh(CylinderMeshAsset);
		if (RepSetup.bHasRepSetup) PillarMesh->SetRelativeScale3D(RepSetup.PillarScale);
		GWM_TestActorsInternal::ApplyShapeColorCached(PillarMesh, this, BasicShapeMaterialAsset, CachedPillarMID, PillarColor);
	}
	FGWM_LevelFontUtils::ApplyChineseFont(DestinationLabel, 24.0f, EHorizTextAligment::EHTA_Center, FColor(100, 220, 255, 255));
}

FString AGWM_LevelTeleportPillar::GetInteractionPrompt() const
{
	const FString NameStr = DisplayName.IsEmpty()
		? LOCTEXT("DefaultPillarName", "展区传送光柱").ToString()
		: DisplayName.ToString().Replace(TEXT("\n"), TEXT(" "));
	return FText::Format(LOCTEXT("TeleportPillarPromptFmt", "按 [F] 交互或步入光柱传送：{0}"), FText::FromString(NameStr)).ToString();
}

void AGWM_LevelTeleportPillar::HandleTriggerOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	(void)OverlappedComponent;
	(void)OtherComp;
	(void)OtherBodyIndex;
	(void)bFromSweep;
	(void)SweepResult;

	if (!HasAuthority()) return;
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsPlayerControlled()) return;

	PerformTeleport(Pawn);
}

void AGWM_LevelTeleportPillar::OnInteract(AController* Interactor)
{
	if (!HasAuthority() || !Interactor) return;
	PerformTeleport(Interactor->GetPawn());
	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(Interactor))
	{
		PC->Client_NotifyStatusMessage(FText::Format(
			LOCTEXT("TeleportedToZoneFmt", "已传送至展区: {0}"),
			DisplayName).ToString());
	}
}

void AGWM_LevelTeleportPillar::PerformTeleport(AActor* TargetActor)
{
	if (!HasAuthority()) return;
	if (!IsValid(TargetActor)) return;
	if (!bHasValidDestination && DestinationLocation.IsZero()) return;

	APawn* Pawn = Cast<APawn>(TargetActor);
	if (!Pawn) return;

	const FRotator TargetRot(0.0f, DestinationYaw, 0.0f);
	Pawn->TeleportTo(DestinationLocation, TargetRot, false, false);

	if (AController* Ctrl = Pawn->GetController())
	{
		Ctrl->SetControlRotation(TargetRot);
		if (APlayerController* PC = Cast<APlayerController>(Ctrl))
		{
			PC->ClientSetRotation(TargetRot);
		}
	}
}

// ============================================================================
// AGWM_LevelPatrolMerchant
// ============================================================================
AGWM_LevelPatrolMerchant::AGWM_LevelPatrolMerchant(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SceneRoot->SetMobility(EComponentMobility::Movable);
	RootComponent = SceneRoot;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderFinder.Succeeded()) CylinderMeshAsset = CylinderFinder.Object;

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (MatFinder.Succeeded()) BasicShapeMaterialAsset = MatFinder.Object;

	MeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComp"));
	MeshComp->SetupAttachment(RootComponent);
	MeshComp->SetMobility(EComponentMobility::Movable);
	MeshComp->SetRelativeLocation(FVector(0.0f, 0.0f, 90.0f));
	MeshComp->SetRelativeScale3D(FVector(1.1f, 1.1f, 1.8f));
	if (CylinderMeshAsset) MeshComp->SetStaticMesh(CylinderMeshAsset);

	NameLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("NameLabel"));
	NameLabel->SetupAttachment(RootComponent);
	NameLabel->SetRelativeLocation(FVector(0.0f, 0.0f, 210.0f));
	NameLabel->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	NameLabel->SetWorldSize(22.0f);
	NameLabel->SetTextRenderColor(FColor(240, 180, 255, 255));
	NameLabel->SetText(LOCTEXT("PatrolMerchantLabel", "巡逻商人 (Patrol Merchant)"));

	POIComponent = CreateDefaultSubobject<UGWM_MapPOIComponent>(TEXT("POIComponent"));
	POIComponent->bIsStatic = false;
	POIComponent->TrackingUpdateRate = 0.02f;
	POIComponent->POIType = GWM_Tags::Map::POI::Merchant;
	POIComponent->bShowWhenUnrevealed = true;
	POIComponent->LocationName = LOCTEXT("PatrolMerchantLabel", "巡逻商人 (Patrol Merchant)");

	Waypoints.Add(FVector(6000.0f, -1500.0f, 0.0f));
	Waypoints.Add(FVector(6000.0f, 1500.0f, 0.0f));

	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(true);
	SetNetUpdateFrequency(60.0f);
	SetMinNetUpdateFrequency(30.0f);
}

void AGWM_LevelPatrolMerchant::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AGWM_LevelPatrolMerchant, MoveSpeed, COND_InitialOnly);
}

void AGWM_LevelPatrolMerchant::SetWaypoints(const TArray<FVector>& InWaypoints)
{
	Waypoints = InWaypoints;
	CurrentWaypointIndex = (Waypoints.Num() > 1) ? 1 : 0;
	bPatrolForward = true;
	if (Waypoints.Num() > 0) SetActorLocation(Waypoints[0]);
}

void AGWM_LevelPatrolMerchant::BeginPlay()
{
	// 权威端按实例生成唯一 GUID，避免多商人硬编码 GUID 冲突（由 UGWM_MapPOIComponent::StablePOIId 自动复制到各端）
	if (HasAuthority() && POIComponent && !POIComponent->StablePOIId.IsValid())
	{
		POIComponent->StablePOIId = FGuid::NewGuid();
	}

	Super::BeginPlay();

	if (HasAuthority() && Waypoints.Num() > 0)
	{
		SetActorLocation(Waypoints[0]);
		CurrentWaypointIndex = (Waypoints.Num() > 1) ? 1 : 0;
		bPatrolForward = true;
	}

	if (MeshComp && !MeshComp->GetStaticMesh() && CylinderMeshAsset) MeshComp->SetStaticMesh(CylinderMeshAsset);
	GWM_TestActorsInternal::ApplyShapeColorCached(MeshComp, this, BasicShapeMaterialAsset, CachedMeshMID, FLinearColor(0.85f, 0.45f, 0.95f, 1.0f));
	FGWM_LevelFontUtils::ApplyChineseFont(NameLabel, 22.0f, EHorizTextAligment::EHTA_Center, FColor(240, 180, 255, 255));
}

void AGWM_LevelPatrolMerchant::PostNetReceiveLocationAndRotation()
{
	if (HasAuthority())
	{
		Super::PostNetReceiveLocationAndRotation();
		return;
	}

	const FVector PrevLoc = bHasReceivedNetTransform ? SmoothedClientLocation : GetActorLocation();
	const FRotator PrevRot = bHasReceivedNetTransform ? SmoothedClientRotation : GetActorRotation();

	Super::PostNetReceiveLocationAndRotation();

	const FVector NewNetLoc = GetActorLocation();
	const FRotator NewNetRot = GetActorRotation();
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const double DeltaNet = Now - LastNetReceiveTime;
	const bool bTeleportSnap = !bHasReceivedNetTransform || FVector::DistSquared(PrevLoc, NewNetLoc) > FMath::Square(350.0f);

	if (!bTeleportSnap && LastNetReceiveTime > 0.0 && DeltaNet > KINDA_SMALL_NUMBER && DeltaNet < 0.5)
	{
		NetEstimatedVelocity = ((NewNetLoc - NetTargetLocation) / static_cast<float>(DeltaNet)).GetClampedToMaxSize(FMath::Max(MoveSpeed * 1.5f, 800.0f));
	}
	else
	{
		// 瞬移拉回或首包时显式清零外推速度，防止下一帧发生过冲抖动
		NetEstimatedVelocity = FVector::ZeroVector;
	}

	NetTargetLocation = NewNetLoc;
	NetTargetRotation = NewNetRot;
	LastNetReceiveTime = Now;

	if (bTeleportSnap)
	{
		bHasReceivedNetTransform = true;
		SmoothedClientLocation = NewNetLoc;
		SmoothedClientRotation = NewNetRot;
	}
	else
	{
		SmoothedClientLocation = PrevLoc;
		SmoothedClientRotation = PrevRot;
		SetActorLocationAndRotation(SmoothedClientLocation, SmoothedClientRotation, false, nullptr, ETeleportType::TeleportPhysics);
	}
}

void AGWM_LevelPatrolMerchant::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!HasAuthority())
	{
		if (!bHasReceivedNetTransform) return;

		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : LastNetReceiveTime;
		const float ExtrapSeconds = FMath::Clamp(static_cast<float>(Now - LastNetReceiveTime), 0.0f, 0.12f);
		const FVector PredictedTarget = NetTargetLocation + NetEstimatedVelocity * ExtrapSeconds;

		SmoothedClientLocation = FMath::VInterpTo(SmoothedClientLocation, PredictedTarget, DeltaTime, 22.0f);
		SmoothedClientRotation = FMath::RInterpTo(SmoothedClientRotation, NetTargetRotation, DeltaTime, 16.0f);
		SetActorLocationAndRotation(SmoothedClientLocation, SmoothedClientRotation, false, nullptr, ETeleportType::TeleportPhysics);
		return;
	}

	if (Waypoints.Num() < 2) return;

	const FVector TargetPoint = Waypoints[CurrentWaypointIndex];
	const FVector CurrentLoc = GetActorLocation();
	const FVector Direction = (TargetPoint - CurrentLoc).GetSafeNormal();
	const float Distance = FVector::Dist(CurrentLoc, TargetPoint);

	const float Step = MoveSpeed * DeltaTime;
	if (Distance <= Step || Distance < 40.0f)
	{
		SetActorLocation(TargetPoint);
		if (bPatrolForward)
		{
			CurrentWaypointIndex++;
			if (CurrentWaypointIndex >= Waypoints.Num())
			{
				CurrentWaypointIndex = FMath::Max(0, Waypoints.Num() - 2);
				bPatrolForward = false;
			}
		}
		else
		{
			CurrentWaypointIndex--;
			if (CurrentWaypointIndex < 0)
			{
				CurrentWaypointIndex = FMath::Min(1, Waypoints.Num() - 1);
				bPatrolForward = true;
			}
		}
	}
	else
	{
		SetActorLocation(CurrentLoc + Direction * Step);
		if (!Direction.IsNearlyZero()) SetActorRotation(Direction.Rotation());
	}
}

// ============================================================================
// AGWM_LevelTargetDummy
// ============================================================================
AGWM_LevelTargetDummy::AGWM_LevelTargetDummy(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SceneRoot->SetMobility(EComponentMobility::Movable);
	RootComponent = SceneRoot;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderFinder.Succeeded()) CylinderMeshAsset = CylinderFinder.Object;

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (MatFinder.Succeeded()) BasicShapeMaterialAsset = MatFinder.Object;

	DummyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DummyMesh"));
	DummyMesh->SetupAttachment(RootComponent);
	DummyMesh->SetMobility(EComponentMobility::Movable);
	DummyMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 90.0f));
	DummyMesh->SetRelativeScale3D(FVector(1.0f, 1.0f, 1.8f));
	if (CylinderMeshAsset) DummyMesh->SetStaticMesh(CylinderMeshAsset);

	DummyLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("DummyLabel"));
	DummyLabel->SetupAttachment(RootComponent);
	DummyLabel->SetRelativeLocation(FVector(0.0f, 0.0f, 210.0f));
	DummyLabel->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	DummyLabel->SetWorldSize(20.0f);
	DummyLabel->SetTextRenderColor(FColor(120, 255, 150, 255));

	// 构造期预置可复制动态首领 POI 组件，默认不自动注册以免干扰普通靶标 A~E
	DynamicBossPOIComponent = CreateDefaultSubobject<UGWM_MapPOIComponent>(TEXT("DynamicBossPOIComponent"));
	DynamicBossPOIComponent->bAutoRegister = false;
	DynamicBossPOIComponent->bIsStatic = false;
	DynamicBossPOIComponent->bShowWhenUnrevealed = true;
	DynamicBossPOIComponent->ArrivalRadius = 500.0f;

	TargetTag = GWM_Tags::Map::POI::Dungeon;
	NPCTag = GWM_Tags::Map::POI::Dungeon;

	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(5.0f);
	SetMinNetUpdateFrequency(1.0f);
}

void AGWM_LevelTargetDummy::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AGWM_LevelTargetDummy, RepConfig, COND_InitialOnly);
	DOREPLIFETIME(AGWM_LevelTargetDummy, bTargetActive);
}

void AGWM_LevelTargetDummy::SetupDummy(
	const FGameplayTag& InTargetTag,
	const FGameplayTag& InNPCTag,
	const FString& InCustomTitle,
	bool bInEnableInterfaceChannel,
	bool bInEnableTagAssetChannel,
	bool bInEnableFunctionChannel,
	bool bInEnablePropertyChannel,
	bool bInEnableActorTagChannel,
	const FVector& InDummyScale)
{
	TargetTag = InTargetTag;
	NPCTag = InNPCTag;
	CustomTitle = InCustomTitle;
	bEnableInterfaceChannel = bInEnableInterfaceChannel;
	bEnableTagAssetChannel = bInEnableTagAssetChannel;
	bEnableFunctionChannel = bInEnableFunctionChannel;
	bEnablePropertyChannel = bInEnablePropertyChannel;
	bEnableActorTagChannel = bInEnableActorTagChannel;

	RepConfig.TargetTag = InTargetTag;
	RepConfig.NPCTag = InNPCTag;
	RepConfig.CustomTitle = InCustomTitle;
	RepConfig.bEnableInterfaceChannel = bInEnableInterfaceChannel;
	RepConfig.bEnableTagAssetChannel = bInEnableTagAssetChannel;
	RepConfig.bEnableFunctionChannel = bInEnableFunctionChannel;
	RepConfig.bEnablePropertyChannel = bInEnablePropertyChannel;
	RepConfig.bEnableActorTagChannel = bInEnableActorTagChannel;
	RepConfig.DummyScale = InDummyScale;
	if (InTargetTag == GWM_LevelTags::Map::POI::BossLate.GetTag() && !RepConfig.DynamicBossPOIId.IsValid())
	{
		RepConfig.DynamicBossPOIId = FGuid::NewGuid();
	}
	RepConfig.bHasRepConfig = true;

	if (DummyMesh) DummyMesh->SetRelativeScale3D(InDummyScale);
}

void AGWM_LevelTargetDummy::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority() && !RepConfig.bHasRepConfig)
	{
		RepConfig.TargetTag = TargetTag;
		RepConfig.NPCTag = NPCTag;
		RepConfig.CustomTitle = CustomTitle;
		RepConfig.bEnableInterfaceChannel = bEnableInterfaceChannel;
		RepConfig.bEnableTagAssetChannel = bEnableTagAssetChannel;
		RepConfig.bEnableFunctionChannel = bEnableFunctionChannel;
		RepConfig.bEnablePropertyChannel = bEnablePropertyChannel;
		RepConfig.bEnableActorTagChannel = bEnableActorTagChannel;
		RepConfig.DummyScale = DummyMesh ? DummyMesh->GetRelativeScale3D() : FVector(1.0f, 1.0f, 1.8f);
		if (TargetTag == GWM_LevelTags::Map::POI::BossLate.GetTag() && !RepConfig.DynamicBossPOIId.IsValid())
		{
			RepConfig.DynamicBossPOIId = FGuid::NewGuid();
		}
		RepConfig.bHasRepConfig = true;
	}
	else if (HasAuthority() && TargetTag == GWM_LevelTags::Map::POI::BossLate.GetTag() && !RepConfig.DynamicBossPOIId.IsValid())
	{
		RepConfig.DynamicBossPOIId = FGuid::NewGuid();
	}

	OnRep_Config();
}

void AGWM_LevelTargetDummy::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnregisterDynamicBossPOI();

	if (UWorld* World = GetWorld())
	{
		if (UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>())
		{
			if (RegisteredTargetTag.IsValid()) QuestSub->UnregisterTrackableActor(RegisteredTargetTag, this);
			if (TargetTag.IsValid() && TargetTag != RegisteredTargetTag) QuestSub->UnregisterTrackableActor(TargetTag, this);
			QuestSub->RemoveQuestSources(this);
			QuestSub->ForceRefresh();
		}
	}

	Super::EndPlay(EndPlayReason);
}

FGameplayTag AGWM_LevelTargetDummy::GWM_GetTrackableTargetTag_Implementation() const
{
	if (!bEnableInterfaceChannel) return FGameplayTag();
	return TargetTag;
}

FVector AGWM_LevelTargetDummy::GWM_GetTrackableTargetLocation_Implementation() const
{
	return GetActorLocation();
}

bool AGWM_LevelTargetDummy::GWM_IsTrackableTargetActive_Implementation() const
{
	return bTargetActive;
}

void AGWM_LevelTargetDummy::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	if (!bTargetActive) return;
	if (bEnableTagAssetChannel && TargetTag.IsValid()) TagContainer.AddTag(TargetTag);
}

bool AGWM_LevelTargetDummy::HasMatchingGameplayTag(FGameplayTag TagToCheck) const
{
	if (!bTargetActive || !bEnableTagAssetChannel || !TargetTag.IsValid()) return false;
	return TargetTag.MatchesTag(TagToCheck);
}

bool AGWM_LevelTargetDummy::HasAllMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const
{
	FGameplayTagContainer OwnedTags;
	GetOwnedGameplayTags(OwnedTags);
	return OwnedTags.HasAll(TagContainer);
}

bool AGWM_LevelTargetDummy::HasAnyMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const
{
	FGameplayTagContainer OwnedTags;
	GetOwnedGameplayTags(OwnedTags);
	return OwnedTags.HasAny(TagContainer);
}

FGameplayTag AGWM_LevelTargetDummy::GetNPCTag() const
{
	if (!bTargetActive || !bEnableFunctionChannel) return FGameplayTag();
	return TargetTag;
}

void AGWM_LevelTargetDummy::ToggleActive()
{
	if (!HasAuthority()) return;
	SetTargetActive(!bTargetActive);
}

void AGWM_LevelTargetDummy::ApplyVisualsAndLabel()
{
	if (CustomTitle.IsEmpty() && TargetTag.IsValid())
	{
		if (TargetTag == GWM_Tags::Map::POI::Town.GetTag()) CustomTitle = LOCTEXT("DummyTitleA", "靶标 A: 通道1 接口解析").ToString();
		else if (TargetTag == GWM_Tags::Map::POI::Dungeon.GetTag()) CustomTitle = LOCTEXT("DummyTitleB", "靶标 B: 通道2 GameplayTagAsset").ToString();
		else if (TargetTag == GWM_Tags::Map::POI::Shop.GetTag()) CustomTitle = LOCTEXT("DummyTitleC", "靶标 C: 通道3 反射 GetNPCTag()").ToString();
		else if (TargetTag == GWM_Tags::Map::POI::Chest.GetTag()) CustomTitle = LOCTEXT("DummyTitleD", "靶标 D: 通道4 反射属性 NPCTag").ToString();
		else if (TargetTag == GWM_Tags::Map::POI::Merchant.GetTag()) CustomTitle = LOCTEXT("DummyTitleE", "靶标 E: 通道5 Actor->Tags").ToString();
		else if (TargetTag == GWM_Tags::Map::POI::QuestGiver.GetTag()) CustomTitle = LOCTEXT("DummyTitleLate", "延迟刷出首领 (Late-Spawned Boss)").ToString();
		else if (TargetTag == GWM_LevelTags::Map::POI::BossLate.GetTag()) CustomTitle = LOCTEXT("DummyTitleDynamicBoss", "动态首领 NPC (Dynamic Boss)").ToString();
	}

	const FString StatusStr = bTargetActive
		? LOCTEXT("DummyAliveStatus", "ALIVE [活跃中]").ToString()
		: LOCTEXT("DummyDeadStatus", "DEAD [已阵亡/失活]").ToString();
	const FString TagStr = TargetTag.IsValid() ? TargetTag.ToString() : TEXT("NoTag");
	const FString HeaderStr = CustomTitle.IsEmpty()
		? FText::Format(LOCTEXT("DummyFallbackHeaderFmt", "靶标 ({0})"), FText::FromString(TagStr)).ToString()
		: FString::Printf(TEXT("%s\n[%s]"), *CustomTitle, *TagStr);
	const FColor TextCol = bTargetActive ? FColor(120, 255, 150, 255) : FColor(255, 100, 100, 255);

	if (DummyMesh)
	{
		if (!DummyMesh->GetStaticMesh() && CylinderMeshAsset) DummyMesh->SetStaticMesh(CylinderMeshAsset);
		if (RepConfig.bHasRepConfig) DummyMesh->SetRelativeScale3D(RepConfig.DummyScale);
		GWM_TestActorsInternal::ApplyShapeColorCached(
			DummyMesh,
			this,
			BasicShapeMaterialAsset,
			CachedDummyMID,
			bTargetActive ? FLinearColor(0.15f, 0.78f, 0.30f, 1.0f) : FLinearColor(0.78f, 0.15f, 0.15f, 1.0f));
	}

	if (DummyLabel)
	{
		DummyLabel->SetText(FText::Format(
			LOCTEXT("DummyLabelFmt", "{0}\n状态: {1}"),
			FText::FromString(HeaderStr),
			FText::FromString(StatusStr)));
		DummyLabel->SetTextRenderColor(TextCol);
		FGWM_LevelFontUtils::ApplyChineseFont(DummyLabel, 20.0f, EHorizTextAligment::EHTA_Center, TextCol);
	}
}

void AGWM_LevelTargetDummy::SetTargetActive(bool bActive)
{
	bTargetActive = bActive;
	ApplyVisualsAndLabel();
	SyncDynamicBossPOIAndQuest();

	if (UWorld* World = GetWorld())
	{
		if (UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>())
		{
			QuestSub->ForceRefresh();
		}
	}
}

void AGWM_LevelTargetDummy::OnRep_Config()
{
	if (RepConfig.bHasRepConfig)
	{
		TargetTag = RepConfig.TargetTag;
		NPCTag = RepConfig.NPCTag;
		CustomTitle = RepConfig.CustomTitle;
		bEnableInterfaceChannel = RepConfig.bEnableInterfaceChannel;
		bEnableTagAssetChannel = RepConfig.bEnableTagAssetChannel;
		bEnableFunctionChannel = RepConfig.bEnableFunctionChannel;
		bEnablePropertyChannel = RepConfig.bEnablePropertyChannel;
		bEnableActorTagChannel = RepConfig.bEnableActorTagChannel;
	}

	OnRep_TargetActive();
}

void AGWM_LevelTargetDummy::OnRep_TargetActive()
{
	if (RegisteredTargetTag.IsValid() && RegisteredTargetTag != TargetTag)
	{
		Tags.Remove(RegisteredTargetTag.GetTagName());
		if (UWorld* World = GetWorld())
		{
			if (UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>())
			{
				QuestSub->UnregisterTrackableActor(RegisteredTargetTag, this);
			}
		}
		RegisteredTargetTag = FGameplayTag();
	}

	if (TargetTag.IsValid() && bEnablePropertyChannel && !NPCTag.IsValid()) NPCTag = TargetTag;
	if (bEnableActorTagChannel && TargetTag.IsValid()) Tags.AddUnique(TargetTag.GetTagName());

	if (TargetTag.IsValid() && TargetTag != GWM_LevelTags::Map::POI::BossLate.GetTag())
	{
		if (UWorld* World = GetWorld())
		{
			if (UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>())
			{
				QuestSub->RegisterTrackableActor(TargetTag, this);
				RegisteredTargetTag = TargetTag;
			}
		}
	}

	ApplyVisualsAndLabel();
	SyncDynamicBossPOIAndQuest();

	if (UWorld* World = GetWorld())
	{
		if (UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>())
		{
			QuestSub->ForceRefresh();
		}
	}
}

void AGWM_LevelTargetDummy::UnregisterDynamicBossPOI()
{
	if (!DynamicBossPOIComponent) return;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearAllTimersForObject(DynamicBossPOIComponent);
		if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			MapSub->UnregisterPOI(DynamicBossPOIComponent);
		}
	}

	if (DynamicBossPOIComponent->IsRegistered()) DynamicBossPOIComponent->UnregisterComponent();
}

void AGWM_LevelTargetDummy::SyncDynamicBossPOIAndQuest()
{
	const FGameplayTag BossLateTag = GWM_LevelTags::Map::POI::BossLate.GetTag();
	if (TargetTag != BossLateTag) return;

	if (!NPCTag.IsValid()) NPCTag = BossLateTag;
	if (bEnableActorTagChannel) Tags.AddUnique(BossLateTag.GetTagName());

	UWorld* World = GetWorld();
	if (!World) return;

	if (DynamicBossPOIComponent)
	{
		if (bTargetActive)
		{
			DynamicBossPOIComponent->POIType = BossLateTag;
			DynamicBossPOIComponent->LocationName = LOCTEXT("DynamicBossPOIName", "动态首领 NPC (Dynamic Boss)");
			DynamicBossPOIComponent->RegionTag = GWM_Tags::Map::Region::MainIsland.GetTag();
			DynamicBossPOIComponent->bIsStatic = false;
			DynamicBossPOIComponent->bShowWhenUnrevealed = true;
			DynamicBossPOIComponent->ArrivalRadius = 500.0f;
			if (RepConfig.DynamicBossPOIId.IsValid())
			{
				DynamicBossPOIComponent->StablePOIId = RepConfig.DynamicBossPOIId;
			}
			else if (HasAuthority() && !DynamicBossPOIComponent->StablePOIId.IsValid())
			{
				RepConfig.DynamicBossPOIId = FGuid::NewGuid();
				DynamicBossPOIComponent->StablePOIId = RepConfig.DynamicBossPOIId;
			}

			if (!DynamicBossPOIComponent->IsRegistered()) DynamicBossPOIComponent->RegisterComponent();
			DynamicBossPOIComponent->RefreshRegistration();
		}
		else
		{
			// 失活时停表并彻底反注册预置 POI 组件，避免持续 10Hz 定时器轮询与地图残留
			UnregisterDynamicBossPOI();
		}
	}

	if (UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>())
	{
		if (bTargetActive)
		{
			QuestSub->RegisterTrackableActor(BossLateTag, this);
			RegisteredTargetTag = BossLateTag;

			FGWM_QuestSourceData BossSource;
			BossSource.QuestTag = BossLateTag;
			BossSource.DynamicTargetTags.Add(BossLateTag);
			BossSource.StageOrdinal = 1;
			BossSource.QuestTitle = LOCTEXT("DynamicBossTitle", "讨伐动态首领 / Defeat Dynamic Boss");
			BossSource.ObjectiveText = LOCTEXT("DynamicBossDesc", "首领已在东北侧刷出，自动通过 5 通道解析接入追踪 / Boss spawned, auto-resolved via 5-channel system");
			QuestSub->UpdateQuestSources(this, { BossSource });
		}
		else
		{
			QuestSub->UnregisterTrackableActor(BossLateTag, this);
			QuestSub->RemoveQuestSources(this);
		}
		QuestSub->ForceRefresh();
	}
}

FString AGWM_LevelTargetDummy::GetInteractionPrompt() const
{
	const FString NameStr = CustomTitle.IsEmpty()
		? (TargetTag.IsValid() ? TargetTag.ToString() : LOCTEXT("DefaultDummyName", "动态测试靶标").ToString())
		: CustomTitle;
	const FText NextState = bTargetActive
		? LOCTEXT("DummyNextDeadState", "切换为 失活/阵亡 [DEAD]")
		: LOCTEXT("DummyNextAliveState", "切换为 活跃/存活 [ALIVE]");
	return FText::Format(LOCTEXT("DummyPromptFmt", "按 [F] 交互：{0} — {1}"), FText::FromString(NameStr), NextState).ToString();
}

// ============================================================================
// AGWM_LevelLatentFloor
// ============================================================================
AGWM_LevelLatentFloor::AGWM_LevelLatentFloor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SceneRoot->SetMobility(EComponentMobility::Movable);
	RootComponent = SceneRoot;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded()) CubeMeshAsset = CubeFinder.Object;

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (MatFinder.Succeeded()) BasicShapeMaterialAsset = MatFinder.Object;

	FloorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FloorMesh"));
	FloorMesh->SetupAttachment(RootComponent);
	FloorMesh->SetMobility(EComponentMobility::Movable);
	FloorMesh->SetRelativeScale3D(FVector(12.0f, 12.0f, 0.5f));
	if (CubeMeshAsset) FloorMesh->SetStaticMesh(CubeMeshAsset);

	StateLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StateLabel"));
	StateLabel->SetupAttachment(RootComponent);
	StateLabel->SetRelativeLocation(FVector(0.0f, 0.0f, 160.0f));
	StateLabel->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	StateLabel->SetWorldSize(26.0f);

	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(5.0f);
	SetMinNetUpdateFrequency(1.0f);
}

void AGWM_LevelLatentFloor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AGWM_LevelLatentFloor, bFloorCollisionActive);
}

void AGWM_LevelLatentFloor::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority())
	{
		SetFloorActive(bFloorCollisionActive);
	}
	else
	{
		ApplyFloorVisualAndCollision();
	}
}

void AGWM_LevelLatentFloor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DelayedActivationHandle);
	}
	DelayedActivationHandle.Invalidate();

	Super::EndPlay(EndPlayReason);
}

void AGWM_LevelLatentFloor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!HasAuthority()) return;

	UWorld* World = GetWorld();
	if (!World) return;

	const FVector FloorLoc = GetActorLocation();

	bool bAnyCharacterTriggering = false;
	bool bAnyCharacterWithinResetDistance = false;

	for (TActorIterator<ACharacter> It(World); It; ++It)
	{
		ACharacter* Char = *It;
		if (!IsValid(Char)) continue;

		const FVector CharLoc = Char->GetActorLocation();
		const float Dist2D = FVector::Dist2D(CharLoc, FloorLoc);
		const float DeltaZ = CharLoc.Z - FloorLoc.Z;

		if (Dist2D <= PlayerDetectionRadius && DeltaZ > -100.0f && DeltaZ <= PlayerResetMaxDeltaZ)
		{
			if (UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
			{
				if (CMC->MovementMode == MOVE_None) bAnyCharacterTriggering = true;
			}
		}

		// 重置检测同步约束 Z 轴高度窗口，避免地板下方遥远地面的玩家阻止高台重置
		if (Dist2D <= PlayerResetDistance && DeltaZ >= -200.0f && DeltaZ <= PlayerResetMaxDeltaZ)
		{
			bAnyCharacterWithinResetDistance = true;
		}
	}

	if (bFloorCollisionActive && bAnyCharacterWithinResetDistance)
	{
		bPlayerEnteredSinceActivation = true;
	}

	if (bAnyCharacterTriggering)
	{
		if (!bFloorCollisionActive && !DelayedActivationHandle.IsValid())
		{
			TriggerDelayedStreaming(AutoEnableDelay);
		}
	}
	else if (bFloorCollisionActive && bPlayerEnteredSinceActivation && !bAnyCharacterWithinResetDistance)
	{
		SetFloorActive(false);
	}
}

void AGWM_LevelLatentFloor::ApplyFloorVisualAndCollision()
{
	if (FloorMesh)
	{
		if (!FloorMesh->GetStaticMesh() && CubeMeshAsset) FloorMesh->SetStaticMesh(CubeMeshAsset);
		FloorMesh->SetCollisionEnabled(bFloorCollisionActive ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
		FloorMesh->SetCollisionObjectType(ECC_WorldStatic);
		FloorMesh->SetCollisionResponseToAllChannels(bFloorCollisionActive ? ECR_Block : ECR_Ignore);

		GWM_TestActorsInternal::ApplyShapeColorCached(
			FloorMesh,
			this,
			BasicShapeMaterialAsset,
			CachedFloorMID,
			bFloorCollisionActive ? FLinearColor(0.15f, 0.80f, 0.35f, 1.0f) : FLinearColor(0.85f, 0.18f, 0.15f, 1.0f));
	}

	if (StateLabel)
	{
		const FColor TextCol = bFloorCollisionActive ? FColor(80, 255, 120, 255) : FColor(255, 110, 90, 255);
		StateLabel->SetText(bFloorCollisionActive
			? LOCTEXT("LatentFloorActiveLabel", "[WP 远端地形已流式加载 - 实体碰撞已激活 (Collision Active)]")
			: LOCTEXT("LatentFloorInactiveLabel", "[WP 远端地形卸载态 - 无碰撞 - 传送至此触发悬停保护 (Unloaded)]"));
		StateLabel->SetTextRenderColor(TextCol);
		FGWM_LevelFontUtils::ApplyChineseFont(StateLabel, 26.0f, EHorizTextAligment::EHTA_Center, TextCol);
	}
}

void AGWM_LevelLatentFloor::SetFloorActive(bool bActive)
{
	if (!HasAuthority()) return;

	bFloorCollisionActive = bActive;
	bPlayerEnteredSinceActivation = false;
	if (bActive)
	{
		if (UWorld* World = GetWorld())
		{
			const FVector FloorLoc = GetActorLocation();
			for (TActorIterator<ACharacter> It(World); It; ++It)
			{
				if (ACharacter* Char = *It)
				{
					const FVector CharLoc = Char->GetActorLocation();
					const float DeltaZ = CharLoc.Z - FloorLoc.Z;
					if (FVector::Dist2D(CharLoc, FloorLoc) <= PlayerResetDistance && DeltaZ >= -200.0f && DeltaZ <= PlayerResetMaxDeltaZ)
					{
						bPlayerEnteredSinceActivation = true;
						break;
					}
				}
			}
		}
	}

	if (!bActive && DelayedActivationHandle.IsValid())
	{
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(DelayedActivationHandle);
		DelayedActivationHandle.Invalidate();
	}

	ApplyFloorVisualAndCollision();
	ForceNetUpdate();
}

void AGWM_LevelLatentFloor::OnRep_FloorActive()
{
	ApplyFloorVisualAndCollision();
}

void AGWM_LevelLatentFloor::TriggerDelayedStreaming(float DelaySeconds)
{
	if (!HasAuthority()) return;

	SetFloorActive(false);

	UWorld* World = GetWorld();
	if (!World) return;

	World->GetTimerManager().SetTimer(DelayedActivationHandle, this, &AGWM_LevelLatentFloor::HandleDelayedActivation, DelaySeconds, false);
}

void AGWM_LevelLatentFloor::HandleDelayedActivation()
{
	if (!HasAuthority()) return;

	DelayedActivationHandle.Invalidate();
	SetFloorActive(true);
	bPlayerEnteredSinceActivation = true;
}

#undef LOCTEXT_NAMESPACE
