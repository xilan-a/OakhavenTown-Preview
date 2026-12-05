// Copyright @Xilan

#include "Actors/SDQ_ShowcaseNPC.h"
#include "Actors/SDQ_ShowcaseLevelBuilder.h"
#include "Components/CapsuleComponent.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_DialogueInteractionComponent.h"
#include "Components/SDQ_PassiveDialogueComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Framework/SDQ_ShowcasePlayerController.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"
#include "Types/SDQ_ShowcaseTags.h"
#include "UObject/ConstructorHelpers.h"
#include "Utils/SDQ_ShowcaseFontUtils.h"
#include "Widgets/Text/STextBlock.h"

ASDQ_ShowcaseNPC::ASDQ_ShowcaseNPC()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;

	GetCapsuleComponent()->SetCapsuleSize(42.f, 96.f);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	VisualBody = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualBody"));
	VisualBody->SetupAttachment(GetCapsuleComponent());
	if (CylinderFinder.Succeeded()) VisualBody->SetStaticMesh(CylinderFinder.Object);
	VisualBody->SetRelativeLocation(FVector(0.f, 0.f, 0.f));
	VisualBody->SetWorldScale3D(FVector(0.8f, 0.8f, 1.8f));
	VisualBody->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	VisualBody->SetCollisionResponseToAllChannels(ECR_Ignore);
	VisualBody->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);

	VisualHead = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualHead"));
	VisualHead->SetupAttachment(GetCapsuleComponent());
	if (SphereFinder.Succeeded()) VisualHead->SetStaticMesh(SphereFinder.Object);
	VisualHead->SetRelativeLocation(FVector(0.f, 0.f, 85.f));
	VisualHead->SetWorldScale3D(FVector(0.35f));
	VisualHead->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	VisualHead->SetCollisionResponseToAllChannels(ECR_Ignore);
	VisualHead->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);

	DialogueComponent = CreateDefaultSubobject<USDQ_DialogueComponent>(TEXT("DialogueComponent"));
	DialogueInteractionComponent = CreateDefaultSubobject<USDQ_DialogueInteractionComponent>(TEXT("DialogueInteractionComponent"));
	PassiveDialogueComponent = CreateDefaultSubobject<USDQ_PassiveDialogueComponent>(TEXT("PassiveDialogueComponent"));

	OverheadStatusText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("OverheadStatusText"));
	OverheadStatusText->SetupAttachment(GetCapsuleComponent());
	OverheadStatusText->SetRelativeLocation(FVector(0.f, 0.f, 118.f));
	OverheadStatusText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	OverheadStatusText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	OverheadStatusText->SetWorldSize(18.f);
	OverheadStatusText->SetTextRenderColor(FColor::Yellow);

	// 非阻塞绿色内环 (650cm 半径 = 直径 1300cm，缩放 13.0)
	DistanceRingInner = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DistanceRingInner"));
	DistanceRingInner->SetupAttachment(GetCapsuleComponent());
	if (CylinderFinder.Succeeded()) DistanceRingInner->SetStaticMesh(CylinderFinder.Object);
	DistanceRingInner->SetRelativeLocation(FVector(0.f, 0.f, -94.f));
	DistanceRingInner->SetWorldScale3D(FVector(13.0f, 13.0f, 0.02f));
	DistanceRingInner->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DistanceRingInner->SetVisibility(false);

	// 非阻塞红色外环 (800cm 半径 = 直径 1600cm，缩放 16.0)
	DistanceRingOuter = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DistanceRingOuter"));
	DistanceRingOuter->SetupAttachment(GetCapsuleComponent());
	if (CylinderFinder.Succeeded()) DistanceRingOuter->SetStaticMesh(CylinderFinder.Object);
	DistanceRingOuter->SetRelativeLocation(FVector(0.f, 0.f, -95.f));
	DistanceRingOuter->SetWorldScale3D(FVector(16.0f, 16.0f, 0.01f));
	DistanceRingOuter->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DistanceRingOuter->SetVisibility(false);
}

void ASDQ_ShowcaseNPC::SyncNPCTagWithDialogueComponent()
{
	if (!DialogueComponent) return;
	if (NPCTag.IsValid()) DialogueComponent->NPCTag = NPCTag;
	else if (DialogueComponent->NPCTag.IsValid()) NPCTag = DialogueComponent->NPCTag;
}

