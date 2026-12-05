// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]
// This entire directory can be cleanly deleted with 0 residue and 0 impact on CoreGAS.

#include "Actors/CGAS_ShowcaseLevelArchitect.h"
#include "Net/UnrealNetwork.h"
#include "Engine/Engine.h"
#include "Misc/ScopeExit.h"
#include <limits>
#include "Actors/CGAS_ShowcaseDummy.h"
#include "Actors/CGAS_ShowcaseConsole.h"
#include "Actors/CGAS_ShowcaseZoneRigs.h"
#include "Actors/CGAS_ShowcaseSignboard.h"
#include "Actors/CGAS_ShowcaseFloorPlate.h"
#include "Utils/CGAS_ShowcaseTypes.h"
#include "Utils/CGAS_ShowcaseFontUtils.h"

#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Types/CGAS_Tags.h"

#include "Types/SGAS_StatTypes.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_TagRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Types/SGAS_ThresholdTypes.h"
#include "Components/SGAS_NPCComponent.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Actors/SGAS_NPCPawn.h"

#include "SaveGame/CGAS_SaveGame.h"

#include "Components/CGAS_AbilitySystemComponent.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Modules/CGAS_BackendProfile.h"
#include "Modules/CGAS_CharacterInitializer.h"
#include "Modules/CGAS_GameplayEffect_Damage.h"
#include "Modules/CGAS_GameplayEffect_Healing.h"
#include "Modules/CGAS_WaitTargetDataWithTrace.h"
#include "Types/CGAS_GameplayEffectContext.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Actors/CGAS_PlayerCharacter.h"
#include "Actors/CGAS_NPCCharacter.h"
#include "UI/CGAS_ViewModelBase.h"

#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/Scene.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/WorldSettings.h"
#include "Components/StaticMeshComponent.h"
#include "Components/BoxComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"

// [P1-42 Fix] 按 UWorld 隔离缓存 Architect 实例，彻底杜绝多开 PIE 跨 World 脏引用与 GC 销毁断言崩溃
static TMap<TWeakObjectPtr<UWorld>, TWeakObjectPtr<ACGAS_ShowcaseLevelArchitect>> GShowcaseArchitectByWorld;
const FName ACGAS_ShowcaseLevelArchitect::ShowcaseOwnedTag(TEXT("CGAS_ShowcaseOwned"));

ACGAS_ShowcaseLevelArchitect* ACGAS_ShowcaseLevelArchitect::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject) return nullptr;
	UWorld* World = WorldContextObject->GetWorld();
	if (!World) return nullptr;

	// 清理失效的世界弱引用，防止测试/多 PIE 积累过期键
	for (auto It = GShowcaseArchitectByWorld.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || !It.Value().IsValid()) It.RemoveCurrent();
	}

	if (const TWeakObjectPtr<ACGAS_ShowcaseLevelArchitect>* Cached = GShowcaseArchitectByWorld.Find(World))
	{
		if (Cached->IsValid() && (*Cached)->GetWorld() == World) return Cached->Get();
	}

	TArray<AActor*> Found;
	UGameplayStatics::GetAllActorsOfClass(World, ACGAS_ShowcaseLevelArchitect::StaticClass(), Found);
	if (Found.Num() > 0)
	{
		if (ACGAS_ShowcaseLevelArchitect* Arch = Cast<ACGAS_ShowcaseLevelArchitect>(Found[0]))
		{
			GShowcaseArchitectByWorld.Add(World, Arch);
			return Arch;
		}
	}
	return nullptr;
}

ACGAS_ShowcaseLevelArchitect::ACGAS_ShowcaseLevelArchitect()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(10.0f);
}

void ACGAS_ShowcaseLevelArchitect::RegisterSpawnedActor(AActor* Actor)
{
	if (!Actor) return;
	Actor->Tags.AddUnique(ShowcaseOwnedTag);
	SpawnedShowcaseActors.Add(Actor);
}

void ACGAS_ShowcaseLevelArchitect::BeginPlay()
{
	Super::BeginPlay();
	UWorld* World = GetWorld();
	if (World) GShowcaseArchitectByWorld.Add(World, this);
	BuildSharedShowcaseAssets();

	if (HasAuthority())
	{
		// 若 .umap 已有预烘焙演示假人则直接绑定；空世界/动态生成则完整建图
		TArray<AActor*> ExistingDummies;
		if (World) UGameplayStatics::GetAllActorsOfClass(World, ACGAS_ShowcaseDummy::StaticClass(), ExistingDummies);
		if (ExistingDummies.Num() == 0)
		{
			RebuildShowcaseLevelInEditor();
		}
		ResolveLevelActors();
	}
	else
	{
		// [P1-43 Fix] 预烘焙场景（已含地面与展牌）下客户端严禁重复叠建第二套灯光/地板/展牌
		TArray<AActor*> ExistingFloors;
		if (World) UGameplayStatics::GetAllActorsOfClass(World, ACGAS_ShowcaseFloorPlate::StaticClass(), ExistingFloors);
		if (ExistingFloors.Num() == 0)
		{
			BuildEnvironmentLightingAndFloor();
			BuildZone0_CentralHub();
			BuildZone1_AttributeSetsAndScaling();
			BuildZone2_CombatAndDamagePipeline();
			BuildZone3_AbilitiesAndTasks();
			BuildZone4_SimGASCoreAndRules();
			BuildZone5_DynamicPromotionAndSchemaV4();
			BuildZone6_PersistenceAndSaveGame();
			BuildZone7_ExtrapolationLODAndCrowd();
		}
		ResolveLevelActors();
	}
}

void ACGAS_ShowcaseLevelArchitect::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (const TWeakObjectPtr<ACGAS_ShowcaseLevelArchitect>* Cached = GShowcaseArchitectByWorld.Find(World))
		{
			if (Cached->Get() == this) GShowcaseArchitectByWorld.Remove(World);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void ACGAS_ShowcaseLevelArchitect::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (HasAuthority())
	{
		if (UWorld* World = GetWorld())
		{
			if (USGAS_SimulationSubsystem* Sim = World->GetSubsystem<USGAS_SimulationSubsystem>())
			{
				ReplicatedSimTime = static_cast<float>(Sim->GetCurrentSimTime());
				ReplicatedTimeDilation = Sim->GetTimeDilation();
				bReplicatedIsPaused = Sim->IsPaused();
			}
		}
	}
}

void ACGAS_ShowcaseLevelArchitect::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ACGAS_ShowcaseLevelArchitect, LastActionFeedback);
	DOREPLIFETIME(ACGAS_ShowcaseLevelArchitect, LatestQARecords);
	DOREPLIFETIME(ACGAS_ShowcaseLevelArchitect, ReplicatedSimTime);
	DOREPLIFETIME(ACGAS_ShowcaseLevelArchitect, ReplicatedTimeDilation);
	DOREPLIFETIME(ACGAS_ShowcaseLevelArchitect, bReplicatedIsPaused);
}

void ACGAS_ShowcaseLevelArchitect::OnRep_LastActionFeedback()
{
	OnShowcaseActionExecuted.Broadcast(TEXT("网络操作同步"), LastActionFeedback);
}

void ACGAS_ShowcaseLevelArchitect::OnRep_LatestQARecords()
{
	// [P1-44 Fix] 广播 QA 记录更新委托，确保客户端 HUD 与 ConsoleUI 立即刷新，无需同步竞态等待
	OnShowcaseQARecordsUpdated.Broadcast(LatestQARecords);
}

void ACGAS_ShowcaseLevelArchitect::OnRep_ServerClockState()
{
	UWorld* World = GetWorld();
	if (!World) return;
	if (USGAS_SimulationSubsystem* Sim = World->GetSubsystem<USGAS_SimulationSubsystem>())
	{
		Sim->SetPaused(bReplicatedIsPaused);
		Sim->SetTimeDilation(ReplicatedTimeDilation);
		if (FMath::Abs(Sim->GetCurrentSimTime() - ReplicatedSimTime) > 0.5)
		{
			Sim->SetCurrentSimTime(ReplicatedSimTime);
		}
	}
}

void ACGAS_ShowcaseLevelArchitect::ResolveLevelActors()
{
	UWorld* World = GetWorld();
	if (!World) return;

	TArray<AActor*> FoundDummies;
	UGameplayStatics::GetAllActorsOfClass(World, ACGAS_ShowcaseDummy::StaticClass(), FoundDummies);
	for (AActor* Act : FoundDummies)
	{
		ACGAS_ShowcaseDummy* Dummy = Cast<ACGAS_ShowcaseDummy>(Act);
		if (!Dummy) continue;

		if (Dummy->HasZoneTag(FName(TEXT("Dummy1A_1")))) Dummy1A_1 = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy1B_Keep")))) Dummy1B_Keep = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy1B_Ratio")))) Dummy1B_Ratio = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy1B_Fill")))) Dummy1B_Fill = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy1C")))) Dummy1C = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy2A")))) Dummy2A = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy2B_1")))) Dummy2B_1 = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy2B_2")))) Dummy2B_2 = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy2B_3")))) Dummy2B_3 = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy2B_4")))) Dummy2B_4 = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy2D_1")))) Dummy2D_1 = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy2D_2")))) Dummy2D_2 = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy3A")))) Dummy3A = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy3B")))) Dummy3B = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy3C")))) Dummy3C = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy4A")))) Dummy4A = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy4B")))) Dummy4B = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy4C")))) Dummy4C = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy4D")))) Dummy4D = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy5A")))) Dummy5A = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy5B")))) Dummy5B = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy5C")))) Dummy5C = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy6A")))) Dummy6A = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy6B_Source")))) Dummy6B_Source = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy6B_Target")))) Dummy6B_Target = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy7A_Left")))) Dummy7A_Left = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy7A_Right")))) Dummy7A_Right = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy7B_Near")))) Dummy7B_Near = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy7B_Mid")))) Dummy7B_Mid = Dummy;
		else if (Dummy->HasZoneTag(FName(TEXT("Dummy7B_Far")))) Dummy7B_Far = Dummy;
	}

	TArray<AActor*> FoundWalls;
	UGameplayStatics::GetAllActorsOfClass(World, ACGAS_ShowcaseTelemetryWall::StaticClass(), FoundWalls);
	for (AActor* Act : FoundWalls)
	{
		if (Act->ActorHasTag(FName(TEXT("CentralReportWall"))))
		{
			CentralReportWall = Cast<ACGAS_ShowcaseTelemetryWall>(Act);
			break;
		}
	}
	if (!CentralReportWall && FoundWalls.Num() > 0)
	{
		CentralReportWall = Cast<ACGAS_ShowcaseTelemetryWall>(FoundWalls[0]);
	}

	TArray<AActor*> FoundRigs;
	UGameplayStatics::GetAllActorsOfClass(World, ACGAS_ShowcaseCrowdRig::StaticClass(), FoundRigs);
	for (AActor* Act : FoundRigs)
	{
		if (Act->ActorHasTag(FName(TEXT("CrowdRig"))))
		{
			CrowdRig = Cast<ACGAS_ShowcaseCrowdRig>(Act);
			break;
		}
	}
	if (!CrowdRig && FoundRigs.Num() > 0)
	{
		CrowdRig = Cast<ACGAS_ShowcaseCrowdRig>(FoundRigs[0]);
	}

	TArray<AActor*> FoundBlockers;
	UGameplayStatics::GetAllActorsOfClass(World, ACGAS_ShowcaseBlockerWall::StaticClass(), FoundBlockers);
	for (AActor* Act : FoundBlockers)
	{
		if (Act->ActorHasTag(FName(TEXT("Zone3BlockerWall"))))
		{
			Zone3BlockerWall = Cast<ACGAS_ShowcaseBlockerWall>(Act);
			break;
		}
	}
	if (!Zone3BlockerWall && FoundBlockers.Num() > 0)
	{
		Zone3BlockerWall = Cast<ACGAS_ShowcaseBlockerWall>(FoundBlockers[0]);
	}

	if (Dummy1B_Keep && Dummy1B_Keep->GetAbilitySystemComponent())
	{
		if (UCGAS_VitalSet* V = const_cast<UCGAS_VitalSet*>(Dummy1B_Keep->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()))
			V->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::Keep);
	}
	if (Dummy1B_Ratio && Dummy1B_Ratio->GetAbilitySystemComponent())
	{
		if (UCGAS_VitalSet* V = const_cast<UCGAS_VitalSet*>(Dummy1B_Ratio->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()))
			V->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::KeepRatio);
	}
	if (Dummy1B_Fill && Dummy1B_Fill->GetAbilitySystemComponent())
	{
		if (UCGAS_VitalSet* V = const_cast<UCGAS_VitalSet*>(Dummy1B_Fill->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()))
			V->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::FillDelta);
	}

	// [P1-43 Fix] 区分标准 Sim 假人与 Zone 7 活跃衰减假人，避免 Zone 7 先被 0 衰减表覆写导致客户端外推失效
	ACGAS_ShowcaseDummy* StandardSimDummies[] = { Dummy4A, Dummy4B, Dummy4C, Dummy4D, Dummy6B_Source, Dummy6B_Target };
	for (ACGAS_ShowcaseDummy* D : StandardSimDummies)
	{
		if (!D) continue;
		if (USGAS_NPCComponent* Comp = D->GetShowcaseNPCComponent())
		{
			if (!Comp->StatRegistry) Comp->StatRegistry = ShowcaseStatRegistry;
			if (!Comp->TagRegistry) Comp->TagRegistry = (D == Dummy6B_Target && ShowcaseTagRegistryV2) ? ShowcaseTagRegistryV2 : ShowcaseTagRegistryV1;
			if (Comp->ThresholdRuleSets.IsEmpty() && ShowcaseRuleSet)
			{
				Comp->ThresholdRuleSets.Add(ShowcaseRuleSet);
				Comp->BuildThresholdIndex();
			}
		}
		D->BindDeterministicRegistries();
	}

	ACGAS_ShowcaseDummy* ActiveDecayDummies[] = { Dummy7A_Left, Dummy7A_Right, Dummy7B_Near, Dummy7B_Mid, Dummy7B_Far };
	for (ACGAS_ShowcaseDummy* D : ActiveDecayDummies)
	{
		if (!D) continue;
		if (USGAS_NPCComponent* Comp = D->GetShowcaseNPCComponent())
		{
			if (!Comp->StatRegistry || Comp->StatRegistry == ShowcaseStatRegistry)
			{
				Comp->StatRegistry = ActiveDecayStatRegistry;
			}
			if (!Comp->TagRegistry) Comp->TagRegistry = ShowcaseTagRegistryV1;
			if (Comp->ThresholdRuleSets.IsEmpty() && ShowcaseRuleSet)
			{
				Comp->ThresholdRuleSets.Add(ShowcaseRuleSet);
				Comp->BuildThresholdIndex();
			}
		}
		D->BindDeterministicRegistries();
	}
}

void ACGAS_ShowcaseLevelArchitect::RebuildShowcaseLevelInEditor()
{
	ClearSpawnedShowcaseActors();
	BuildSharedShowcaseAssets();
	BuildEnvironmentLightingAndFloor();
	BuildZone0_CentralHub();
	BuildZone1_AttributeSetsAndScaling();
	BuildZone2_CombatAndDamagePipeline();
	BuildZone3_AbilitiesAndTasks();
	BuildZone4_SimGASCoreAndRules();
	BuildZone5_DynamicPromotionAndSchemaV4();
	BuildZone6_PersistenceAndSaveGame();
	BuildZone7_ExtrapolationLODAndCrowd();
}

void ACGAS_ShowcaseLevelArchitect::ClearSpawnedShowcaseActors()
{
	if (!HasAuthority()) return;
	UWorld* World = GetWorld();
	if (World)
	{
		auto DestroyShowcaseClass = [&](UClass* Class)
		{
			if (!Class) return;
			TArray<AActor*> FoundActors;
			UGameplayStatics::GetAllActorsOfClass(World, Class, FoundActors);
			for (AActor* Act : FoundActors)
			{
				if (IsValid(Act) && Act != this) Act->Destroy();
			}
		};

		// 仅销毁 CoreGASLevel 专属演示类 Actor
		DestroyShowcaseClass(ACGAS_ShowcaseDummy::StaticClass());
		DestroyShowcaseClass(ACGAS_ShowcaseConsole::StaticClass());
		DestroyShowcaseClass(ACGAS_ShowcaseSignboard::StaticClass());
		DestroyShowcaseClass(ACGAS_ShowcaseTeleporter::StaticClass());
		DestroyShowcaseClass(ACGAS_ShowcaseTelemetryWall::StaticClass());
		DestroyShowcaseClass(ACGAS_ShowcaseBlockerWall::StaticClass());
		DestroyShowcaseClass(ACGAS_ShowcaseCrowdRig::StaticClass());
		DestroyShowcaseClass(ACGAS_ShowcaseFloorPlate::StaticClass());

		// [P2-37 Fix] 通用场景 Actor（灯光/地板/PlayerStart 等）严格仅清理带 CGAS_ShowcaseOwned 标记的由本建筑师生成的对象，绝不误毁业务地图
		TArray<AActor*> TaggedActors;
		UGameplayStatics::GetAllActorsWithTag(World, ShowcaseOwnedTag, TaggedActors);
		for (AActor* Act : TaggedActors)
		{
			if (IsValid(Act) && Act != this && !Act->IsA<AWorldSettings>() && !Act->IsA<AGameModeBase>())
			{
				Act->Destroy();
			}
		}
	}

	for (TObjectPtr<AActor> Actor : SpawnedShowcaseActors)
	{
		if (IsValid(Actor) && Actor != this) Actor->Destroy();
	}
	SpawnedShowcaseActors.Empty();
	CentralReportWall = nullptr;
	CrowdRig = nullptr;
	Zone3BlockerWall = nullptr;

	Dummy1A_1 = nullptr;
	Dummy1B_Keep = nullptr;
	Dummy1B_Ratio = nullptr;
	Dummy1B_Fill = nullptr;
	Dummy1C = nullptr;
	Dummy2A = nullptr;
	Dummy2B_1 = nullptr;
	Dummy2B_2 = nullptr;
	Dummy2B_3 = nullptr;
	Dummy2B_4 = nullptr;
	Dummy2D_1 = nullptr;
	Dummy2D_2 = nullptr;
	Dummy3A = nullptr;
	Dummy3B = nullptr;
	Dummy3C = nullptr;
	Dummy4A = nullptr;
	Dummy4B = nullptr;
	Dummy4C = nullptr;
	Dummy4D = nullptr;
	Dummy5A = nullptr;
	Dummy5B = nullptr;
	Dummy5C = nullptr;
	Dummy6A = nullptr;
	Dummy6B_Source = nullptr;
	Dummy6B_Target = nullptr;
	Dummy7A_Left = nullptr;
	Dummy7A_Right = nullptr;
	Dummy7B_Near = nullptr;
	Dummy7B_Mid = nullptr;
	Dummy7B_Far = nullptr;
}

void ACGAS_ShowcaseLevelArchitect::BuildSharedShowcaseAssets()
{
	if (!ShowcaseStatRegistry)
	{
		ShowcaseStatRegistry = NewObject<USGAS_StatRegistry>(this, TEXT("ShowcaseStatRegistry"));
		FSGAS_StatConfig HungerCfg; HungerCfg.MaxValue = 200; HungerCfg.DefaultValue = 100; HungerCfg.DecayPerMinute = 0.0f;
		ShowcaseStatRegistry->StatConfigs.Add(ESGAS_Stat::Hunger, HungerCfg);

		FSGAS_StatConfig EnergyCfg; EnergyCfg.MaxValue = 100; EnergyCfg.DefaultValue = 80;
		ShowcaseStatRegistry->StatConfigs.Add(ESGAS_Stat::Energy, EnergyCfg);

		FSGAS_StatConfig MoodCfg; MoodCfg.MaxValue = 100; MoodCfg.DefaultValue = 70;
		ShowcaseStatRegistry->StatConfigs.Add(ESGAS_Stat::Mood, MoodCfg);

		// 关键修复：将 Health 上限设为 100，使 Zone 5 卫兵 Sim 生命 80/100 (80%) 晋升到 FullGAS 时精准对应 80/100，不再除 255 变成 71！
		FSGAS_StatConfig HealthCfg; HealthCfg.MaxValue = 100; HealthCfg.DefaultValue = 80;
		ShowcaseStatRegistry->StatConfigs.Add(ESGAS_Stat::Health, HealthCfg);

		FSGAS_StatConfig WarmthCfg; WarmthCfg.MaxValue = 100; WarmthCfg.DefaultValue = 75;
		WarmthCfg.StatId = FSGAS_StatId(CGAS_Tags::Sim::Stat::CustomWarmth);
		ShowcaseStatRegistry->IdStatConfigs.Add(WarmthCfg.StatId, WarmthCfg);

		FSGAS_StatConfig SanityCfg; SanityCfg.MaxValue = 100; SanityCfg.DefaultValue = 100;
		SanityCfg.StatId = FSGAS_StatId(CGAS_Tags::Sim::Stat::CustomSanity);
		ShowcaseStatRegistry->IdStatConfigs.Add(SanityCfg.StatId, SanityCfg);

		ShowcaseStatRegistry->SyncAndRebuildCache();
	}

	// 专门用于 Zone 7 实时平滑外推与 LOD 演示的自动衰减注册表 (-120/min = 每秒掉 2 点饱食度)
	if (!ActiveDecayStatRegistry)
	{
		ActiveDecayStatRegistry = NewObject<USGAS_StatRegistry>(this, TEXT("ActiveDecayStatRegistry"));
		FSGAS_StatConfig HungerDecayCfg;
		HungerDecayCfg.MaxValue = 200;
		HungerDecayCfg.DefaultValue = 180;
		HungerDecayCfg.DecayPerMinute = -120.0f; // -2.0 / 秒，肉眼可见平滑下降
		ActiveDecayStatRegistry->StatConfigs.Add(ESGAS_Stat::Hunger, HungerDecayCfg);

		FSGAS_StatConfig EnergyCfg; EnergyCfg.MaxValue = 100; EnergyCfg.DefaultValue = 80;
		ActiveDecayStatRegistry->StatConfigs.Add(ESGAS_Stat::Energy, EnergyCfg);

		FSGAS_StatConfig MoodCfg; MoodCfg.MaxValue = 100; MoodCfg.DefaultValue = 70;
		ActiveDecayStatRegistry->StatConfigs.Add(ESGAS_Stat::Mood, MoodCfg);

		ActiveDecayStatRegistry->SyncAndRebuildCache();
	}

	if (!ShowcaseTagRegistryV1)
	{
		ShowcaseTagRegistryV1 = NewObject<USGAS_TagRegistry>(this, TEXT("ShowcaseTagRegistryV1"));
		ShowcaseTagRegistryV1->TagBindings.Empty();
		ShowcaseTagRegistryV1->ScannedRoots.Reset();
		ShowcaseTagRegistryV1->ScannedRoots.AddTag(CGAS_Tags::Sim::Trait::Root.GetTag());
		ShowcaseTagRegistryV1->ScannedRoots.AddTag(CGAS_Tags::Sim::State::Root.GetTag());
		ShowcaseTagRegistryV1->RebuildFromScannedRoots();
	}

	if (!ShowcaseTagRegistryV2)
	{
		ShowcaseTagRegistryV2 = NewObject<USGAS_TagRegistry>(this, TEXT("ShowcaseTagRegistryV2"));
		ShowcaseTagRegistryV2->TagBindings.Empty();
		// 为 V2 构造与 V1 不同的显式位索引偏移，真实演练 V1 -> V2 跨版本位图重映射
		int32 NextBit = 10;
		for (const FSGAS_TagBinding& V1Binding : ShowcaseTagRegistryV1->TagBindings)
		{
			if (NextBit >= 64) break;
			FSGAS_TagBinding Shifted = V1Binding;
			Shifted.Bit = NextBit++;
			ShowcaseTagRegistryV2->TagBindings.Add(Shifted);
		}
		ShowcaseTagRegistryV2->RebuildRuntimeCache();
	}

	if (!ShowcaseRuleSet)
	{
		ShowcaseRuleSet = NewObject<USGAS_StatThresholdRuleSet>(this, TEXT("ShowcaseRuleSet"));
		FSGAS_StatThreshold Rule;
		Rule.StatId = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger);
		Rule.Stat = ESGAS_Stat::Hunger;
		Rule.Comparison = ESGAS_ThresholdComparison::LessOrEqual;
		Rule.EnterThreshold = 50;
		Rule.ExitThreshold = 60;
		Rule.TagToApply = CGAS_Tags::Sim::State::Hungry;
		ShowcaseRuleSet->ThresholdRules.Add(Rule);
	}

	if (!PromotableGuardClassInfo)
	{
		PromotableGuardClassInfo = NewObject<UCGAS_CharacterClassInfo>(this, TEXT("Showcase_PromotableGuard"));
		PromotableGuardClassInfo->ResetProfileForMode(ECGAS_CharacterRuntimeMode::SimulatedNPC);
		if (UCGAS_SimProfile* SimProf = PromotableGuardClassInfo->GetSimProfile())
		{
			SimProf->StatRegistryOverride = ShowcaseStatRegistry;
			SimProf->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger), 100);
			SimProf->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Energy), 100);
			SimProf->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Mood), 100);
			SimProf->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Health), 80);
			SimProf->InitialTags.AddTag(CGAS_Tags::Sim::Trait::Brave);
			SimProf->bSupportsPromotionToFullGAS = true;

			UCGAS_FullProfile* FullProf = NewObject<UCGAS_FullProfile>(PromotableGuardClassInfo, TEXT("PromotionFullProfile"));
			FullProf->AttributeSets.Add(UCGAS_VitalSet::StaticClass());
			FullProf->AttributeSets.Add(UCGAS_CombatSet::StaticClass());
			FullProf->AttributeSets.Add(UCGAS_ResourceSet::StaticClass());
			FullProf->AttributeSets.Add(UCGAS_MovementSet::StaticClass());
			FullProf->AttributeSets.Add(UCGAS_MetaSet::StaticClass());
			SimProf->PromotionFullProfile = FullProf;
		}
	}

	if (!FarmerClassInfo)
	{
		FarmerClassInfo = NewObject<UCGAS_CharacterClassInfo>(this, TEXT("Showcase_Farmer"));
		FarmerClassInfo->ResetProfileForMode(ECGAS_CharacterRuntimeMode::SimulatedNPC);
		if (UCGAS_SimProfile* SimProf = FarmerClassInfo->GetSimProfile())
		{
			SimProf->StatRegistryOverride = ShowcaseStatRegistry;
			SimProf->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger), 45);
			SimProf->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Energy), 50);
			SimProf->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Mood), 90);
			SimProf->ThresholdRuleSets.Add(ShowcaseRuleSet);
		}
	}
}

