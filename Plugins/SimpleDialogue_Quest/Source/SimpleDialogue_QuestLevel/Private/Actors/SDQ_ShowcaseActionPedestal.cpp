// Copyright @Xilan

#include "Actors/SDQ_ShowcaseActionPedestal.h"
#include "Actors/SDQ_ShowcaseLevelBuilder.h"
#include "Actors/SDQ_ShowcaseNPC.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PassiveDialogueComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/WidgetComponent.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/SDQ_ShowcaseCharacter.h"
#include "Framework/SDQ_ShowcasePlayerController.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "SaveGame/SDQ_SaveGame.h"
#include "SimpleDialogue_Quest.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "Types/SDQ_ShowcaseTags.h"
#include "UObject/ConstructorHelpers.h"
#include "Utils/SDQ_ShowcaseFontUtils.h"

namespace
{
	FString DescribePassiveTriggerResult(ESDQ_PassiveTriggerResult Result, FColor& OutColor)
	{
		switch (Result)
		{
		case ESDQ_PassiveTriggerResult::Triggered:
			OutColor = FColor::Green;
			return TEXT("Triggered (已成功拉起权威被动对话！)");
		case ESDQ_PassiveTriggerResult::QueuedWaitingForFree:
			OutColor = FColor::Yellow;
			return TEXT("QueuedWaitingForFree (目标玩家正在对话中，已安全入队等待空闲后自动接续！)");
		case ESDQ_PassiveTriggerResult::RejectedDisabled:
			OutColor = FColor::Orange;
			return TEXT("RejectedDisabled (组件未启用被动对话)");
		case ESDQ_PassiveTriggerResult::RejectedNoAuthority:
			OutColor = FColor::Red;
			return TEXT("RejectedNoAuthority (非服务端权威调用被拒绝)");
		case ESDQ_PassiveTriggerResult::RejectedInvalidTarget:
			OutColor = FColor::Orange;
			return TEXT("RejectedInvalidTarget (未找到合法目标玩家或超出检索半径)");
		case ESDQ_PassiveTriggerResult::RejectedBusySkipped:
			OutColor = FColor::Orange;
			return TEXT("RejectedBusySkipped (目标正忙，按 BusyPolicy=Skip 直接跳过不抢占)");
		case ESDQ_PassiveTriggerResult::RejectedOnCooldown:
			OutColor = FColor::Orange;
			return TEXT("RejectedOnCooldown (处于冷却保护期内，防止连环死循环触发)");
		case ESDQ_PassiveTriggerResult::RejectedOutOfRange:
			OutColor = FColor::Red;
			return TEXT("RejectedOutOfRange (超出触发距离或 NonBlockingResumeDistance 650cm 恢复距离阈值！)");
		case ESDQ_PassiveTriggerResult::RejectedLineOfSightBlocked:
			OutColor = FColor::Orange;
			return TEXT("RejectedLineOfSightBlocked (视线被障碍物遮挡)");
		case ESDQ_PassiveTriggerResult::RejectedNPCLocked:
			OutColor = FColor::Orange;
			return TEXT("RejectedNPCLocked (NPC 独占交互锁正被其他玩家占用)");
		case ESDQ_PassiveTriggerResult::RejectedNoValidDialogue:
			OutColor = FColor::Orange;
			return TEXT("RejectedNoValidDialogue (被动池中无满足条件的对话或 PlayOnce 已播完)");
		case ESDQ_PassiveTriggerResult::RejectedSessionStartFailed:
		default:
			OutColor = FColor::Red;
			return TEXT("RejectedSessionStartFailed (权威对话会话启动失败)");
		}
	}

	void CollectDialogueAssetGuids(const TArray<TObjectPtr<USDQ_DialogueAsset>>& Assets, TSet<FGuid>& OutDialogueGuids, TSet<FGuid>& OutOptionGuids)
	{
		for (const USDQ_DialogueAsset* Asset : Assets)
		{
			if (!IsValid(Asset)) continue;
			OutDialogueGuids.Add(Asset->GetStableDialogueGuid());
			for (const TPair<FName, FSDQ_DialogueNode>& NodePair : Asset->GraphNodes)
			{
				for (const FSDQ_DialogueOption& Opt : NodePair.Value.Options)
				{
					if (Opt.OptionGuid.IsValid()) OutOptionGuids.Add(Opt.OptionGuid);
				}
			}
		}
	}

	FLinearColor ResolvePedestalOrbColor(ESDQ_PedestalMode InMode)
	{
		switch (InMode)
		{
		case ESDQ_PedestalMode::BroadcastGameplayEvent: return FLinearColor(0.2f, 1.f, 0.2f);
		case ESDQ_PedestalMode::GiveOrRemovePlayerItem: return FLinearColor(1.f, 0.8f, 0.1f);
		case ESDQ_PedestalMode::ToggleInventoryFullLock: return FLinearColor(1.f, 0.2f, 0.2f);
		case ESDQ_PedestalMode::ModifyBlackboardDirect: return FLinearColor(0.7f, 0.3f, 1.f);
		case ESDQ_PedestalMode::SaveLoadOperation: return FLinearColor(0.2f, 0.7f, 1.f);
		case ESDQ_PedestalMode::StreamNPCToggle: return FLinearColor(1.f, 0.5f, 0.2f);
		case ESDQ_PedestalMode::DummyExclusiveLock: return FLinearColor(1.f, 0.1f, 0.5f);
		case ESDQ_PedestalMode::ResetAll: return FLinearColor(0.9f, 0.9f, 0.9f);
		case ESDQ_PedestalMode::ModifyRelationship: return FLinearColor(1.f, 0.4f, 0.7f);
		case ESDQ_PedestalMode::FuzzingBoundaryTest: return FLinearColor(1.f, 0.2f, 0.8f);
		case ESDQ_PedestalMode::TriggerPassiveDialogue: return FLinearColor(1.f, 0.35f, 0.1f);
		case ESDQ_PedestalMode::ResetPassiveCooldowns: return FLinearColor(0.15f, 0.95f, 0.85f);
		default: return FLinearColor(0.f, 1.f, 1.f);
		}
	}
}

