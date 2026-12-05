// Copyright @Xilan

#include "Actors/SDQ_ShowcaseLevelBuilder.h"
#include "Actors/SDQ_ShowcaseActionPedestal.h"
#include "Actors/SDQ_ShowcaseBoothSign.h"
#include "Actors/SDQ_ShowcaseBuilderHelpers.h"
#include "Actors/SDQ_ShowcaseLocationZone.h"
#include "Actors/SDQ_ShowcaseNPC.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PassiveDialogueComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/SDQ_ShowcaseGameMode.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "SimpleDialogue_Quest.h"
#include "Types/SDQ_ShowcaseTags.h"
#include "Utils/SDQ_ShowcaseFontUtils.h"

ASDQ_ShowcaseLevelBuilder::ASDQ_ShowcaseLevelBuilder()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
}

void ASDQ_ShowcaseLevelBuilder::BeginPlay()
{
	Super::BeginPlay();
	BuildShowcaseLevel();

	if (UWorld* World = GetWorld(); World && World->GetNetMode() == NM_Client)
	{
		// 对已到达或延后复制到达的 NPC 补绑定本地确定性对话资产
		for (TActorIterator<ASDQ_ShowcaseNPC> It(World); It; ++It)
		{
			BindLocalDialogueAssetsForNPC(*It);
		}
	}
}

#if WITH_EDITOR
void ASDQ_ShowcaseLevelBuilder::PostActorCreated()
{
	Super::PostActorCreated();
	BuildShowcaseLevel();
}

void ASDQ_ShowcaseLevelBuilder::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	const FName PropName = PropertyChangedEvent.GetPropertyName();
	if (PropName == GET_MEMBER_NAME_CHECKED(ASDQ_ShowcaseLevelBuilder, bTriggerRebuild))
	{
		if (bTriggerRebuild)
		{
			ClearSpawnedActors();
			BuildShowcaseLevel();
			bTriggerRebuild = false;
		}
	}
}
#endif

void ASDQ_ShowcaseLevelBuilder::RegisterNPCDialogueBinding(
	FGameplayTag NPCTag,
	const TArray<USDQ_DialogueAsset*>& InAvailableDialogues,
	const TArray<USDQ_DialogueAsset*>& InPassiveDialogues)
{
	if (!NPCTag.IsValid()) return;

	FSDQ_ShowcaseNPCDialogueBinding& Binding = DialogueBindingsByNPCTag.FindOrAdd(NPCTag);
	Binding.AvailableDialogues.Reset();
	for (USDQ_DialogueAsset* Asset : InAvailableDialogues)
	{
		if (IsValid(Asset)) Binding.AvailableDialogues.Add(Asset);
	}
	Binding.PassiveDialogues.Reset();
	for (USDQ_DialogueAsset* Asset : InPassiveDialogues)
	{
		if (IsValid(Asset)) Binding.PassiveDialogues.Add(Asset);
	}
}

void ASDQ_ShowcaseLevelBuilder::BindLocalDialogueAssetsForNPC(ASDQ_ShowcaseNPC* NPC)
{
	if (!IsValid(NPC) || !NPC->NPCTag.IsValid()) return;
	UWorld* World = NPC->GetWorld();
	if (!World) return;

	ASDQ_ShowcaseLevelBuilder* Builder = nullptr;
	for (TActorIterator<ASDQ_ShowcaseLevelBuilder> It(World); It; ++It)
	{
		Builder = *It;
		break;
	}
	if (!IsValid(Builder)) return;

	const FSDQ_ShowcaseNPCDialogueBinding* Binding = Builder->DialogueBindingsByNPCTag.Find(NPC->NPCTag);
	if (!Binding) return;

	if (USDQ_DialogueComponent* DComp = NPC->GetDialogueComponent())
	{
		DComp->NPCTag = NPC->NPCTag;
		if (Binding->AvailableDialogues.Num() > 0)
		{
			DComp->AvailableDialogues = Binding->AvailableDialogues;
		}
	}
	if (USDQ_PassiveDialogueComponent* PComp = NPC->GetPassiveDialogueComponent())
	{
		if (Binding->PassiveDialogues.Num() > 0)
		{
			PComp->PassiveDialogues = Binding->PassiveDialogues;
		}
	}
}