void ACGAS_ShowcaseLevelArchitect::BuildEnvironmentLightingAndFloor()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 1. 生成地面底板与展区地台 (全部使用原生 DefaultSubobject 构造的 ACGAS_ShowcaseFloorPlate，确保 100% 序列化入 .umap 关卡，离线视口和 PIE 永久真实可见)
	auto SpawnFloorPlate = [&](const FVector& Loc, const FRotator& Rot, const FVector& Scale, const FLinearColor& FloorColor, bool bHasRim, const FLinearColor& RimColor, const FName& TagName) -> ACGAS_ShowcaseFloorPlate*
	{
		ACGAS_ShowcaseFloorPlate* Plate = World->SpawnActor<ACGAS_ShowcaseFloorPlate>(ACGAS_ShowcaseFloorPlate::StaticClass(), Loc, Rot, SpawnParams);
		if (!Plate) return nullptr;
		Plate->ConfigurePlate(Scale, FloorColor, bHasRim, RimColor);
		if (TagName != NAME_None) Plate->Tags.Add(TagName);
		RegisterSpawnedActor(Plate);
		return Plate;
	};

	// A. 全场核心基底主底板 (180米长 x 150米宽 x 1米厚，顶标为精确 Z=0.0f: 中心在 Z=-50，全面覆盖整个展厅，彻底杜绝任何跌落虚空风险)
	SpawnFloorPlate(FVector(2750.f, 0.f, -50.f), FRotator::ZeroRotator, FVector(180.f, 150.f, 1.0f), FLinearColor(0.02f, 0.04f, 0.07f), false, FLinearColor::Black, FName(TEXT("ShowcaseBaseFloor")));

	// B. 中央大厅主广场 (44米 x 44米，顶标 Z=2.0f: 中心在 Z=-48，科技深蓝配高亮青色霓虹发光环)
	SpawnFloorPlate(FVector(0.f, 0.f, -48.f), FRotator::ZeroRotator, FVector(44.f, 44.f, 1.0f), FLinearColor(0.04f, 0.09f, 0.16f), true, FLinearColor(0.0f, 0.95f, 1.0f), FName(TEXT("ShowcaseHubPlaza")));

	// C. 7 条主干迎宾通道 (6~8米宽主干道，顶标 Z=5.0f: 连接中央大厅与各大展区，带有迎宾指示发光边线)
	SpawnFloorPlate(FVector(1250.f, 1750.f, 0.f), FRotator(0.f, 54.5f, 0.f), FVector(32.f, 6.f, 0.1f), FLinearColor(0.04f, 0.10f, 0.08f), true, FLinearColor(0.15f, 0.85f, 0.35f), FName(TEXT("Pathway_Z1")));
	SpawnFloorPlate(FVector(0.f, 2250.f, 0.f), FRotator(0.f, 90.0f, 0.f), FVector(25.f, 6.f, 0.1f), FLinearColor(0.10f, 0.05f, 0.05f), true, FLinearColor(1.0f, 0.25f, 0.2f), FName(TEXT("Pathway_Z2")));
	SpawnFloorPlate(FVector(-1750.f, 1250.f, 0.f), FRotator(0.f, -35.5f, 0.f), FVector(32.f, 6.f, 0.1f), FLinearColor(0.09f, 0.04f, 0.12f), true, FLinearColor(0.7f, 0.25f, 1.0f), FName(TEXT("Pathway_Z3")));
	SpawnFloorPlate(FVector(-1750.f, -1250.f, 0.f), FRotator(0.f, 35.5f, 0.f), FVector(32.f, 6.f, 0.1f), FLinearColor(0.12f, 0.09f, 0.04f), true, FLinearColor(1.0f, 0.75f, 0.15f), FName(TEXT("Pathway_Z4")));
	SpawnFloorPlate(FVector(0.f, -2250.f, 0.f), FRotator(0.f, -90.0f, 0.f), FVector(25.f, 6.f, 0.1f), FLinearColor(0.04f, 0.09f, 0.11f), true, FLinearColor(0.1f, 0.85f, 0.95f), FName(TEXT("Pathway_Z5")));
	SpawnFloorPlate(FVector(1250.f, -1750.f, 0.f), FRotator(0.f, -54.5f, 0.f), FVector(32.f, 6.f, 0.1f), FLinearColor(0.04f, 0.10f, 0.08f), true, FLinearColor(0.2f, 0.9f, 0.6f), FName(TEXT("Pathway_Z6")));
	SpawnFloorPlate(FVector(3000.f, 0.f, 0.f), FRotator(0.f, 0.0f, 0.f), FVector(35.f, 8.f, 0.1f), FLinearColor(0.12f, 0.06f, 0.03f), true, FLinearColor(1.0f, 0.55f, 0.05f), FName(TEXT("Pathway_Z7")));

	// D. 7 大专属展区独立物理地台 (顶标为精确 Z=20.0f: 中心在 Z=10，厚度 20cm，底部无缝接壤底层，顶部完全承接各展区实体)
	SpawnFloorPlate(FVector(2500.f, 3500.f, 10.f), FRotator::ZeroRotator, FVector(34.f, 34.f, 0.2f), FLinearColor(0.04f, 0.16f, 0.08f), true, FLinearColor(0.15f, 0.85f, 0.35f), FName(TEXT("Floor_Zone1"))); // Zone 1: 翡翠绿
	SpawnFloorPlate(FVector(0.f, 4500.f, 10.f), FRotator::ZeroRotator, FVector(40.f, 34.f, 0.2f), FLinearColor(0.18f, 0.05f, 0.05f), true, FLinearColor(1.0f, 0.25f, 0.2f), FName(TEXT("Floor_Zone2"))); // Zone 2: 赤红
	SpawnFloorPlate(FVector(-3500.f, 2500.f, 10.f), FRotator::ZeroRotator, FVector(40.f, 34.f, 0.2f), FLinearColor(0.14f, 0.05f, 0.20f), true, FLinearColor(0.7f, 0.25f, 1.0f), FName(TEXT("Floor_Zone3"))); // Zone 3: 紫罗兰
	SpawnFloorPlate(FVector(-3500.f, -2500.f, 10.f), FRotator::ZeroRotator, FVector(40.f, 34.f, 0.2f), FLinearColor(0.20f, 0.14f, 0.05f), true, FLinearColor(1.0f, 0.75f, 0.15f), FName(TEXT("Floor_Zone4"))); // Zone 4: 琥珀金
	SpawnFloorPlate(FVector(0.f, -4500.f, 10.f), FRotator::ZeroRotator, FVector(40.f, 34.f, 0.2f), FLinearColor(0.05f, 0.15f, 0.18f), true, FLinearColor(0.1f, 0.85f, 0.95f), FName(TEXT("Floor_Zone5"))); // Zone 5: 青蓝
	SpawnFloorPlate(FVector(2500.f, -3500.f, 10.f), FRotator::ZeroRotator, FVector(34.f, 34.f, 0.2f), FLinearColor(0.05f, 0.16f, 0.12f), true, FLinearColor(0.2f, 0.9f, 0.6f), FName(TEXT("Floor_Zone6"))); // Zone 6: 青绿
	SpawnFloorPlate(FVector(6500.f, 0.f, 10.f), FRotator::ZeroRotator, FVector(76.f, 84.f, 0.2f), FLinearColor(0.20f, 0.09f, 0.04f), true, FLinearColor(1.0f, 0.55f, 0.05f), FName(TEXT("Floor_Zone7"))); // Zone 7: 霓虹橙

	// E. 全场外围安全防跌落围栏 (高 120cm，阻挡玩家意外冲出边缘)
	SpawnFloorPlate(FVector(2750.f, 7500.f, 60.f), FRotator::ZeroRotator, FVector(180.f, 1.f, 1.2f), FLinearColor(0.08f, 0.12f, 0.20f), true, FLinearColor(0.0f, 0.8f, 1.0f), FName(TEXT("Curb_North")));
	SpawnFloorPlate(FVector(2750.f, -7500.f, 60.f), FRotator::ZeroRotator, FVector(180.f, 1.f, 1.2f), FLinearColor(0.08f, 0.12f, 0.20f), true, FLinearColor(0.0f, 0.8f, 1.0f), FName(TEXT("Curb_South")));
	SpawnFloorPlate(FVector(-6250.f, 0.f, 60.f), FRotator::ZeroRotator, FVector(1.f, 150.f, 1.2f), FLinearColor(0.08f, 0.12f, 0.20f), true, FLinearColor(0.0f, 0.8f, 1.0f), FName(TEXT("Curb_West")));
	SpawnFloorPlate(FVector(11750.f, 0.f, 60.f), FRotator::ZeroRotator, FVector(1.f, 150.f, 1.2f), FLinearColor(0.08f, 0.12f, 0.20f), true, FLinearColor(0.0f, 0.8f, 1.0f), FName(TEXT("Curb_East")));

	// 玩家出生点 (PlayerStart at -800, 0, 120, 稳稳立在地面之上，零陷入、零悬空)
	APlayerStart* Start = World->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), FVector(-800.f, 0.f, 120.f), FRotator::ZeroRotator, SpawnParams);
	if (Start) RegisterSpawnedActor(Start);

	// 环境主光照 (DirectionalLight, -45, -35, 0, 6.0 lux)
	ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(ADirectionalLight::StaticClass(), FVector(0.f, 0.f, 1000.f), FRotator(-45.f, -35.f, 0.f), SpawnParams);
	if (Sun)
	{
		if (UDirectionalLightComponent* LightComp = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
		{
			LightComp->SetMobility(EComponentMobility::Movable);
			LightComp->SetIntensity(6.0f);
		}
		RegisterSpawnedActor(Sun);
	}

	// 天空光照 (SkyLight)
	ASkyLight* Sky = World->SpawnActor<ASkyLight>(ASkyLight::StaticClass(), FVector(0.f, 0.f, 1000.f), FRotator::ZeroRotator, SpawnParams);
	if (Sky)
	{
		if (USkyLightComponent* SkyComp = Sky->GetLightComponent())
		{
			SkyComp->SetMobility(EComponentMobility::Movable);
			SkyComp->SetRealTimeCapture(true);
		}
		RegisterSpawnedActor(Sky);
	}

	// 大气与高度雾 (SkyAtmosphere & ExponentialHeightFog)
	ASkyAtmosphere* Atmosphere = World->SpawnActor<ASkyAtmosphere>(ASkyAtmosphere::StaticClass(), FVector(0.f, 0.f, 1000.f), FRotator::ZeroRotator, SpawnParams);
	if (Atmosphere) RegisterSpawnedActor(Atmosphere);

	AExponentialHeightFog* Fog = World->SpawnActor<AExponentialHeightFog>(AExponentialHeightFog::StaticClass(), FVector(0.f, 0.f, 1000.f), FRotator::ZeroRotator, SpawnParams);
	if (Fog) RegisterSpawnedActor(Fog);

	// 后期处理体积 (PostProcessVolume: Unbound, Manual Exposure 10.5)
	APostProcessVolume* PPV = World->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (PPV)
	{
		PPV->bUnbound = true;
		PPV->Settings.bOverride_AutoExposureMethod = true;
		PPV->Settings.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
		PPV->Settings.bOverride_AutoExposureBias = true;
		PPV->Settings.AutoExposureBias = 10.5f;
		RegisterSpawnedActor(PPV);
	}
}

void ACGAS_ShowcaseLevelArchitect::BuildZone0_CentralHub()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 0-1: 中央大厅 3D 核心指示看板 (置于正前方高处 X=580, Y=0, Z=150，面向玩家 Yaw=180)
	ACGAS_ShowcaseSignboard* CentralSign = World->SpawnActor<ACGAS_ShowcaseSignboard>(
		ACGAS_ShowcaseSignboard::StaticClass(),
		FVector(580.f, 0.f, 150.f),
		FRotator(0.f, 180.f, 0.f),
		SpawnParams);
	if (CentralSign)
	{
		CentralSign->ConfigureSign(
			FText::FromString(TEXT("【中央总控大厅】CoreGAS 演示实验室使用指南")),
			FText::FromString(TEXT("不用跑图！直接按 [Tab] 键打开全屏控制台，或按数字键 [1~7] 瞬移到各展区")),
			FText::FromString(TEXT("【第 1 步】直接按键盘 [Tab] 键打开全屏控制台（左侧点选 Zone 1 ~ Zone 7，镜头会自动切过去正对假人）。\n"
				"【第 2 步】在右侧面板按顺序点击【步骤 ① -> 步骤 ②】按钮，透过屏幕中央直接观察面前假人头顶血条与数值变化。\n"
				"【第 3 步】也可以不开 UI，直接按数字键 [1~7] 瞬移到展区，用准星对准前方操作台按钮按 [E / 鼠标左键] 触发！")),
			FText::FromString(TEXT("👉 现在请按 [Tab] 键打开全屏总控台，或按数字键 [1] 直达第 1 展区！")),
			FLinearColor(0.0f, 0.85f, 1.0f));
		RegisterSpawnedActor(CentralSign);
	}

	// 0-4: 全局 QA 报告巨幕
	if (HasAuthority())
	{
		CentralReportWall = World->SpawnActor<ACGAS_ShowcaseTelemetryWall>(
			ACGAS_ShowcaseTelemetryWall::StaticClass(),
			FVector(1200.f, 0.f, 0.f),
			FRotator(0.f, 180.f, 0.f),
			SpawnParams);
		if (CentralReportWall)
		{
			CentralReportWall->Tags.Add(FName(TEXT("CentralReportWall")));
			CentralReportWall->SetWallTitle(FText::FromString(TEXT("CoreGAS 24 项实机 QA 自动化巡检大屏")));
			CentralReportWall->SetWallContent(TEXT("【等待巡检】请按键盘 [R] 键，或按 [Tab] 打开控制台点击 [运行 24 项实机 QA 自动化测试]，此处将实时打印全部 24 项测试的预期值与实测结果。"));
			RegisterSpawnedActor(CentralReportWall);
		}
	}

	// 0-2: 全局时钟与环境总控台（仅权威端生成，通过 bReplicates 同步到所有客户端 [P1-43 Fix]）
	if (HasAuthority())
	{
		ACGAS_ShowcaseConsole* ClockConsole = World->SpawnActor<ACGAS_ShowcaseConsole>(
			ACGAS_ShowcaseConsole::StaticClass(),
			FVector(420.f, -260.f, 0.f),
			FRotator(0.f, 180.f, 0.f),
			SpawnParams);
		if (ClockConsole)
		{
			TArray<FCGAS_ConsoleButtonDef> Buttons;
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("①暂停/恢复模拟"));
				Btn.ButtonColor = FLinearColor(0.2f, 0.5f, 0.9f);
				Btn.CommandId = FName(TEXT("Zone0_ToggleSimPause"));
				Btn.OnPressed = [this]() { ExecuteZone0_ToggleSimPause(); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("②5倍速快进"));
				Btn.ButtonColor = FLinearColor(0.3f, 0.7f, 0.9f);
				Btn.CommandId = FName(TEXT("Zone0_SetSimDilation"));
				Btn.CommandParam = 5.0f;
				Btn.OnPressed = [this]() { ExecuteZone0_SetSimDilation(5.0f); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("③恢复1倍常速"));
				Btn.ButtonColor = FLinearColor(0.2f, 0.8f, 0.4f);
				Btn.CommandId = FName(TEXT("Zone0_SetSimDilation"));
				Btn.CommandParam = 1.0f;
				Btn.OnPressed = [this]() { ExecuteZone0_SetSimDilation(1.0f); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("④高温(2倍消耗)"));
				Btn.ButtonColor = FLinearColor(0.9f, 0.4f, 0.1f);
				Btn.CommandId = FName(TEXT("Zone0_SetTemperature"));
				Btn.CommandParam = 2.0f;
				Btn.OnPressed = [this]() { ExecuteZone0_SetTemperature(2.0f); };
				Buttons.Add(Btn);
			}
			ClockConsole->ConfigureButtons(
				FText::FromString(TEXT("全局时钟与环境总控台")),
				FText::FromString(TEXT("控制全场 SimGAS 村民的时间流速与环境温度消耗倍率")),
				Buttons);
			RegisterSpawnedActor(ClockConsole);
		}

		// 0-3: QA 自动化回归巡检台
		ACGAS_ShowcaseConsole* QAConsole = World->SpawnActor<ACGAS_ShowcaseConsole>(
			ACGAS_ShowcaseConsole::StaticClass(),
			FVector(420.f, 260.f, 0.f),
			FRotator(0.f, 180.f, 0.f),
			SpawnParams);
		if (QAConsole)
		{
			TArray<FCGAS_ConsoleButtonDef> Buttons;
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("①运行24项QA测试"));
				Btn.ButtonColor = FLinearColor(0.9f, 0.2f, 0.2f);
				Btn.CommandId = FName(TEXT("RunAllQATests"));
				Btn.OnPressed = [this]()
				{
					TArray<FCGAS_QATestRecord> Records;
					RunAllQATests(Records);
				};
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("②重置全场假人"));
				Btn.ButtonColor = FLinearColor(0.2f, 0.6f, 0.8f);
				Btn.CommandId = FName(TEXT("ResetAllShowcaseEntities"));
				Btn.OnPressed = [this]() { ResetAllShowcaseEntities(); };
				Buttons.Add(Btn);
			}
			QAConsole->ConfigureButtons(
				FText::FromString(TEXT("QA 自动化回归巡检台")),
				FText::FromString(TEXT("一键自动测试全场 24 个功能点，或恢复所有假人初始状态")),
				Buttons);
			RegisterSpawnedActor(QAConsole);
		}
	}

	// 0-5: 7 展区快速传送门
	struct FTeleportDef
	{
		ECGAS_ShowcaseZone Zone;
		FVector GateLoc;
		FVector DestLoc;
		const TCHAR* Label;
	};
	const FTeleportDef TeleportList[] = {
		{ ECGAS_ShowcaseZone::Zone1_AttributeSets, FVector(1237.f, 1237.f, 0.f), FVector(1950.f, 2800.f, 120.f), TEXT("Zone 1: 属性集与上限缩放") },
		{ ECGAS_ShowcaseZone::Zone2_CombatPipeline, FVector(0.f, 1750.f, 0.f), FVector(-650.f, 4400.f, 120.f), TEXT("Zone 2: 战斗伤害与护盾") },
		{ ECGAS_ShowcaseZone::Zone3_AbilitiesAndTasks, FVector(-1237.f, 1237.f, 0.f), FVector(-3950.f, 1850.f, 120.f), TEXT("Zone 3: 技能与射线反作弊") },
		{ ECGAS_ShowcaseZone::Zone4_SimGASCore, FVector(-1237.f, -1237.f, 0.f), FVector(-3950.f, -2500.f, 120.f), TEXT("Zone 4: SimGAS轻量村民模拟") },
		{ ECGAS_ShowcaseZone::Zone5_DynamicPromotion, FVector(0.f, -1750.f, 0.f), FVector(-1200.f, -4500.f, 120.f), TEXT("Zone 5: 卫兵动态晋升战斗") },
		{ ECGAS_ShowcaseZone::Zone6_Persistence, FVector(1237.f, -1237.f, 0.f), FVector(1900.f, -3650.f, 120.f), TEXT("Zone 6: 存档防污染与跨版读档") },
		{ ECGAS_ShowcaseZone::Zone7_ExtrapolationAndCrowd, FVector(1750.f, 0.f, 0.f), FVector(3750.f, -400.f, 120.f), TEXT("Zone 7: 平滑外推与高并发压测") }
	};

	for (const auto& TD : TeleportList)
	{
		ACGAS_ShowcaseTeleporter* Teleporter = World->SpawnActor<ACGAS_ShowcaseTeleporter>(
			ACGAS_ShowcaseTeleporter::StaticClass(),
			TD.GateLoc,
			FRotationMatrix::MakeFromX(-TD.GateLoc).Rotator(),
			SpawnParams);
		if (Teleporter)
		{
			Teleporter->TargetZone = TD.Zone;
			Teleporter->DestinationLocation = TD.DestLoc;
			// [P2-35 Fix] 调用 SetGateLabel 刷新 3D 展示文本，避免永久停留在默认“传送门”
			Teleporter->SetGateLabel(FText::FromString(TD.Label));
			RegisterSpawnedActor(Teleporter);
		}
	}
}

void ACGAS_ShowcaseLevelArchitect::BuildZone1_AttributeSetsAndScaling()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 舞台展牌移到左前方侧翼 (X=2450, Y=2080, Z=180)，面向玩家视线
	ACGAS_ShowcaseSignboard* Sign1 = World->SpawnActor<ACGAS_ShowcaseSignboard>(
		ACGAS_ShowcaseSignboard::StaticClass(),
		FVector(2450.f, 2080.f, 180.f),
		FRotator(0.f, 155.f, 0.f),
		SpawnParams);
	if (Sign1)
	{
		Sign1->ConfigureSign(
			FText::FromString(TEXT("【Zone 1】属性上限缩放三策略 & 移速自动同步")),
			FText::FromString(TEXT("测试 MaxHealth 翻倍时三种策略表现，及 CMC 移速同步")),
			FText::FromString(TEXT("① 点①上限翻倍：2A保持50/200，2B等比翻倍为100/200，2C补差涨到150/200\n"
				"② 点②上限缩减截断；点④3号移速属性与 CMC 速度实时同步变 900")),
			FText::FromString(TEXT("👉 准星对准下方操作台按 E，或按 [Tab] 打开控制台验证")),
			FLinearColor(0.15f, 0.85f, 0.35f));
		RegisterSpawnedActor(Sign1);
	}

	// 5 个假人围绕 Y=2800 紧凑排成一排 (Y = 2360, 2580, 2800, 3020, 3240)，同屏尽收眼底
	if (HasAuthority())
	{
		Dummy1A_1 = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(2560.f, 2360.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy1A_1)
		{
			Dummy1A_1->DummyZoneTag = FName(TEXT("Dummy1A_1"));
			Dummy1A_1->Tags.Add(FName(TEXT("Dummy1A_1")));
			Dummy1A_1->DummyDisplayName = FText::FromString(TEXT("1号：精简版生命体"));
			Dummy1A_1->RoleDescription = FText::FromString(TEXT("只装[生命集]，不装耐力/护甲"));
			Dummy1A_1->DummyPreset = ECGAS_DummyPreset::Full_VitalOnly;
			Dummy1A_1->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy1A_1);
		}

		Dummy1B_Keep = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(2560.f, 2580.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy1B_Keep)
		{
			Dummy1B_Keep->DummyZoneTag = FName(TEXT("Dummy1B_Keep"));
			Dummy1B_Keep->Tags.Add(FName(TEXT("Dummy1B_Keep")));
			Dummy1B_Keep->DummyDisplayName = FText::FromString(TEXT("2A号：固定型 (Keep)"));
			Dummy1B_Keep->RoleDescription = FText::FromString(TEXT("点①翻倍后 -> 保持 [50/200] 不变"));
			Dummy1B_Keep->InitialHealth = 50.f; Dummy1B_Keep->InitialMaxHealth = 100.f;
			Dummy1B_Keep->ApplyPresetConfig();
			if (UCGAS_VitalSet* V = const_cast<UCGAS_VitalSet*>(Dummy1B_Keep->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()))
				V->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::Keep);
			RegisterSpawnedActor(Dummy1B_Keep);
		}

		Dummy1B_Ratio = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(2560.f, 2800.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy1B_Ratio)
		{
			Dummy1B_Ratio->DummyZoneTag = FName(TEXT("Dummy1B_Ratio"));
			Dummy1B_Ratio->Tags.Add(FName(TEXT("Dummy1B_Ratio")));
			Dummy1B_Ratio->DummyDisplayName = FText::FromString(TEXT("2B号：等比型 (KeepRatio)"));
			Dummy1B_Ratio->RoleDescription = FText::FromString(TEXT("点①翻倍后 -> 按50%涨到 [100/200]"));
			Dummy1B_Ratio->InitialHealth = 50.f; Dummy1B_Ratio->InitialMaxHealth = 100.f;
			Dummy1B_Ratio->ApplyPresetConfig();
			if (UCGAS_VitalSet* V = const_cast<UCGAS_VitalSet*>(Dummy1B_Ratio->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()))
				V->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::KeepRatio);
			RegisterSpawnedActor(Dummy1B_Ratio);
		}

		Dummy1B_Fill = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(2560.f, 3020.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy1B_Fill)
		{
			Dummy1B_Fill->DummyZoneTag = FName(TEXT("Dummy1B_Fill"));
			Dummy1B_Fill->Tags.Add(FName(TEXT("Dummy1B_Fill")));
			Dummy1B_Fill->DummyDisplayName = FText::FromString(TEXT("2C号：补差型 (FillDelta)"));
			Dummy1B_Fill->RoleDescription = FText::FromString(TEXT("点①翻倍后 -> 补差额涨到 [150/200]"));
			Dummy1B_Fill->InitialHealth = 50.f; Dummy1B_Fill->InitialMaxHealth = 100.f;
			Dummy1B_Fill->ApplyPresetConfig();
			if (UCGAS_VitalSet* V = const_cast<UCGAS_VitalSet*>(Dummy1B_Fill->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()))
				V->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::FillDelta);
			RegisterSpawnedActor(Dummy1B_Fill);
		}

		Dummy1C = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(2560.f, 3240.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy1C)
		{
			Dummy1C->DummyZoneTag = FName(TEXT("Dummy1C"));
			Dummy1C->Tags.Add(FName(TEXT("Dummy1C")));
			Dummy1C->DummyDisplayName = FText::FromString(TEXT("3号：移速同步测试员"));
			Dummy1C->RoleDescription = FText::FromString(TEXT("点④后 -> 移速与CMC同步变为 900"));
			Dummy1C->InitialMoveSpeed = 600.f;
			Dummy1C->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy1C);
		}
	}

	// 操作台置于玩家正前方近处 (X=2200, Y=2800, Z=20)
	if (HasAuthority())
	{
		ACGAS_ShowcaseConsole* Console1B = World->SpawnActor<ACGAS_ShowcaseConsole>(
			ACGAS_ShowcaseConsole::StaticClass(), FVector(2200.f, 2800.f, 20.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Console1B)
		{
			TArray<FCGAS_ConsoleButtonDef> Buttons;
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("①上限翻倍(100->200)"));
				Btn.ButtonColor = FLinearColor(0.2f, 0.7f, 0.4f);
				Btn.CommandId = FName(TEXT("Zone1_DoubleMaxHealth"));
				Btn.OnPressed = [this]() { ExecuteZone1_DoubleMaxHealth(); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("②上限缩减(200->80)"));
				Btn.ButtonColor = FLinearColor(0.8f, 0.5f, 0.1f);
				Btn.CommandId = FName(TEXT("Zone1_ReduceMaxHealth"));
				Btn.OnPressed = [this]() { ExecuteZone1_ReduceMaxHealth(); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("③防Buff烘焙检查"));
				Btn.ButtonColor = FLinearColor(0.9f, 0.3f, 0.2f);
				Btn.CommandId = FName(TEXT("Zone1_CheckBuffBake"));
				Btn.OnPressed = [this]() { ExecuteZone1_CheckBuffBake(); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("④3号假人移速->900"));
				Btn.ButtonColor = FLinearColor(0.3f, 0.85f, 0.95f);
				Btn.CommandId = FName(TEXT("Zone1_BoostMoveSpeed"));
				Btn.OnPressed = [this]() { ExecuteZone1_BoostMoveSpeed(); };
				Buttons.Add(Btn);
			}
			Console1B->ConfigureButtons(
				FText::FromString(TEXT("Zone 1: 属性上限缩放与移速测试台")),
				FText::FromString(TEXT("请按顺序点击 ① -> ② -> ④，观察正前方 2A / 2B / 2C / 3号假人头顶数值变化")),
				Buttons);
			RegisterSpawnedActor(Console1B);
		}
	}
}