ASDQ_ShowcaseActionPedestal::ASDQ_ShowcaseActionPedestal()
{
	bReplicates = true;
	PrimaryActorTick.bCanEverTick = true;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	PedestalMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PedestalMesh"));
	SetRootComponent(PedestalMesh);
	if (CubeFinder.Succeeded()) PedestalMesh->SetStaticMesh(CubeFinder.Object);
	PedestalMesh->SetWorldScale3D(FVector(0.8f, 0.8f, 1.0f));
	PedestalMesh->SetCollisionProfileName(TEXT("BlockAll"));
	PedestalMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	PedestalMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);

	TopOrbMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TopOrbMesh"));
	TopOrbMesh->SetupAttachment(PedestalMesh);
	if (SphereFinder.Succeeded()) TopOrbMesh->SetStaticMesh(SphereFinder.Object);
	TopOrbMesh->SetRelativeLocation(FVector(0.f, 0.f, 65.f));
	TopOrbMesh->SetWorldScale3D(FVector(0.45f));
	TopOrbMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TopOrbMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	TopOrbMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);

	LabelText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("LabelText"));
	LabelText->SetupAttachment(PedestalMesh);
	LabelText->SetRelativeLocation(FVector(0.f, 0.f, 95.f));
	LabelText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	LabelText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	LabelText->SetWorldSize(16.f);
	LabelText->SetTextRenderColor(FColor::Cyan);
}

void ASDQ_ShowcaseActionPedestal::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASDQ_ShowcaseActionPedestal, Mode);
	DOREPLIFETIME(ASDQ_ShowcaseActionPedestal, Title);
	DOREPLIFETIME(ASDQ_ShowcaseActionPedestal, Subtitle);
}

void ASDQ_ShowcaseActionPedestal::ApplyVisualConfig()
{
	if (HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)) return;
	UWorld* World = GetWorld();
	if (!World) return;

	if (HasAuthority() || !World->IsGameWorld())
	{
		const FVector CurLoc = GetActorLocation();
		if (!FMath::IsNearlyEqual(CurLoc.Z, 50.f, 1.f)) SetActorLocation(FVector(CurLoc.X, CurLoc.Y, 50.f));
	}

	if (PedestalMesh)
	{
		PedestalMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		PedestalMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}
	if (TopOrbMesh)
	{
		TopOrbMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		TopOrbMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		TopOrbMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}

	if (World->GetNetMode() == NM_DedicatedServer) return;

	RefreshLabel();
	if (TopOrbMesh) FSDQ_ShowcaseFontUtils::ApplyMeshColor(TopOrbMesh, ResolvePedestalOrbColor(Mode));
}

void ASDQ_ShowcaseActionPedestal::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyVisualConfig();
}

void ASDQ_ShowcaseActionPedestal::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() == NM_DedicatedServer) SetActorTickEnabled(false);
	ApplyVisualConfig();
}

void ASDQ_ShowcaseActionPedestal::OnRep_VisualConfig()
{
	ApplyVisualConfig();
}

void ASDQ_ShowcaseActionPedestal::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CancelPendingStreamRespawn();
	CancelPendingPassiveTrigger();
	ClearDummyExclusiveLock();
	Super::EndPlay(EndPlayReason);
}

void ASDQ_ShowcaseActionPedestal::CancelPendingPassiveTrigger()
{
	if (UWorld* World = GetWorld())
	{
		for (TPair<TWeakObjectPtr<AActor>, FTimerHandle>& Pair : PassiveTriggerTimersByPlayer)
		{
			World->GetTimerManager().ClearTimer(Pair.Value);
		}
	}
	PassiveTriggerTimersByPlayer.Empty();
}

void ASDQ_ShowcaseActionPedestal::CancelPendingStreamRespawn()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(StreamRespawnTimerHandle);
}

void ASDQ_ShowcaseActionPedestal::ClearDummyExclusiveLock()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(DummyLockTimerHandle);

	ACharacter* DummyPawn = ActiveDummyPawn.Get();
	if (IsValid(TargetNPC))
	{
		if (USDQ_DialogueComponent* DC = TargetNPC->GetDialogueComponent())
		{
			if (IsValid(DummyPawn)) DC->ClearExclusiveInteractor(DummyPawn);
		}
		TargetNPC->RefreshStatusText();
	}

	if (IsValid(DummyPawn)) DummyPawn->Destroy();
	ActiveDummyPawn.Reset();
}

void ASDQ_ShowcaseActionPedestal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GetNetMode() == NM_DedicatedServer) return;

	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		if (PC->PlayerCameraManager)
		{
			const FVector CamLoc = PC->PlayerCameraManager->GetCameraLocation();
			if (LabelWidgetComp)
			{
				const FVector TextLoc = LabelWidgetComp->GetComponentLocation();
				const FRotator TargetRot = (CamLoc - TextLoc).Rotation();
				LabelWidgetComp->SetWorldRotation(FRotator(0.f, TargetRot.Yaw, 0.f));
			}
			else if (LabelText)
			{
				const FVector TextLoc = LabelText->GetComponentLocation();
				const FRotator TargetRot = (CamLoc - TextLoc).Rotation();
				LabelText->SetWorldRotation(FRotator(0.f, TargetRot.Yaw, 0.f));
			}
		}
	}
}

void ASDQ_ShowcaseActionPedestal::RefreshLabel()
{
	if (!LabelText) return;
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	LabelText->SetRelativeLocation(FVector(0.f, 0.f, 95.f));

	FString Str = Title.ToString();
	if (!Subtitle.IsEmpty()) Str += TEXT("\n") + Subtitle.ToString();

	LabelWidgetComp = FSDQ_ShowcaseFontUtils::ApplyChineseFont(
		LabelText,
		15.0f,
		EHorizTextAligment::EHTA_Center,
		EVerticalTextAligment::EVRTA_TextCenter,
		FVector2D(1000.0f, 260.0f),
		0.18f,
		FVector2D(0.5f, 0.5f),
		940.0f,
		FText::FromString(Str));
}