void ASDQ_ShowcaseNPC::ApplyVisualConfig()
{
	if (HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)) return;
	UWorld* World = GetWorld();
	if (!World) return;

	SyncNPCTagWithDialogueComponent();

	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}
	if (VisualBody)
	{
		VisualBody->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		VisualBody->SetCollisionResponseToAllChannels(ECR_Ignore);
		VisualBody->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}
	if (VisualHead)
	{
		VisualHead->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		VisualHead->SetCollisionResponseToAllChannels(ECR_Ignore);
		VisualHead->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}

	if (World->GetNetMode() == NM_DedicatedServer) return;

	SetNPCColor(NPCColor);
	SetShowDistanceRings(bShowDistanceRings);
	RefreshStatusText();
}

void ASDQ_ShowcaseNPC::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyVisualConfig();
}

void ASDQ_ShowcaseNPC::BeginPlay()
{
	Super::BeginPlay();

	UWorld* World = GetWorld();
	if (World && World->GetNetMode() == NM_Client)
	{
		ASDQ_ShowcaseLevelBuilder::BindLocalDialogueAssetsForNPC(this);
	}

	ApplyVisualConfig();

	if (World && World->GetNetMode() == NM_DedicatedServer)
	{
		SetActorTickEnabled(false);
		UpdateReplicatedStatusSummary();
		World->GetTimerManager().SetTimer(
			ServerStatusSyncTimerHandle,
			this,
			&ASDQ_ShowcaseNPC::UpdateReplicatedStatusSummary,
			0.5f,
			true);
	}
}

void ASDQ_ShowcaseNPC::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ServerStatusSyncTimerHandle);
	}
	CachedStatusTextBlock.Reset();
	LastStatusStr.Empty();
	Super::EndPlay(EndPlayReason);
}

void ASDQ_ShowcaseNPC::OnRep_VisualConfig()
{
	SyncNPCTagWithDialogueComponent();
	ASDQ_ShowcaseLevelBuilder::BindLocalDialogueAssetsForNPC(this);
	ApplyVisualConfig();
}

void ASDQ_ShowcaseNPC::OnRep_ReplicatedStatus()
{
	RefreshStatusText();
}

void ASDQ_ShowcaseNPC::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GetNetMode() == NM_DedicatedServer) return;

	// 每帧平滑面向本地玩家相机（仅水平 Yaw）
	UpdateBillboardOrientation();

	StatusUpdateTimer += DeltaSeconds;
	if (StatusUpdateTimer >= 0.25f)
	{
		StatusUpdateTimer = 0.f;
		if (HasAuthority()) UpdateReplicatedStatusSummary();
		RefreshStatusText();
	}
}

void ASDQ_ShowcaseNPC::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASDQ_ShowcaseNPC, NPCTag);
	DOREPLIFETIME(ASDQ_ShowcaseNPC, DisplayName);
	DOREPLIFETIME(ASDQ_ShowcaseNPC, NPCColor);
	DOREPLIFETIME(ASDQ_ShowcaseNPC, bShowDistanceRings);
	DOREPLIFETIME(ASDQ_ShowcaseNPC, ReplicatedStatus);
	DOREPLIFETIME(ASDQ_ShowcaseNPC, NPCInventory);
	DOREPLIFETIME(ASDQ_ShowcaseNPC, NPCMoney);
}

void ASDQ_ShowcaseNPC::SetShowDistanceRings(bool bShow)
{
	bShowDistanceRings = bShow;
	if (GetNetMode() == NM_DedicatedServer) return;

	if (DistanceRingInner)
	{
		DistanceRingInner->SetVisibility(bShow);
		if (bShow) FSDQ_ShowcaseFontUtils::ApplyMeshColor(DistanceRingInner, FLinearColor(0.1f, 0.9f, 0.2f, 0.4f));
	}
	if (DistanceRingOuter)
	{
		DistanceRingOuter->SetVisibility(bShow);
		if (bShow) FSDQ_ShowcaseFontUtils::ApplyMeshColor(DistanceRingOuter, FLinearColor(0.9f, 0.15f, 0.15f, 0.4f));
	}
}

void ASDQ_ShowcaseNPC::SetNPCColor(const FLinearColor& NewColor)
{
	NPCColor = NewColor;
	if (GetNetMode() == NM_DedicatedServer) return;
	if (VisualBody) FSDQ_ShowcaseFontUtils::ApplyMeshColor(VisualBody, NewColor);
}