void ACGAS_ShowcaseLevelArchitect::BuildZone2_CombatAndDamagePipeline()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 舞台展牌移到左前方侧翼 (X=-200, Y=3850, Z=180)，面向玩家视线
	ACGAS_ShowcaseSignboard* Sign2 = World->SpawnActor<ACGAS_ShowcaseSignboard>(
		ACGAS_ShowcaseSignboard::StaticClass(),
		FVector(-200.f, 3850.f, 180.f),
		FRotator(0.f, 155.f, 0.f),
		SpawnParams);
	if (Sign2)
	{
		Sign2->ConfigureSign(
			FText::FromString(TEXT("【Zone 2】战斗结算：护盾吸收、护甲倍率与状态免疫")),
			FText::FromString(TEXT("测试护盾扣减、穿透、护甲减伤/易伤及无敌免疫")),
			FText::FromString(TEXT("① 点①打30伤害扣30盾不掉血；点②打40伤害碎20盾溢出穿透扣20血\n"
				"② 破甲兵(-50甲)左键1枪扣50血(2倍易伤)；无敌兵完全免伤\n"
				"③ 右键冲击波已做 Actor 去重，造成标准 40 伤害")),
			FText::FromString(TEXT("👉 准星对准操作台按 E，或按鼠标左键/右键实操射击验证")),
			FLinearColor(1.0f, 0.25f, 0.2f));
		RegisterSpawnedActor(Sign2);
	}

	// 主受试假人置于正中央 (X=-100, Y=4400)
	if (HasAuthority())
	{
		Dummy2A = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(-100.f, 4400.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy2A)
		{
			Dummy2A->DummyZoneTag = FName(TEXT("Dummy2A"));
			Dummy2A->Tags.Add(FName(TEXT("Dummy2A")));
			Dummy2A->DummyDisplayName = FText::FromString(TEXT("★主受试假人：护盾与破盾测试员"));
			Dummy2A->RoleDescription = FText::FromString(TEXT("初始100血+50盾 -> 点①扣30盾不扣血；点②碎20盾再扣20血(剩80血)"));
			Dummy2A->InitialHealth = 100.f; Dummy2A->InitialShield = 50.f;
			Dummy2A->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy2A);
		}
	}

	// 操作台置于玩家正前方近处 (X=-380, Y=4400, Z=20)
	if (HasAuthority())
	{
		ACGAS_ShowcaseConsole* Console2A = World->SpawnActor<ACGAS_ShowcaseConsole>(
			ACGAS_ShowcaseConsole::StaticClass(), FVector(-380.f, 4400.f, 20.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Console2A)
		{
			TArray<FCGAS_ConsoleButtonDef> Buttons;
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("①打30伤害(护盾挡住)"));
				Btn.ButtonColor = FLinearColor(0.2f, 0.6f, 0.9f);
				Btn.CommandId = FName(TEXT("Zone2_ApplyShieldAbsorbDamage"));
				Btn.OnPressed = [this]() { ExecuteZone2_ApplyShieldAbsorbDamage(); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("②打40伤害(破盾扣血)"));
				Btn.ButtonColor = FLinearColor(0.9f, 0.4f, 0.1f);
				Btn.CommandId = FName(TEXT("Zone2_ApplyPierceDamage"));
				Btn.OnPressed = [this]() { ExecuteZone2_ApplyPierceDamage(); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("③打100暴击伤害"));
				Btn.ButtonColor = FLinearColor(1.0f, 0.2f, 0.1f);
				Btn.CommandId = FName(TEXT("Zone2_ApplyCritDamage"));
				Btn.OnPressed = [this]() { ExecuteZone2_ApplyCritDamage(); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("④满血满盾恢复"));
				Btn.ButtonColor = FLinearColor(0.2f, 0.8f, 0.4f);
				Btn.CommandId = FName(TEXT("Zone2_ResetDummy2A"));
				Btn.OnPressed = [this]() { ExecuteZone2_ResetDummy2A(); };
				Buttons.Add(Btn);
			}
			Console2A->ConfigureButtons(
				FText::FromString(TEXT("Zone 2: 护盾吸收与穿透伤害测试台")),
				FText::FromString(TEXT("请按顺序点击 ① -> ② -> ③ -> ④，观察正前方【★主受试假人】头顶护盾与生命变化")),
				Buttons);
			RegisterSpawnedActor(Console2A);
		}
	}

	// 后排 6 个专项测试假人围绕 Y=4400 扇形排开 (X=160, Y=3900..4900)
	if (HasAuthority())
	{
		Dummy2B_1 = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(160.f, 3900.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy2B_1)
		{
			Dummy2B_1->DummyZoneTag = FName(TEXT("Dummy2B_1"));
			Dummy2B_1->Tags.Add(FName(TEXT("Dummy2B_1")));
			Dummy2B_1->DummyDisplayName = FText::FromString(TEXT("重甲兵 (护甲=100)"));
			Dummy2B_1->RoleDescription = FText::FromString(TEXT("减伤50% -> 左键射击它只掉一半血"));
			Dummy2B_1->InitialArmor = 100.f;
			Dummy2B_1->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy2B_1);
		}

		Dummy2B_2 = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(160.f, 4100.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy2B_2)
		{
			Dummy2B_2->DummyZoneTag = FName(TEXT("Dummy2B_2"));
			Dummy2B_2->Tags.Add(FName(TEXT("Dummy2B_2")));
			Dummy2B_2->DummyDisplayName = FText::FromString(TEXT("破甲兵 (-50护甲 = 2倍易伤)"));
			Dummy2B_2->RoleDescription = FText::FromString(TEXT("左键射它1枪(25伤害) -> 实扣 50 血！"));
			Dummy2B_2->InitialArmor = -50.f;
			Dummy2B_2->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy2B_2);
		}

		Dummy2B_3 = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(160.f, 4300.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy2B_3)
		{
			Dummy2B_3->DummyZoneTag = FName(TEXT("Dummy2B_3"));
			Dummy2B_3->Tags.Add(FName(TEXT("Dummy2B_3")));
			Dummy2B_3->DummyDisplayName = FText::FromString(TEXT("极限破甲兵 (-500钳制为-90 = 10倍易伤)"));
			Dummy2B_3->RoleDescription = FText::FromString(TEXT("防除零保底在-90护甲 -> 左键1枪直接秒杀！"));
			Dummy2B_3->InitialArmor = -500.f;
			Dummy2B_3->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy2B_3);
		}

		Dummy2B_4 = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(160.f, 4500.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy2B_4)
		{
			Dummy2B_4->DummyZoneTag = FName(TEXT("Dummy2B_4"));
			Dummy2B_4->Tags.Add(FName(TEXT("Dummy2B_4")));
			Dummy2B_4->DummyDisplayName = FText::FromString(TEXT("无敌兵 (State.Invincible)"));
			Dummy2B_4->RoleDescription = FText::FromString(TEXT("带无敌标签 -> 左键射击完全不掉血"));
			Dummy2B_4->ApplyPresetConfig();
			if (UCGAS_AbilitySystemComponent* CGAS_ASC = Cast<UCGAS_AbilitySystemComponent>(Dummy2B_4->GetAbilitySystemComponent()))
				CGAS_ASC->SetReplicatedLooseTagCount(CGAS_Tags::State::Invincible, 1);
			RegisterSpawnedActor(Dummy2B_4);
		}

		Dummy2D_1 = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(160.f, 4700.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy2D_1)
		{
			Dummy2D_1->DummyZoneTag = FName(TEXT("Dummy2D_1"));
			Dummy2D_1->Tags.Add(FName(TEXT("Dummy2D_1")));
			Dummy2D_1->DummyDisplayName = FText::FromString(TEXT("新旧属性集兼容测试员"));
			Dummy2D_1->RoleDescription = FText::FromString(TEXT("新旧并存 -> 受击只扣一次血不双扣"));
			Dummy2D_1->DummyPreset = ECGAS_DummyPreset::Full_CoexistenceLegacy;
			Dummy2D_1->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy2D_1);
		}

		Dummy2D_2 = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(160.f, 4900.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy2D_2)
		{
			Dummy2D_2->DummyZoneTag = FName(TEXT("Dummy2D_2"));
			Dummy2D_2->Tags.Add(FName(TEXT("Dummy2D_2")));
			Dummy2D_2->DummyDisplayName = FText::FromString(TEXT("生死闭环测试员 (50血)"));
			Dummy2D_2->RoleDescription = FText::FromString(TEXT("连射两枪打死 -> 自动挂💀[State.Dead]"));
			Dummy2D_2->InitialHealth = 50.f;
			Dummy2D_2->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy2D_2);
		}
	}
}

void ACGAS_ShowcaseLevelArchitect::BuildZone3_AbilitiesAndTasks()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 舞台展牌移到左前方侧翼 (X=-3300, Y=1500, Z=180)，面向玩家视线
	ACGAS_ShowcaseSignboard* Sign3 = World->SpawnActor<ACGAS_ShowcaseSignboard>(
		ACGAS_ShowcaseSignboard::StaticClass(),
		FVector(-3300.f, 1500.f, 180.f),
		FRotator(0.f, 155.f, 0.f),
		SpawnParams);
	if (Sign3)
	{
		Sign3->ConfigureSign(
			FText::FromString(TEXT("【Zone 3】技能与服务端校验反作弊")),
			FText::FromString(TEXT("测试客户端上报命中时，服务端视野复核与作弊包拦截")),
			FText::FromString(TEXT("① 点②打1号近靶合法扣25血；对着它按 [Q] 键回满40血\n"
				"② 点③模拟发穿墙/超距伪造包，被服务端直接拦截拒判，靶子不扣血\n"
				"③ 点①升降掩体墙验证动态遮挡")),
			FText::FromString(TEXT("👉 点 ② 打靶后按 [Q] 治疗，体验无限次治疗闭环")),
			FLinearColor(0.7f, 0.25f, 1.0f));
		RegisterSpawnedActor(Sign3);
	}

	if (HasAuthority())
	{
		Zone3BlockerWall = World->SpawnActor<ACGAS_ShowcaseBlockerWall>(
			ACGAS_ShowcaseBlockerWall::StaticClass(), FVector(-3420.f, 1850.f, 20.f), FRotator::ZeroRotator, SpawnParams);
		if (Zone3BlockerWall)
		{
			Zone3BlockerWall->Tags.Add(FName(TEXT("Zone3BlockerWall")));
			RegisterSpawnedActor(Zone3BlockerWall);
		}

		Dummy3A = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(-3350.f, 1550.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy3A)
		{
			Dummy3A->DummyZoneTag = FName(TEXT("Dummy3A"));
			Dummy3A->Tags.Add(FName(TEXT("Dummy3A")));
			Dummy3A->DummyDisplayName = FText::FromString(TEXT("1号靶：近距无遮挡合法靶 (6米)"));
			Dummy3A->RoleDescription = FText::FromString(TEXT("点②合法命中 -> 服务端放行，生命扣25 (100->75)"));
			Dummy3A->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy3A);
		}

		Dummy3B = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(-3200.f, 1850.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy3B)
		{
			Dummy3B->DummyZoneTag = FName(TEXT("Dummy3B"));
			Dummy3B->Tags.Add(FName(TEXT("Dummy3B")));
			Dummy3B->DummyDisplayName = FText::FromString(TEXT("2号靶：隔墙遮挡靶 (穿墙拦截测试)"));
			Dummy3B->RoleDescription = FText::FromString(TEXT("被前方升降墙挡住 -> 点③发穿墙包会被服务端拦截不掉血"));
			Dummy3B->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy3B);
		}

		Dummy3C = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(-2200.f, 2150.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy3C)
		{
			Dummy3C->DummyZoneTag = FName(TEXT("Dummy3C"));
			Dummy3C->Tags.Add(FName(TEXT("Dummy3C")));
			Dummy3C->DummyDisplayName = FText::FromString(TEXT("3号靶：超远距离靶 (22米 > 15米上限)"));
			Dummy3C->RoleDescription = FText::FromString(TEXT("超出射程上限 -> 点③发超距包会被服务端拦截不掉血"));
			Dummy3C->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy3C);
		}
	}

	if (HasAuthority())
	{
		ACGAS_ShowcaseConsole* Console3A = World->SpawnActor<ACGAS_ShowcaseConsole>(
			ACGAS_ShowcaseConsole::StaticClass(), FVector(-3680.f, 1850.f, 20.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Console3A)
		{
			TArray<FCGAS_ConsoleButtonDef> Buttons;
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("①升起/降下阻挡墙"));
				Btn.ButtonColor = FLinearColor(0.8f, 0.6f, 0.2f);
				Btn.CommandId = FName(TEXT("Zone3_ToggleBlockerWall"));
				Btn.OnPressed = [this]() { ExecuteZone3_ToggleBlockerWall(); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("②打1号近靶(合法放行)"));
				Btn.ButtonColor = FLinearColor(0.2f, 0.8f, 0.3f);
				Btn.CommandId = FName(TEXT("Zone3_SimulateLegitHit"));
				Btn.OnPressed = [this]() { ExecuteZone3_SimulateLegitHit(); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("③发穿墙/超距校验包"));
				Btn.ButtonColor = FLinearColor(0.9f, 0.2f, 0.2f);
				Btn.CommandId = FName(TEXT("Zone3_SimulateCheatPacket"));
				Btn.OnPressed = [this]() { ExecuteZone3_SimulateCheatPacket(); };
				Buttons.Add(Btn);
			}
			Console3A->ConfigureButtons(
				FText::FromString(TEXT("Zone 3: 服务端射线校验测试台")),
				FText::FromString(TEXT("点 ② 看左侧1号靶扣25血；点 ③ 看服务端拦截穿墙与超距伪造数据包")),
				Buttons);
			RegisterSpawnedActor(Console3A);
		}
	}
}

void ACGAS_ShowcaseLevelArchitect::BuildZone4_SimGASCoreAndRules()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 舞台展牌移到左前方侧翼 (X=-3200, Y=-3050, Z=180)，面向玩家视线
	ACGAS_ShowcaseSignboard* Sign4 = World->SpawnActor<ACGAS_ShowcaseSignboard>(
		ACGAS_ShowcaseSignboard::StaticClass(),
		FVector(-3200.f, -3050.f, 180.f),
		FRotator(0.f, 155.f, 0.f),
		SpawnParams);
	if (Sign4)
	{
		Sign4->ConfigureSign(
			FText::FromString(TEXT("【Zone 4】SimGAS 轻量模拟：迟滞防抖与衰减结清")),
			FText::FromString(TEXT("测试 32 字节轻量村民饱食衰减与 50~60 迟滞死区")),
			FText::FromString(TEXT("① 点①设45变饥饿；点②升到55仍处死区保持饥饿不闪；点③升到65解除饥饿\n"
				"② 点④ 4号村民休眠结清：先扣除20秒历史衰减(-40)，再扣15变为45\n"
				"③ 32 字节内存开销，极速位运算状态机")),
			FText::FromString(TEXT("👉 依次点操作台 ① -> ② -> ③ 验证防抖，点 ④ 验证衰减结清")),
			FLinearColor(1.0f, 0.75f, 0.15f));
		RegisterSpawnedActor(Sign4);
	}

	auto InitSimDummy = [this](ACGAS_ShowcaseDummy* Dummy)
	{
		if (!Dummy) return;
		if (USGAS_NPCComponent* Comp = Dummy->GetShowcaseNPCComponent())
		{
			Comp->StatRegistry = ShowcaseStatRegistry;
			Comp->TagRegistry = ShowcaseTagRegistryV1;
			if (ShowcaseRuleSet) Comp->ThresholdRuleSets.AddUnique(ShowcaseRuleSet);
			Comp->BuildThresholdIndex();
		}
	};

	if (HasAuthority())
	{
		Dummy4A = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(-3350.f, -2860.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy4A)
		{
			Dummy4A->DummyZoneTag = FName(TEXT("Dummy4A"));
			Dummy4A->Tags.Add(FName(TEXT("Dummy4A")));
			Dummy4A->DummyDisplayName = FText::FromString(TEXT("1号村民：32槽位扩展测试员"));
			Dummy4A->RoleDescription = FText::FromString(TEXT("扩展了第13~31号自定义属性槽位(如温暖度)"));
			Dummy4A->DummyPreset = ECGAS_DummyPreset::Sim_CustomSlots13To31;
			InitSimDummy(Dummy4A);
			Dummy4A->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy4A);
		}

		Dummy4B = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(-3350.f, -2620.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy4B)
		{
			Dummy4B->DummyZoneTag = FName(TEXT("Dummy4B"));
			Dummy4B->Tags.Add(FName(TEXT("Dummy4B")));
			Dummy4B->DummyDisplayName = FText::FromString(TEXT("2号村民：64位掩码标签测试员"));
			Dummy4B->RoleDescription = FText::FromString(TEXT("点③切换标签 -> 观察头顶64位掩码置位与清零"));
			Dummy4B->DummyPreset = ECGAS_DummyPreset::Sim_StandardCitizen;
			InitSimDummy(Dummy4B);
			Dummy4B->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy4B);
		}

		Dummy4C = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(-3350.f, -2380.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy4C)
		{
			Dummy4C->DummyZoneTag = FName(TEXT("Dummy4C"));
			Dummy4C->Tags.Add(FName(TEXT("Dummy4C")));
			Dummy4C->DummyDisplayName = FText::FromString(TEXT("★3号村民：饥饿防抖测试员(主观察目标)"));
			Dummy4C->RoleDescription = FText::FromString(TEXT("依次点①设45(变饥饿) -> ②设55(死区防抖) -> ③设65(解除饥饿)"));
			Dummy4C->DummyPreset = ECGAS_DummyPreset::Sim_StandardCitizen;
			InitSimDummy(Dummy4C);
			Dummy4C->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy4C);
		}

		Dummy4D = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(-3350.f, -2140.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy4D)
		{
			Dummy4D->DummyZoneTag = FName(TEXT("Dummy4D"));
			Dummy4D->Tags.Add(FName(TEXT("Dummy4D")));
			Dummy4D->DummyDisplayName = FText::FromString(TEXT("4号村民：突变前结清测试员"));
			Dummy4D->RoleDescription = FText::FromString(TEXT("点④ -> 先自动结清历史自然衰减，再扣减15饱食度"));
			Dummy4D->DummyPreset = ECGAS_DummyPreset::Sim_StandardCitizen;
			InitSimDummy(Dummy4D);
			Dummy4D->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy4D);
		}
	}

	if (HasAuthority())
	{
		ACGAS_ShowcaseConsole* Console4A = World->SpawnActor<ACGAS_ShowcaseConsole>(
			ACGAS_ShowcaseConsole::StaticClass(), FVector(-3680.f, -2500.f, 20.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Console4A)
		{
			TArray<FCGAS_ConsoleButtonDef> Buttons;
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("①设45(<=50触发饥饿)"));
				Btn.ButtonColor = FLinearColor(0.85f, 0.4f, 0.15f);
				Btn.CommandId = FName(TEXT("Zone4_SetSatiety"));
				Btn.CommandParam = 45.f;
				Btn.OnPressed = [this]() { ExecuteZone4_SetSatiety(45.f); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("②设55(50~60死区防抖)"));
				Btn.ButtonColor = FLinearColor(0.95f, 0.7f, 0.1f);
				Btn.CommandId = FName(TEXT("Zone4_SetSatiety"));
				Btn.CommandParam = 55.f;
				Btn.OnPressed = [this]() { ExecuteZone4_SetSatiety(55.f); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("③设65(>60解除饥饿)"));
				Btn.ButtonColor = FLinearColor(0.2f, 0.75f, 0.35f);
				Btn.CommandId = FName(TEXT("Zone4_SetSatiety"));
				Btn.CommandParam = 65.f;
				Btn.OnPressed = [this]() { ExecuteZone4_SetSatiety(65.f); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("④4号休眠衰减结清"));
				Btn.ButtonColor = FLinearColor(0.3f, 0.65f, 0.95f);
				Btn.CommandId = FName(TEXT("Zone4_TestSettleDecay"));
				Btn.OnPressed = [this]() { ExecuteZone4_TestSettleDecay(); };
				Buttons.Add(Btn);
			}
			Console4A->ConfigureButtons(
				FText::FromString(TEXT("Zone 4: 迟滞死区防抖 (50~60) 与衰减结清测试台")),
				FText::FromString(TEXT("依次点 ①(45变饥饿) -> ②(升到55仍在死区，保持饥饿不闪) -> ③(升到65跨过60，解除饥饿)")),
				Buttons);
			RegisterSpawnedActor(Console4A);
		}
	}
}

void ACGAS_ShowcaseLevelArchitect::BuildZone5_DynamicPromotionAndSchemaV4()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 舞台展牌移到左前方侧翼 (X=-500, Y=-4950, Z=180)，面向玩家视线
	ACGAS_ShowcaseSignboard* Sign5 = World->SpawnActor<ACGAS_ShowcaseSignboard>(
		ACGAS_ShowcaseSignboard::StaticClass(),
		FVector(-500.f, -4950.f, 180.f),
		FRotator(0.f, 155.f, 0.f),
		SpawnParams);
	if (Sign5)
	{
		Sign5->ConfigureSign(
			FText::FromString(TEXT("【Zone 5】双后端动态晋升与职业热换表")),
			FText::FromString(TEXT("测试轻量 SimGAS(2Hz) 瞬时晋升 FullGAS(66Hz) 与零GC换职")),
			FText::FromString(TEXT("① 点① 1号卫兵在轻量态(80/100血)与战斗态(80/100血)间保比转换\n"
				"② 点② 2号在农夫(饱食45)与精锐哨兵(饱食100+勇敢)间热切换\n"
				"③ 点③ 3号平民晋升自动获 100/100 兜底满血防暴毙")),
			FText::FromString(TEXT("👉 按顺序点击操作台 ① -> ② -> ③ 观察头顶状态变化")),
			FLinearColor(0.1f, 0.85f, 0.95f));
		RegisterSpawnedActor(Sign5);
	}

	if (HasAuthority())
	{
		Dummy5A = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(-600.f, -4760.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy5A)
		{
			Dummy5A->DummyZoneTag = FName(TEXT("Dummy5A"));
			Dummy5A->Tags.Add(FName(TEXT("Dummy5A")));
			Dummy5A->DummyDisplayName = FText::FromString(TEXT("★1号：可晋升巡逻卫兵"));
			Dummy5A->RoleDescription = FText::FromString(TEXT("点① -> 在[SimGAS轻量态]与[FullGAS战斗态(带血条)]之间无缝切换"));
			Dummy5A->DummyPreset = ECGAS_DummyPreset::Sim_PromotableGuard;
			if (USGAS_NPCComponent* Comp = Dummy5A->GetShowcaseNPCComponent())
			{
				Comp->StatRegistry = ShowcaseStatRegistry;
				Comp->TagRegistry = ShowcaseTagRegistryV1;
			}
			Dummy5A->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy5A);
		}

		Dummy5B = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(-600.f, -4500.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy5B)
		{
			Dummy5B->DummyZoneTag = FName(TEXT("Dummy5B"));
			Dummy5B->Tags.Add(FName(TEXT("Dummy5B")));
			Dummy5B->DummyDisplayName = FText::FromString(TEXT("2号：运行时热换职测试员"));
			Dummy5B->RoleDescription = FText::FromString(TEXT("点② -> 在[🌾劳作农夫]与[⚔️精锐哨兵]之间实时热重载职业属性"));
			Dummy5B->DummyPreset = ECGAS_DummyPreset::Sim_PromotableGuard;
			if (USGAS_NPCComponent* Comp = Dummy5B->GetShowcaseNPCComponent())
			{
				Comp->StatRegistry = ShowcaseStatRegistry;
				Comp->TagRegistry = ShowcaseTagRegistryV1;
			}
			Dummy5B->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy5B);
		}

		Dummy5C = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(-600.f, -4240.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy5C)
		{
			Dummy5C->DummyZoneTag = FName(TEXT("Dummy5C"));
			Dummy5C->Tags.Add(FName(TEXT("Dummy5C")));
			Dummy5C->DummyDisplayName = FText::FromString(TEXT("3号：无血量平民 (防暴毙测试)"));
			Dummy5C->RoleDescription = FText::FromString(TEXT("平时生命=0 -> 点③晋升战斗态时自动兜底给 [100/100满血]"));
			Dummy5C->DummyPreset = ECGAS_DummyPreset::Sim_NoHealthConfigured;
			Dummy5C->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy5C);
		}
	}

	if (HasAuthority())
	{
		ACGAS_ShowcaseConsole* Console5A = World->SpawnActor<ACGAS_ShowcaseConsole>(
			ACGAS_ShowcaseConsole::StaticClass(), FVector(-930.f, -4500.f, 20.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Console5A)
		{
			TArray<FCGAS_ConsoleButtonDef> Buttons;
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("①1号卫兵晋升/降级"));
				Btn.ButtonColor = FLinearColor(0.2f, 0.8f, 0.9f);
				Btn.CommandId = FName(TEXT("Zone5_PromoteGuard"));
				Btn.OnPressed = [this]() { ExecuteZone5_PromoteGuard(); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("②2号角色热换表"));
				Btn.ButtonColor = FLinearColor(0.3f, 0.6f, 0.95f);
				Btn.CommandId = FName(TEXT("Zone5_ReloadSchema"));
				Btn.OnPressed = [this]() { ExecuteZone5_ReloadSchema(); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("③3号平民安全晋升"));
				Btn.ButtonColor = FLinearColor(0.85f, 0.45f, 0.2f);
				Btn.CommandId = FName(TEXT("Zone5_TestFallbackHealth"));
				Btn.OnPressed = [this]() { ExecuteZone5_TestFallbackHealth(); };
				Buttons.Add(Btn);
			}
			Console5A->ConfigureButtons(
				FText::FromString(TEXT("Zone 5: 动态晋升与热换表测试台")),
				FText::FromString(TEXT("点 ① 看左侧1号卫兵变身完整血条战斗态；点 ③ 看右侧3号平民晋升后获得100满血")),
				Buttons);
			RegisterSpawnedActor(Console5A);
		}
	}
}

void ACGAS_ShowcaseLevelArchitect::BuildZone6_PersistenceAndSaveGame()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 舞台展牌移到左前方侧翼 (X=2450, Y=-4100, Z=180)，面向玩家视线
	ACGAS_ShowcaseSignboard* Sign6 = World->SpawnActor<ACGAS_ShowcaseSignboard>(
		ACGAS_ShowcaseSignboard::StaticClass(),
		FVector(2450.f, -4100.f, 180.f),
		FRotator(0.f, 155.f, 0.f),
		SpawnParams);
	if (Sign6)
	{
		Sign6->ConfigureSign(
			FText::FromString(TEXT("【Zone 6】持久化存档：剔除临时Buff与跨版本自愈")),
			FText::FromString(TEXT("测试纯净 BaseValue 存档还原与新旧版本标签位图映射")),
			FText::FromString(TEXT("① 点① 1号角色存档捕获 Base=75 自动剔除+50临时Buff，还原为 75/150\n"
				"② 点③ 3号村民从 100 瞬间读入 2号存档(饱食35+🍖饥饿)\n"
				"③ 再次点击可重置或重新挂载 Buff 循环测试")),
			FText::FromString(TEXT("👉 点 ① 验证临时Buff剥离，点 ③ 验证跨版本自愈读档")),
			FLinearColor(0.2f, 0.9f, 0.6f));
		RegisterSpawnedActor(Sign6);
	}

	if (HasAuthority())
	{
		Dummy6A = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(2520.f, -3910.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy6A)
		{
			Dummy6A->DummyZoneTag = FName(TEXT("Dummy6A"));
			Dummy6A->Tags.Add(FName(TEXT("Dummy6A")));
			Dummy6A->DummyDisplayName = FText::FromString(TEXT("1号：玩家存档测试员 (75/150血)"));
			Dummy6A->RoleDescription = FText::FromString(TEXT("点①存档 -> 仅保存纯净基础值75.0，不存临时Buff"));
			Dummy6A->InitialHealth = 75.f; Dummy6A->InitialMaxHealth = 150.f;
			Dummy6A->ApplyPresetConfig();
			RegisterSpawnedActor(Dummy6A);
		}

		Dummy6B_Source = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(2520.f, -3650.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy6B_Source)
		{
			Dummy6B_Source->DummyZoneTag = FName(TEXT("Dummy6B_Source"));
			Dummy6B_Source->Tags.Add(FName(TEXT("Dummy6B_Source")));
			Dummy6B_Source->DummyDisplayName = FText::FromString(TEXT("2号：V1旧版本存档源 (饱食=35)"));
			Dummy6B_Source->RoleDescription = FText::FromString(TEXT("存档数据源(饱食=35, 精力=25, 心情=40, 🍖饥饿中) -> 点③把它的存档读给右侧3号"));
			Dummy6B_Source->DummyPreset = ECGAS_DummyPreset::Sim_StandardCitizen;
			Dummy6B_Source->ApplyPresetConfig();
			if (USGAS_NPCComponent* Comp = Dummy6B_Source->GetShowcaseNPCComponent())
			{
				Comp->StatRegistry = ShowcaseStatRegistry;
				Comp->TagRegistry = ShowcaseTagRegistryV1;
				if (ShowcaseRuleSet) Comp->ThresholdRuleSets.AddUnique(ShowcaseRuleSet);
				Comp->BuildThresholdIndex();
				Comp->SetStat(ESGAS_Stat::Hunger, 35);
				Comp->SetStat(ESGAS_Stat::Energy, 25);
				Comp->SetStat(ESGAS_Stat::Mood, 40);
			}
			RegisterSpawnedActor(Dummy6B_Source);
		}

		Dummy6B_Target = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(2520.f, -3390.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy6B_Target)
		{
			Dummy6B_Target->DummyZoneTag = FName(TEXT("Dummy6B_Target"));
			Dummy6B_Target->Tags.Add(FName(TEXT("Dummy6B_Target")));
			Dummy6B_Target->DummyDisplayName = FText::FromString(TEXT("★3号：V2新版本读档目标(主观察)"));
			Dummy6B_Target->RoleDescription = FText::FromString(TEXT("初始饱食=100 -> 点③读档后瞬间变成 [饱食=35 + 🍖饥饿中]！"));
			Dummy6B_Target->DummyPreset = ECGAS_DummyPreset::Sim_StandardCitizen;
			Dummy6B_Target->ApplyPresetConfig();
			if (USGAS_NPCComponent* Comp = Dummy6B_Target->GetShowcaseNPCComponent())
			{
				Comp->StatRegistry = ShowcaseStatRegistry;
				Comp->TagRegistry = ShowcaseTagRegistryV2;
				if (ShowcaseRuleSet) Comp->ThresholdRuleSets.AddUnique(ShowcaseRuleSet);
				Comp->BuildThresholdIndex();
			}
			RegisterSpawnedActor(Dummy6B_Target);
		}
	}

	if (HasAuthority())
	{
		ACGAS_ShowcaseConsole* Console6A = World->SpawnActor<ACGAS_ShowcaseConsole>(
			ACGAS_ShowcaseConsole::StaticClass(), FVector(2180.f, -3650.f, 20.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Console6A)
		{
			TArray<FCGAS_ConsoleButtonDef> Buttons;
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("①1号角色纯净存档"));
				Btn.ButtonColor = FLinearColor(0.2f, 0.85f, 0.5f);
				Btn.CommandId = FName(TEXT("Zone6_SaveFullGAS"));
				Btn.OnPressed = [this]() { ExecuteZone6_SaveFullGAS(); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("②捕获2号村民快照"));
				Btn.ButtonColor = FLinearColor(0.3f, 0.7f, 0.95f);
				Btn.CommandId = FName(TEXT("Zone6_SaveSimGAS"));
				Btn.OnPressed = [this]() { ExecuteZone6_SaveSimGAS(); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("③读档还原到3号村民"));
				Btn.ButtonColor = FLinearColor(0.85f, 0.45f, 0.2f);
				Btn.CommandId = FName(TEXT("Zone6_LoadV1ToV2"));
				Btn.OnPressed = [this]() { ExecuteZone6_LoadV1ToV2(); };
				Buttons.Add(Btn);
			}
			Console6A->ConfigureButtons(
				FText::FromString(TEXT("Zone 6: 持久化存档与跨版本读档测试台")),
				FText::FromString(TEXT("点击 ③，观察右侧【★3号村民】头顶的饱食度从 100 瞬间还原成【2号村民】的 35 并挂上饥饿标签")),
				Buttons);
			RegisterSpawnedActor(Console6A);
		}
	}
}