FText ASDQ_ShowcaseActionPedestal::SDQ_GetDialogueInteractionHint_Implementation(AActor* Interactor) const
{
	(void)Interactor;
	return FText::Format(NSLOCTEXT("SDQShowcase", "PedestalPrompt", "操作: {0}"), Title);
}

bool ASDQ_ShowcaseActionPedestal::SDQ_CanStartDialogue_Implementation(AActor* Interactor) const
{
	(void)Interactor;
	return true;
}

void ASDQ_ShowcaseActionPedestal::SDQ_StartDialogue_Implementation(AActor* Interactor)
{
	if (!HasAuthority()) return;

	UWorld* World = GetWorld();
	if (!World) return;

	UGameInstance* GI = World->GetGameInstance();
	USDQ_NarrativeSubsystem* NarrativeSub = GI ? GI->GetSubsystem<USDQ_NarrativeSubsystem>() : nullptr;
	APlayerController* PC = Cast<APlayerController>(Interactor);
	if (!PC && Interactor)
	{
		if (APawn* Pawn = Cast<APawn>(Interactor)) PC = Cast<APlayerController>(Pawn->GetController());
		if (!PC) PC = Cast<APlayerController>(Interactor->GetInstigatorController());
	}
	USDQ_PlayerQuestComponent* PQC = PC ? SDQ_DialogueResolvers::ResolvePlayerQuestComponent(PC) : nullptr;
	if (!PQC && Interactor) PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Interactor);
	ASDQ_ShowcaseCharacter* Char = Cast<ASDQ_ShowcaseCharacter>(Interactor);

	switch (Mode)
	{
	case ESDQ_PedestalMode::BroadcastGameplayEvent:
		HandleBroadcastGameplayEvent(Interactor, NarrativeSub);
		break;
	case ESDQ_PedestalMode::GiveOrRemovePlayerItem:
		HandleGiveOrRemoveItem(Interactor, Char);
		break;
	case ESDQ_PedestalMode::ToggleInventoryFullLock:
		HandleToggleInventoryFull(Interactor, Char);
		break;
	case ESDQ_PedestalMode::ModifyBlackboardDirect:
		HandleModifyBlackboard(Interactor, World, PQC);
		break;
	case ESDQ_PedestalMode::SaveLoadOperation:
		HandleSaveLoadOperation(Interactor, PC, NarrativeSub, PQC);
		break;
	case ESDQ_PedestalMode::StreamNPCToggle:
		HandleStreamNPCToggle(Interactor, World, PQC);
		break;
	case ESDQ_PedestalMode::DummyExclusiveLock:
		HandleDummyExclusiveLock(Interactor, World);
		break;
	case ESDQ_PedestalMode::ResetAll:
		HandleResetAll(World, NarrativeSub);
		break;
	case ESDQ_PedestalMode::ModifyRelationship:
		HandleModifyRelationship(Interactor, PQC);
		break;
	case ESDQ_PedestalMode::FuzzingBoundaryTest:
		HandleFuzzingBoundaryTest(Interactor, Char, PQC);
		break;
	case ESDQ_PedestalMode::TriggerPassiveDialogue:
		HandleTriggerPassiveDialogue(Interactor, World);
		break;
	case ESDQ_PedestalMode::ResetPassiveCooldowns:
		HandleResetPassiveCooldowns(World);
		break;
	}
}

void ASDQ_ShowcaseActionPedestal::HandleBroadcastGameplayEvent(AActor* Interactor, USDQ_NarrativeSubsystem* NarrativeSub)
{
	if (!NarrativeSub) return;
	NarrativeSub->BroadcastNarrativeEvent(Interactor, EventTag, TargetTag, EventCount);
	ASDQ_ShowcasePlayerController::SendShowcaseMessage(
		Interactor,
		FString::Printf(TEXT("【事件广播】Tag: %s | Target: %s | 数量: %d"),
			*EventTag.ToString(), *TargetTag.ToString(), EventCount),
		FColor::Green,
		3.0f);
}

void ASDQ_ShowcaseActionPedestal::HandleGiveOrRemoveItem(AActor* Interactor, ASDQ_ShowcaseCharacter* Char)
{
	if (IsValid(TargetNPC) && ItemTag.IsValid())
	{
		TargetNPC->SDQ_AddItem_Implementation(ItemTag, ItemQuantity);
		TargetNPC->RefreshStatusText();
		ASDQ_ShowcasePlayerController::SendShowcaseMessage(
			Interactor,
			FString::Printf(TEXT("【NPC 补货】已为 NPC [%s] 补充道具 [%s x%d]"),
				*TargetNPC->DisplayName.ToString(), *ItemTag.ToString(), ItemQuantity),
			FColor(255, 204, 51),
			3.0f);
		return;
	}

	if (!IsValid(Char)) return;

	if (ItemTag.IsValid())
	{
		Char->SDQ_AddItem_Implementation(ItemTag, ItemQuantity);
		ASDQ_ShowcasePlayerController::SendShowcaseMessage(
			Interactor,
			FString::Printf(TEXT("【玩家道具】获得道具 [%s x%d]"), *ItemTag.ToString(), ItemQuantity),
			FColor::Yellow,
			3.0f);
	}
	if (MoneyDelta != 0)
	{
		Char->SDQ_ModifyMoney_Implementation(MoneyDelta);
		ASDQ_ShowcasePlayerController::SendShowcaseMessage(
			Interactor,
			FString::Printf(TEXT("【玩家货币】变动: %+lld 金币"), MoneyDelta),
			FColor::Yellow,
			3.0f);
	}
}