void ASDQ_ShowcaseLevelBuilder::ClearSpawnedActors()
{
	UWorld* World = GetWorld();
	for (AActor* Actor : SpawnedActors)
	{
		if (IsValid(Actor) && Actor != this)
		{
#if WITH_EDITOR
			if (World && !World->IsGameWorld())
			{
				World->EditorDestroyActor(Actor, true);
				continue;
			}
#endif
			if (World && World->IsGameWorld() && Actor->HasAnyFlags(RF_WasLoaded)) continue;
			if (World && World->GetNetMode() == NM_Client && Actor->GetIsReplicated()) continue;
			Actor->Destroy();
		}
	}
	SpawnedActors.Empty();
	CreatedAssets.Empty();
	DialogueBindingsByNPCTag.Empty();

#if WITH_EDITOR
	if (World && !World->IsGameWorld())
	{
		TArray<AActor*> ResidualActors;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == this) continue;
			const bool bIsShowcaseActor = Candidate->IsA<ASDQ_ShowcaseBoothSign>()
				|| Candidate->IsA<ASDQ_ShowcaseNPC>()
				|| Candidate->IsA<ASDQ_ShowcaseActionPedestal>()
				|| Candidate->IsA<ASDQ_ShowcaseLocationZone>()
				|| Candidate->ActorHasTag(FName(TEXT("SDQ_ShowcaseStaticMesh")));
			if (bIsShowcaseActor) ResidualActors.Add(Candidate);
		}
		for (AActor* Res : ResidualActors) World->EditorDestroyActor(Res, true);
	}
#endif
}

void ASDQ_ShowcaseLevelBuilder::BuildShowcaseLevel()
{
	UWorld* World = GetWorld();
	if (!World) return;

	ClearSpawnedActors();

	BuildEnvironment();
	BuildBoundaries();
	BuildZone00_Hub();
	BuildZone01_Scheduling();
	BuildZone02_RichText();
	BuildZone03_Economy();
	BuildZone04_NonBlocking();
	BuildZone05_QuestObjectives();
	BuildZone06_Timers();
	BuildZone07_WorldQuests();
	BuildZone08_SaveLoad();
	BuildZone09_PassiveDialogue();

	if (World->GetNetMode() != NM_Client)
	{
		for (TActorIterator<ASDQ_ShowcaseBoothSign> It(World); It; ++It)
		{
			const FVector Loc = It->GetActorLocation();
			if (!FMath::IsNearlyEqual(Loc.Z, 125.f, 1.f)) It->SetActorLocation(FVector(Loc.X, Loc.Y, 125.f));
		}

		// 清理所有不在权威 SpawnedActors 集合内的孤儿展示 Actor（含 ASDQ_ShowcaseNPC）
		TArray<AActor*> OrphanDuplicates;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == this) continue;
			const bool bIsShowcaseActor = Candidate->IsA<ASDQ_ShowcaseBoothSign>()
				|| Candidate->IsA<ASDQ_ShowcaseNPC>()
				|| Candidate->IsA<ASDQ_ShowcaseActionPedestal>()
				|| Candidate->IsA<ASDQ_ShowcaseLocationZone>();
			if (bIsShowcaseActor && !SpawnedActors.Contains(Candidate))
			{
				OrphanDuplicates.Add(Candidate);
			}
		}
		for (AActor* Dup : OrphanDuplicates)
		{
#if WITH_EDITOR
			if (!World->IsGameWorld())
			{
				World->EditorDestroyActor(Dup, true);
				continue;
			}
#endif
			Dup->Destroy();
		}
	}

	UE_LOG(LogSDQ, Log, TEXT("SDQ Proving Ground 全功能演示关卡已全自动构建完成！共管理 %d 个专用测试 Actor。"), SpawnedActors.Num());
}