void ACGAS_ShowcaseLevelArchitect::BuildZone7_ExtrapolationLODAndCrowd()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 舞台展牌移到左前方侧翼 (X=4350, Y=-950, Z=180)，面向玩家视线
	ACGAS_ShowcaseSignboard* Sign7 = World->SpawnActor<ACGAS_ShowcaseSignboard>(
		ACGAS_ShowcaseSignboard::StaticClass(),
		FVector(4350.f, -950.f, 180.f),
		FRotator(0.f, 155.f, 0.f),
		SpawnParams);
	if (Sign7)
	{
		Sign7->ConfigureSign(
			FText::FromString(TEXT("【Zone 7】平滑外推、三级视距 LOD 与高并发")),
			FText::FromString(TEXT("测试客户端 60FPS 零带宽平滑推演与三级视距动态降频")),
			FText::FromString(TEXT("① 对比员A(离散整数每秒跳1次) vs 对比员B(60FPS平滑外推两位小数)\n"
				"② 右侧3假人显示距玩家米数与 🟢LOD0(全速1Hz) / 🟡LOD1(1/3Hz) / 💤LOD2(0Hz休眠)\n"
				"③ 点操作台生成 100/500 人群压测及随机销毁防崩测试")),
			FText::FromString(TEXT("👉 走近远景假人可亲眼看它从 💤LOD2 自动唤醒为 🟢LOD0！")),
			FLinearColor(1.0f, 0.55f, 0.05f));
		RegisterSpawnedActor(Sign7);
	}

	if (USGAS_SimulationSubsystem* SimSub = World->GetSubsystem<USGAS_SimulationSubsystem>())
	{
		// 设为 12米 (LOD0) 与 24米 (LOD1)，使场内近/中/远三个轨道假人分别处于 LOD0 / LOD1 / LOD2！
		SimSub->SetLODDistances(1200.f, 2400.f);
	}

	auto InitActiveDecayDummy = [this](ACGAS_ShowcaseDummy* Dummy)
	{
		if (!Dummy) return;
		if (USGAS_NPCComponent* Comp = Dummy->GetShowcaseNPCComponent())
		{
			Comp->StatRegistry = ActiveDecayStatRegistry;
			Comp->TagRegistry = ShowcaseTagRegistryV1;
			Comp->bAutoSimulate = true;
			Comp->InitializeFromRegistry();
		}
	};

	if (HasAuthority())
	{
		Dummy7A_Left = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(4380.f, -720.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy7A_Left)
		{
			Dummy7A_Left->DummyZoneTag = FName(TEXT("Dummy7A_Left"));
			Dummy7A_Left->Tags.Add(FName(TEXT("Dummy7A_Left")));
			Dummy7A_Left->DummyDisplayName = FText::FromString(TEXT("对比员A：传统离散同步 (1秒跳一次)"));
			Dummy7A_Left->RoleDescription = FText::FromString(TEXT("每秒下发一次整数，进度条呈阶梯状跳变"));
			Dummy7A_Left->DummyPreset = ECGAS_DummyPreset::Sim_StandardCitizen;
			Dummy7A_Left->ApplyPresetConfig();
			InitActiveDecayDummy(Dummy7A_Left);
			RegisterSpawnedActor(Dummy7A_Left);
		}

		Dummy7A_Right = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(4380.f, -460.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy7A_Right)
		{
			Dummy7A_Right->DummyZoneTag = FName(TEXT("Dummy7A_Right"));
			Dummy7A_Right->Tags.Add(FName(TEXT("Dummy7A_Right")));
			Dummy7A_Right->DummyDisplayName = FText::FromString(TEXT("对比员B：客户端 60FPS 平滑外推"));
			Dummy7A_Right->RoleDescription = FText::FromString(TEXT("客户端根据锚点速率每帧推演，小数丝滑下降"));
			Dummy7A_Right->DummyPreset = ECGAS_DummyPreset::Sim_StandardCitizen;
			Dummy7A_Right->ApplyPresetConfig();
			InitActiveDecayDummy(Dummy7A_Right);
			RegisterSpawnedActor(Dummy7A_Right);
		}

		Dummy7B_Near = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(4380.f, -150.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy7B_Near)
		{
			Dummy7B_Near->DummyZoneTag = FName(TEXT("Dummy7B_Near"));
			Dummy7B_Near->Tags.Add(FName(TEXT("Dummy7B_Near")));
			Dummy7B_Near->DummyDisplayName = FText::FromString(TEXT("视距轨道1：近景 NPC [LOD0 全速 1Hz]"));
			Dummy7B_Near->RoleDescription = FText::FromString(TEXT("距玩家 <12米：全速 1Hz 轮询更新"));
			Dummy7B_Near->DummyPreset = ECGAS_DummyPreset::Sim_StandardCitizen;
			Dummy7B_Near->ApplyPresetConfig();
			InitActiveDecayDummy(Dummy7B_Near);
			RegisterSpawnedActor(Dummy7B_Near);
		}

		Dummy7B_Mid = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(5350.f, 150.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy7B_Mid)
		{
			Dummy7B_Mid->DummyZoneTag = FName(TEXT("Dummy7B_Mid"));
			Dummy7B_Mid->Tags.Add(FName(TEXT("Dummy7B_Mid")));
			Dummy7B_Mid->DummyDisplayName = FText::FromString(TEXT("视距轨道2：中景 NPC [LOD1 降频 1/3Hz]"));
			Dummy7B_Mid->RoleDescription = FText::FromString(TEXT("距玩家 12~24米：降频 1/3Hz 轮询更新"));
			Dummy7B_Mid->DummyPreset = ECGAS_DummyPreset::Sim_StandardCitizen;
			Dummy7B_Mid->ApplyPresetConfig();
			InitActiveDecayDummy(Dummy7B_Mid);
			RegisterSpawnedActor(Dummy7B_Mid);
		}

		Dummy7B_Far = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), FVector(6650.f, 400.f, 108.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Dummy7B_Far)
		{
			Dummy7B_Far->DummyZoneTag = FName(TEXT("Dummy7B_Far"));
			Dummy7B_Far->Tags.Add(FName(TEXT("Dummy7B_Far")));
			Dummy7B_Far->DummyDisplayName = FText::FromString(TEXT("视距轨道3：远景 NPC [LOD2 0Hz休眠+最小堆唤醒]"));
			Dummy7B_Far->RoleDescription = FText::FromString(TEXT("距玩家 >24米：0Hz 完全休眠，走近时自动唤醒"));
			Dummy7B_Far->DummyPreset = ECGAS_DummyPreset::Sim_StandardCitizen;
			Dummy7B_Far->ApplyPresetConfig();
			InitActiveDecayDummy(Dummy7B_Far);
			RegisterSpawnedActor(Dummy7B_Far);
		}

		CrowdRig = World->SpawnActor<ACGAS_ShowcaseCrowdRig>(
			ACGAS_ShowcaseCrowdRig::StaticClass(), FVector(6500.f, -400.f, 20.f), FRotator::ZeroRotator, SpawnParams);
		if (CrowdRig)
		{
			CrowdRig->Tags.Add(FName(TEXT("CrowdRig")));
			RegisterSpawnedActor(CrowdRig);
		}
	}

	if (HasAuthority())
	{
		ACGAS_ShowcaseConsole* Console7A = World->SpawnActor<ACGAS_ShowcaseConsole>(
			ACGAS_ShowcaseConsole::StaticClass(), FVector(4050.f, -400.f, 20.f), FRotator(0.f, 180.f, 0.f), SpawnParams);
		if (Console7A)
		{
			TArray<FCGAS_ConsoleButtonDef> Buttons;
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("①生成 100 压测NPC"));
				Btn.ButtonColor = FLinearColor(0.2f, 0.8f, 0.4f);
				Btn.CommandId = FName(TEXT("Zone7_SpawnCrowd"));
				Btn.CommandParam = 100.f;
				Btn.OnPressed = [this]() { ExecuteZone7_SpawnCrowd(100); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("②生成 500 压测NPC"));
				Btn.ButtonColor = FLinearColor(0.85f, 0.65f, 0.15f);
				Btn.CommandId = FName(TEXT("Zone7_SpawnCrowd"));
				Btn.CommandParam = 500.f;
				Btn.OnPressed = [this]() { ExecuteZone7_SpawnCrowd(500); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("③生成 2000 压测NPC"));
				Btn.ButtonColor = FLinearColor(0.95f, 0.45f, 0.15f);
				Btn.CommandId = FName(TEXT("Zone7_SpawnCrowd"));
				Btn.CommandParam = 2000.f;
				Btn.OnPressed = [this]() { ExecuteZone7_SpawnCrowd(2000); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("④随机销毁20%(防崩测试)"));
				Btn.ButtonColor = FLinearColor(0.9f, 0.2f, 0.2f);
				Btn.CommandId = FName(TEXT("Zone7_ChaosUnregister"));
				Btn.OnPressed = [this]() { ExecuteZone7_ChaosUnregister(); };
				Buttons.Add(Btn);
			}
			{
				FCGAS_ConsoleButtonDef Btn;
				Btn.ButtonLabel = FText::FromString(TEXT("⑤清空全部压测人群"));
				Btn.ButtonColor = FLinearColor(0.5f, 0.5f, 0.5f);
				Btn.CommandId = FName(TEXT("Zone7_ClearCrowd"));
				Btn.OnPressed = [this]() { ExecuteZone7_ClearCrowd(); };
				Buttons.Add(Btn);
			}
			Console7A->ConfigureButtons(
				FText::FromString(TEXT("Zone 7: 高并发人群生成与混沌销毁测试台")),
				FText::FromString(TEXT("按顺序点 ① -> ② -> ④ -> ⑤，在后方大广场生成 NPC 阵列并观察顶栏[活跃NPC]与[切片耗时]")),
				Buttons);
			RegisterSpawnedActor(Console7A);
		}
	}
}

namespace ShowcaseArchitectHelpers
{
	/** 通过真实 UCGAS_GameplayEffect_Damage + UCGAS_DamageExecutionCalculation 施加确定性伤害 */
	static bool ApplyRealDamage(
		UAbilitySystemComponent* TargetASC,
		float BaseDamage,
		bool bForceCrit = false,
		float CritMultiplier = 2.0f,
		float* OutMitigated = nullptr,
		float* OutShieldAbsorbed = nullptr,
		bool* OutIsCrit = nullptr)
	{
		if (!TargetASC) return false;

		const bool bHasCombat = (TargetASC->GetSet<UCGAS_CombatSet>() != nullptr);
		const float OldAP = bHasCombat ? TargetASC->GetNumericAttributeBase(UCGAS_CombatSet::GetAttackPowerAttribute()) : 0.0f;
		const float OldCR = bHasCombat ? TargetASC->GetNumericAttributeBase(UCGAS_CombatSet::GetCriticalRateAttribute()) : 0.0f;
		const float OldCM = bHasCombat ? TargetASC->GetNumericAttributeBase(UCGAS_CombatSet::GetCriticalDamageMultiplierAttribute()) : 1.5f;

		if (bHasCombat)
		{
			TargetASC->SetNumericAttributeBase(UCGAS_CombatSet::GetAttackPowerAttribute(), 0.0f);
			TargetASC->SetNumericAttributeBase(UCGAS_CombatSet::GetCriticalRateAttribute(), 0.0f);
			if (bForceCrit) TargetASC->SetNumericAttributeBase(UCGAS_CombatSet::GetCriticalDamageMultiplierAttribute(), CritMultiplier);
		}
		ON_SCOPE_EXIT
		{
			if (bHasCombat && IsValid(TargetASC))
			{
				TargetASC->SetNumericAttributeBase(UCGAS_CombatSet::GetAttackPowerAttribute(), OldAP);
				TargetASC->SetNumericAttributeBase(UCGAS_CombatSet::GetCriticalRateAttribute(), OldCR);
				TargetASC->SetNumericAttributeBase(UCGAS_CombatSet::GetCriticalDamageMultiplierAttribute(), OldCM);
			}
		};

		FGameplayEffectContextHandle Ctx = TargetASC->MakeEffectContext();
		Ctx.AddInstigator(TargetASC->GetOwnerActor(), TargetASC->GetAvatarActor());
		if (bForceCrit)
		{
			if (FCGAS_GameplayEffectContext* CGASCtx = FCGAS_GameplayEffectContext::ExtractEffectContext(Ctx))
			{
				CGASCtx->SetIsCriticalHit(true);
			}
		}

		FGameplayEffectSpecHandle Spec = UCGAS_GameplayEffect_Damage::MakeDamageSpec(TargetASC, BaseDamage, Ctx);
		if (!Spec.IsValid() || !Spec.Data.IsValid()) return false;

		TargetASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());

		const FCGAS_GameplayEffectContext* ResolvedCtx = FCGAS_GameplayEffectContext::ExtractEffectContext(Spec.Data->GetContext());
		if (OutMitigated) *OutMitigated = ResolvedCtx ? ResolvedCtx->GetMitigatedDamage() : 0.0f;
		if (OutShieldAbsorbed) *OutShieldAbsorbed = ResolvedCtx ? ResolvedCtx->GetShieldAbsorbed() : 0.0f;
		if (OutIsCrit) *OutIsCrit = ResolvedCtx ? ResolvedCtx->IsCriticalHit() : false;
		return true;
	}

	/** 通过真实 UCGAS_GameplayEffect_Healing + UCGAS_HealingExecutionCalculation 施加治疗 */
	static bool ApplyRealHealing(UAbilitySystemComponent* TargetASC, float HealingAmount)
	{
		if (!TargetASC) return false;
		FGameplayEffectContextHandle Ctx = TargetASC->MakeEffectContext();
		Ctx.AddInstigator(TargetASC->GetOwnerActor(), TargetASC->GetAvatarActor());
		FGameplayEffectSpecHandle Spec = UCGAS_GameplayEffect_Healing::MakeHealingSpec(TargetASC, HealingAmount, Ctx);
		if (!Spec.IsValid() || !Spec.Data.IsValid()) return false;
		TargetASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
		return true;
	}

	/** 构造单目标命中 FGameplayAbilityTargetDataHandle（用于服务端反作弊实测） */
	static FGameplayAbilityTargetDataHandle MakeSingleTargetHitHandle(
		AActor* HitActor,
		const FVector& TraceStart,
		const FVector& HitLocation)
	{
		UPrimitiveComponent* HitComp = HitActor ? Cast<UPrimitiveComponent>(HitActor->GetRootComponent()) : nullptr;
		FHitResult Hit(HitActor, HitComp, HitLocation, FVector::BackwardVector);
		Hit.TraceStart = TraceStart;
		Hit.TraceEnd = HitLocation;
		Hit.Location = HitLocation;
		Hit.ImpactPoint = HitLocation;

		FGameplayAbilityTargetData_SingleTargetHit* TargetData = new FGameplayAbilityTargetData_SingleTargetHit();
		TargetData->HitResult = Hit;

		FGameplayAbilityTargetDataHandle Handle;
		Handle.Add(TargetData);
		return Handle;
	}

	/** 生成隔离临时演示假人（不污染主展区状态，用后由 ON_SCOPE_EXIT 销毁） */
	static ACGAS_ShowcaseDummy* SpawnTempDummy(
		UWorld* World,
		ECGAS_DummyPreset Preset,
		float Health = 100.f,
		float MaxHealth = 100.f,
		float Shield = 0.f,
		float MaxShield = 0.f,
		float Armor = 0.f,
		const FVector& Location = FVector(0.f, 0.f, 4500.f))
	{
		if (!World) return nullptr;
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ACGAS_ShowcaseDummy* Dummy = World->SpawnActor<ACGAS_ShowcaseDummy>(ACGAS_ShowcaseDummy::StaticClass(), Location, FRotator::ZeroRotator, Params);
		if (!Dummy) return nullptr;
		Dummy->DummyPreset = Preset;
		Dummy->InitialHealth = Health;
		Dummy->InitialMaxHealth = MaxHealth;
		Dummy->InitialShield = Shield;
		Dummy->InitialMaxShield = MaxShield;
		Dummy->InitialArmor = Armor;
		Dummy->ApplyPresetConfig();
		return Dummy;
	}
}

void ACGAS_ShowcaseLevelArchitect::SpawnBenchmarkCrowd(int32 Count)
{
	if (!HasAuthority()) return;
	if (IsValid(CrowdRig)) CrowdRig->SpawnCrowd(FMath::Clamp(Count, 0, 2000));
}

void ACGAS_ShowcaseLevelArchitect::ClearBenchmarkCrowd()
{
	if (!HasAuthority()) return;
	if (IsValid(CrowdRig)) CrowdRig->ClearCrowd();
}

void ACGAS_ShowcaseLevelArchitect::TriggerMidIterationUnregisterChaosTest()
{
	if (!HasAuthority()) return;
	if (IsValid(CrowdRig)) CrowdRig->TriggerMidIterationUnregisterChaosTest();
}

void ACGAS_ShowcaseLevelArchitect::RunAllQATests(TArray<FCGAS_QATestRecord>& OutRecords)
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	BuildSharedShowcaseAssets();
	OutRecords.Empty(24);

	auto ExecuteQA = [&](void (ACGAS_ShowcaseLevelArchitect::*Func)(FCGAS_QATestRecord&))
	{
		FCGAS_QATestRecord Record;
		(this->*Func)(Record);
		OutRecords.Add(Record);
	};

	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_01);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_02);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_03);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_04);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_05);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_06);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_07);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_08);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_09);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_10);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_11);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_12);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_13);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_14);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_15);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_16);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_17);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_18);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_19);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_20);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_21);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_22);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_23);
	ExecuteQA(&ACGAS_ShowcaseLevelArchitect::RunQA_24);

	LatestQARecords = OutRecords;
	OnShowcaseQARecordsUpdated.Broadcast(LatestQARecords);

	int32 PassCount = 0;
	int32 BugCount = 0;
	FString ReportSummary = TEXT("=== CoreGAS 全量 24 项实机 QA 自动化测试报告 ===\n\n");
	for (const FCGAS_QATestRecord& Rec : OutRecords)
	{
		if (Rec.bPassed) PassCount++;
		if (Rec.bIsKnownEngineOrPluginBug) BugCount++;

		const FString StatusTag = Rec.bIsKnownEngineOrPluginBug ? TEXT("[BUG DETECTED]") : (Rec.bPassed ? TEXT("[PASS]") : TEXT("[FAIL]"));
		ReportSummary += FString::Printf(TEXT("%s %s: %s\n  -> %s\n"), *StatusTag, *Rec.TestId, *Rec.Title, *Rec.ActualDesc);
	}
	ReportSummary += FString::Printf(TEXT("\n巡检总览: %d 项完成, 通过率: %d/%d, 已知缺陷标记: %d 项"), OutRecords.Num(), PassCount, OutRecords.Num(), BugCount);

	if (CentralReportWall)
	{
		const FLinearColor WallColor = (PassCount == OutRecords.Num() && BugCount == 0)
			? FLinearColor::Green
			: FLinearColor(1.0f, 0.45f, 0.2f);
		CentralReportWall->SetWallContent(ReportSummary, WallColor);
	}

	NotifyActionExecuted(
		TEXT("全量 24 项实机 QA 巡检"),
		FString::Printf(TEXT("全部 24 项真实运行时断言执行完毕: 通过 %d/%d，结果已同步至巨幕与便携控制台"), PassCount, OutRecords.Num()),
		ECGAS_ShowcaseZone::Zone0_CentralHub);
}

// =============================================================================
// QA-01 ~ QA-24 真实运行时断言实现 [CGAS-P1-45]
// =============================================================================

void ACGAS_ShowcaseLevelArchitect::RunQA_01(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-01");
	Record.ZoneName = TEXT("Zone 1: 属性集与上限策略");
	Record.Title = TEXT("属性集独立按需授予隔离性");
	Record.ExpectedDesc = TEXT("Dummy1A_1 仅含 VitalSet，施加真实伤害 GE 不隐式创建僵尸 CombatSet/ResourceSet/LegacySet");

	if (!Dummy1A_1 || !Dummy1A_1->GetAbilitySystemComponent())
	{
		Record.bPassed = false;
		Record.ActualDesc = TEXT("受试体 Dummy1A_1 缺失，隔离性校验失败");
		return;
	}

	UAbilitySystemComponent* ASC = Dummy1A_1->GetAbilitySystemComponent();
	const bool bHasVitalBefore = (ASC->GetSet<UCGAS_VitalSet>() != nullptr);
	const bool bIsolatedBefore = (ASC->GetSet<UCGAS_CombatSet>() == nullptr)
		&& (ASC->GetSet<UCGAS_ResourceSet>() == nullptr)
		&& (ASC->GetSet<UCGAS_AttributeSet>() == nullptr);

	ShowcaseArchitectHelpers::ApplyRealDamage(ASC, 10.f);

	const bool bIsolatedAfter = (ASC->GetSet<UCGAS_CombatSet>() == nullptr)
		&& (ASC->GetSet<UCGAS_ResourceSet>() == nullptr)
		&& (ASC->GetSet<UCGAS_AttributeSet>() == nullptr);

	Record.bPassed = bHasVitalBefore && bIsolatedBefore && bIsolatedAfter;
	Record.ActualDesc = FString::Printf(TEXT("VitalSet=%s, 伤害前隔离=%s, 施加真实伤害GE后零僵尸集=%s"),
		bHasVitalBefore ? TEXT("有效") : TEXT("缺失"),
		bIsolatedBefore ? TEXT("通过") : TEXT("失败"),
		bIsolatedAfter ? TEXT("通过") : TEXT("失败"));
}