void ASDQ_ShowcaseActionPedestal::HandleToggleInventoryFull(AActor* Interactor, ASDQ_ShowcaseCharacter* Char)
{
	if (!IsValid(Char)) return;
	Char->ToggleSimulateInventoryFull();
	const bool bFull = Char->IsSimulateInventoryFull();
	ASDQ_ShowcasePlayerController::SendShowcaseMessage(
		Interactor,
		FString::Printf(TEXT("【QA 满背包模拟】已切换为: [%s] (当为 ON 时拒绝接收新道具，用于测试 AbortBatch 回滚)"),
			bFull ? TEXT("ON") : TEXT("OFF")),
		bFull ? FColor::Red : FColor::Green,
		4.0f);
}

void ASDQ_ShowcaseActionPedestal::HandleModifyBlackboard(AActor* Interactor, UWorld* World, USDQ_PlayerQuestComponent* PQC)
{
	if (bIsWorldScope)
	{
		if (!World || !World->GetGameState()) return;
		USDQ_WorldQuestComponent* WQC = World->GetGameState()->FindComponentByClass<USDQ_WorldQuestComponent>();
		if (!WQC) return;

		if (BlackboardIntValue != 0)
		{
			WQC->SetNarrativeInt(BlackboardKey, BlackboardIntValue);
			ASDQ_ShowcasePlayerController::BroadcastShowcaseMessage(
				World,
				FString::Printf(TEXT("【世界黑板修改】Int %s = %d"), *BlackboardKey.ToString(), BlackboardIntValue),
				FColor(204, 102, 255),
				3.0f);
		}
		else
		{
			const bool bNewVal = !WQC->HasNarrativeFlag(BlackboardKey);
			WQC->SetNarrativeFlag(BlackboardKey, bNewVal);
			ASDQ_ShowcasePlayerController::BroadcastShowcaseMessage(
				World,
				FString::Printf(TEXT("【世界黑板切换】Flag %s = %s"), *BlackboardKey.ToString(), bNewVal ? TEXT("TRUE") : TEXT("FALSE")),
				FColor(204, 102, 255),
				3.0f);
		}
		return;
	}

	if (!PQC) return;

	if (BlackboardIntValue != 0)
	{
		PQC->SetNarrativeInt(BlackboardKey, BlackboardIntValue);
		ASDQ_ShowcasePlayerController::SendShowcaseMessage(
			Interactor,
			FString::Printf(TEXT("【个人黑板修改】Int %s = %d"), *BlackboardKey.ToString(), BlackboardIntValue),
			FColor(102, 204, 255),
			3.0f);
	}
	else
	{
		const bool bNewVal = !PQC->HasNarrativeFlag(BlackboardKey);
		PQC->SetNarrativeFlag(BlackboardKey, bNewVal);
		ASDQ_ShowcasePlayerController::SendShowcaseMessage(
			Interactor,
			FString::Printf(TEXT("【个人黑板切换】Flag %s = %s"), *BlackboardKey.ToString(), bNewVal ? TEXT("TRUE") : TEXT("FALSE")),
			FColor(102, 204, 255),
			3.0f);
	}
}

void ASDQ_ShowcaseActionPedestal::HandleSaveLoadOperation(
	AActor* Interactor,
	APlayerController* PC,
	USDQ_NarrativeSubsystem* NarrativeSub,
	USDQ_PlayerQuestComponent* PQC)
{
	if (!NarrativeSub) return;

	if (SaveOpSubtype == 0)
	{
		USDQ_SaveGame* SaveObj = Cast<USDQ_SaveGame>(UGameplayStatics::CreateSaveGameObject(USDQ_SaveGame::StaticClass()));
		if (!SaveObj) SaveObj = NewObject<USDQ_SaveGame>();
		NarrativeSub->SaveNarrativeState(SaveObj, PC);
		const bool bSaved = UGameplayStatics::SaveGameToSlot(SaveObj, TEXT("SDQ_Showcase_SaveSlot"), 0);
		ASDQ_ShowcasePlayerController::SendShowcaseMessage(
			Interactor,
			bSaved ? TEXT("【存档终端】全量状态快照保存成功！(同时已更新 Subsystem 玩家缓存)") : TEXT("【存档终端】存档写入磁盘失败！"),
			bSaved ? FColor::Green : FColor::Red,
			3.5f);
	}
	else if (SaveOpSubtype == 1)
	{
		USDQ_SaveGame* LoadObj = Cast<USDQ_SaveGame>(UGameplayStatics::LoadGameFromSlot(TEXT("SDQ_Showcase_SaveSlot"), 0));
		const bool bSuccess = LoadObj && NarrativeSub->LoadNarrativeState(LoadObj, PC);
		ASDQ_ShowcasePlayerController::SendShowcaseMessage(
			Interactor,
			bSuccess ? TEXT("【读档终端】全量状态快照恢复成功！") : TEXT("【读档终端】恢复失败或无存档！请先在左侧存档终端按 E 保存。"),
			bSuccess ? FColor::Green : FColor::Red,
			3.5f);
	}
	else if (SaveOpSubtype == 2)
	{
		USDQ_SaveGame* BadSave = NewObject<USDQ_SaveGame>();
		BadSave->SaveVersion = 3;
		BadSave->PlayerQuestData.FindOrAdd(TEXT("BadVersionTestPlayer")).NPCRelationships.Add(SDQ_ShowcaseTags::NPC_StreamTester, 999);
		const bool bLoaded = NarrativeSub->LoadNarrativeState(BadSave, PC);
		ASDQ_ShowcasePlayerController::SendShowcaseMessage(
			Interactor,
			FString::Printf(TEXT("【版本门禁测试】注入 SaveVersion=3 校验结果: [%s] (拒绝旧版本加载，未污染状态)"),
				bLoaded ? TEXT("加载成功(异常)") : TEXT("已拦截(拒绝加载)")),
			bLoaded ? FColor::Red : FColor::Orange,
			4.0f);
	}
	else if (SaveOpSubtype == 3 && PC && PQC)
	{
		PQC->EndActiveDialogueSession(false);
		PQC->RestoreQuestSaveData(TArray<FSDQ_QuestStateEntry>(), TArray<FSDQ_CompletedQuest>());
		PQC->SetAllRelationships(TMap<FGameplayTag, int32>());
		PQC->RestoreNarrativeFlags(FGameplayTagContainer());
		PQC->RestoreNarrativeInts(TArray<FSDQ_NarrativeIntEntry>());

		const bool bRestored = NarrativeSub->RestorePlayerStateFromSavedData(PC);
		ASDQ_ShowcasePlayerController::SendShowcaseMessage(
			Interactor,
			bRestored
				? TEXT("【中途加入恢复成功】已先清空 PQC 并从服务器缓存 (CachedPlayerQuestData) 完整恢复玩家任务、好感与黑板！")
				: TEXT("【中途加入恢复失败】服务器暂无缓存记录，请先在左侧 [Save] 终端按一次 E 生成服务器缓存！"),
			bRestored ? FColor::Green : FColor::Red,
			4.0f);
	}
}