void ASDQ_ShowcaseLevelBuilder::BuildEnvironment()
{
	UWorld* World = GetWorld();
	if (!World) return;

	// PlayerStart 仅在权威端/编辑器中补全
	if (World->GetNetMode() != NM_Client)
	{
		TArray<AActor*> FoundPlayerStarts;
		UGameplayStatics::GetAllActorsOfClass(World, APlayerStart::StaticClass(), FoundPlayerStarts);
		if (FoundPlayerStarts.IsEmpty())
		{
			FActorSpawnParameters P;
			P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (APlayerStart* PS = World->SpawnActor<APlayerStart>(FVector(0.f, 0.f, 120.f), FRotator(0.f, -90.f, 0.f), P))
			{
				SpawnedActors.AddUnique(PS);
			}
		}
	}

	// 共用光照与后期环境补全逻辑（跳过 DS，空白关卡下允许 NM_Client 本地补全光照）
	ASDQ_ShowcaseGameMode::EnsureShowcaseLightingAndPostProcess(World, &SpawnedActors);
}

void ASDQ_ShowcaseLevelBuilder::BuildBoundaries()
{
	UWorld* World = GetWorld();
	if (!World) return;

	UStaticMesh* CubeMesh = FSDQ_ShowcaseFontUtils::GetBasicCubeMesh();
	if (!CubeMesh) return;

	auto SpawnWall = [&](const FVector& Loc, const FVector& Scale, const FLinearColor& Color) -> AStaticMeshActor*
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AStaticMeshActor* SMA = GetOrSpawnLocalVisualActor<AStaticMeshActor>(World, Loc, FRotator::ZeroRotator, P);
		if (SMA && SMA->GetStaticMeshComponent())
		{
			SMA->Tags.AddUnique(FName(TEXT("SDQ_ShowcaseStaticMesh")));
			SMA->GetStaticMeshComponent()->SetStaticMesh(CubeMesh);
			SMA->SetActorScale3D(Scale);
			SMA->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
			if (World->GetNetMode() != NM_DedicatedServer)
			{
				FSDQ_ShowcaseFontUtils::ApplyMeshColor(SMA->GetStaticMeshComponent(), Color);
			}
		}
		return SMA;
	};

	// 120m x 80m 地面（空白关卡下 NM_Client 本地同步生成碰撞地面，防止坠落虚空）
	SpawnWall(FVector(0.f, 0.f, -25.f), FVector(120.f, 80.f, 0.5f), FLinearColor(0.08f, 0.1f, 0.14f));

	// 四周 4m 防跌落围墙
	SpawnWall(FVector(0.f, -4000.f, 200.f), FVector(120.f, 0.5f, 4.0f), FLinearColor(0.2f, 0.25f, 0.35f));
	SpawnWall(FVector(0.f, +4000.f, 200.f), FVector(120.f, 0.5f, 4.0f), FLinearColor(0.2f, 0.25f, 0.35f));
	SpawnWall(FVector(-6000.f, 0.f, 200.f), FVector(0.5f, 80.f, 4.0f), FLinearColor(0.2f, 0.25f, 0.35f));
	SpawnWall(FVector(+6000.f, 0.f, 200.f), FVector(0.5f, 80.f, 4.0f), FLinearColor(0.2f, 0.25f, 0.35f));
}