void ASDQ_ShowcaseNPC::UpdateReplicatedStatusSummary()
{
	if (!HasAuthority()) return;

	FSDQ_ShowcaseNPCNetStatus NewStatus;
	if (IsValid(DialogueComponent))
	{
		if (AActor* LockHolder = DialogueComponent->GetExclusiveInteractor())
		{
			NewStatus.ExclusiveLockHolderName = LockHolder->GetName();
		}
	}

	if (IsValid(PassiveDialogueComponent))
	{
		NewStatus.PassiveDialogueCount = PassiveDialogueComponent->PassiveDialogues.Num();
		if (UWorld* World = GetWorld(); World && NewStatus.PassiveDialogueCount > 0)
		{
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				APlayerController* PC = It->Get();
				if (!IsValid(PC)) continue;
				AActor* PlayerTarget = PC->GetPawn() ? static_cast<AActor*>(PC->GetPawn()) : static_cast<AActor*>(PC);
				if (PassiveDialogueComponent->HasPendingRequestForPlayer(PlayerTarget)) NewStatus.bAnyPlayerQueued = true;
				if (PassiveDialogueComponent->IsPlayerOnCooldown(PlayerTarget)) NewStatus.bAnyPlayerOnCooldown = true;
			}
		}
	}

	if (NewStatus != ReplicatedStatus)
	{
		ReplicatedStatus = MoveTemp(NewStatus);
		ForceNetUpdate();
	}
}

void ASDQ_ShowcaseNPC::ResetShowcaseDialogueState()
{
	if (USDQ_DialogueComponent* DC = GetDialogueComponent())
	{
		DC->SetPlayedDialogueGuids(TSet<FGuid>());
		DC->ClearExclusiveInteractor();
	}
	if (HasAuthority() && IsValid(PassiveDialogueComponent))
	{
		PassiveDialogueComponent->CancelAllPendingRequests();
		PassiveDialogueComponent->ResetCooldowns();
	}
	if (HasAuthority()) UpdateReplicatedStatusSummary();
	RefreshStatusText();
}

void ASDQ_ShowcaseNPC::UpdateBillboardOrientation()
{
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	if (!PC || !PC->PlayerCameraManager) return;

	const FVector CamLoc = PC->PlayerCameraManager->GetCameraLocation();
	if (IsValid(OverheadWidgetComp))
	{
		const FVector TextLoc = OverheadWidgetComp->GetComponentLocation();
		const FRotator LookAtRot = (CamLoc - TextLoc).Rotation();
		OverheadWidgetComp->SetWorldRotation(FRotator(0.f, LookAtRot.Yaw, 0.f));
	}
	else if (IsValid(OverheadStatusText))
	{
		const FVector TextLoc = OverheadStatusText->GetComponentLocation();
		const FRotator LookAtRot = (CamLoc - TextLoc).Rotation();
		OverheadStatusText->SetWorldRotation(FRotator(0.f, LookAtRot.Yaw, 0.f));
	}
}