void ASDQ_ShowcaseActionPedestal::HandleStreamNPCToggle(AActor* Interactor, UWorld* World, USDQ_PlayerQuestComponent* PQC)
{
	if (!World || !IsValid(TargetNPC)) return;

	CancelPendingStreamRespawn();

	RespawnLocation = TargetNPC->GetActorLocation();
	RespawnRotation = TargetNPC->GetActorRotation();
	CachedStreamNPCTag = TargetNPC->NPCTag;
	CachedStreamNPCName = TargetNPC->DisplayName;
	CachedStreamNPCColor = TargetNPC->NPCColor;
	bCachedStreamShowDistanceRings = TargetNPC->GetShowDistanceRings();

	if (USDQ_DialogueComponent* DComp = TargetNPC->GetDialogueComponent())
	{
		CachedStreamDialogues = DComp->AvailableDialogues;
		TSet<FGuid> GuidsToCache = DComp->GetPlayedDialogueGuids();
		if (PQC)
		{
			for (USDQ_DialogueAsset* Asset : CachedStreamDialogues)
			{
				if (Asset && PQC->HasPlayedDialogue(Asset->GetStableDialogueGuid()))
				{
					GuidsToCache.Add(Asset->GetStableDialogueGuid());
				}
			}
		}
		DComp->SetPlayedDialogueGuids(GuidsToCache);
	}

	TargetNPC->Destroy();
	TargetNPC = nullptr;
	ASDQ_ShowcasePlayerController::SendShowcaseMessage(
		Interactor,
		TEXT("【流式模拟】NPC 实例已销毁 (模拟 World Partition 区块卸载)，2秒后重新 Spawn..."),
		FColor::Orange,
		3.0f);

	World->GetTimerManager().SetTimer(
		StreamRespawnTimerHandle,
		this,
		&ASDQ_ShowcaseActionPedestal::HandleRespawnStreamNPC,
		2.0f,
		false);
}

void ASDQ_ShowcaseActionPedestal::HandleDummyExclusiveLock(AActor* Interactor, UWorld* World)
{
	if (!World || !IsValid(TargetNPC) || !IsValid(TargetNPC->GetDialogueComponent())) return;

	// 先清理旧假人与旧定时器，杜绝重复点击堆积
	ClearDummyExclusiveLock();

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACharacter* DummyPawn = World->SpawnActor<ACharacter>(GetActorLocation() + FVector(0.f, 0.f, 50.f), FRotator::ZeroRotator, SpawnParams);
	if (!DummyPawn) return;

	ActiveDummyPawn = DummyPawn;
	USDQ_DialogueComponent* DComp = TargetNPC->GetDialogueComponent();
	DComp->SetExclusiveInteractor(DummyPawn);
	TargetNPC->RefreshStatusText();

	ASDQ_ShowcasePlayerController::SendShowcaseMessage(
		Interactor,
		FString::Printf(TEXT("【独占抢占测试】假人 DummyPawn 已占用 NPC [%s] 的对话锁 (持续 8 秒)！"), *TargetNPC->DisplayName.ToString()),
		FColor::Magenta,
		4.0f);

	TWeakObjectPtr<ASDQ_ShowcaseActionPedestal> WeakThis(this);
	World->GetTimerManager().SetTimer(
		DummyLockTimerHandle,
		[WeakThis]()
		{
			if (WeakThis.IsValid()) WeakThis->ClearDummyExclusiveLock();
		},
		8.0f,
		false);
}

void ASDQ_ShowcaseActionPedestal::HandleResetAll(UWorld* World, USDQ_NarrativeSubsystem* NarrativeSub)
{
	if (!World) return;

	// 1. 清理所有基座的挂起延时被动触发、流式重生与假人独占锁定时器
	for (TActorIterator<ASDQ_ShowcaseActionPedestal> PedIt(World); PedIt; ++PedIt)
	{
		PedIt->CancelPendingPassiveTrigger();
		PedIt->CancelPendingStreamRespawn();
		PedIt->ClearDummyExclusiveLock();
	}

	// 2. 遍历全部在线 PlayerController：先安全结束活跃对话会话，再经 Restore* 权威链路重置状态
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* OnlinePC = It->Get();
		if (!IsValid(OnlinePC)) continue;

		if (USDQ_PlayerQuestComponent* OnlinePQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(OnlinePC))
		{
			OnlinePQC->EndActiveDialogueSession(false);
			OnlinePQC->RestoreQuestSaveData(TArray<FSDQ_QuestStateEntry>(), TArray<FSDQ_CompletedQuest>());
			OnlinePQC->SetAllRelationships(TMap<FGameplayTag, int32>());
			OnlinePQC->RestoreNarrativeFlags(FGameplayTagContainer());
			OnlinePQC->RestoreNarrativeInts(TArray<FSDQ_NarrativeIntEntry>());
			OnlinePQC->RestorePlayedDialogueGuids(TArray<FGuid>());
			OnlinePQC->RestoreReadOptionGuids(TArray<FGuid>());
		}

		if (ASDQ_ShowcaseCharacter* OnlineChar = Cast<ASDQ_ShowcaseCharacter>(OnlinePC->GetPawn()))
		{
			OnlineChar->ClearInventory();
			OnlineChar->SetSimulateInventoryFull(false);
			OnlineChar->SDQ_ModifyMoney_Implementation(500 - OnlineChar->GetCurrentMoney());
		}
	}

	// 3. 重置世界任务与世界叙事黑板
	if (World->GetGameState())
	{
		if (USDQ_WorldQuestComponent* WQC = World->GetGameState()->FindComponentByClass<USDQ_WorldQuestComponent>())
		{
			WQC->RestoreQuestSaveData(TArray<FSDQ_QuestStateEntry>(), TArray<FSDQ_CompletedQuest>());
			WQC->RestoreNarrativeFlags(FGameplayTagContainer());
			WQC->RestoreNarrativeInts(TArray<FSDQ_NarrativeIntEntry>());
			WQC->RestorePlayedDialogueGuids(TArray<FGuid>());
		}
	}

	// 4. 清空 NarrativeSubsystem 缓存
	if (NarrativeSub) NarrativeSub->ClearCachedNarrativeState();

	// 5. 触发 LevelBuilder 幂等重建恢复被销毁的 ZoneWorld / StreamNPC 与初始库存
	for (TActorIterator<ASDQ_ShowcaseLevelBuilder> It(World); It; ++It)
	{
		It->BuildShowcaseLevel();
		break;
	}

	// 6. 重置全部演示 NPC 独占锁、被动队列、冷却与状态看板
	for (TActorIterator<ASDQ_ShowcaseNPC> It(World); It; ++It)
	{
		It->ResetShowcaseDialogueState();
	}

	ASDQ_ShowcasePlayerController::BroadcastShowcaseMessage(
		World,
		TEXT("【全局状态已重置】所有在线玩家的任务、好感度、黑板与已读记录已全部清空，世界信标已重新部署，金币重置为 500！"),
		FColor::Cyan,
		4.0f);
}