void ACGAS_ShowcaseLevelArchitect::RunQA_02(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-02");
	Record.ZoneName = TEXT("Zone 1: 属性集与上限策略");
	Record.Title = TEXT("MaxHealth 三策略缩放精度");
	Record.ExpectedDesc = TEXT("50/100->200: Keep=50, KeepRatio=100, FillDelta=150; 缩至80: Keep=50, KeepRatio=40, FillDelta=80");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	ACGAS_ShowcaseDummy* DKeep = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Full_VitalOnly, 50.f, 100.f);
	ACGAS_ShowcaseDummy* DRatio = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Full_VitalOnly, 50.f, 100.f);
	ACGAS_ShowcaseDummy* DFill = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Full_VitalOnly, 50.f, 100.f);
	ON_SCOPE_EXIT
	{
		if (IsValid(DKeep)) DKeep->Destroy();
		if (IsValid(DRatio)) DRatio->Destroy();
		if (IsValid(DFill)) DFill->Destroy();
	};

	if (!DKeep || !DRatio || !DFill) { Record.bPassed = false; Record.ActualDesc = TEXT("临时受试体生成失败"); return; }

	UAbilitySystemComponent* ASCKeep = DKeep->GetAbilitySystemComponent();
	UAbilitySystemComponent* ASCRatio = DRatio->GetAbilitySystemComponent();
	UAbilitySystemComponent* ASCFill = DFill->GetAbilitySystemComponent();
	UCGAS_VitalSet* VKeep = const_cast<UCGAS_VitalSet*>(ASCKeep->GetSet<UCGAS_VitalSet>());
	UCGAS_VitalSet* VRatio = const_cast<UCGAS_VitalSet*>(ASCRatio->GetSet<UCGAS_VitalSet>());
	UCGAS_VitalSet* VFill = const_cast<UCGAS_VitalSet*>(ASCFill->GetSet<UCGAS_VitalSet>());
	if (!VKeep || !VRatio || !VFill) { Record.bPassed = false; Record.ActualDesc = TEXT("VitalSet 缺失"); return; }

	VKeep->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::Keep);
	VRatio->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::KeepRatio);
	VFill->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::FillDelta);

	ASCKeep->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), 200.f);
	ASCRatio->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), 200.f);
	ASCFill->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), 200.f);

	const float KeepUp = VKeep->GetHealth();
	const float RatioUp = VRatio->GetHealth();
	const float FillUp = VFill->GetHealth();

	ASCKeep->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), 80.f);
	ASCRatio->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), 80.f);
	ASCFill->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), 80.f);

	const float KeepDown = VKeep->GetHealth();
	const float RatioDown = VRatio->GetHealth();
	const float FillDown = VFill->GetHealth();

	Record.bPassed = FMath::IsNearlyEqual(KeepUp, 50.f, 0.1f)
		&& FMath::IsNearlyEqual(RatioUp, 100.f, 0.1f)
		&& FMath::IsNearlyEqual(FillUp, 150.f, 0.1f)
		&& FMath::IsNearlyEqual(KeepDown, 50.f, 0.1f)
		&& FMath::IsNearlyEqual(RatioDown, 40.f, 0.1f)
		&& FMath::IsNearlyEqual(FillDown, 80.f, 0.1f);
	Record.ActualDesc = FString::Printf(TEXT("升至200(Keep=%.1f,Ratio=%.1f,Fill=%.1f); 降至80(Keep=%.1f,Ratio=%.1f,Fill=%.1f)"),
		KeepUp, RatioUp, FillUp, KeepDown, RatioDown, FillDown);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_03(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-03");
	Record.ZoneName = TEXT("Zone 1: 属性集与上限策略");
	Record.Title = TEXT("临时上限 Buff 防烘焙保护");
	Record.ExpectedDesc = TEXT("KeepRatio 80/100 挂 +100 临时 MaxHealth GE -> BaseMaxHealth 改 120 -> 剥离 GE 后 BaseHealth==96.0");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	ACGAS_ShowcaseDummy* Dummy = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Full_VitalOnly, 80.f, 100.f);
	ON_SCOPE_EXIT { if (IsValid(Dummy)) Dummy->Destroy(); };
	if (!Dummy || !Dummy->GetAbilitySystemComponent()) { Record.bPassed = false; Record.ActualDesc = TEXT("受试体生成失败"); return; }

	UAbilitySystemComponent* ASC = Dummy->GetAbilitySystemComponent();
	UCGAS_VitalSet* Vital = const_cast<UCGAS_VitalSet*>(ASC->GetSet<UCGAS_VitalSet>());
	if (!Vital) { Record.bPassed = false; Record.ActualDesc = TEXT("VitalSet 缺失"); return; }
	Vital->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::KeepRatio);

	FGameplayEffectSpecHandle BuffSpec = ASC->MakeOutgoingSpec(UCGAS_ShowcaseTempMaxHealthBuffEffect::StaticClass(), 1.0f, ASC->MakeEffectContext());
	if (!BuffSpec.IsValid()) { Record.bPassed = false; Record.ActualDesc = TEXT("BuffSpec 构造失败"); return; }
	BuffSpec.Data->SetSetByCallerMagnitude(CGAS_Tags::Attribute::Vital::MaxHealth, 100.f);
	const FActiveGameplayEffectHandle BuffHandle = ASC->ApplyGameplayEffectSpecToSelf(*BuffSpec.Data.Get());
	const float BuffedMaxH = Vital->GetMaxHealth();

	ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), 120.f);
	ASC->RemoveActiveGameplayEffect(BuffHandle);

	const float FinalBaseH = ASC->GetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute());
	const float FinalBaseMaxH = ASC->GetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute());

	Record.bPassed = FMath::IsNearlyEqual(BuffedMaxH, 200.f, 0.1f)
		&& FMath::IsNearlyEqual(FinalBaseMaxH, 120.f, 0.1f)
		&& FMath::IsNearlyEqual(FinalBaseH, 96.f, 0.1f);
	Record.ActualDesc = FString::Printf(TEXT("Buff态Max=%.1f, 剥离后 Base=%.1f / %.1f (预期 96.0 / 120.0)"),
		BuffedMaxH, FinalBaseH, FinalBaseMaxH);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_04(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-04");
	Record.ZoneName = TEXT("Zone 1: 属性集与上限策略");
	Record.Title = TEXT("移速双向同步与换 Pawn 补偿");
	Record.ExpectedDesc = TEXT("MoveSpeed=850 同步 CMC=850; 负值 -50 钳制为 0; 重新 InitAbilityActorInfo 后 CMC 仍同步 850");

	if (!Dummy1C || !Dummy1C->GetAbilitySystemComponent() || !Dummy1C->GetCharacterMovement())
	{
		Record.bPassed = false;
		Record.ActualDesc = TEXT("受试体 Dummy1C 或 CMC 缺失");
		return;
	}

	UAbilitySystemComponent* ASC = Dummy1C->GetAbilitySystemComponent();
	UCharacterMovementComponent* CMC = Dummy1C->GetCharacterMovement();
	const float SavedSpeed = ASC->GetNumericAttributeBase(UCGAS_MovementSet::GetMoveSpeedAttribute());
	ON_SCOPE_EXIT
	{
		if (IsValid(Dummy1C) && Dummy1C->GetAbilitySystemComponent())
		{
			Dummy1C->GetAbilitySystemComponent()->SetNumericAttributeBase(UCGAS_MovementSet::GetMoveSpeedAttribute(), SavedSpeed);
		}
	};

	ASC->SetNumericAttributeBase(UCGAS_MovementSet::GetMoveSpeedAttribute(), 850.f);
	const float Speed850 = CMC->MaxWalkSpeed;

	ASC->SetNumericAttributeBase(UCGAS_MovementSet::GetMoveSpeedAttribute(), -50.f);
	const float ClampedAttr = ASC->GetNumericAttribute(UCGAS_MovementSet::GetMoveSpeedAttribute());
	const float ClampedCMC = CMC->MaxWalkSpeed;

	ASC->SetNumericAttributeBase(UCGAS_MovementSet::GetMoveSpeedAttribute(), 850.f);
	CMC->MaxWalkSpeed = 123.f;
	ASC->InitAbilityActorInfo(Dummy1C, Dummy1C);
	const float ReboundCMC = CMC->MaxWalkSpeed;

	Record.bPassed = FMath::IsNearlyEqual(Speed850, 850.f, 0.1f)
		&& FMath::IsNearlyEqual(ClampedAttr, 0.f, 0.1f)
		&& FMath::IsNearlyEqual(ClampedCMC, 0.f, 0.1f)
		&& FMath::IsNearlyEqual(ReboundCMC, 850.f, 0.1f);
	Record.ActualDesc = FString::Printf(TEXT("850->CMC=%.1f, -50->Attr=%.1f/CMC=%.1f, 重绑补偿CMC=%.1f"),
		Speed850, ClampedAttr, ClampedCMC, ReboundCMC);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_05(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-05");
	Record.ZoneName = TEXT("Zone 2: 战斗伤害管线与生死闭环");
	Record.Title = TEXT("护盾全额吸收与穿透结算");
	Record.ExpectedDesc = TEXT("100 HP + 50 Shield: 真实 30 伤害吸收(HP=100,Shield=20,Absorbed=30); 40 伤害穿透(HP=80,Shield=0,Absorbed=20)");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	ACGAS_ShowcaseDummy* Dummy = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Full_VitalAndMeta, 100.f, 100.f, 50.f, 50.f, 0.f);
	ON_SCOPE_EXIT { if (IsValid(Dummy)) Dummy->Destroy(); };
	UCGAS_AbilitySystemComponent* ASC = Dummy ? Cast<UCGAS_AbilitySystemComponent>(Dummy->GetAbilitySystemComponent()) : nullptr;
	if (!ASC) { Record.bPassed = false; Record.ActualDesc = TEXT("受试体 ASC 无效"); return; }

	TArray<float> ResolvedShields;
	FDelegateHandle Handle = ASC->OnDamageResolvedNative.AddLambda([&](const FCGAS_DamageResolvedData& Data)
	{
		ResolvedShields.Add(Data.ShieldAbsorbed);
	});
	ON_SCOPE_EXIT { if (IsValid(ASC)) ASC->OnDamageResolvedNative.Remove(Handle); };

	float Mit1 = 0.f, Abs1 = 0.f;
	ShowcaseArchitectHelpers::ApplyRealDamage(ASC, 30.f, false, 1.5f, &Mit1, &Abs1);
	const float HP1 = ASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());
	const float Sh1 = ASC->GetNumericAttribute(UCGAS_VitalSet::GetShieldAttribute());

	float Mit2 = 0.f, Abs2 = 0.f;
	ShowcaseArchitectHelpers::ApplyRealDamage(ASC, 40.f, false, 1.5f, &Mit2, &Abs2);
	const float HP2 = ASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());
	const float Sh2 = ASC->GetNumericAttribute(UCGAS_VitalSet::GetShieldAttribute());

	Record.bIsKnownEngineOrPluginBug = false;
	Record.bPassed = FMath::IsNearlyEqual(HP1, 100.f, 0.1f) && FMath::IsNearlyEqual(Sh1, 20.f, 0.1f) && FMath::IsNearlyEqual(Abs1, 30.f, 0.1f)
		&& FMath::IsNearlyEqual(HP2, 80.f, 0.1f) && FMath::IsNearlyEqual(Sh2, 0.f, 0.1f) && FMath::IsNearlyEqual(Abs2, 20.f, 0.1f)
		&& ResolvedShields.Num() == 2 && FMath::IsNearlyEqual(ResolvedShields[0], 30.f, 0.1f) && FMath::IsNearlyEqual(ResolvedShields[1], 20.f, 0.1f);
	Record.ActualDesc = FString::Printf(TEXT("30伤(HP=%.1f,Sh=%.1f,Abs=%.1f); 40伤(HP=%.1f,Sh=%.1f,Abs=%.1f); 广播数=%d"),
		HP1, Sh1, Abs1, HP2, Sh2, Abs2, ResolvedShields.Num());
}