void ASDQ_ShowcaseNPC::RefreshStatusText()
{
	SyncNPCTagWithDialogueComponent();
	if (HasAuthority()) UpdateReplicatedStatusSummary();

	UWorld* World = GetWorld();
	if (!OverheadStatusText || !World || World->GetNetMode() == NM_DedicatedServer) return;
	OverheadStatusText->SetRelativeLocation(FVector(0.f, 0.f, 118.f));

	int32 Affection = 0;
	AActor* LocalPlayerTarget = nullptr;
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		LocalPlayerTarget = PC->GetPawn() ? static_cast<AActor*>(PC->GetPawn()) : static_cast<AActor*>(PC);
		if (USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(PC))
		{
			Affection = PQC->GetRelationship(NPCTag);
		}
	}

	FString LockStatus = TEXT("空闲");
	if (HasAuthority() && IsValid(DialogueComponent))
	{
		if (AActor* LockHolder = DialogueComponent->GetExclusiveInteractor())
		{
			LockStatus = FString::Printf(TEXT("占用中 (%s)"), *LockHolder->GetName());
		}
	}
	else if (!ReplicatedStatus.ExclusiveLockHolderName.IsEmpty())
	{
		LockStatus = FString::Printf(TEXT("占用中 (%s)"), *ReplicatedStatus.ExclusiveLockHolderName);
	}

	const int32 SwordCount = SDQ_GetItemCount_Implementation(SDQ_ShowcaseTags::Item_IronSword);
	const FString StockStr = (SwordCount > 0) ? FString::Printf(TEXT(" | 库存剑: %d"), SwordCount) : TEXT("");

	FString PassiveStr;
	const int32 PassiveCount = (IsValid(PassiveDialogueComponent) && PassiveDialogueComponent->PassiveDialogues.Num() > 0)
		? PassiveDialogueComponent->PassiveDialogues.Num()
		: ReplicatedStatus.PassiveDialogueCount;
	if (PassiveCount > 0)
	{
		const TCHAR* PassiveState = TEXT("就绪");
		if (HasAuthority() && IsValid(PassiveDialogueComponent) && LocalPlayerTarget)
		{
			if (PassiveDialogueComponent->HasPendingRequestForPlayer(LocalPlayerTarget)) PassiveState = TEXT("排队等待空闲");
			else if (PassiveDialogueComponent->IsPlayerOnCooldown(LocalPlayerTarget)) PassiveState = TEXT("冷却保护中");
		}
		else
		{
			if (ReplicatedStatus.bAnyPlayerQueued) PassiveState = TEXT("排队等待空闲");
			else if (ReplicatedStatus.bAnyPlayerOnCooldown) PassiveState = TEXT("冷却保护中");
		}
		PassiveStr = FString::Printf(TEXT(" | 被动池: %d(%s)"), PassiveCount, PassiveState);
	}

	const FString StatusStr = FString::Printf(TEXT("[%s]\nTag: %s | 好感: %d | 独占锁: %s%s%s"),
		*DisplayName.ToString(),
		*NPCTag.ToString(),
		Affection,
		*LockStatus,
		*StockStr,
		*PassiveStr);

	// 文本未变更且 Slate 句柄存活时直接跳过，彻底消灭 64Hz 重建风暴
	if (StatusStr == LastStatusStr && IsValid(OverheadWidgetComp) && CachedStatusTextBlock.IsValid()) return;

	if (IsValid(OverheadWidgetComp) && CachedStatusTextBlock.IsValid())
	{
		CachedStatusTextBlock->SetText(FText::FromString(StatusStr));
		LastStatusStr = StatusStr;
		return;
	}

	OverheadWidgetComp = FSDQ_ShowcaseFontUtils::ApplyChineseFont(
		OverheadStatusText,
		15.0f,
		EHorizTextAligment::EHTA_Center,
		EVerticalTextAligment::EVRTA_TextCenter,
		FVector2D(1000.0f, 250.0f),
		0.18f,
		FVector2D(0.5f, 0.5f),
		940.0f,
		FText::FromString(StatusStr),
		&CachedStatusTextBlock);

	if (IsValid(OverheadWidgetComp))
	{
		LastStatusStr = StatusStr;
		UpdateBillboardOrientation();
	}
}

// ═══════════════════════════════════════════════════════════════════
// ISDQ_DialogueInteractableInterface 实现
// ═══════════════════════════════════════════════════════════════════

void ASDQ_ShowcaseNPC::SDQ_StartDialogue_Implementation(AActor* Interactor)
{
	SyncNPCTagWithDialogueComponent();
	if (!HasAuthority() || !IsValid(Interactor) || !IsValid(DialogueComponent)) return;

	// 将非阻塞暂停恢复判断前置至 SDQ_CanStartDialogue 之前，并优先走 PQC 权威恢复链路
	if (USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Interactor))
	{
		if (PQC->TryResumePausedDialogueSession(DialogueComponent, Interactor)) return;
	}
	if (DialogueComponent->IsDialoguePaused() && DialogueComponent->IsCurrentDialogueNonBlocking())
	{
		DialogueComponent->ResumeDialogue();
		return;
	}

	if (!SDQ_CanStartDialogue_Implementation(Interactor)) return;

	if (IsValid(DialogueInteractionComponent))
	{
		DialogueInteractionComponent->BeginAuthoritativeDialogueSessionForInteractor(Interactor);
		UpdateReplicatedStatusSummary();
	}
}

bool ASDQ_ShowcaseNPC::SDQ_CanStartDialogue_Implementation(AActor* Interactor) const
{
	if (!IsValid(DialogueComponent) || !IsValid(DialogueInteractionComponent) || !DialogueInteractionComponent->IsInteractionActive()) return false;
	if (DialogueComponent->bExclusiveSingleInteractor)
	{
		AActor* LockHolder = DialogueComponent->GetExclusiveInteractor();
		if (IsValid(LockHolder) && LockHolder != Interactor) return false;
	}
	if (DialogueComponent->IsDialoguePaused() && DialogueComponent->IsCurrentDialogueNonBlocking()) return true;
	if (const USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Interactor))
	{
		if (PQC->GetActiveDialogueComponent() == DialogueComponent) return true;
	}
	return DialogueComponent->GetBestDialogue(Interactor) != nullptr;
}