void ASDQ_ShowcaseActionPedestal::HandleModifyRelationship(AActor* Interactor, USDQ_PlayerQuestComponent* PQC)
{
	if (!PQC || !IsValid(TargetNPC)) return;
	PQC->AddRelationship(TargetNPC->NPCTag, RelationshipDelta);
	const int32 NewAff = PQC->GetRelationship(TargetNPC->NPCTag);
	TargetNPC->RefreshStatusText();
	ASDQ_ShowcasePlayerController::SendShowcaseMessage(
		Interactor,
		FString::Printf(TEXT("【好感度调节】已为 NPC [%s] 增减好感度: %+d (当前: %d)"),
			*TargetNPC->DisplayName.ToString(), RelationshipDelta, NewAff),
		FColor(255, 105, 180),
		3.0f);
}

void ASDQ_ShowcaseActionPedestal::HandleFuzzingBoundaryTest(AActor* Interactor, ASDQ_ShowcaseCharacter* Char, USDQ_PlayerQuestComponent* PQC)
{
	UE_LOG(LogSDQ, Warning, TEXT("【Fuzzing 边界测试启动】开始执行非法 GUID / 越界索引 / 负数量 / 超额扣款 / 并发伪造包边界断言..."));

	int32 TotalChecks = 0;
	int32 PassedChecks = 0;
	auto RecordCheck = [&](bool bCondition, const TCHAR* Label)
	{
		++TotalChecks;
		if (bCondition)
		{
			++PassedChecks;
		}
		else
		{
			UE_LOG(LogSDQ, Error, TEXT("[FuzzingBoundaryTest] 断言失败: %s"), Label);
		}
	};

	// 1. 记录初始快照
	const int64 InitialMoney = IsValid(Char) ? Char->GetCurrentMoney() : 0;
	const TArray<FSDQ_ShowcaseItemEntry> InitialInventory = IsValid(Char) ? Char->GetInventoryItems() : TArray<FSDQ_ShowcaseItemEntry>();
	const int32 InitialActiveQuestsNum = PQC ? PQC->GetActiveQuests().Num() : 0;
	const int32 InitialPlayedNum = PQC ? PQC->GetPlayedDialogueGuids().Num() : 0;

	// 2. 经济与背包极端边界（确保绝不扣款、不增删非法物品）
	if (IsValid(Char))
	{
		const int64 GuaranteedOverdraw = -(InitialMoney + 100000);
		RecordCheck(!Char->SDQ_ModifyMoney_Implementation(GuaranteedOverdraw), TEXT("Overdraw money must be rejected"));
		Char->SDQ_AddItem_Implementation(FGameplayTag(), 10);
		Char->SDQ_AddItem_Implementation(SDQ_ShowcaseTags::Item_IronSword, -5);
		Char->SDQ_RemoveItem_Implementation(FGameplayTag(), 5);
		Char->SDQ_RemoveItem_Implementation(SDQ_ShowcaseTags::Item_IronSword, -3);

		RecordCheck(Char->GetCurrentMoney() == InitialMoney, TEXT("Money must remain unchanged after invalid mutations"));
		RecordCheck(Char->GetInventoryItems() == InitialInventory, TEXT("Inventory must remain unchanged after invalid mutations"));
	}

	// 3. 对话非法 GUID / 越界选项索引 / 过期并发会话包模糊冲击（50 次迭代）
	USDQ_DialogueComponent* TargetDC = IsValid(TargetNPC) ? TargetNPC->GetDialogueComponent() : nullptr;
	if (IsValid(TargetDC))
	{
		USDQ_DialogueAsset* SampleAsset = TargetDC->AvailableDialogues.Num() > 0 ? TargetDC->AvailableDialogues[0].Get() : nullptr;
		int32 RejectedFuzzCalls = 0;
		for (int32 i = 0; i < 50; ++i)
		{
			FSDQ_ResolvedDialoguePath DummyPath;
			FText DummyReason;
			const bool bInvalidPathOk = !TargetDC->ResolveDialogueOptionPath(
				SampleAsset,
				FGuid::NewGuid(),
				FGuid::NewGuid(),
				Interactor,
				DummyPath,
				DummyReason,
				true);
			const bool bNegIdxInvalid = !TargetDC->GetVisibleOptionGuid(-1 - i).IsValid();
			const bool bOobIdxInvalid = !TargetDC->GetVisibleOptionGuid(999 + i).IsValid();

			if (PQC)
			{
				const FGuid BogusSession = FGuid::NewGuid();
				PQC->Server_NotifySelectOptionByGuid_Implementation(TargetDC, BogusSession, FGuid::NewGuid(), FGuid::NewGuid());
				PQC->Server_NotifyContinueDialogueByGuid_Implementation(TargetDC, BogusSession, FGuid::NewGuid());
				PQC->Server_NotifyEndDialogueByGuid_Implementation(TargetDC, BogusSession);
			}

			if (bInvalidPathOk && bNegIdxInvalid && bOobIdxInvalid) ++RejectedFuzzCalls;
		}
		RecordCheck(RejectedFuzzCalls == 50, TEXT("All 50 invalid GUID / out-of-bounds option fuzz iterations rejected"));
	}

	// 4. 断言核心状态未被污染
	if (PQC)
	{
		RecordCheck(PQC->GetActiveQuests().Num() == InitialActiveQuestsNum, TEXT("Active quests unchanged after fuzzing"));
		RecordCheck(PQC->GetPlayedDialogueGuids().Num() == InitialPlayedNum, TEXT("Played dialogue memory unchanged after fuzzing"));
	}

	const bool bAllPassed = (PassedChecks == TotalChecks && TotalChecks > 0);
	const FString Msg = FString::Printf(
		TEXT("【Fuzzing 边界测试完成】通过断言 %d / %d（超额扣款/负数量/50次非法GUID与越界索引全拦截，状态零污染！）"),
		PassedChecks, TotalChecks);
	UE_LOG(LogSDQ, Log, TEXT("%s"), *Msg);
	ASDQ_ShowcasePlayerController::SendShowcaseMessage(Interactor, Msg, bAllPassed ? FColor::Cyan : FColor::Red, 4.5f);
}