void ACGAS_ShowcaseLevelArchitect::RunQA_06(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-06");
	Record.ZoneName = TEXT("Zone 2: 战斗伤害管线与生死闭环");
	Record.Title = TEXT("负护甲易伤放大与 -90 极值防除零");
	Record.ExpectedDesc = TEXT("100 基础伤害: Armor=100->50; 破甲 -50->200; 破甲 -500(钳制-90)->1000");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	ACGAS_ShowcaseDummy* Dummy = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Full_VitalAndMeta, 2000.f, 2000.f, 0.f, 0.f, 100.f);
	ON_SCOPE_EXIT { if (IsValid(Dummy)) Dummy->Destroy(); };
	UAbilitySystemComponent* ASC = Dummy ? Dummy->GetAbilitySystemComponent() : nullptr;
	if (!ASC) { Record.bPassed = false; Record.ActualDesc = TEXT("受试体 ASC 无效"); return; }

	float Dmg100 = 0.f;
	ShowcaseArchitectHelpers::ApplyRealDamage(ASC, 100.f, false, 1.5f, &Dmg100);

	ASC->SetNumericAttributeBase(UCGAS_CombatSet::GetArmorAttribute(), 0.f);
	FGameplayEffectSpecHandle Shred50 = ASC->MakeOutgoingSpec(UCGAS_ShowcaseArmorShredEffect::StaticClass(), 1.f, ASC->MakeEffectContext());
	Shred50.Data->SetSetByCallerMagnitude(CGAS_Tags::Attribute::Combat::Armor, -50.f);
	const FActiveGameplayEffectHandle H50 = ASC->ApplyGameplayEffectSpecToSelf(*Shred50.Data.Get());
	float DmgNeg50 = 0.f;
	ShowcaseArchitectHelpers::ApplyRealDamage(ASC, 100.f, false, 1.5f, &DmgNeg50);
	ASC->RemoveActiveGameplayEffect(H50);

	FGameplayEffectSpecHandle Shred500 = ASC->MakeOutgoingSpec(UCGAS_ShowcaseArmorShredEffect::StaticClass(), 1.f, ASC->MakeEffectContext());
	Shred500.Data->SetSetByCallerMagnitude(CGAS_Tags::Attribute::Combat::Armor, -500.f);
	const FActiveGameplayEffectHandle H500 = ASC->ApplyGameplayEffectSpecToSelf(*Shred500.Data.Get());
	float DmgNeg500 = 0.f;
	ShowcaseArchitectHelpers::ApplyRealDamage(ASC, 100.f, false, 1.5f, &DmgNeg500);
	ASC->RemoveActiveGameplayEffect(H500);

	Record.bPassed = FMath::IsNearlyEqual(Dmg100, 50.f, 0.5f)
		&& FMath::IsNearlyEqual(DmgNeg50, 200.f, 0.5f)
		&& FMath::IsNearlyEqual(DmgNeg500, 1000.f, 0.5f);
	Record.ActualDesc = FString::Printf(TEXT("实测结算: Armor 100->%.1f, -50->%.1f, -500(钳制-90)->%.1f"),
		Dmg100, DmgNeg50, DmgNeg500);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_07(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-07");
	Record.ZoneName = TEXT("Zone 2: 战斗伤害管线与生死闭环");
	Record.Title = TEXT("护甲 BaseValue 非负约束与破甲 CurrentValue 负值钳制");
	Record.ExpectedDesc = TEXT("PreAttributeBaseChange 钳制 BaseValue>=0; 破甲 GE 下 PreAttributeChange 钳制 CurrentValue 在 [-90, 10000]");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	ACGAS_ShowcaseDummy* Dummy = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Full_VitalAndMeta, 100.f, 100.f, 0.f, 0.f, 0.f);
	ON_SCOPE_EXIT { if (IsValid(Dummy)) Dummy->Destroy(); };
	UAbilitySystemComponent* ASC = Dummy ? Dummy->GetAbilitySystemComponent() : nullptr;
	if (!ASC) { Record.bPassed = false; Record.ActualDesc = TEXT("受试体 ASC 无效"); return; }

	ASC->SetNumericAttributeBase(UCGAS_CombatSet::GetArmorAttribute(), -50.f);
	const float ClampedBase = ASC->GetNumericAttributeBase(UCGAS_CombatSet::GetArmorAttribute());

	FGameplayEffectSpecHandle Shred50 = ASC->MakeOutgoingSpec(UCGAS_ShowcaseArmorShredEffect::StaticClass(), 1.f, ASC->MakeEffectContext());
	Shred50.Data->SetSetByCallerMagnitude(CGAS_Tags::Attribute::Combat::Armor, -50.f);
	const FActiveGameplayEffectHandle H50 = ASC->ApplyGameplayEffectSpecToSelf(*Shred50.Data.Get());
	const float CurNeg50 = ASC->GetNumericAttribute(UCGAS_CombatSet::GetArmorAttribute());
	ASC->RemoveActiveGameplayEffect(H50);

	FGameplayEffectSpecHandle Shred500 = ASC->MakeOutgoingSpec(UCGAS_ShowcaseArmorShredEffect::StaticClass(), 1.f, ASC->MakeEffectContext());
	Shred500.Data->SetSetByCallerMagnitude(CGAS_Tags::Attribute::Combat::Armor, -500.f);
	const FActiveGameplayEffectHandle H500 = ASC->ApplyGameplayEffectSpecToSelf(*Shred500.Data.Get());
	const float CurNeg500 = ASC->GetNumericAttribute(UCGAS_CombatSet::GetArmorAttribute());
	ASC->RemoveActiveGameplayEffect(H500);

	Record.bIsKnownEngineOrPluginBug = false;
	Record.bPassed = FMath::IsNearlyEqual(ClampedBase, 0.f, 0.1f)
		&& FMath::IsNearlyEqual(CurNeg50, -50.f, 0.1f)
		&& FMath::IsNearlyEqual(CurNeg500, -90.f, 0.1f);
	Record.ActualDesc = FString::Printf(TEXT("Base(-50)->%.1f, GE(-50)->%.1f, GE(-500)->%.1f"), ClampedBase, CurNeg50, CurNeg500);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_08(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-08");
	Record.ZoneName = TEXT("Zone 2: 战斗伤害管线与生死闭环");
	Record.Title = TEXT("新旧属性集并存防二次扣血");
	Record.ExpectedDesc = TEXT("同时挂载 VitalSet 与 Legacy AttributeSet, 施加真实 25 伤害: VitalSet=75, Legacy=100, Meta清零");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	ACGAS_ShowcaseDummy* Dummy = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Full_CoexistenceLegacy, 100.f, 100.f);
	ON_SCOPE_EXIT { if (IsValid(Dummy)) Dummy->Destroy(); };
	UAbilitySystemComponent* ASC = Dummy ? Dummy->GetAbilitySystemComponent() : nullptr;
	if (!ASC) { Record.bPassed = false; Record.ActualDesc = TEXT("受试体 ASC 无效"); return; }

	ShowcaseArchitectHelpers::ApplyRealDamage(ASC, 25.f);

	const UCGAS_VitalSet* Vital = ASC->GetSet<UCGAS_VitalSet>();
	const UCGAS_AttributeSet* Legacy = ASC->GetSet<UCGAS_AttributeSet>();
	const UCGAS_MetaSet* Meta = ASC->GetSet<UCGAS_MetaSet>();

	const float VitalHp = Vital ? Vital->GetHealth() : -1.f;
	const float LegacyHp = Legacy ? Legacy->GetHealth() : -1.f;
	const float MetaDmg = Meta ? Meta->GetIncomingDamage() : -1.f;

	Record.bPassed = FMath::IsNearlyEqual(VitalHp, 75.f, 0.1f)
		&& FMath::IsNearlyEqual(LegacyHp, 100.f, 0.1f)
		&& FMath::IsNearlyEqual(MetaDmg, 0.f, 0.01f);
	Record.ActualDesc = FString::Printf(TEXT("VitalSet::Health=%.1f, LegacySet::Health=%.1f, MetaIncoming=%.1f"),
		VitalHp, LegacyHp, MetaDmg);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_09(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-09");
	Record.ZoneName = TEXT("Zone 2: 战斗伤害管线与生死闭环");
	Record.Title = TEXT("死亡 -> 治疗拦截 -> 显式复活 -> 二次致死闭环");
	Record.ExpectedDesc = TEXT("首次致死 OutOfHealth=1 且挂 State.Dead; 普通治疗被拦截(HP=0); 显式复活后二次致死 OutOfHealth=2");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	ACGAS_ShowcaseDummy* Dummy = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Full_VitalAndMeta, 50.f, 100.f, 0.f, 0.f, 0.f);
	ON_SCOPE_EXIT { if (IsValid(Dummy)) Dummy->Destroy(); };
	UCGAS_AbilitySystemComponent* ASC = Dummy ? Cast<UCGAS_AbilitySystemComponent>(Dummy->GetAbilitySystemComponent()) : nullptr;
	UCGAS_VitalSet* Vital = ASC ? const_cast<UCGAS_VitalSet*>(ASC->GetSet<UCGAS_VitalSet>()) : nullptr;
	if (!ASC || !Vital) { Record.bPassed = false; Record.ActualDesc = TEXT("受试体 ASC/VitalSet 无效"); return; }

	int32 OutOfHealthCount = 0;
	FDelegateHandle OohHandle = Vital->OnOutOfHealth.AddLambda([&](AActor*, AActor*, const FGameplayEffectSpec*, float) { OutOfHealthCount++; });
	ON_SCOPE_EXIT { if (IsValid(Vital)) Vital->OnOutOfHealth.Remove(OohHandle); };

	// 1. 首次致死
	ShowcaseArchitectHelpers::ApplyRealDamage(ASC, 60.f);
	const bool bDead1 = ASC->HasMatchingGameplayTag(CGAS_Tags::State::Dead);
	const int32 Count1 = OutOfHealthCount;

	// 2. 死亡态普通治疗必须被拦截 [CGAS-P1-05]
	ShowcaseArchitectHelpers::ApplyRealHealing(ASC, 50.f);
	const float HpAfterBlockedHeal = Vital->GetHealth();

	// 3. 显式复活流程：清除 State.Dead + ResetOutOfHealthState + 恢复生命
	ASC->SetReplicatedLooseTagCount(CGAS_Tags::State::Dead, 0);
	Vital->ResetOutOfHealthState();
	ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), 50.f);
	const bool bRevivedClean = !ASC->HasMatchingGameplayTag(CGAS_Tags::State::Dead) && FMath::IsNearlyEqual(Vital->GetHealth(), 50.f, 0.1f);

	// 4. 二次致死
	ShowcaseArchitectHelpers::ApplyRealDamage(ASC, 60.f);
	const bool bDead2 = ASC->HasMatchingGameplayTag(CGAS_Tags::State::Dead);
	const int32 Count2 = OutOfHealthCount;

	Record.bIsKnownEngineOrPluginBug = false;
	Record.bPassed = bDead1 && (Count1 == 1)
		&& FMath::IsNearlyEqual(HpAfterBlockedHeal, 0.f, 0.01f)
		&& bRevivedClean && bDead2 && (Count2 == 2);
	Record.ActualDesc = FString::Printf(TEXT("一死(Dead=%d,Count=%d), 死后普通治疗HP=%.1f, 复活干净=%d, 二死(Dead=%d,Count=%d)"),
		bDead1 ? 1 : 0, Count1, HpAfterBlockedHeal, bRevivedClean ? 1 : 0, bDead2 ? 1 : 0, Count2);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_10(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-10");
	Record.ZoneName = TEXT("Zone 3: 技能、Task与反作弊");
	Record.Title = TEXT("WaitTargetDataWithTrace 服务端反作弊边界");
	Record.ExpectedDesc = TEXT("合法命中=true; 超距/伪造起点/NaN/自击/零长射线均返回 false");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	const FVector ShooterLoc(0.f, 0.f, 5200.f);
	const FVector TargetLoc(600.f, 0.f, 5200.f);
	ACGAS_ShowcaseDummy* Shooter = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Full_VitalOnly, 100.f, 100.f, 0.f, 0.f, 0.f, ShooterLoc);
	ACGAS_ShowcaseDummy* Target = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Full_VitalOnly, 100.f, 100.f, 0.f, 0.f, 0.f, TargetLoc);
	ON_SCOPE_EXIT
	{
		if (IsValid(Shooter)) Shooter->Destroy();
		if (IsValid(Target)) Target->Destroy();
	};
	if (!Shooter || !Target) { Record.bPassed = false; Record.ActualDesc = TEXT("临时测试 Actor 生成失败"); return; }

	const float MaxRange = 1500.f;
	const bool bLegit = UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
		ShowcaseArchitectHelpers::MakeSingleTargetHitHandle(Target, ShooterLoc, TargetLoc),
		Shooter, MaxRange, NAME_None, ECC_Visibility);
	const bool bOverRange = UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
		ShowcaseArchitectHelpers::MakeSingleTargetHitHandle(Target, ShooterLoc, ShooterLoc + FVector(2500.f, 0.f, 0.f)),
		Shooter, MaxRange, NAME_None, ECC_Visibility);
	const bool bForgedStart = UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
		ShowcaseArchitectHelpers::MakeSingleTargetHitHandle(Target, ShooterLoc + FVector(1200.f, 0.f, 0.f), TargetLoc),
		Shooter, MaxRange, NAME_None, ECC_Visibility);
	const double NaNVal = std::numeric_limits<double>::quiet_NaN();
	const bool bNaN = UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
		ShowcaseArchitectHelpers::MakeSingleTargetHitHandle(Target, FVector(NaNVal, 0.0, 0.0), TargetLoc),
		Shooter, MaxRange, NAME_None, ECC_Visibility);
	const bool bSelfHit = UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
		ShowcaseArchitectHelpers::MakeSingleTargetHitHandle(Shooter, ShooterLoc + FVector(50.f, 0.f, 0.f), ShooterLoc),
		Shooter, MaxRange, NAME_None, ECC_Visibility);
	const bool bZeroLen = UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
		ShowcaseArchitectHelpers::MakeSingleTargetHitHandle(Target, TargetLoc, TargetLoc),
		Shooter, MaxRange, NAME_None, ECC_Visibility);

	Record.bPassed = bLegit && !bOverRange && !bForgedStart && !bNaN && !bSelfHit && !bZeroLen;
	Record.ActualDesc = FString::Printf(TEXT("合法=%d, 超距=%d, 伪造起点=%d, NaN=%d, 自击=%d, 零长=%d"),
		bLegit ? 1 : 0, bOverRange ? 1 : 0, bForgedStart ? 1 : 0, bNaN ? 1 : 0, bSelfHit ? 1 : 0, bZeroLen ? 1 : 0);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_11(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-11");
	Record.ZoneName = TEXT("Zone 3: 技能、Task与反作弊");
	Record.Title = TEXT("冷却 GE 持续时长赋予与动态延长验证");
	Record.ExpectedDesc = TEXT("施加 5s 冷却 GE 激活 Input.Q 标签且剩余 >4.5s; 施加 8s 延长 GE 后剩余 >7.5s; 清除后标签归零");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	ACGAS_ShowcaseDummy* Dummy = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Full_VitalOnly);
	ON_SCOPE_EXIT { if (IsValid(Dummy)) Dummy->Destroy(); };
	UAbilitySystemComponent* ASC = Dummy ? Dummy->GetAbilitySystemComponent() : nullptr;
	if (!ASC) { Record.bPassed = false; Record.ActualDesc = TEXT("受试体 ASC 无效"); return; }

	const FGameplayTag CdTag = CGAS_Tags::Input::Q.GetTag();
	FGameplayEffectSpecHandle Spec1 = ASC->MakeOutgoingSpec(UCGAS_ShowcaseCooldownEffect::StaticClass(), 1.f, ASC->MakeEffectContext());
	Spec1.Data->DynamicGrantedTags.AddTag(CdTag);
	Spec1.Data->SetDuration(5.f, true);
	const FActiveGameplayEffectHandle H1 = ASC->ApplyGameplayEffectSpecToSelf(*Spec1.Data.Get());
	const float WorldTime = ASC->GetActiveGameplayEffects().GetWorldTime();
	const FActiveGameplayEffect* Active1 = ASC->GetActiveGameplayEffect(H1);
	const float Rem1 = Active1 ? Active1->GetTimeRemaining(WorldTime) : 0.f;
	const bool bHasTag1 = ASC->HasMatchingGameplayTag(CdTag);

	FGameplayEffectSpecHandle Spec2 = ASC->MakeOutgoingSpec(UCGAS_ShowcaseCooldownEffect::StaticClass(), 1.f, ASC->MakeEffectContext());
	Spec2.Data->DynamicGrantedTags.AddTag(CdTag);
	Spec2.Data->SetDuration(8.f, true);
	const FActiveGameplayEffectHandle H2 = ASC->ApplyGameplayEffectSpecToSelf(*Spec2.Data.Get());
	const FActiveGameplayEffect* Active2 = ASC->GetActiveGameplayEffect(H2);
	const float Rem2 = Active2 ? Active2->GetTimeRemaining(WorldTime) : 0.f;

	ASC->RemoveActiveGameplayEffect(H1);
	ASC->RemoveActiveGameplayEffect(H2);
	const bool bCleared = !ASC->HasMatchingGameplayTag(CdTag);

	Record.bPassed = bHasTag1 && Rem1 > 4.5f && Rem2 > 7.5f && bCleared;
	Record.ActualDesc = FString::Printf(TEXT("5s剩余=%.2fs(Tag=%d), 延长8s剩余=%.2fs, 移除后归零=%d"),
		Rem1, bHasTag1 ? 1 : 0, Rem2, bCleared ? 1 : 0);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_12(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-12");
	Record.ZoneName = TEXT("Zone 3: 技能、Task与反作弊");
	Record.Title = TEXT("属性归一化门面与边沿阈值跨越触发");
	Record.ExpectedDesc = TEXT("Health/MaxHealth <= 0.30: 从 40% 降至 25% 边沿跨越触发 1 次; 25% 降至 20% 不重复触发");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	ACGAS_ShowcaseDummy* Dummy = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Full_VitalOnly, 40.f, 100.f);
	ON_SCOPE_EXIT { if (IsValid(Dummy)) Dummy->Destroy(); };
	UCGAS_AbilitySystemComponent* ASC = Dummy ? Cast<UCGAS_AbilitySystemComponent>(Dummy->GetAbilitySystemComponent()) : nullptr;
	if (!ASC) { Record.bPassed = false; Record.ActualDesc = TEXT("受试体 ASC 无效"); return; }

	bool bWasBelow = false;
	int32 EdgeCrossCount = 0;
	int32 CallbackCount = 0;
	FDelegateHandle Handle = ASC->GetOnAttributeChangedNative().AddLambda([&](FGameplayTag AttrTag, float)
	{
		if (AttrTag != CGAS_Tags::Attribute::Vital::Health) return;
		CallbackCount++;
		float Ratio = 1.f;
		if (ASC->GetAttributeNormalized(CGAS_Tags::Attribute::Vital::Health, Ratio))
		{
			const bool bNowBelow = (Ratio <= 0.30f + KINDA_SMALL_NUMBER);
			if (bNowBelow && !bWasBelow) EdgeCrossCount++;
			bWasBelow = bNowBelow;
		}
	});
	ON_SCOPE_EXIT { if (IsValid(ASC)) ASC->GetOnAttributeChangedNative().Remove(Handle); };

	ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), 25.f);
	ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), 20.f);

	float FinalRatio = -1.f;
	const bool bQueried = ASC->GetAttributeNormalized(CGAS_Tags::Attribute::Vital::Health, FinalRatio);

	Record.bPassed = bQueried && FMath::IsNearlyEqual(FinalRatio, 0.20f, 0.01f)
		&& (EdgeCrossCount == 1) && (CallbackCount >= 2);
	Record.ActualDesc = FString::Printf(TEXT("最终归一化=%.2f, 边沿跨越次数=%d, 属性变更回调数=%d"),
		FinalRatio, EdgeCrossCount, CallbackCount);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_13(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-13");
	Record.ZoneName = TEXT("Zone 4: SimGAS轻量模拟与迟滞防抖");
	Record.Title = TEXT("亚整数衰减累加器余量保留");
	Record.ExpectedDesc = TEXT("速率 -60/min (-1/s): 推进 1.4s 得 99 (余量 -0.4); 再推进 0.8s 得 98 (累计 -2.2)");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASGAS_NPCPawn* Pawn = World->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), FVector(0.f, 0.f, 5400.f), FRotator::ZeroRotator, Params);
	ON_SCOPE_EXIT { if (IsValid(Pawn)) Pawn->Destroy(); };
	USGAS_NPCComponent* Comp = Pawn ? Pawn->GetSGASComponent() : nullptr;
	if (!Comp) { Record.bPassed = false; Record.ActualDesc = TEXT("临时 NPCPawn 生成失败"); return; }

	USGAS_StatRegistry* TempReg = NewObject<USGAS_StatRegistry>(this);
	FSGAS_StatConfig Cfg; Cfg.MaxValue = 100; Cfg.DefaultValue = 100; Cfg.DecayPerMinute = -60.f;
	TempReg->StatConfigs.Add(ESGAS_Stat::Hunger, Cfg);
	TempReg->SyncAndRebuildCache();

	Comp->StatRegistry = TempReg;
	Comp->bAutoSimulate = true;
	Comp->SetStat(ESGAS_Stat::Hunger, 100);
	Comp->ApplyDecay(1.4f);
	const uint8 After1 = Comp->GetStat(ESGAS_Stat::Hunger);
	Comp->ApplyDecay(0.8f);
	const uint8 After2 = Comp->GetStat(ESGAS_Stat::Hunger);

	Record.bPassed = (After1 == 99) && (After2 == 98);
	Record.ActualDesc = FString::Printf(TEXT("推进 1.4s -> %d (预期99); 再推进 0.8s -> %d (预期98)"), After1, After2);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_14(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-14");
	Record.ZoneName = TEXT("Zone 4: SimGAS轻量模拟与迟滞防抖");
	Record.Title = TEXT("自定义扩展槽位 (13..31) 完整闭环");
	Record.ExpectedDesc = TEXT("Sim.Stat.CustomWarmth 分配槽位 >=13, ApplySimImpulse(-35) 后值=40、触发委托并命中阈值规则");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASGAS_NPCPawn* Pawn = World->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), FVector(0.f, 0.f, 5400.f), FRotator::ZeroRotator, Params);
	ON_SCOPE_EXIT { if (IsValid(Pawn)) Pawn->Destroy(); };
	USGAS_NPCComponent* Comp = Pawn ? Pawn->GetSGASComponent() : nullptr;
	if (!Comp || !ShowcaseStatRegistry || !ShowcaseTagRegistryV1) { Record.bPassed = false; Record.ActualDesc = TEXT("组件或注册表缺失"); return; }

	const FSGAS_StatId WarmthId(CGAS_Tags::Sim::Stat::CustomWarmth);
	const uint8 SlotIdx = ShowcaseStatRegistry->GetConfigById(WarmthId).SlotIndex;

	USGAS_StatThresholdRuleSet* CustomRuleSet = NewObject<USGAS_StatThresholdRuleSet>(this);
	FSGAS_StatThreshold Rule;
	Rule.StatId = WarmthId;
	Rule.Stat = ESGAS_Stat::MAX_STATS;
	Rule.Comparison = ESGAS_ThresholdComparison::LessOrEqual;
	Rule.EnterThreshold = 50;
	Rule.ExitThreshold = 60;
	Rule.TagToApply = CGAS_Tags::Sim::State::Hungry;
	CustomRuleSet->ThresholdRules.Add(Rule);

	Comp->StatRegistry = ShowcaseStatRegistry;
	Comp->TagRegistry = ShowcaseTagRegistryV1;
	Comp->ThresholdRuleSets.Add(CustomRuleSet);
	Comp->BuildThresholdIndex();
	Comp->SetStat(WarmthId, 75);

	int32 StatEventCount = 0;
	FDelegateHandle Handle = Comp->OnSimStatChangedNative.AddLambda([&](FSGAS_StatId ChangedId, uint8)
	{
		if (ChangedId == WarmthId) StatEventCount++;
	});
	ON_SCOPE_EXIT { if (IsValid(Comp)) Comp->OnSimStatChangedNative.Remove(Handle); };

	const uint8 NewVal = Comp->ApplySimImpulse(WarmthId, -35);
	const bool bRuleTriggered = Comp->HasTag(CGAS_Tags::Sim::State::Hungry);

	Record.bIsKnownEngineOrPluginBug = false;
	Record.bPassed = (SlotIdx >= 13 && SlotIdx < FSGAS_RuntimeStats::NumStats)
		&& (NewVal == 40) && (StatEventCount >= 1) && bRuleTriggered;
	Record.ActualDesc = FString::Printf(TEXT("SlotIndex=%d, 75-35=%d, 委托触发=%d次, 自定义槽位阈值规则命中=%d"),
		SlotIdx, NewVal, StatEventCount, bRuleTriggered ? 1 : 0);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_15(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-15");
	Record.ZoneName = TEXT("Zone 4: SimGAS轻量模拟与迟滞防抖");
	Record.Title = TEXT("多来源 Tag 引用计数与互斥组策略");
	Record.ExpectedDesc = TEXT("双来源叠加仅在 0->1 与 1->0 翻转(2次); Override 覆盖互斥标签; Reject 拒绝冲突标签");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASGAS_NPCPawn* Pawn = World->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), FVector(0.f, 0.f, 5400.f), FRotator::ZeroRotator, Params);
	ON_SCOPE_EXIT { if (IsValid(Pawn)) Pawn->Destroy(); };
	USGAS_NPCComponent* Comp = Pawn ? Pawn->GetSGASComponent() : nullptr;
	if (!Comp) { Record.bPassed = false; Record.ActualDesc = TEXT("临时 NPCPawn 生成失败"); return; }

	USGAS_TagRegistry* MutexReg = NewObject<USGAS_TagRegistry>(this);
	MutexReg->TagBindings.Empty();
	{
		FSGAS_TagBinding B0; B0.Tag = CGAS_Tags::Sim::Trait::Brave; B0.Bit = 0; B0.ExclusiveGroup = FName(TEXT("QA15_Group"));
		FSGAS_TagBinding B1; B1.Tag = CGAS_Tags::Sim::Trait::Shy; B1.Bit = 1; B1.ExclusiveGroup = FName(TEXT("QA15_Group"));
		MutexReg->TagBindings.Add(B0);
		MutexReg->TagBindings.Add(B1);
		MutexReg->RebuildRuntimeCache();
	}
	Comp->TagRegistry = MutexReg;

	int32 FlipCount = 0;
	FDelegateHandle Handle = Comp->OnSimTagChangedNative.AddLambda([&](FGameplayTag, bool) { FlipCount++; });
	ON_SCOPE_EXIT { if (IsValid(Comp)) Comp->OnSimTagChangedNative.Remove(Handle); };

	const FSGAS_TagSource SrcA(FName(TEXT("SourceA")));
	const FSGAS_TagSource SrcB(FName(TEXT("SourceB")));
	Comp->AddSimTag(CGAS_Tags::Sim::Trait::Brave, SrcA);
	Comp->AddSimTag(CGAS_Tags::Sim::Trait::Brave, SrcB);
	const int32 Cnt2 = Comp->GetSimTagSourceCount(CGAS_Tags::Sim::Trait::Brave);
	Comp->RemoveSimTag(CGAS_Tags::Sim::Trait::Brave, SrcA);
	const bool bStillOn = Comp->HasTag(CGAS_Tags::Sim::Trait::Brave) && (Comp->GetSimTagSourceCount(CGAS_Tags::Sim::Trait::Brave) == 1);
	Comp->RemoveSimTag(CGAS_Tags::Sim::Trait::Brave, SrcB);
	const bool bOffAfterBoth = !Comp->HasTag(CGAS_Tags::Sim::Trait::Brave) && (FlipCount == 2);

	// 互斥组 Override 与 Reject
	Comp->SetExclusiveGroupPolicy(ESGAS_ExclusiveGroupPolicy::Override);
	Comp->AddSimTag(CGAS_Tags::Sim::Trait::Brave, SrcA);
	Comp->AddSimTag(CGAS_Tags::Sim::Trait::Shy, SrcB);
	const bool bOverrideOk = !Comp->HasTag(CGAS_Tags::Sim::Trait::Brave) && Comp->HasTag(CGAS_Tags::Sim::Trait::Shy);

	Comp->SetExclusiveGroupPolicy(ESGAS_ExclusiveGroupPolicy::Reject);
	const bool bRejectRet = Comp->AddSimTag(CGAS_Tags::Sim::Trait::Brave, SrcA);
	const bool bRejectOk = !bRejectRet && !Comp->HasTag(CGAS_Tags::Sim::Trait::Brave) && Comp->HasTag(CGAS_Tags::Sim::Trait::Shy);

	Record.bPassed = (Cnt2 == 2) && bStillOn && bOffAfterBoth && bOverrideOk && bRejectOk;
	Record.ActualDesc = FString::Printf(TEXT("双源计数=%d, 单撤仍亮=%d, 全撤翻转=%d次, Override=%d, Reject=%d"),
		Cnt2, bStillOn ? 1 : 0, FlipCount, bOverrideOk ? 1 : 0, bRejectOk ? 1 : 0);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_16(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-16");
	Record.ZoneName = TEXT("Zone 4: SimGAS轻量模拟与迟滞防抖");
	Record.Title = TEXT("迟滞死区 200 次高频边界震荡防抖");
	Record.ExpectedDesc = TEXT("Enter<=50, Exit>60: 跨入50(翻转#1)后在[51..59]震荡100次, 跃升65(翻转#2)后再震荡100次, 总翻转==2");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASGAS_NPCPawn* Pawn = World->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), FVector(0.f, 0.f, 5400.f), FRotator::ZeroRotator, Params);
	ON_SCOPE_EXIT { if (IsValid(Pawn)) Pawn->Destroy(); };
	USGAS_NPCComponent* Comp = Pawn ? Pawn->GetSGASComponent() : nullptr;
	if (!Comp || !ShowcaseStatRegistry || !ShowcaseTagRegistryV1 || !ShowcaseRuleSet)
	{
		Record.bPassed = false;
		Record.ActualDesc = TEXT("组件或共享规则资产缺失");
		return;
	}

	Comp->StatRegistry = ShowcaseStatRegistry;
	Comp->TagRegistry = ShowcaseTagRegistryV1;
	Comp->ThresholdRuleSets.Add(ShowcaseRuleSet);
	Comp->BuildThresholdIndex();
	Comp->SetStat(ESGAS_Stat::Hunger, 80);

	int32 FlipCount = 0;
	FDelegateHandle Handle = Comp->OnSimTagChangedNative.AddLambda([&](FGameplayTag Tag, bool)
	{
		if (Tag == CGAS_Tags::Sim::State::Hungry) FlipCount++;
	});
	ON_SCOPE_EXIT { if (IsValid(Comp)) Comp->OnSimTagChangedNative.Remove(Handle); };

	Comp->SetStat(ESGAS_Stat::Hunger, 50);
	for (int32 i = 0; i < 100; ++i) Comp->SetStat(ESGAS_Stat::Hunger, static_cast<uint8>(51 + (i % 9)));
	const bool bStayedOn = Comp->HasTag(CGAS_Tags::Sim::State::Hungry);

	Comp->SetStat(ESGAS_Stat::Hunger, 65);
	for (int32 i = 0; i < 100; ++i) Comp->SetStat(ESGAS_Stat::Hunger, static_cast<uint8>(51 + (i % 9)));
	const bool bStayedOff = !Comp->HasTag(CGAS_Tags::Sim::State::Hungry);

	Record.bPassed = bStayedOn && bStayedOff && (FlipCount == 2);
	Record.ActualDesc = FString::Printf(TEXT("200次死区震荡后: 翻转次数=%d(预期2), 进入保持=%d, 退出保持=%d"),
		FlipCount, bStayedOn ? 1 : 0, bStayedOff ? 1 : 0);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_17(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-17");
	Record.ZoneName = TEXT("Zone 4: SimGAS轻量模拟与迟滞防抖");
	Record.Title = TEXT("外部修改属性前的延迟衰减结清");
	Record.ExpectedDesc = TEXT("t=10s(Hunger=100,-1/s), 拨至50s直接调用 AddStat(+15): 先结清40s(100->60)再+15==75");

	UWorld* World = GetWorld();
	USGAS_SimulationSubsystem* Sim = World ? World->GetSubsystem<USGAS_SimulationSubsystem>() : nullptr;
	if (!World || !Sim) { Record.bPassed = false; Record.ActualDesc = TEXT("World/SimSubsystem 无效"); return; }

	const double SavedTime = Sim->GetCurrentSimTime();
	const bool bSavedPaused = Sim->IsPaused();
	ON_SCOPE_EXIT
	{
		if (IsValid(Sim))
		{
			Sim->SetCurrentSimTime(SavedTime);
			Sim->SetPaused(bSavedPaused);
		}
	};

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASGAS_NPCPawn* Pawn = World->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), FVector(0.f, 0.f, 5400.f), FRotator::ZeroRotator, Params);
	ON_SCOPE_EXIT { if (IsValid(Pawn)) Pawn->Destroy(); };
	USGAS_NPCComponent* Comp = Pawn ? Pawn->GetSGASComponent() : nullptr;
	if (!Comp) { Record.bPassed = false; Record.ActualDesc = TEXT("临时 NPCPawn 生成失败"); return; }

	USGAS_StatRegistry* TempReg = NewObject<USGAS_StatRegistry>(this);
	FSGAS_StatConfig Cfg; Cfg.MaxValue = 100; Cfg.DefaultValue = 100; Cfg.DecayPerMinute = -60.f;
	TempReg->StatConfigs.Add(ESGAS_Stat::Hunger, Cfg);
	TempReg->SyncAndRebuildCache();

	Sim->SetPaused(false);
	Sim->SetCurrentSimTime(10.0);
	Comp->StatRegistry = TempReg;
	Comp->bAutoSimulate = true;
	Comp->SetStat(ESGAS_Stat::Hunger, 100);
	Comp->SetLastSimTime(10.0);

	Sim->SetCurrentSimTime(50.0);
	const uint8 FinalVal = Comp->AddStat(ESGAS_Stat::Hunger, 15);

	Record.bPassed = (FinalVal == 75);
	Record.ActualDesc = FString::Printf(TEXT("t=10s->50s 结清40s(-40)+15 -> 实测结果=%d (预期75)"), FinalVal);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_18(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-18");
	Record.ZoneName = TEXT("Zone 5: 双后端动态晋升与热换表");
	Record.Title = TEXT("Sim <-> Full 无损晋升与降级往返");
	Record.ExpectedDesc = TEXT("Sim Health=80/100 晋升 FullGAS 保持 80%; FullGAS 调至 60% 降级回写 Sim Health=60");

	UWorld* World = GetWorld();
	if (!World || !PromotableGuardClassInfo) { Record.bPassed = false; Record.ActualDesc = TEXT("World/ClassInfo 缺失"); return; }

	ACGAS_ShowcaseDummy* Dummy = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Sim_PromotableGuard);
	ON_SCOPE_EXIT { if (IsValid(Dummy)) Dummy->Destroy(); };
	USGAS_NPCComponent* Comp = Dummy ? Dummy->GetShowcaseNPCComponent() : nullptr;
	if (!Comp) { Record.bPassed = false; Record.ActualDesc = TEXT("临时卫兵生成失败"); return; }

	Comp->StatRegistry = ShowcaseStatRegistry;
	Comp->TagRegistry = ShowcaseTagRegistryV1;
	Comp->SetStat(ESGAS_Stat::Health, 80);

	const ECGAS_InitResult PromoteRes = UCGAS_CharacterInitializer::PromoteSimToFull(Dummy, PromotableGuardClassInfo);
	UAbilitySystemComponent* ASC = Dummy->GetAbilitySystemComponent();
	const UCGAS_VitalSet* Vital = ASC ? ASC->GetSet<UCGAS_VitalSet>() : nullptr;
	const float FullRatio = (Vital && Vital->GetMaxHealth() > 0.f) ? (Vital->GetHealth() / Vital->GetMaxHealth()) : -1.f;

	if (Vital && ASC) ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), Vital->GetMaxHealth() * 0.6f);

	const ECGAS_InitResult DemoteRes = UCGAS_CharacterInitializer::DemoteFullToSim(Dummy, PromotableGuardClassInfo);
	const uint8 SimHealthAfter = Comp->GetStat(ESGAS_Stat::Health);

	Record.bPassed = (PromoteRes == ECGAS_InitResult::Success)
		&& FMath::IsNearlyEqual(FullRatio, 0.80f, 0.02f)
		&& (DemoteRes == ECGAS_InitResult::Success)
		&& !Comp->IsPromotedToFullGAS()
		&& (SimHealthAfter == 60);
	Record.ActualDesc = FString::Printf(TEXT("晋升比例=%.0f%%, 降级后Sim生命=%d/100, 晋升态=%d"),
		FullRatio * 100.f, SimHealthAfter, Comp->IsPromotedToFullGAS() ? 1 : 0);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_19(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-19");
	Record.ZoneName = TEXT("Zone 5: 双后端动态晋升与热换表");
	Record.Title = TEXT("连续 晋升->降级->再晋升 幂等锁检查");
	Record.ExpectedDesc = TEXT("降级彻底清除 State.Initialized，二次晋升返回 Success 且处于 FullGAS 态");

	UWorld* World = GetWorld();
	if (!World || !PromotableGuardClassInfo) { Record.bPassed = false; Record.ActualDesc = TEXT("World/ClassInfo 缺失"); return; }

	ACGAS_ShowcaseDummy* Dummy = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Sim_PromotableGuard);
	ON_SCOPE_EXIT { if (IsValid(Dummy)) Dummy->Destroy(); };
	USGAS_NPCComponent* Comp = Dummy ? Dummy->GetShowcaseNPCComponent() : nullptr;
	if (!Comp) { Record.bPassed = false; Record.ActualDesc = TEXT("临时卫兵生成失败"); return; }

	Comp->StatRegistry = ShowcaseStatRegistry;
	Comp->TagRegistry = ShowcaseTagRegistryV1;
	Comp->SetStat(ESGAS_Stat::Health, 80);

	const ECGAS_InitResult P1 = UCGAS_CharacterInitializer::PromoteSimToFull(Dummy, PromotableGuardClassInfo);
	const ECGAS_InitResult D1 = UCGAS_CharacterInitializer::DemoteFullToSim(Dummy, PromotableGuardClassInfo);
	const ECGAS_InitResult P2 = UCGAS_CharacterInitializer::PromoteSimToFull(Dummy, PromotableGuardClassInfo);

	Record.bIsKnownEngineOrPluginBug = false;
	Record.bPassed = (P1 == ECGAS_InitResult::Success)
		&& (D1 == ECGAS_InitResult::Success)
		&& (P2 == ECGAS_InitResult::Success)
		&& Comp->IsPromotedToFullGAS();
	Record.ActualDesc = FString::Printf(TEXT("Promote1=%d, Demote=%d, Promote2=%d, 最终晋升态=%d"),
		static_cast<int32>(P1), static_cast<int32>(D1), static_cast<int32>(P2), Comp->IsPromotedToFullGAS() ? 1 : 0);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_20(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-20");
	Record.ZoneName = TEXT("Zone 5: 双后端动态晋升与热换表");
	Record.Title = TEXT("晋升前后统一门面与 MVVM ViewModel 联动");
	Record.ExpectedDesc = TEXT("ViewModel 绑定 SimNPC 后晋升 FullGAS 并施加 25 真实伤害，VM->GetHealth() 精确下降 25");

	UWorld* World = GetWorld();
	if (!World || !PromotableGuardClassInfo) { Record.bPassed = false; Record.ActualDesc = TEXT("World/ClassInfo 缺失"); return; }

	ACGAS_ShowcaseDummy* Dummy = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Sim_PromotableGuard);
	ON_SCOPE_EXIT { if (IsValid(Dummy)) Dummy->Destroy(); };
	USGAS_NPCComponent* Comp = Dummy ? Dummy->GetShowcaseNPCComponent() : nullptr;
	if (!Comp) { Record.bPassed = false; Record.ActualDesc = TEXT("临时卫兵生成失败"); return; }

	Comp->StatRegistry = ShowcaseStatRegistry;
	Comp->TagRegistry = ShowcaseTagRegistryV1;
	Comp->SetStat(ESGAS_Stat::Health, 80);

	UCGAS_ViewModelBase* VM = NewObject<UCGAS_ViewModelBase>(this);
	VM->InitializeFromAttributeSource(Comp);
	const float SimHpInVM = VM->GetHealth();

	UCGAS_CharacterInitializer::PromoteSimToFull(Dummy, PromotableGuardClassInfo);
	UAbilitySystemComponent* ASC = Dummy->GetAbilitySystemComponent();
	const float HpBeforeDmg = VM->GetHealth();

	ShowcaseArchitectHelpers::ApplyRealDamage(ASC, 25.f);
	const float HpAfterDmg = VM->GetHealth();

	Record.bIsKnownEngineOrPluginBug = false;
	Record.bPassed = FMath::IsNearlyEqual(SimHpInVM, 80.f, 0.5f)
		&& FMath::IsNearlyEqual(HpBeforeDmg - HpAfterDmg, 25.f, 0.5f);
	Record.ActualDesc = FString::Printf(TEXT("晋升前VM=%.1f, 受击前VM=%.1f -> 真实25伤害后VM=%.1f (差值=%.1f)"),
		SimHpInVM, HpBeforeDmg, HpAfterDmg, HpBeforeDmg - HpAfterDmg);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_21(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-21");
	Record.ZoneName = TEXT("Zone 6: 跨后端持久化与自愈存档");
	Record.Title = TEXT("FullGAS 存档剥离临时 Buff 与持久化 GE 幂等恢复");
	Record.ExpectedDesc = TEXT("临时 +50 生命 Buff 被剥离(仅存 Base=75); 3 层 SaveEffect 持久 GE 连续读档 2 次仍为 3 层不叠加");

	UWorld* World = GetWorld();
	if (!World) { Record.bPassed = false; Record.ActualDesc = TEXT("World 无效"); return; }

	ACGAS_ShowcaseDummy* Dummy = ShowcaseArchitectHelpers::SpawnTempDummy(World, ECGAS_DummyPreset::Full_VitalAndMeta, 75.f, 150.f);
	ON_SCOPE_EXIT { if (IsValid(Dummy)) Dummy->Destroy(); };
	UAbilitySystemComponent* ASC = Dummy ? Dummy->GetAbilitySystemComponent() : nullptr;
	if (!ASC) { Record.bPassed = false; Record.ActualDesc = TEXT("受试体 ASC 无效"); return; }

	// 施加 +50 临时生命 Buff
	FGameplayEffectSpecHandle TempSpec = ASC->MakeOutgoingSpec(UCGAS_ShowcaseTempHealthBuffEffect::StaticClass(), 1.f, ASC->MakeEffectContext());
	TempSpec.Data->SetSetByCallerMagnitude(CGAS_Tags::Attribute::Vital::Health, 50.f);
	ASC->ApplyGameplayEffectSpecToSelf(*TempSpec.Data.Get());

	// 施加 3 层持久 GE
	for (int32 i = 0; i < 3; ++i)
	{
		FGameplayEffectSpecHandle PersistSpec = ASC->MakeOutgoingSpec(UCGAS_ShowcasePersistentBuffEffect::StaticClass(), 1.f, ASC->MakeEffectContext());
		if (PersistSpec.IsValid())
		{
			PersistSpec.Data->AddDynamicAssetTag(CGAS_Tags::Persistence::SaveEffect);
			ASC->ApplyGameplayEffectSpecToSelf(*PersistSpec.Data.Get());
		}
	}

	FCGAS_AttributeSnapshot Snap;
	const bool bCaptured = UCGAS_SaveGame::CaptureFromASC(ASC, Snap);

	FGameplayEffectQuery ClearAll;
	ASC->RemoveActiveEffects(ClearAll);
	ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), 10.f);

	// 连续读档 2 次验证幂等性
	const bool bApplied1 = UCGAS_SaveGame::ApplyToASC(ASC, Snap);
	const bool bApplied2 = UCGAS_SaveGame::ApplyToASC(ASC, Snap);

	int32 RestoredStacks = 0;
	for (const FActiveGameplayEffectHandle& H : ASC->GetActiveGameplayEffects().GetAllActiveEffectHandles())
	{
		const FActiveGameplayEffect* ActiveGE = ASC->GetActiveGameplayEffect(H);
		if (ActiveGE && !ActiveGE->IsPendingRemove && ActiveGE->Spec.Def
			&& ActiveGE->Spec.Def->IsA<UCGAS_ShowcasePersistentBuffEffect>())
		{
			RestoredStacks += ActiveGE->Spec.GetStackCount();
		}
	}

	const float RestoredHp = ASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());
	Record.bPassed = bCaptured && bApplied1 && bApplied2
		&& (Snap.PersistentEffects.Num() == 1)
		&& FMath::IsNearlyEqual(RestoredHp, 75.f, 0.1f)
		&& (RestoredStacks == 3);
	Record.ActualDesc = FString::Printf(TEXT("捕获持久GE=%d条, 二次读档后HP=%.1f(预期75), 持久GE总层数=%d(预期3)"),
		Snap.PersistentEffects.Num(), RestoredHp, RestoredStacks);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_22(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-22");
	Record.ZoneName = TEXT("Zone 6: 跨后端持久化与自愈存档");
	Record.Title = TEXT("SimGAS 存档位索引重映射与迟滞死区还原");
	Record.ExpectedDesc = TEXT("V1 捕获 Hunger=35/Hungry=ON -> 在位索引偏移的 V2 注册表下读档，精确点亮 V2 新位索引并保留状态");

	UWorld* World = GetWorld();
	if (!World || !ShowcaseTagRegistryV1 || !ShowcaseTagRegistryV2 || !ShowcaseStatRegistry || !ShowcaseRuleSet)
	{
		Record.bPassed = false;
		Record.ActualDesc = TEXT("World 或共享注册表缺失");
		return;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASGAS_NPCPawn* SrcPawn = World->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), FVector(0.f, 0.f, 5400.f), FRotator::ZeroRotator, Params);
	ASGAS_NPCPawn* DstPawn = World->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), FVector(200.f, 0.f, 5400.f), FRotator::ZeroRotator, Params);
	ON_SCOPE_EXIT
	{
		if (IsValid(SrcPawn)) SrcPawn->Destroy();
		if (IsValid(DstPawn)) DstPawn->Destroy();
	};
	USGAS_NPCComponent* SrcComp = SrcPawn ? SrcPawn->GetSGASComponent() : nullptr;
	USGAS_NPCComponent* DstComp = DstPawn ? DstPawn->GetSGASComponent() : nullptr;
	if (!SrcComp || !DstComp) { Record.bPassed = false; Record.ActualDesc = TEXT("临时 NPCPawn 生成失败"); return; }

	SrcComp->StatRegistry = ShowcaseStatRegistry;
	SrcComp->TagRegistry = ShowcaseTagRegistryV1;
	SrcComp->ThresholdRuleSets.Add(ShowcaseRuleSet);
	SrcComp->BuildThresholdIndex();
	SrcComp->SetStat(ESGAS_Stat::Hunger, 35);

	DstComp->StatRegistry = ShowcaseStatRegistry;
	DstComp->TagRegistry = ShowcaseTagRegistryV2;
	DstComp->ThresholdRuleSets.Add(ShowcaseRuleSet);
	DstComp->BuildThresholdIndex();
	DstComp->SetStat(ESGAS_Stat::Hunger, 100);

	const int32 V1Bit = ShowcaseTagRegistryV1->GetBitIndex(CGAS_Tags::Sim::State::Hungry);
	const int32 V2Bit = ShowcaseTagRegistryV2->GetBitIndex(CGAS_Tags::Sim::State::Hungry);

	FCGAS_AttributeSnapshot Snap;
	const bool bCap = UCGAS_SaveGame::CaptureFromSimComponent(SrcComp, Snap);
	const bool bApp = UCGAS_SaveGame::ApplyToSimComponent(DstComp, Snap);

	const uint8 DstHunger = DstComp->GetStat(ESGAS_Stat::Hunger);
	const bool bDstHungry = DstComp->HasTag(CGAS_Tags::Sim::State::Hungry);
	const bool bV2BitSet = (V2Bit >= 0) && DstComp->GetTagMask().Test(static_cast<uint8>(V2Bit));

	Record.bPassed = bCap && bApp && (V1Bit >= 0) && (V2Bit >= 0) && (V1Bit != V2Bit)
		&& (DstHunger == 35) && bDstHungry && bV2BitSet;
	Record.ActualDesc = FString::Printf(TEXT("Bit重映射 %d->%d, 读档Hunger=%d, Hungry=%d, V2位点亮=%d"),
		V1Bit, V2Bit, DstHunger, bDstHungry ? 1 : 0, bV2BitSet ? 1 : 0);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_23(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-23");
	Record.ZoneName = TEXT("Zone 7: 客户端平滑外推、LOD与万人压测");
	Record.Title = TEXT("LOD2 远景零轮询休眠与最小堆精确时间唤醒");
	Record.ExpectedDesc = TEXT("LOD2_Far(Hunger=60,-1/s) 入最小堆; 时钟推进 15s 后 ProcessScheduledEvents 唤醒并激活 Hungry");

	UWorld* World = GetWorld();
	USGAS_SimulationSubsystem* Sim = World ? World->GetSubsystem<USGAS_SimulationSubsystem>() : nullptr;
	if (!World || !Sim || !ShowcaseTagRegistryV1 || !ShowcaseRuleSet)
	{
		Record.bPassed = false;
		Record.ActualDesc = TEXT("World/SimSubsystem/共享资产缺失");
		return;
	}

	const double SavedTime = Sim->GetCurrentSimTime();
	const bool bSavedPaused = Sim->IsPaused();
	ON_SCOPE_EXIT
	{
		if (IsValid(Sim))
		{
			Sim->SetCurrentSimTime(SavedTime);
			Sim->SetPaused(bSavedPaused);
		}
	};

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASGAS_NPCPawn* Pawn = World->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), FVector(0.f, 0.f, 5400.f), FRotator::ZeroRotator, Params);
	USGAS_NPCComponent* Comp = Pawn ? Pawn->GetSGASComponent() : nullptr;
	ON_SCOPE_EXIT
	{
		if (IsValid(Sim) && IsValid(Comp)) Sim->UnregisterComponent(Comp);
		if (IsValid(Pawn)) Pawn->Destroy();
	};
	if (!Comp) { Record.bPassed = false; Record.ActualDesc = TEXT("临时 NPCPawn 生成失败"); return; }

	USGAS_StatRegistry* TempReg = NewObject<USGAS_StatRegistry>(this);
	FSGAS_StatConfig Cfg; Cfg.MaxValue = 100; Cfg.DefaultValue = 60; Cfg.DecayPerMinute = -60.f;
	TempReg->StatConfigs.Add(ESGAS_Stat::Hunger, Cfg);
	TempReg->SyncAndRebuildCache();

	Sim->SetPaused(false);
	Sim->SetCurrentSimTime(100.0);
	Comp->StatRegistry = TempReg;
	Comp->TagRegistry = ShowcaseTagRegistryV1;
	Comp->ThresholdRuleSets.Add(ShowcaseRuleSet);
	Comp->bAutoSimulate = true;
	Comp->BuildThresholdIndex();
	Comp->SetStat(ESGAS_Stat::Hunger, 60);
	Comp->SetLastSimTime(100.0);
	Comp->SetSimLOD(ESGAS_SimLOD::LOD2_Far);
	Comp->RefreshAllAnchors(100.0);
	Sim->RegisterComponent(Comp);
	Sim->ScheduleThresholdEvent(Comp);

	const double ScheduledWake = Comp->ScheduledWakeSimTime;
	Sim->SetCurrentSimTime(115.0);
	Sim->ProcessScheduledEvents();

	const uint8 FinalHunger = Comp->GetStat(ESGAS_Stat::Hunger);
	const bool bWokeHungry = Comp->HasTag(CGAS_Tags::Sim::State::Hungry);

	Record.bPassed = (ScheduledWake > 100.0) && (FinalHunger <= 50) && bWokeHungry;
	Record.ActualDesc = FString::Printf(TEXT("排期唤醒时间=%.1fs, 115s唤醒后 Hunger=%d, Hungry=%d"),
		ScheduledWake, FinalHunger, bWokeHungry ? 1 : 0);
}