void ASDQ_ShowcaseLevelBuilder::BuildZone00_Hub()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 1. 欢迎立牌
	ASDQ_ShowcaseBoothSign* Sign = GetOrSpawnLocalVisualActor<ASDQ_ShowcaseBoothSign>(World, FVector(0.f, -750.f, 125.f), FRotator(0.f, 90.f, 0.f), P);
	if (Sign)
	{
		Sign->SetSignContent(
			TEXT("展区 00: 总控迎宾与全局遥测看板"),
			TEXT("• 北侧展区 01~04: 01 对话调度与条件入口 / 02 富文本与黑板插值 / 03 原子贸易事务 / 04 非阻塞随行对话\n• 南侧展区 05~08: 05 单人多阶段任务树 / 06 阶段限时与跨阶段跳步 / 07 世界共享任务与独占锁 / 08 存档持久化与模糊测试\n• 东侧走廊 展区 09: NPC 被动与强制对话 (独立被动池隔离 / 急停软聚焦 / WaitUntilFree 忙碌排队 / 范围点名)"),
			TEXT("• 探索各个展区，观察左侧任务追踪器与右上角 Telemetry 面板的实时变化\n• 踩上地面绿色(320cm)/黄色(500cm)/红色(550cm)刻度线测试防作弊拦截\n• [Tab] 键折叠/展开遥测面板，[J] 键随时查看任务日志，[F5]/[F9] 权威存读档"),
			TEXT("• 站在红色线(550cm)按 G 键强行交互，服务端必须拦截 (DistSquared > 500^2) 并经 RPC 回传提示")
		);
	}

	// 2. 全局重置台
	ASDQ_ShowcaseActionPedestal* ResetPedestal = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(-600.f, -400.f, 50.f), FRotator(0.f, 90.f, 0.f), P);
	if (ResetPedestal && World->GetNetMode() != NM_Client)
	{
		ResetPedestal->Mode = ESDQ_PedestalMode::ResetAll;
		ResetPedestal->Title = FText::FromString(TEXT("全局状态快速重置台"));
		ResetPedestal->Subtitle = FText::FromString(TEXT("按 [E] 清空全服在线玩家任务、黑板与好感度，金币恢复500"));
		ResetPedestal->ApplyVisualConfig();
		ResetPedestal->ForceNetUpdate();
	}

	// 3. 防作弊距离靶机 NPC 资产（客户端亦预先构建确定性资产供 OnRep 绑定）
	USDQ_DialogueAsset* DA = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_00_DistanceGuard"));
	FSDQ_DialogueNode StartNode;
	StartNode.DialogueText = FText::FromString(TEXT("你好！我是防作弊距离测试靶机。请在地面 320cm / 500cm / 550cm 刻度线分别测试交互。"));
	FSDQ_DialogueOption ExitOpt;
	ExitOpt.OptionText = FText::FromString(TEXT("收到，我正在测试。"));
	ExitOpt.NextNodeID = NAME_None;
	StartNode.Options.Add(ExitOpt);
	DA->GraphNodes.Add(TEXT("Start"), StartNode);
	DA->StartNodeID = TEXT("Start");
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA, TEXT("Zone00_Guard"));
	CreatedAssets.AddUnique(DA);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_DistanceGuard, { DA });

	ASDQ_ShowcaseNPC* GuardNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(+800.f, -400.f, 96.f), FRotator(0.f, 180.f, 0.f), P);
	if (GuardNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			GuardNPC->NPCTag = SDQ_ShowcaseTags::NPC_DistanceGuard;
			GuardNPC->DisplayName = FText::FromString(TEXT("防作弊距离靶机"));
			GuardNPC->NPCColor = FLinearColor(0.2f, 0.8f, 0.4f);
			GuardNPC->ApplyVisualConfig();
			GuardNPC->ForceNetUpdate();
		}
		if (USDQ_DialogueComponent* DComp = GuardNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA };
		}
	}

	// 4. 地面刻度线 (绿色 320cm / 黄色 500cm / 红色 550cm)
	if (World->GetNetMode() != NM_DedicatedServer)
	{
		if (UStaticMesh* CubeMesh = FSDQ_ShowcaseFontUtils::GetBasicCubeMesh())
		{
			auto SpawnLine = [&](const FVector& Loc, const FLinearColor& Col)
			{
				AStaticMeshActor* SMA = GetOrSpawnLocalVisualActor<AStaticMeshActor>(World, Loc, FRotator::ZeroRotator, P);
				if (SMA && SMA->GetStaticMeshComponent())
				{
					SMA->Tags.AddUnique(FName(TEXT("SDQ_ShowcaseStaticMesh")));
					SMA->GetStaticMeshComponent()->SetStaticMesh(CubeMesh);
					SMA->SetActorScale3D(FVector(0.04f, 2.0f, 0.02f));
					SMA->GetStaticMeshComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					FSDQ_ShowcaseFontUtils::ApplyMeshColor(SMA->GetStaticMeshComponent(), Col);
				}
			};

			SpawnLine(FVector(+480.f, -400.f, 2.f), FLinearColor(0.1f, 1.f, 0.2f));
			SpawnLine(FVector(+300.f, -400.f, 2.f), FLinearColor(1.f, 0.9f, 0.1f));
			SpawnLine(FVector(+250.f, -400.f, 2.f), FLinearColor(1.f, 0.2f, 0.2f));
		}
	}
}