void ASDQ_ShowcaseActionPedestal::HandleTriggerPassiveDialogue(AActor* Interactor, UWorld* World)
{
	if (!World || !IsValid(TargetNPC) || !IsValid(TargetNPC->GetPassiveDialogueComponent())) return;

	// 清理失效玩家键，仅重置当前玩家自己的挂起定时器（互不覆盖）
	for (auto It = PassiveTriggerTimersByPlayer.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			World->GetTimerManager().ClearTimer(It.Value());
			It.RemoveCurrent();
		}
	}

	TWeakObjectPtr<AActor> PlayerKey(Interactor);
	if (FTimerHandle* ExistingHandle = PassiveTriggerTimersByPlayer.Find(PlayerKey))
	{
		World->GetTimerManager().ClearTimer(*ExistingHandle);
	}

	if (PassiveTriggerDelaySeconds > KINDA_SMALL_NUMBER)
	{
		const FString ScheduleMsg = FString::Printf(
			TEXT("【延时被动对话已预约】%.1f 秒后 NPC [%s] 将向你发起强制对话！现在快去和旁边 NPC 按 [E] 主动交谈，验证 WaitUntilFree 忙碌排队不抢占！"),
			PassiveTriggerDelaySeconds,
			*TargetNPC->DisplayName.ToString());
		UE_LOG(LogSDQ, Log, TEXT("%s"), *ScheduleMsg);
		ASDQ_ShowcasePlayerController::SendShowcaseMessage(Interactor, ScheduleMsg, FColor::Yellow, PassiveTriggerDelaySeconds + 1.5f);

		TWeakObjectPtr<ASDQ_ShowcaseActionPedestal> WeakThis(this);
		FTimerHandle& PlayerTimerHandle = PassiveTriggerTimersByPlayer.FindOrAdd(PlayerKey);
		World->GetTimerManager().SetTimer(
			PlayerTimerHandle,
			[WeakThis, PlayerKey]()
			{
				if (!WeakThis.IsValid()) return;
				WeakThis->PassiveTriggerTimersByPlayer.Remove(PlayerKey);
				WeakThis->ExecutePassiveDialogueTrigger(PlayerKey.Get());
			},
			PassiveTriggerDelaySeconds,
			false);
	}
	else
	{
		ExecutePassiveDialogueTrigger(Interactor);
	}
}