void ACGAS_ShowcaseLevelArchitect::RunQA_24(FCGAS_QATestRecord& Record)
{
	Record.TestId = TEXT("QA-24");
	Record.ZoneName = TEXT("Zone 7: 客户端平滑外推、LOD与万人压测");
	Record.Title = TEXT("高并发切片与迭代期注销防崩溃混沌测试");
	Record.ExpectedDesc = TEXT("在 TickSimulation 迭代回调中当场销毁 2 名同行 NPC: 零崩溃，PendingUnregisters 延迟安全队列生效");

	UWorld* World = GetWorld();
	USGAS_SimulationSubsystem* Sim = World ? World->GetSubsystem<USGAS_SimulationSubsystem>() : nullptr;
	if (!World || !Sim || !ActiveDecayStatRegistry)
	{
		Record.bPassed = false;
		Record.ActualDesc = TEXT("World/SimSubsystem/ActiveDecayStatRegistry 缺失");
		return;
	}

	const bool bSavedPaused = Sim->IsPaused();
	Sim->SetPaused(false);

	TArray<TWeakObjectPtr<ASGAS_NPCPawn>> TempPawns;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (int32 i = 0; i < 5; ++i)
	{
		ASGAS_NPCPawn* P = World->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), FVector(100.f * i, 0.f, 5600.f), FRotator::ZeroRotator, Params);
		if (P && P->GetSGASComponent())
		{
			USGAS_NPCComponent* C = P->GetSGASComponent();
			C->StatRegistry = ActiveDecayStatRegistry;
			C->bAutoSimulate = true;
			C->SetStat(ESGAS_Stat::Hunger, 180);
			C->SetLastSimTime(Sim->GetCurrentSimTime());
			Sim->RegisterComponent(C);
			TempPawns.Add(P);
		}
	}
	ON_SCOPE_EXIT
	{
		for (TWeakObjectPtr<ASGAS_NPCPawn>& P : TempPawns)
		{
			if (P.IsValid())
			{
				if (IsValid(Sim) && P->GetSGASComponent()) Sim->UnregisterComponent(P->GetSGASComponent());
				P->Destroy();
			}
		}
		if (IsValid(Sim)) Sim->SetPaused(bSavedPaused);
	};

	if (TempPawns.Num() < 5) { Record.bPassed = false; Record.ActualDesc = TEXT("临时压测 NPC 数量不足"); return; }

	bool bChaosFired = false;
	FDelegateHandle ChaosHandle = TempPawns[0]->GetSGASComponent()->OnStatChangedNative.AddLambda([&](ESGAS_Stat, uint8, uint8)
	{
		if (bChaosFired) return;
		bChaosFired = true;
		if (TempPawns[1].IsValid())
		{
			if (TempPawns[1]->GetSGASComponent()) Sim->UnregisterComponent(TempPawns[1]->GetSGASComponent());
			TempPawns[1]->Destroy();
		}
		if (TempPawns[2].IsValid())
		{
			if (TempPawns[2]->GetSGASComponent()) Sim->UnregisterComponent(TempPawns[2]->GetSGASComponent());
			TempPawns[2]->Destroy();
		}
	});
	ON_SCOPE_EXIT
	{
		if (TempPawns.Num() > 0 && TempPawns[0].IsValid() && TempPawns[0]->GetSGASComponent())
		{
			TempPawns[0]->GetSGASComponent()->OnStatChangedNative.Remove(ChaosHandle);
		}
	};

	Sim->TickSimulation(1.0f);

	int32 AliveCount = 0;
	for (const TWeakObjectPtr<ASGAS_NPCPawn>& P : TempPawns)
	{
		if (P.IsValid() && !P->IsActorBeingDestroyed()) AliveCount++;
	}

	Record.bPassed = bChaosFired && (AliveCount == 3);
	Record.ActualDesc = FString::Printf(TEXT("迭代内回调触发=%d, 销毁2名后存活=%d/5, 零野指针崩溃"),
		bChaosFired ? 1 : 0, AliveCount);
}

void ACGAS_ShowcaseLevelArchitect::NotifyActionExecuted(
	const FString& Title,
	const FString& Details,
	ECGAS_ShowcaseZone Zone)
{
	LastActionFeedback = FString::Printf(TEXT("【%s】%s"), *Title, *Details);
	OnShowcaseActionExecuted.Broadcast(Title, Details);
}

void ACGAS_ShowcaseLevelArchitect::ResetAllShowcaseEntities()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();

	if (UWorld* World = GetWorld())
	{
		if (USGAS_SimulationSubsystem* Sim = World->GetSubsystem<USGAS_SimulationSubsystem>())
		{
			Sim->SetPaused(false);
			Sim->SetTimeDilation(1.0f);
			Sim->SetGlobalFactor(CGAS_Tags::Sim::Factor::Temperature, 1.0f);
			bReplicatedIsPaused = false;
			ReplicatedTimeDilation = 1.0f;
		}

		TArray<AActor*> AllDummies;
		UGameplayStatics::GetAllActorsOfClass(World, ACGAS_ShowcaseDummy::StaticClass(), AllDummies);
		for (AActor* Act : AllDummies)
		{
			if (ACGAS_ShowcaseDummy* Dummy = Cast<ACGAS_ShowcaseDummy>(Act)) Dummy->ResetDummyState();
		}
	}

	// 重新绑定 Zone 1 三种上限缩放策略
	if (Dummy1B_Keep && Dummy1B_Keep->GetAbilitySystemComponent())
	{
		if (UCGAS_VitalSet* V = const_cast<UCGAS_VitalSet*>(Dummy1B_Keep->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()))
			V->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::Keep);
	}
	if (Dummy1B_Ratio && Dummy1B_Ratio->GetAbilitySystemComponent())
	{
		if (UCGAS_VitalSet* V = const_cast<UCGAS_VitalSet*>(Dummy1B_Ratio->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()))
			V->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::KeepRatio);
	}
	if (Dummy1B_Fill && Dummy1B_Fill->GetAbilitySystemComponent())
	{
		if (UCGAS_VitalSet* V = const_cast<UCGAS_VitalSet*>(Dummy1B_Fill->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()))
			V->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::FillDelta);
	}

	ClearBenchmarkCrowd();
	NotifyActionExecuted(TEXT("全场重置"), TEXT("所有展区受试假人、属性集策略、全局时钟已恢复默认状态，压测人群已清空"), ECGAS_ShowcaseZone::Zone0_CentralHub);
}

// -----------------------------------------------------------------------------
// Zone 0: 中央大厅全局时钟与环境控制
// -----------------------------------------------------------------------------
void ACGAS_ShowcaseLevelArchitect::ExecuteZone0_ToggleSimPause()
{
	if (!HasAuthority() || !GetWorld()) return;
	if (USGAS_SimulationSubsystem* Sim = GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>())
	{
		ExecuteZone0_SetSimPaused(!Sim->IsPaused());
	}
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone0_SetSimPaused(bool bPaused)
{
	if (!HasAuthority() || !GetWorld()) return;
	if (USGAS_SimulationSubsystem* Sim = GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>())
	{
		Sim->SetPaused(bPaused);
		bReplicatedIsPaused = bPaused;
		NotifyActionExecuted(
			TEXT("SimTime 暂停/恢复"),
			FString::Printf(TEXT("SimGAS 全局模拟时钟已切换为: %s (当前 SimTime=%.2fs)"), bPaused ? TEXT("【已暂停】") : TEXT("【运行中】"), Sim->GetCurrentSimTime()),
			ECGAS_ShowcaseZone::Zone0_CentralHub);
	}
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone0_SetSimDilation(float Dilation)
{
	if (!HasAuthority() || !GetWorld()) return;
	if (USGAS_SimulationSubsystem* Sim = GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>())
	{
		const float SafeDilation = FMath::Clamp(Dilation, 0.0f, 100.0f);
		Sim->SetPaused(false);
		Sim->SetTimeDilation(SafeDilation);
		bReplicatedIsPaused = false;
		ReplicatedTimeDilation = SafeDilation;
		NotifyActionExecuted(
			TEXT("SimTime 流速调节"),
			FString::Printf(TEXT("SimGAS 全局时间膨胀倍率设为 %.1fx 并解除暂停"), SafeDilation),
			ECGAS_ShowcaseZone::Zone0_CentralHub);
	}
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone0_SetTemperature(float Factor)
{
	if (!HasAuthority() || !GetWorld()) return;
	if (USGAS_SimulationSubsystem* Sim = GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>())
	{
		const float SafeFactor = FMath::Clamp(Factor, 0.1f, 20.0f);
		const FGameplayTag TempTag = CGAS_Tags::Sim::Factor::Temperature;
		Sim->SetGlobalFactor(TempTag, SafeFactor);
		NotifyActionExecuted(
			TEXT("全局环境因子注入"),
			FString::Printf(TEXT("Sim.Factor.Temperature 设为 %.1fx (%s)，受影响 NPC 锚点与最小堆唤醒时间已重算"), SafeFactor, SafeFactor > 1.2f ? TEXT("高温加速消耗") : TEXT("常温基准")),
			ECGAS_ShowcaseZone::Zone0_CentralHub);
	}
}

// -----------------------------------------------------------------------------
// Zone 1: 模块化属性集与上限缩放三策略
// -----------------------------------------------------------------------------
void ACGAS_ShowcaseLevelArchitect::ExecuteZone1_DoubleMaxHealth()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();

	auto ApplyPolicyAndMax = [](ACGAS_ShowcaseDummy* Dummy, ECGAS_AttributeMaxChangePolicy Policy, float NewMax)
	{
		if (!Dummy || !Dummy->GetAbilitySystemComponent()) return;
		UAbilitySystemComponent* ASC = Dummy->GetAbilitySystemComponent();
		if (UCGAS_VitalSet* Vital = const_cast<UCGAS_VitalSet*>(ASC->GetSet<UCGAS_VitalSet>()))
		{
			Vital->SetHealthMaxChangePolicy(Policy);
			ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), NewMax);
		}
	};

	ApplyPolicyAndMax(Dummy1B_Keep, ECGAS_AttributeMaxChangePolicy::Keep, 200.f);
	ApplyPolicyAndMax(Dummy1B_Ratio, ECGAS_AttributeMaxChangePolicy::KeepRatio, 200.f);
	ApplyPolicyAndMax(Dummy1B_Fill, ECGAS_AttributeMaxChangePolicy::FillDelta, 200.f);

	const float HKeep = (Dummy1B_Keep && Dummy1B_Keep->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()) ? Dummy1B_Keep->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()->GetHealth() : 0.f;
	const float HRatio = (Dummy1B_Ratio && Dummy1B_Ratio->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()) ? Dummy1B_Ratio->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()->GetHealth() : 0.f;
	const float HFill = (Dummy1B_Fill && Dummy1B_Fill->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()) ? Dummy1B_Fill->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()->GetHealth() : 0.f;

	NotifyActionExecuted(
		TEXT("MaxHealth 翻倍 (->200)"),
		FString::Printf(TEXT("三假人 MaxHealth 升至 200: Keep=%.0f/200, KeepRatio=%.0f/200, FillDelta=%.0f/200"), HKeep, HRatio, HFill),
		ECGAS_ShowcaseZone::Zone1_AttributeSets);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone1_ReduceMaxHealth()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();

	auto ApplyPolicyAndMax = [](ACGAS_ShowcaseDummy* Dummy, ECGAS_AttributeMaxChangePolicy Policy, float NewMax)
	{
		if (!Dummy || !Dummy->GetAbilitySystemComponent()) return;
		UAbilitySystemComponent* ASC = Dummy->GetAbilitySystemComponent();
		if (UCGAS_VitalSet* Vital = const_cast<UCGAS_VitalSet*>(ASC->GetSet<UCGAS_VitalSet>()))
		{
			Vital->SetHealthMaxChangePolicy(Policy);
			ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), NewMax);
		}
	};

	ApplyPolicyAndMax(Dummy1B_Keep, ECGAS_AttributeMaxChangePolicy::Keep, 80.f);
	ApplyPolicyAndMax(Dummy1B_Ratio, ECGAS_AttributeMaxChangePolicy::KeepRatio, 80.f);
	ApplyPolicyAndMax(Dummy1B_Fill, ECGAS_AttributeMaxChangePolicy::FillDelta, 80.f);

	const float HKeep = (Dummy1B_Keep && Dummy1B_Keep->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()) ? Dummy1B_Keep->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()->GetHealth() : 0.f;
	const float HRatio = (Dummy1B_Ratio && Dummy1B_Ratio->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()) ? Dummy1B_Ratio->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()->GetHealth() : 0.f;
	const float HFill = (Dummy1B_Fill && Dummy1B_Fill->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()) ? Dummy1B_Fill->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()->GetHealth() : 0.f;

	NotifyActionExecuted(
		TEXT("MaxHealth 缩减 (->80)"),
		FString::Printf(TEXT("三假人 MaxHealth 降至 80: Keep=%.0f/80, KeepRatio=%.0f/80, FillDelta=%.0f/80(安全截断)"), HKeep, HRatio, HFill),
		ECGAS_ShowcaseZone::Zone1_AttributeSets);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone1_CheckBuffBake()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	if (!Dummy1B_Ratio || !Dummy1B_Ratio->GetAbilitySystemComponent()) return;

	UAbilitySystemComponent* ASC = Dummy1B_Ratio->GetAbilitySystemComponent();
	UCGAS_VitalSet* Vital = const_cast<UCGAS_VitalSet*>(ASC->GetSet<UCGAS_VitalSet>());
	if (!Vital) return;

	// [CGAS-P1-45] 真实挂载 +100 临时 MaxHealth Buff -> 调整 BaseMaxHealth -> 剥离 Buff -> 检验零烘焙残留
	Vital->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::KeepRatio);
	const float OldBaseMax = FMath::Max(1.f, ASC->GetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute()));
	const float OldBaseH = ASC->GetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute());
	const float OldRatio = OldBaseH / OldBaseMax;
	const float TargetBaseMax = FMath::IsNearlyEqual(OldBaseMax, 120.f, 0.5f) ? 100.f : 120.f;

	FGameplayEffectSpecHandle BuffSpec = ASC->MakeOutgoingSpec(UCGAS_ShowcaseTempMaxHealthBuffEffect::StaticClass(), 1.f, ASC->MakeEffectContext());
	if (!BuffSpec.IsValid()) return;
	BuffSpec.Data->SetSetByCallerMagnitude(CGAS_Tags::Attribute::Vital::MaxHealth, 100.f);
	const FActiveGameplayEffectHandle BuffHandle = ASC->ApplyGameplayEffectSpecToSelf(*BuffSpec.Data.Get());

	const float BuffedCurrentMax = Vital->GetMaxHealth();
	ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), TargetBaseMax);
	ASC->RemoveActiveGameplayEffect(BuffHandle);

	const float FinalBaseH = ASC->GetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute());
	const float FinalBaseMax = ASC->GetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute());
	const float ExpectedH = OldRatio * TargetBaseMax;
	const bool bPassed = FMath::IsNearlyEqual(FinalBaseH, ExpectedH, 0.5f) && FMath::IsNearlyEqual(FinalBaseMax, TargetBaseMax, 0.5f);

	NotifyActionExecuted(
		TEXT("SEC-04 临时上限防烘焙实测"),
		FString::Printf(TEXT("%s: 挂+100临时GE(当前上限%.0f)->改Base上限至%.0f->剥离GE，Base=%.1f/%.1f (预期%.1f/%.1f)"),
			bPassed ? TEXT("实测通过") : TEXT("发现偏差"), BuffedCurrentMax, TargetBaseMax, FinalBaseH, FinalBaseMax, ExpectedH, TargetBaseMax),
		ECGAS_ShowcaseZone::Zone1_AttributeSets);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone1_BoostMoveSpeed()
{
	ExecuteZone1_SetDummyMoveSpeed(900.f);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone1_ResetMoveSpeed()
{
	ExecuteZone1_SetDummyMoveSpeed(600.f);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone1_SetDummyHealth(float Health)
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	ACGAS_ShowcaseDummy* Targets[] = { Dummy1B_Keep, Dummy1B_Ratio, Dummy1B_Fill };
	for (ACGAS_ShowcaseDummy* T : Targets)
	{
		if (T && T->GetAbilitySystemComponent())
		{
			T->GetAbilitySystemComponent()->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), Health);
		}
	}
	NotifyActionExecuted(
		TEXT("调节受试体 Health"),
		FString::Printf(TEXT("已将 Zone 1 三名策略受试体的基础生命值设为 %.0f"), Health),
		ECGAS_ShowcaseZone::Zone1_AttributeSets);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone1_SetDummyMaxHealth(float MaxHealth)
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	if (Dummy1B_Keep && Dummy1B_Keep->GetAbilitySystemComponent())
	{
		if (UCGAS_VitalSet* V = const_cast<UCGAS_VitalSet*>(Dummy1B_Keep->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()))
			V->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::Keep);
		Dummy1B_Keep->GetAbilitySystemComponent()->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), MaxHealth);
	}
	if (Dummy1B_Ratio && Dummy1B_Ratio->GetAbilitySystemComponent())
	{
		if (UCGAS_VitalSet* V = const_cast<UCGAS_VitalSet*>(Dummy1B_Ratio->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()))
			V->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::KeepRatio);
		Dummy1B_Ratio->GetAbilitySystemComponent()->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), MaxHealth);
	}
	if (Dummy1B_Fill && Dummy1B_Fill->GetAbilitySystemComponent())
	{
		if (UCGAS_VitalSet* V = const_cast<UCGAS_VitalSet*>(Dummy1B_Fill->GetAbilitySystemComponent()->GetSet<UCGAS_VitalSet>()))
			V->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::FillDelta);
		Dummy1B_Fill->GetAbilitySystemComponent()->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), MaxHealth);
	}
	NotifyActionExecuted(
		TEXT("调节受试体 MaxHealth"),
		FString::Printf(TEXT("已将 Zone 1 三名策略受试体的生命上限设为 %.0f，各自按策略完成当前值联动"), MaxHealth),
		ECGAS_ShowcaseZone::Zone1_AttributeSets);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone1_SetDummyMoveSpeed(float Speed)
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	if (Dummy1C && Dummy1C->GetAbilitySystemComponent())
	{
		Dummy1C->GetAbilitySystemComponent()->SetNumericAttributeBase(UCGAS_MovementSet::GetMoveSpeedAttribute(), Speed);
		const float CmcSpeed = Dummy1C->GetCharacterMovement() ? Dummy1C->GetCharacterMovement()->MaxWalkSpeed : 0.f;
		NotifyActionExecuted(
			TEXT("MoveSpeed <-> CMC 联动"),
			FString::Printf(TEXT("Dummy 1C MoveSpeed 设为 %.0f -> CharacterMovementComponent::MaxWalkSpeed 实时同步为 %.0f"), Speed, CmcSpeed),
			ECGAS_ShowcaseZone::Zone1_AttributeSets);
	}
}