FText ASDQ_ShowcaseNPC::SDQ_GetDialogueInteractionHint_Implementation(AActor* Interactor) const
{
	(void)Interactor;
	if (!DisplayName.IsEmpty()) return FText::Format(NSLOCTEXT("SDQShowcase", "NPCPromptFormat", "与 {0} 对话"), DisplayName);
	return NSLOCTEXT("SDQShowcase", "DefaultNPCPrompt", "对话");
}

// ═══════════════════════════════════════════════════════════════════
// ISDQ_NarrativeInventoryInterface 实现 (NPC 库存)
// ═══════════════════════════════════════════════════════════════════

bool ASDQ_ShowcaseNPC::SDQ_HasItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const
{
	if (!ItemTag.IsValid() || Quantity <= 0) return true;
	int32 Total = 0;
	for (const FSDQ_ShowcaseItemEntry& Entry : NPCInventory)
	{
		if (Entry.ItemTag.MatchesTag(ItemTag))
		{
			Total += Entry.Quantity;
			if (Total >= Quantity) return true;
		}
	}
	return false;
}

void ASDQ_ShowcaseNPC::SDQ_AddItem_Implementation(FGameplayTag ItemTag, int32 Quantity)
{
	if (!HasAuthority() || !ItemTag.IsValid() || Quantity <= 0) return;

	for (FSDQ_ShowcaseItemEntry& Entry : NPCInventory)
	{
		if (Entry.ItemTag == ItemTag)
		{
			Entry.Quantity += Quantity;
			ForceNetUpdate();
			return;
		}
	}

	FSDQ_ShowcaseItemEntry NewEntry;
	NewEntry.ItemTag = ItemTag;
	NewEntry.Quantity = Quantity;
	NPCInventory.Add(NewEntry);
	ForceNetUpdate();
}

void ASDQ_ShowcaseNPC::SDQ_RemoveItem_Implementation(FGameplayTag ItemTag, int32 Quantity)
{
	if (!HasAuthority() || !ItemTag.IsValid() || Quantity <= 0) return;

	int32 Rem = Quantity;
	for (int32 i = NPCInventory.Num() - 1; i >= 0 && Rem > 0; --i)
	{
		if (NPCInventory[i].ItemTag.MatchesTag(ItemTag))
		{
			if (NPCInventory[i].Quantity <= Rem)
			{
				Rem -= NPCInventory[i].Quantity;
				NPCInventory.RemoveAt(i);
			}
			else
			{
				NPCInventory[i].Quantity -= Rem;
				Rem = 0;
			}
		}
	}
	ForceNetUpdate();
}

int32 ASDQ_ShowcaseNPC::SDQ_GetItemCount_Implementation(FGameplayTag ItemTag) const
{
	if (!ItemTag.IsValid()) return 0;
	int32 Total = 0;
	for (const FSDQ_ShowcaseItemEntry& Entry : NPCInventory)
	{
		if (Entry.ItemTag.MatchesTag(ItemTag)) Total += Entry.Quantity;
	}
	return Total;
}

int64 ASDQ_ShowcaseNPC::SDQ_GetMoney_Implementation() const
{
	return NPCMoney;
}

bool ASDQ_ShowcaseNPC::SDQ_HasMoney_Implementation(int64 Amount) const
{
	return NPCMoney >= Amount;
}

bool ASDQ_ShowcaseNPC::SDQ_ModifyMoney_Implementation(int64 Delta)
{
	if (!HasAuthority()) return false;
	if (NPCMoney + Delta < 0) return false;
	NPCMoney += Delta;
	ForceNetUpdate();
	return true;
}

bool ASDQ_ShowcaseNPC::SDQ_CanAddItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const
{
	(void)ItemTag;
	(void)Quantity;
	return true;
}

bool ASDQ_ShowcaseNPC::SDQ_OpenShop_Implementation(AActor* Customer, FName ShopComponentName)
{
	const FString ShopMsg = FString::Printf(
		TEXT("【商店开启回调】已为顾客打开 NPC [%s] 的商店组件: [%s]"),
		*DisplayName.ToString(),
		*ShopComponentName.ToString());
	ASDQ_ShowcasePlayerController::SendShowcaseMessage(Customer, ShopMsg, FColor(51, 255, 102), 4.0f);
	return true;
}