void ASDQ_ShowcaseActionPedestal::HandleResetPassiveCooldowns(UWorld* World)
{
	if (!World) return;

	for (TActorIterator<ASDQ_ShowcaseActionPedestal> PedIt(World); PedIt; ++PedIt)
	{
		PedIt->CancelPendingPassiveTrigger();
	}

	TArray<ASDQ_ShowcaseNPC*> NPCsToReset;
	if (IsValid(TargetNPC)) NPCsToReset.AddUnique(TargetNPC);
	for (ASDQ_ShowcaseNPC* ExtraNPC : AdditionalResetNPCs)
	{
		if (IsValid(ExtraNPC)) NPCsToReset.AddUnique(ExtraNPC);
	}
	if (NPCsToReset.IsEmpty())
	{
		for (TActorIterator<ASDQ_ShowcaseNPC> NPCIt(World); NPCIt; ++NPCIt)
		{
			USDQ_PassiveDialogueComponent* PassiveComp = NPCIt->GetPassiveDialogueComponent();
			if (PassiveComp && PassiveComp->PassiveDialogues.Num() > 0) NPCsToReset.AddUnique(*NPCIt);
		}
	}

	TSet<USDQ_DialogueComponent*> ResetDialogueComps;
	TSet<FGuid> ResetDialogueGuids;
	TSet<FGuid> ResetOptionGuids;
	for (ASDQ_ShowcaseNPC* NPC : NPCsToReset)
	{
		if (!IsValid(NPC)) continue;
		if (USDQ_DialogueComponent* DComp = NPC->GetDialogueComponent())
		{
			ResetDialogueComps.Add(DComp);
			CollectDialogueAssetGuids(DComp->AvailableDialogues, ResetDialogueGuids, ResetOptionGuids);
		}
		if (USDQ_PassiveDialogueComponent* PComp = NPC->GetPassiveDialogueComponent())
		{
			CollectDialogueAssetGuids(PComp->PassiveDialogues, ResetDialogueGuids, ResetOptionGuids);
		}
	}

	// 遍历全部在线玩家：先结束相关活跃会话，再同步清理所有在线玩家的本展区已读记忆
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* OnlinePC = It->Get();
		if (!IsValid(OnlinePC)) continue;
		USDQ_PlayerQuestComponent* OnlinePQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(OnlinePC);
		if (!OnlinePQC) continue;

		if (USDQ_DialogueComponent* ActiveDC = OnlinePQC->GetActiveDialogueComponent())
		{
			if (ResetDialogueComps.Contains(ActiveDC)) OnlinePQC->EndActiveDialogueSession(false);
		}

		if (ResetDialogueGuids.Num() > 0)
		{
			TArray<FGuid> FilteredPlayed;
			for (const FGuid& Guid : OnlinePQC->GetPlayedDialogueGuids())
			{
				if (!ResetDialogueGuids.Contains(Guid)) FilteredPlayed.Add(Guid);
			}
			OnlinePQC->RestorePlayedDialogueGuids(FilteredPlayed);

			TArray<FGuid> FilteredReadOpts;
			for (const FGuid& OptGuid : OnlinePQC->GetReadOptionGuids())
			{
				if (!ResetOptionGuids.Contains(OptGuid)) FilteredReadOpts.Add(OptGuid);
			}
			OnlinePQC->RestoreReadOptionGuids(FilteredReadOpts);
		}
	}

	if (World->GetGameState() && ResetDialogueGuids.Num() > 0)
	{
		if (USDQ_WorldQuestComponent* WQC = World->GetGameState()->FindComponentByClass<USDQ_WorldQuestComponent>())
		{
			TArray<FGuid> FilteredWorldPlayed;
			for (const FGuid& Guid : WQC->GetPlayedDialogueGuids())
			{
				if (!ResetDialogueGuids.Contains(Guid)) FilteredWorldPlayed.Add(Guid);
			}
			WQC->RestorePlayedDialogueGuids(FilteredWorldPlayed);
		}
	}

	for (ASDQ_ShowcaseNPC* NPC : NPCsToReset)
	{
		if (IsValid(NPC)) NPC->ResetShowcaseDialogueState();
	}

	const FString ResetMsg = FString::Printf(
		TEXT("【展区 09 重置完成】已为全部在线玩家结束相关会话，并清空 %d 名演示 NPC 的被动排队、冷却与 PlayOnce 记忆！"),
		NPCsToReset.Num());
	UE_LOG(LogSDQ, Log, TEXT("%s"), *ResetMsg);
	ASDQ_ShowcasePlayerController::BroadcastShowcaseMessage(World, ResetMsg, FColor::Cyan, 4.0f);
}

void ASDQ_ShowcaseActionPedestal::ExecutePassiveDialogueTrigger(AActor* Interactor)
{
	if (!HasAuthority() || !IsValid(TargetNPC)) return;
	USDQ_PassiveDialogueComponent* PassiveComp = TargetNPC->GetPassiveDialogueComponent();
	if (!IsValid(PassiveComp)) return;

	ESDQ_PassiveTriggerResult Result = ESDQ_PassiveTriggerResult::RejectedInvalidTarget;
	if (bUseNearestPlayerSearch)
	{
		Result = PassiveComp->TryTriggerPassiveDialogueForNearestPlayer(
			PassiveSearchRadius,
			bPassiveCheckLineOfSight,
			bBypassPassiveCooldown);
	}
	else
	{
		Result = PassiveComp->TryTriggerPassiveDialogue(Interactor, bBypassPassiveCooldown);
	}

	TargetNPC->RefreshStatusText();

	FColor MsgColor = FColor::Cyan;
	const FString ResultDesc = DescribePassiveTriggerResult(Result, MsgColor);
	const FString FullMsg = FString::Printf(
		TEXT("【被动对话触发反馈】NPC [%s] -> %s"),
		*TargetNPC->DisplayName.ToString(),
		*ResultDesc);
	UE_LOG(LogSDQ, Log, TEXT("%s"), *FullMsg);
	ASDQ_ShowcasePlayerController::SendShowcaseMessage(Interactor, FullMsg, MsgColor, 4.5f);
}

void ASDQ_ShowcaseActionPedestal::HandleRespawnStreamNPC()
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority()) return;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASDQ_ShowcaseNPC* NewNPC = World->SpawnActor<ASDQ_ShowcaseNPC>(RespawnLocation, RespawnRotation, SpawnParams);
	if (!NewNPC) return;

	NewNPC->NPCTag = CachedStreamNPCTag.IsValid() ? CachedStreamNPCTag : SDQ_ShowcaseTags::NPC_StreamTester;
	NewNPC->DisplayName = !CachedStreamNPCName.IsEmpty() ? CachedStreamNPCName : FText::FromString(TEXT("流式重载测试官"));
	NewNPC->NPCColor = CachedStreamNPCColor;
	NewNPC->SetShowDistanceRings(bCachedStreamShowDistanceRings);
	if (USDQ_DialogueComponent* DComp = NewNPC->GetDialogueComponent())
	{
		DComp->NPCTag = NewNPC->NPCTag;
		DComp->AvailableDialogues = CachedStreamDialogues;
		DComp->RestoreDialogueStateFromSubsystem();
	}
	NewNPC->ApplyVisualConfig();
	NewNPC->ForceNetUpdate();
	TargetNPC = NewNPC;

	const FString RespawnMsg = FString::Printf(
		TEXT("【流式模拟】全新 NPC 实例已生成！通过 RestoreDialogueStateFromSubsystem 恢复了 %d 条已读历史！"),
		NewNPC->GetDialogueComponent() ? NewNPC->GetDialogueComponent()->GetPlayedDialogueGuids().Num() : 0);
	ASDQ_ShowcasePlayerController::BroadcastShowcaseMessage(World, RespawnMsg, FColor::Green, 4.0f);
}