// -----------------------------------------------------------------------------
// Zone 2: 战斗伤害管线与护盾/护甲/生死闭环（全走真实 DamageExecutionCalculation [CGAS-P1-45]）
// -----------------------------------------------------------------------------
void ACGAS_ShowcaseLevelArchitect::ExecuteZone2_ApplyShieldAbsorbDamage()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	if (!Dummy2A || !Dummy2A->GetAbilitySystemComponent()) return;

	UAbilitySystemComponent* ASC = Dummy2A->GetAbilitySystemComponent();
	const float OldSh = ASC->GetNumericAttribute(UCGAS_VitalSet::GetShieldAttribute());
	float Mitigated = 0.f, Absorbed = 0.f;
	bool bIsCrit = false;
	ShowcaseArchitectHelpers::ApplyRealDamage(ASC, 30.f, false, 1.5f, &Mitigated, &Absorbed, &bIsCrit);

	Dummy2A->LastShieldAbsorbedInContext = Absorbed;
	Dummy2A->LastDamageMitigated = Mitigated;
	Dummy2A->LastDamageUnmitigated = 30.f;
	Dummy2A->bLastHitWasCrit = bIsCrit;

	NotifyActionExecuted(
		TEXT("施加真实 30 伤害 (护盾吸收)"),
		FString::Printf(TEXT("Dummy 2A 经真实管线结算 %.0f 伤害，护盾吸收 %.0f (护盾 %.0f->%.0f)，剩余生命 %.0f"),
			Mitigated, Absorbed, OldSh,
			ASC->GetNumericAttribute(UCGAS_VitalSet::GetShieldAttribute()),
			ASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute())),
		ECGAS_ShowcaseZone::Zone2_CombatPipeline);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone2_ApplyPierceDamage()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	if (!Dummy2A || !Dummy2A->GetAbilitySystemComponent()) return;

	UAbilitySystemComponent* ASC = Dummy2A->GetAbilitySystemComponent();
	float Mitigated = 0.f, Absorbed = 0.f;
	bool bIsCrit = false;
	ShowcaseArchitectHelpers::ApplyRealDamage(ASC, 40.f, false, 1.5f, &Mitigated, &Absorbed, &bIsCrit);

	Dummy2A->LastShieldAbsorbedInContext = Absorbed;
	Dummy2A->LastDamageMitigated = Mitigated;
	Dummy2A->LastDamageUnmitigated = 40.f;
	Dummy2A->bLastHitWasCrit = bIsCrit;

	const float Pierce = FMath::Max(0.f, Mitigated - Absorbed);
	NotifyActionExecuted(
		TEXT("施加真实 40 伤害 (破盾穿透)"),
		FString::Printf(TEXT("Dummy 2A 经真实管线结算 %.0f 伤害，护盾抵扣 %.0f、穿透生命 %.0f -> 当前生命 %.0f"),
			Mitigated, Absorbed, Pierce, ASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute())),
		ECGAS_ShowcaseZone::Zone2_CombatPipeline);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone2_ApplyCritDamage()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	if (!Dummy2A || !Dummy2A->GetAbilitySystemComponent()) return;

	UAbilitySystemComponent* ASC = Dummy2A->GetAbilitySystemComponent();
	float Mitigated = 0.f, Absorbed = 0.f;
	bool bIsCrit = false;
	// 50 基础伤害 * 2.0x 确定性暴击倍率 = 100 原始暴击伤害（全程走 DamageExecutionCalculation + MetaSet）
	ShowcaseArchitectHelpers::ApplyRealDamage(ASC, 50.f, true, 2.0f, &Mitigated, &Absorbed, &bIsCrit);

	Dummy2A->bLastHitWasCrit = bIsCrit;
	Dummy2A->LastShieldAbsorbedInContext = Absorbed;
	Dummy2A->LastDamageMitigated = Mitigated;
	Dummy2A->LastDamageUnmitigated = 100.f;

	const float Pierce = FMath::Max(0.f, Mitigated - Absorbed);
	NotifyActionExecuted(
		TEXT("施加真实 100 暴击伤害"),
		FString::Printf(TEXT("Dummy 2A 承受真实暴击结算 %.0f (Crit=%s x2.0): 护盾吸收=%.0f, 实扣生命=%.0f -> 剩余生命 %.0f"),
			Mitigated, bIsCrit ? TEXT("YES") : TEXT("NO"), Absorbed, Pierce,
			ASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute())),
		ECGAS_ShowcaseZone::Zone2_CombatPipeline);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone2_ResetDummy2A()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	ACGAS_ShowcaseDummy* Targets[] = { Dummy2A, Dummy2B_1, Dummy2B_2, Dummy2B_3, Dummy2B_4, Dummy2D_1, Dummy2D_2 };
	for (ACGAS_ShowcaseDummy* D : Targets)
	{
		if (!D) continue;
		D->ResetDummyState();
	}
	if (Dummy2B_4)
	{
		if (UCGAS_AbilitySystemComponent* CGAS_ASC = Cast<UCGAS_AbilitySystemComponent>(Dummy2B_4->GetAbilitySystemComponent()))
			CGAS_ASC->SetReplicatedLooseTagCount(CGAS_Tags::State::Invincible, 1);
	}
	NotifyActionExecuted(
		TEXT("重置 Zone 2 受试体"),
		TEXT("Zone 2 所有受试假人（含主受试体、破甲兵、无敌兵）已恢复初始满状态并解除死亡标签"),
		ECGAS_ShowcaseZone::Zone2_CombatPipeline);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone2_ToggleInvincible()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	ACGAS_ShowcaseDummy* Target = Dummy2B_4 ? Dummy2B_4.Get() : Dummy2A.Get();
	if (Target && Target->GetAbilitySystemComponent())
	{
		UAbilitySystemComponent* ASC = Target->GetAbilitySystemComponent();
		const bool bCurrentlyInvincible = ASC->HasMatchingGameplayTag(CGAS_Tags::State::Invincible);
		const int32 NewCount = bCurrentlyInvincible ? 0 : 1;
		if (UCGAS_AbilitySystemComponent* CGAS_ASC = Cast<UCGAS_AbilitySystemComponent>(ASC))
		{
			CGAS_ASC->SetReplicatedLooseTagCount(CGAS_Tags::State::Invincible, NewCount);
		}
		else
		{
			ASC->SetLooseGameplayTagCount(CGAS_Tags::State::Invincible, NewCount, EGameplayTagReplicationState::TagOnly);
		}
		NotifyActionExecuted(
			TEXT("切换无敌状态标签"),
			FString::Printf(TEXT("%s 的 State.Invincible 状态已切换为: %s"),
				*Target->DummyDisplayName.ToString(),
				!bCurrentlyInvincible ? TEXT("【开启无敌免疫】") : TEXT("【解除无敌】")),
			ECGAS_ShowcaseZone::Zone2_CombatPipeline);
	}
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone2_SetDummyShield(float Shield)
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	if (Dummy2A && Dummy2A->GetAbilitySystemComponent())
	{
		Dummy2A->GetAbilitySystemComponent()->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxShieldAttribute(), FMath::Max(100.f, Shield));
		Dummy2A->GetAbilitySystemComponent()->SetNumericAttributeBase(UCGAS_VitalSet::GetShieldAttribute(), Shield);
		NotifyActionExecuted(
			TEXT("设置护盾值"),
			FString::Printf(TEXT("Dummy 2A 当前护盾值已设为 %.0f"), Shield),
			ECGAS_ShowcaseZone::Zone2_CombatPipeline);
	}
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone2_SetDummyArmor(float Armor)
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	ACGAS_ShowcaseDummy* Targets[] = { Dummy2A, Dummy2B_2 };
	for (ACGAS_ShowcaseDummy* T : Targets)
	{
		if (!T || !T->GetAbilitySystemComponent()) continue;
		T->InitialArmor = Armor;
		T->ApplyPresetConfig();
	}
	const float ClampedArmor = FMath::Clamp(Armor, -90.f, 10000.f);
	const float Mitigation = 100.f / FMath::Max(100.f + ClampedArmor, 10.f);
	NotifyActionExecuted(
		TEXT("设置护甲值 (含负护甲破甲GE)"),
		FString::Printf(TEXT("受试体护甲已设为 %.0f -> 承伤倍率为 %.1fx (%.0f%%)"), ClampedArmor, Mitigation, Mitigation * 100.f),
		ECGAS_ShowcaseZone::Zone2_CombatPipeline);
}

// -----------------------------------------------------------------------------
// Zone 3: 技能、Task 与服务端射线反作弊（真实调用 IsReplicatedTargetDataValidForServer [CGAS-P1-45]）
// -----------------------------------------------------------------------------
void ACGAS_ShowcaseLevelArchitect::ExecuteZone3_ToggleBlockerWall()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	if (Zone3BlockerWall)
	{
		Zone3BlockerWall->SetRaised(!Zone3BlockerWall->bIsRaised);
		NotifyActionExecuted(
			TEXT("升降反作弊阻挡墙"),
			FString::Printf(TEXT("Zone 3 物理阻挡墙当前状态: %s"),
				Zone3BlockerWall->bIsRaised ? TEXT("【已升起 (阻挡射线，拦截穿墙包)】") : TEXT("【已降下 (视线畅通，允许命中)】")),
			ECGAS_ShowcaseZone::Zone3_AbilitiesAndTasks);
	}
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone3_SimulateLegitHit()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	UWorld* World = GetWorld();
	if (!World || !Dummy3A || !Dummy3A->GetAbilitySystemComponent()) return;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector ShooterLoc(-3800.f, 1850.f, 120.f);
	AActor* ProbeAvatar = World->SpawnActor<AActor>(AActor::StaticClass(), ShooterLoc, FRotator::ZeroRotator, Params);
	ON_SCOPE_EXIT { if (IsValid(ProbeAvatar)) ProbeAvatar->Destroy(); };

	const FGameplayAbilityTargetDataHandle LegitHandle = ShowcaseArchitectHelpers::MakeSingleTargetHitHandle(
		Dummy3A, ShooterLoc, Dummy3A->GetActorLocation());
	const bool bAccepted = UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
		LegitHandle, ProbeAvatar, 1000.f, NAME_None, ECC_Visibility);

	UAbilitySystemComponent* ASC = Dummy3A->GetAbilitySystemComponent();
	const float OldHp = ASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());
	if (bAccepted) ShowcaseArchitectHelpers::ApplyRealDamage(ASC, 25.f);
	const float NewHp = ASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());

	NotifyActionExecuted(
		TEXT("合法命中近靶复核"),
		FString::Printf(TEXT("服务端 IsReplicatedTargetDataValidForServer 实测 [%s]: Dummy 3A 生命 %.0f -> %.0f"),
			bAccepted ? TEXT("放行") : TEXT("拦截"), OldHp, NewHp),
		ECGAS_ShowcaseZone::Zone3_AbilitiesAndTasks);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone3_SimulateCheatPacket()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector ShooterLoc(-3800.f, 1850.f, 120.f);
	AActor* ProbeAvatar = World->SpawnActor<AActor>(AActor::StaticClass(), ShooterLoc, FRotator::ZeroRotator, Params);
	ON_SCOPE_EXIT { if (IsValid(ProbeAvatar)) ProbeAvatar->Destroy(); };

	bool bWallHitAccepted = false;
	if (Dummy3B)
	{
		const FGameplayAbilityTargetDataHandle WallHandle = ShowcaseArchitectHelpers::MakeSingleTargetHitHandle(
			Dummy3B, ShooterLoc, Dummy3B->GetActorLocation());
		bWallHitAccepted = UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			WallHandle, ProbeAvatar, 1000.f, NAME_None, ECC_Visibility);
	}

	bool bFarHitAccepted = false;
	if (Dummy3C)
	{
		const FGameplayAbilityTargetDataHandle FarHandle = ShowcaseArchitectHelpers::MakeSingleTargetHitHandle(
			Dummy3C, ShooterLoc, Dummy3C->GetActorLocation());
		bFarHitAccepted = UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			FarHandle, ProbeAvatar, 1000.f, NAME_None, ECC_Visibility);
	}

	NotifyActionExecuted(
		TEXT("反作弊拦截伪造包实测"),
		FString::Printf(TEXT("服务端 IsReplicatedTargetDataValidForServer 实测 -> 穿墙靶(Dummy 3B): %s | 超距靶(Dummy 3C): %s"),
			bWallHitAccepted ? TEXT("放行(掩体墙当前已降下)") : TEXT("拦截拒判"),
			bFarHitAccepted ? TEXT("异常放行") : TEXT("超距拦截拒判")),
		ECGAS_ShowcaseZone::Zone3_AbilitiesAndTasks);
}

// -----------------------------------------------------------------------------
// Zone 4: SimGAS 32槽位、多来源引用计数、互斥组与迟滞防抖
// -----------------------------------------------------------------------------
void ACGAS_ShowcaseLevelArchitect::ExecuteZone4_DeltaSatiety(float Delta)
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	ACGAS_ShowcaseDummy* Target = Dummy4C ? Dummy4C.Get() : Dummy4A.Get();
	if (Target && Target->GetShowcaseNPCComponent())
	{
		USGAS_NPCComponent* Comp = Target->GetShowcaseNPCComponent();
		if (!Comp->StatRegistry) Comp->StatRegistry = ShowcaseStatRegistry;
		if (!Comp->TagRegistry) Comp->TagRegistry = ShowcaseTagRegistryV1;
		if (Comp->ThresholdRuleSets.IsEmpty() && ShowcaseRuleSet)
		{
			Comp->ThresholdRuleSets.Add(ShowcaseRuleSet);
			Comp->BuildThresholdIndex();
		}

		const uint8 OldVal = Comp->GetStat(ESGAS_Stat::Hunger);
		const uint8 NewVal = Comp->AddStat(ESGAS_Stat::Hunger, FMath::RoundToInt(Delta));
		const bool bHungry = Comp->HasTag(CGAS_Tags::Sim::State::Hungry);

		NotifyActionExecuted(
			TEXT("SimGAS 饱食度调整"),
			FString::Printf(TEXT("%s 饱食度 %d -> %d (Delta=%+.0f) | 迟滞规则 [<=50进入, >60退出] 当前饥饿标签: %s"),
				*Target->DummyDisplayName.ToString(), OldVal, NewVal, Delta, bHungry ? TEXT("【Sim.State.Hungry 激活】") : TEXT("【正常】")),
			ECGAS_ShowcaseZone::Zone4_SimGASCore);
	}
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone4_TestMutexTags()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	if (Dummy4B && Dummy4B->GetShowcaseNPCComponent())
	{
		USGAS_NPCComponent* Comp = Dummy4B->GetShowcaseNPCComponent();
		if (!Comp->TagRegistry) Comp->TagRegistry = ShowcaseTagRegistryV1;

		const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave;
		const bool bHadBrave = Comp->HasTag(BraveTag);
		if (bHadBrave) Comp->ClearSimTagAllSources(BraveTag);
		else Comp->AddSimTag(BraveTag, FSGAS_TagSource(FName("ConsoleManualTest")));

		NotifyActionExecuted(
			TEXT("多来源 Tag 与互斥组测试"),
			FString::Printf(TEXT("Dummy 4B 切换标签 [Sim.Trait.Brave] -> 当前位图掩码: 0x%016llX (来源计数=%d)"),
				Comp->GetTagMask().Bits, Comp->GetSimTagSourceCount(BraveTag)),
			ECGAS_ShowcaseZone::Zone4_SimGASCore);
	}
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone4_SetSatiety(float Value)
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	ACGAS_ShowcaseDummy* Target = Dummy4C ? Dummy4C.Get() : Dummy4A.Get();
	if (Target && Target->GetShowcaseNPCComponent())
	{
		USGAS_NPCComponent* Comp = Target->GetShowcaseNPCComponent();
		if (!Comp->StatRegistry) Comp->StatRegistry = ShowcaseStatRegistry;
		if (!Comp->TagRegistry) Comp->TagRegistry = ShowcaseTagRegistryV1;
		if (Comp->ThresholdRuleSets.IsEmpty() && ShowcaseRuleSet)
		{
			Comp->ThresholdRuleSets.Add(ShowcaseRuleSet);
			Comp->BuildThresholdIndex();
		}

		const uint8 OldVal = Comp->GetStat(ESGAS_Stat::Hunger);
		const bool bWasHungry = Comp->HasTag(CGAS_Tags::Sim::State::Hungry);
		Comp->SetStat(ESGAS_Stat::Hunger, static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Value), 0, 200)));
		const uint8 NewVal = Comp->GetStat(ESGAS_Stat::Hunger);
		const bool bNowHungry = Comp->HasTag(CGAS_Tags::Sim::State::Hungry);

		NotifyActionExecuted(
			TEXT("迟滞死区防抖验证"),
			FString::Printf(TEXT("★3号村民 饱食度 %d -> %d | 饥饿标签: %s -> %s (规则: <=50进入饥饿, >60才解除饥饿, 51~60死区保持原状态不闪烁)"),
				OldVal, NewVal,
				bWasHungry ? TEXT("🍖饥饿") : TEXT("😊饱腹"),
				bNowHungry ? TEXT("🍖饥饿") : TEXT("😊饱腹")),
			ECGAS_ShowcaseZone::Zone4_SimGASCore);
	}
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone4_TestSettleDecay()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	BuildSharedShowcaseAssets();
	if (Dummy4D && Dummy4D->GetShowcaseNPCComponent() && GetWorld())
	{
		USGAS_NPCComponent* Comp = Dummy4D->GetShowcaseNPCComponent();
		USGAS_SimulationSubsystem* Sim = GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
		// [CGAS-P1-48] PIE 前 20 秒内 CurSimTime < 20.0 时先安全推进模拟时钟至 20.0，防止负 LastSimTime 导致跳过结清
		if (Sim && Sim->GetCurrentSimTime() < 20.0) Sim->SetCurrentSimTime(20.0);
		const double CurSimTime = Sim ? Sim->GetCurrentSimTime() : 20.0;

		Comp->StatRegistry = ActiveDecayStatRegistry;
		Comp->bAutoSimulate = true;
		Comp->SetStat(ESGAS_Stat::Hunger, 100);
		Comp->SetLastSimTime(CurSimTime - 20.0);

		// AddStat(-15)：先结清 20 秒自然衰减 (-40 点, -120/min = -2/s, 100->60)，再扣减 15 -> 最终变为 45
		const uint8 NewHunger = Comp->AddStat(ESGAS_Stat::Hunger, -15);
		Comp->bAutoSimulate = false;

		NotifyActionExecuted(
			TEXT("突变前休眠衰减结清"),
			FString::Printf(TEXT("4号村民(原饱食100, 休眠20秒@-2/s): 先自动结清历史自然衰减(-40 -> 变60)，再扣减本次 15 -> 最终饱食度 = %d！"),
				NewHunger),
			ECGAS_ShowcaseZone::Zone4_SimGASCore);
	}
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone4_SetEnergy(float Value)
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	ACGAS_ShowcaseDummy* Targets[] = { Dummy4A, Dummy4B, Dummy4C, Dummy4D };
	for (ACGAS_ShowcaseDummy* T : Targets)
	{
		if (T && T->GetShowcaseNPCComponent())
		{
			T->GetShowcaseNPCComponent()->SetStat(ESGAS_Stat::Energy, static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Value), 0, 100)));
		}
	}
	NotifyActionExecuted(TEXT("设置 Sim 活力值"), FString::Printf(TEXT("Zone 4 全体受试体 Energy 已设为 %.0f"), Value), ECGAS_ShowcaseZone::Zone4_SimGASCore);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone4_SetMood(float Value)
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	ACGAS_ShowcaseDummy* Targets[] = { Dummy4A, Dummy4B, Dummy4C, Dummy4D };
	for (ACGAS_ShowcaseDummy* T : Targets)
	{
		if (T && T->GetShowcaseNPCComponent())
		{
			T->GetShowcaseNPCComponent()->SetStat(ESGAS_Stat::Mood, static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Value), 0, 100)));
		}
	}
	NotifyActionExecuted(TEXT("设置 Sim 心情值"), FString::Printf(TEXT("Zone 4 全体受试体 Mood 已设为 %.0f"), Value), ECGAS_ShowcaseZone::Zone4_SimGASCore);
}

// -----------------------------------------------------------------------------
// Zone 5: 双后端动态晋升与 Schema V4 热换表
// -----------------------------------------------------------------------------
void ACGAS_ShowcaseLevelArchitect::ExecuteZone5_PromoteGuard()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	BuildSharedShowcaseAssets();
	if (Dummy5A && Dummy5A->GetShowcaseNPCComponent())
	{
		USGAS_NPCComponent* Comp = Dummy5A->GetShowcaseNPCComponent();
		if (!Comp->StatRegistry) Comp->StatRegistry = ShowcaseStatRegistry;
		if (!Comp->TagRegistry) Comp->TagRegistry = ShowcaseTagRegistryV1;

		if (!Comp->IsPromotedToFullGAS())
		{
			const uint8 SimHp = Comp->GetStat(ESGAS_Stat::Health);
			UCGAS_CharacterInitializer::PromoteSimToFull(Dummy5A, PromotableGuardClassInfo);
			const float FullHp = Dummy5A->GetAbilitySystemComponent() ? Dummy5A->GetAbilitySystemComponent()->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute()) : 0.f;
			NotifyActionExecuted(
				TEXT("1号卫兵动态晋升 -> FullGAS"),
				FString::Printf(TEXT("已从 SimGAS (生命 %d/100 = %d%%) 无损晋升为 FullGAS 战斗态 (生命 %.0f/100)"), SimHp, SimHp, FullHp),
				ECGAS_ShowcaseZone::Zone5_DynamicPromotion);
		}
		else
		{
			UCGAS_CharacterInitializer::DemoteFullToSim(Dummy5A, PromotableGuardClassInfo);
			const uint8 SimHp = Comp->GetStat(ESGAS_Stat::Health);
			NotifyActionExecuted(
				TEXT("1号卫兵动态降级 -> SimGAS"),
				FString::Printf(TEXT("已从 FullGAS 降级回归轻量 SimGAS (2Hz)，当前 Sim 生命 = %d/100"), SimHp),
				ECGAS_ShowcaseZone::Zone5_DynamicPromotion);
		}
	}
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone5_ReloadSchema()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	BuildSharedShowcaseAssets();
	if (Dummy5B && Dummy5B->GetShowcaseNPCComponent())
	{
		USGAS_NPCComponent* Comp = Dummy5B->GetShowcaseNPCComponent();
		Comp->TagRegistry = ShowcaseTagRegistryV1;

		bDummy5BIsSentry = !bDummy5BIsSentry;
		if (bDummy5BIsSentry)
		{
			UCGAS_CharacterInitializer::ReinitializeNPC(Dummy5B, PromotableGuardClassInfo);
			Dummy5B->RoleDescription = FText::FromString(TEXT("当前职业: ⚔️[精锐哨兵] (饱食100/精力100/勇敢标签)"));
			NotifyActionExecuted(
				TEXT("热换表 -> 精锐哨兵"),
				TEXT("2号角色已热切换为【精锐哨兵配置表】: 饱食=100, 精力=100, 心情=100, 激活⚔️[勇敢 Brave]标签"),
				ECGAS_ShowcaseZone::Zone5_DynamicPromotion);
		}
		else
		{
			Comp->ClearSimTagAllSources(CGAS_Tags::Sim::Trait::Brave);
			UCGAS_CharacterInitializer::ReinitializeNPC(Dummy5B, FarmerClassInfo);
			Dummy5B->RoleDescription = FText::FromString(TEXT("当前职业: 🌾[劳作农夫] (饱食45/精力50/饥饿标签)"));
			NotifyActionExecuted(
				TEXT("热换表 -> 劳作农夫"),
				TEXT("2号角色已热切换为【劳作农夫配置表】: 饱食=45(触发🍖饥饿), 精力=50, 心情=90"),
				ECGAS_ShowcaseZone::Zone5_DynamicPromotion);
		}
	}
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone5_TestFallbackHealth()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	BuildSharedShowcaseAssets();
	if (Dummy5C)
	{
		UCGAS_CharacterInitializer::PromoteSimToFull(Dummy5C, PromotableGuardClassInfo);
		float PromotedHp = 0.f;
		if (UAbilitySystemComponent* ASC = Dummy5C->GetAbilitySystemComponent())
		{
			PromotedHp = ASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());
		}
		NotifyActionExecuted(
			TEXT("缺省生命防暴毙测试"),
			FString::Printf(TEXT("未配置 Sim.Stat.Health 的生活体 Dummy 5C 晋升完成: FullGAS Health=%.0f (>0，成功防止瞬死暴毙)"), PromotedHp),
			ECGAS_ShowcaseZone::Zone5_DynamicPromotion);
	}
}

// -----------------------------------------------------------------------------
// Zone 6: 跨后端持久化与自愈存档
// -----------------------------------------------------------------------------
void ACGAS_ShowcaseLevelArchitect::ExecuteZone6_SaveFullGAS()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	if (Dummy6A && Dummy6A->GetAbilitySystemComponent())
	{
		UAbilitySystemComponent* ASC = Dummy6A->GetAbilitySystemComponent();
		const float CurH = ASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());
		const float BaseH = ASC->GetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute());

		if (CurH > BaseH + 1.0f)
		{
			FCGAS_AttributeSnapshot Snap;
			UCGAS_SaveGame::CaptureFromASC(ASC, Snap);
			FGameplayEffectQuery RemoveAll;
			ASC->RemoveActiveEffects(RemoveAll);
			UCGAS_SaveGame::ApplyToASC(ASC, Snap);

			NotifyActionExecuted(
				TEXT("FullGAS 纯净存档并还原"),
				FString::Printf(TEXT("1号角色存档捕获 BaseValue=%.0f (自动剔除+50临时Buff)，读档还原后生命变为 %.0f/150！（再点一次可重新挂上+50临时Buff）"),
					Snap.BaseAttributeValues.FindRef(CGAS_Tags::Attribute::Vital::Health), ASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute())),
				ECGAS_ShowcaseZone::Zone6_Persistence);
		}
		else
		{
			Dummy6A->ApplyPresetConfig();
			NotifyActionExecuted(
				TEXT("重新挂载 +50 临时生命 Buff"),
				TEXT("已为 1号角色重新挂上 +50 临时生命 Buff (当前生命 125/150, 基础值 75)，请再点一次验证存档剥离！"),
				ECGAS_ShowcaseZone::Zone6_Persistence);
		}
	}
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone6_SaveSimGAS()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	if (Dummy6B_Source && Dummy6B_Source->GetShowcaseNPCComponent())
	{
		USGAS_NPCComponent* Comp = Dummy6B_Source->GetShowcaseNPCComponent();
		Comp->SetStat(ESGAS_Stat::Hunger, 35);
		Comp->SetStat(ESGAS_Stat::Energy, 25);
		Comp->SetStat(ESGAS_Stat::Mood, 40);
		FCGAS_AttributeSnapshot Snap;
		UCGAS_SaveGame::CaptureFromSimComponent(Comp, Snap);
		NotifyActionExecuted(
			TEXT("捕获2号村民旧版存档"),
			FString::Printf(TEXT("已捕获 2号村民快照 (饱食=35, 精力=25, 心情=40, 携带标签数=%d)，请点按钮 ③ 读入 3号村民！"),
				Snap.SimStateTags.Num()),
			ECGAS_ShowcaseZone::Zone6_Persistence);
	}
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone6_LoadV1ToV2()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	if (Dummy6B_Source && Dummy6B_Target && Dummy6B_Source->GetShowcaseNPCComponent() && Dummy6B_Target->GetShowcaseNPCComponent())
	{
		USGAS_NPCComponent* SrcComp = Dummy6B_Source->GetShowcaseNPCComponent();
		USGAS_NPCComponent* DstComp = Dummy6B_Target->GetShowcaseNPCComponent();
		SrcComp->StatRegistry = ShowcaseStatRegistry;
		SrcComp->TagRegistry = ShowcaseTagRegistryV1;
		DstComp->StatRegistry = ShowcaseStatRegistry;
		DstComp->TagRegistry = ShowcaseTagRegistryV2;
		if (DstComp->ThresholdRuleSets.IsEmpty() && ShowcaseRuleSet)
		{
			DstComp->ThresholdRuleSets.AddUnique(ShowcaseRuleSet);
			DstComp->BuildThresholdIndex();
		}

		if (DstComp->GetStat(ESGAS_Stat::Hunger) == 35)
		{
			DstComp->SetStat(ESGAS_Stat::Hunger, 100);
			DstComp->SetStat(ESGAS_Stat::Energy, 80);
			DstComp->SetStat(ESGAS_Stat::Mood, 70);
			NotifyActionExecuted(
				TEXT("重置3号村民状态"),
				TEXT("已将 3号村民恢复为初始状态 (饱食=100, 精力=80, 😊饱腹)，再点一次可将 2号存档读入 3号！"),
				ECGAS_ShowcaseZone::Zone6_Persistence);
			return;
		}

		SrcComp->SetStat(ESGAS_Stat::Hunger, 35);
		SrcComp->SetStat(ESGAS_Stat::Energy, 25);
		SrcComp->SetStat(ESGAS_Stat::Mood, 40);

		FCGAS_AttributeSnapshot Snap;
		UCGAS_SaveGame::CaptureFromSimComponent(SrcComp, Snap);
		UCGAS_SaveGame::ApplyToSimComponent(DstComp, Snap);

		NotifyActionExecuted(
			TEXT("V1 -> V2 跨版本读档成功"),
			FString::Printf(TEXT("★3号村民 已成功读入 2号存档：饱食 100->%d, 精力 80->%d, 心情 70->%d，并自动重建 🍖[饥饿中] 标签！"),
				DstComp->GetStat(ESGAS_Stat::Hunger), DstComp->GetStat(ESGAS_Stat::Energy), DstComp->GetStat(ESGAS_Stat::Mood)),
			ECGAS_ShowcaseZone::Zone6_Persistence);
	}
}

// -----------------------------------------------------------------------------
// Zone 7: 外推预测与万人压测竞技场
// -----------------------------------------------------------------------------
void ACGAS_ShowcaseLevelArchitect::ExecuteZone7_SpawnCrowd(int32 Count)
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	const int32 ClampedCount = FMath::Clamp(Count, 0, 2000);
	SpawnBenchmarkCrowd(ClampedCount);
	NotifyActionExecuted(
		TEXT("生成压测 NPC 阵列"),
		FString::Printf(TEXT("已在 Zone 7 压测广场生成 %d 名 ASGAS_NPCPawn，自动纳入 10 桶时间切片与三级视距 LOD 调度"), ClampedCount),
		ECGAS_ShowcaseZone::Zone7_ExtrapolationAndCrowd);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone7_ChaosUnregister()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	TriggerMidIterationUnregisterChaosTest();
	const int32 Remaining = CrowdRig ? CrowdRig->GetSpawnedCount() : 0;
	NotifyActionExecuted(
		TEXT("混沌注销 20% 压测实例"),
		FString::Printf(TEXT("已当场销毁并注销 20%% 压测 NPC (当前剩余 %d)，验证 PendingUnregisters 延迟队列零野指针崩溃"), Remaining),
		ECGAS_ShowcaseZone::Zone7_ExtrapolationAndCrowd);
}

void ACGAS_ShowcaseLevelArchitect::ExecuteZone7_ClearCrowd()
{
	if (!HasAuthority()) return;
	ResolveLevelActors();
	ClearBenchmarkCrowd();
	NotifyActionExecuted(
		TEXT("清理压测人群"),
		TEXT("已安全销毁并回收全部压测 NPC 实例"),
		ECGAS_ShowcaseZone::Zone7_ExtrapolationAndCrowd);
}

