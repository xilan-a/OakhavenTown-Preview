// Copyright @Xilan

#include "Components/HBT_BuildAreaComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Data/HBT_TemplateAssetDefinition.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HomelandBuilderLog.h"
#include "Materials/MaterialInterface.h"
#include "Subsystems/HBT_TemplateRegistry.h"
#include "Components/HBT_OrderReplicationComponent.h"
#include "Actors/HBT_TemplateParcelActor.h"

namespace
{
	AActor* SpawnRepairedFallbackActor(UWorld* World, const FTransform& BaseTransform, AActor* OwnerActor)
	{
		if (!World) return nullptr;

		FActorSpawnParameters FallbackParams;
		FallbackParams.Owner = OwnerActor;
		FallbackParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		FTransform AdjustedTransform = BaseTransform;
		AdjustedTransform.AddToTranslation(FVector(0.f, 0.f, 125.f));
		AdjustedTransform.SetScale3D(FVector(3.5f, 3.5f, 2.5f));

		AStaticMeshActor* FallbackActor = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), AdjustedTransform, FallbackParams);
		if (!FallbackActor) return nullptr;

		FallbackActor->SetReplicates(false);
		if (UStaticMeshComponent* MeshComp = FallbackActor->GetStaticMeshComponent())
		{
			MeshComp->SetMobility(EComponentMobility::Movable);
			if (UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
			{
				MeshComp->SetStaticMesh(CubeMesh);
			}
			if (UMaterialInterface* FallbackMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/MI_HB_CounterTop_A.MI_HB_CounterTop_A")))
			{
				MeshComp->SetMaterial(0, FallbackMat);
			}
			MeshComp->SetCollisionProfileName(TEXT("BlockAll"));
		}
		return FallbackActor;
	}
}

UHBT_BuildAreaComponent::UHBT_BuildAreaComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

AHBT_TemplateParcelActor* UHBT_BuildAreaComponent::GetOwningParcel() const
{
	return Cast<AHBT_TemplateParcelActor>(GetOwner());
}

UHBT_OrderReplicationComponent* UHBT_BuildAreaComponent::ResolveOrderComponent() const
{
	if (AActor* OwnerActor = GetOwner())
	{
		return OwnerActor->FindComponentByClass<UHBT_OrderReplicationComponent>();
	}
	return nullptr;
}

void UHBT_BuildAreaComponent::BeginPlay()
{
	Super::BeginPlay();

	if (UHBT_OrderReplicationComponent* OrderComp = ResolveOrderComponent())
	{
		BoundOrderComponent = OrderComp;
		OrderChangedHandle = OrderComp->OnOrderChangedNative.AddUObject(this, &UHBT_BuildAreaComponent::HandleOrderChanged_Native);
	}

	RefreshVisualization();
}

void UHBT_BuildAreaComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (BoundOrderComponent.IsValid() && OrderChangedHandle.IsValid())
	{
		BoundOrderComponent->OnOrderChangedNative.Remove(OrderChangedHandle);
	}
	OrderChangedHandle.Reset();
	BoundOrderComponent.Reset();

	DestroyStageActor();
	DestroyCompletedActor();
	UnloadStreamingLevel();

	Super::EndPlay(EndPlayReason);
}

void UHBT_BuildAreaComponent::HandleOrderChanged_Native(UHBT_OrderReplicationComponent* Component, const FHBT_TemplateOrder& Order)
{
	HandleOrderChanged(Component, Order);
}

void UHBT_BuildAreaComponent::HandleOrderChanged(UHBT_OrderReplicationComponent* Component, const FHBT_TemplateOrder& NewOrder)
{
	if (NewOrder.State != VisualizedState
		|| NewOrder.TemplateAssetId != VisualizedTemplateAssetId
		|| NewOrder.bRepairedFallback != bVisualizedRepairedFallback)
	{
		TransitionTo(NewOrder.State, NewOrder);
	}
}

void UHBT_BuildAreaComponent::RefreshVisualization()
{
	if (UHBT_OrderReplicationComponent* OrderComp = ResolveOrderComponent())
	{
		const FHBT_TemplateOrder& Order = OrderComp->GetOrder();
		TransitionTo(Order.State, Order);
	}
	else
	{
		// 没有 OrderComp -> 视为 None 状态。
		TransitionTo(EHBT_OrderState::None, FHBT_TemplateOrder());
	}
}

void UHBT_BuildAreaComponent::TransitionTo(EHBT_OrderState NewState, const FHBT_TemplateOrder& Order)
{
	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("HBT_BuildArea: %s transition %d -> %d on %s."),
		*GetNameSafe(GetOwner()), static_cast<int32>(VisualizedState), static_cast<int32>(NewState),
		*GetNameSafe(GetOwner()));

	// 已经在目标状态、且目标状态相关资源（CompletedActor / StreamingLevel）已存在，
	// 直接返回，避免 RefreshVisualization() 在 Completed 态被调用时再 spawn 一份完成态实体
	// （DestroyCompletedActor 只在 NewState != Completed 时才会执行）。
	if (NewState == VisualizedState && NewState == EHBT_OrderState::Completed
		&& Order.TemplateAssetId == VisualizedTemplateAssetId
		&& Order.bRepairedFallback == bVisualizedRepairedFallback)
	{
		if (CurrentCompletedActor.IsValid() || CurrentStreamingLevel.IsValid() || bPendingCompletedSpawn || bReplicatedCompletedVisualHandled)
		{
			return;
		}
	}

	UpdateAirWall(NewState);

	const bool bCompletedVisualChanged = (Order.TemplateAssetId != VisualizedTemplateAssetId)
		|| (Order.bRepairedFallback != bVisualizedRepairedFallback);

	VisualizedState = NewState;
	VisualizedTemplateAssetId = Order.TemplateAssetId;
	bVisualizedRepairedFallback = Order.bRepairedFallback;

	// 清理上一次的 stage / completed actor 与 streaming 关卡（按目标状态决定哪些保留）。
	DestroyStageActor();
	if (NewState != EHBT_OrderState::Completed || bCompletedVisualChanged)
	{
		DestroyCompletedActor();
		UnloadStreamingLevel();
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		VisualizedState = NewState;
		return;
	}

	const FTransform SpawnTransform = GetComponentTransform();
	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = GetOwner();
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	switch (NewState)
	{
	case EHBT_OrderState::None:
		{
			if (TSubclassOf<AActor> ActorClass = EmptyStageActorClass.LoadSynchronous())
			{
				AActor* Stage = World->SpawnActor<AActor>(ActorClass, SpawnTransform, SpawnParams);
				// 围挡 / 空气墙是各端各自本地 SpawnActor 的纯视觉/阻挡 actor，不应参与复制；
				// 若 BP 类不慎勾了 bReplicates=true，服务端的实例会被自动复制到客户端，与
				// 客户端本地 Spawn 出来的实例同处一地，造成穿模 / 双重碰撞 / 双重 destroy。
				if (Stage)
				{
					Stage->SetReplicates(false);
				}
				CurrentStageActor = Stage;
			}
		}
		break;

	case EHBT_OrderState::Building:
		{
			TSubclassOf<AActor> ActorClass = nullptr;
			if (UHBT_TemplateRegistry* Registry = UHBT_TemplateRegistry::Get(this))
			{
				if (UHBT_TemplateAssetDefinition* TemplateDef = Registry->FindByAssetId(Order.TemplateAssetId))
				{
					ActorClass = TemplateDef->ConstructionStageActorClass.LoadSynchronous();
				}
			}
			if (!ActorClass)
			{
				ActorClass = DefaultConstructionStageActorClass.LoadSynchronous();
			}
			if (ActorClass)
			{
				AActor* Stage = World->SpawnActor<AActor>(ActorClass, SpawnTransform, SpawnParams);
				// 同 None 分支注释：脚手架是本地 spawn 的，不能让服务端的实例自动复制过来。
				if (Stage)
				{
					Stage->SetReplicates(false);
				}
				CurrentStageActor = Stage;
			}
		}
		break;

	case EHBT_OrderState::Completed:
		{
			const bool bAuthority = GetOwner() && GetOwner()->HasAuthority();
			auto HandleCompletedVisualFailure = [this, World, &SpawnTransform, &Order, bAuthority](const TCHAR* Reason)
			{
				if (Order.bRepairedFallback)
				{
					AActor* Fallback = SpawnRepairedFallbackActor(World, SpawnTransform, GetOwner());
					CurrentCompletedActor = Fallback;
					if (bAuthority)
					{
						if (UHBT_OrderReplicationComponent* OrderComp = ResolveOrderComponent())
						{
							const FGuid Id = Fallback ? FGuid::NewGuid() : FGuid();
							OrderComp->ServerSetCompletedActorId(Id);
						}
					}
					else
					{
						bReplicatedCompletedVisualHandled = true;
					}
					return;
				}

				UE_LOG(LogHomelandBuilder, Warning, TEXT("HBT_BuildArea: %s on %s; setting state to RepairNeeded."), Reason, *GetNameSafe(GetOwner()));
				if (bAuthority)
				{
					if (UHBT_OrderReplicationComponent* OrderComp = ResolveOrderComponent())
					{
						FHBT_TemplateOrder RepairOrder = Order;
						RepairOrder.State = EHBT_OrderState::RepairNeeded;
						OrderComp->ServerSetOrder(RepairOrder);
					}
				}
			};

			UHBT_TemplateRegistry* Registry = UHBT_TemplateRegistry::Get(this);
			UHBT_TemplateAssetDefinition* TemplateDef = Registry ? Registry->FindByAssetId(Order.TemplateAssetId) : nullptr;
			if (!TemplateDef)
			{
				HandleCompletedVisualFailure(*FString::Printf(TEXT("Completed template asset %s not resolved"), *Order.TemplateAssetId.ToString()));
				break;
			}

			// 路径 1：CompletedActorClass。若可复制则仅服务端生成；若不可复制则两端各自本地生成。
			if (TemplateDef->HasCompletedActorClass())
			{
				if (bPendingCompletedSpawn || CurrentCompletedActor.IsValid() || bReplicatedCompletedVisualHandled)
				{
					break;
				}
				bPendingCompletedSpawn = true;

				// 关键：Completed 阶段同帧 DestroyStageActor + SpawnActor 会让 Chaos PhysicsScene 的 AABBTree
				// 在同帧 destroy 旧节点 + insert 新节点时形成内部循环引用，导致 QueryImp 自递归 stack overflow。
				// 把 SpawnActor 延迟到下一帧，让物理 scene 完成上一帧的 destroy 清理后再 spawn 新 actor。
				TSoftClassPtr<AActor> SoftCls = TemplateDef->CompletedActorClass;
				const FTransform CapturedTransform = SpawnTransform;
				FActorSpawnParameters CapturedParams = SpawnParams;
				TWeakObjectPtr<UHBT_BuildAreaComponent> WeakSelf(this);
				TWeakObjectPtr<UWorld> WeakWorld(World);

				CompletedSpawnTimerHandle = World->GetTimerManager().SetTimerForNextTick([WeakSelf, WeakWorld, SoftCls, CapturedTransform, CapturedParams, Order, bAuthority]() mutable
				{
					UHBT_BuildAreaComponent* Self = WeakSelf.Get();
					UWorld* W = WeakWorld.Get();
					if (!Self || !W) return;
					Self->CompletedSpawnTimerHandle.Invalidate();
					Self->bPendingCompletedSpawn = false;
					// 重新校验：可能在等待下一帧期间 Order 状态或模板又变了（例如玩家取消订单或读档替换）。
					if (Self->VisualizedState != EHBT_OrderState::Completed
						|| Self->VisualizedTemplateAssetId != Order.TemplateAssetId
						|| Self->bVisualizedRepairedFallback != Order.bRepairedFallback)
					{
						UE_LOG(LogHomelandBuilder, Verbose, TEXT("HBT_BuildArea: deferred completed-spawn aborted; state changed."));
						return;
					}
					TSubclassOf<AActor> ActorClass = SoftCls.LoadSynchronous();
					if (!ActorClass)
					{
						if (Order.bRepairedFallback)
						{
							AActor* Fallback = SpawnRepairedFallbackActor(W, CapturedTransform, Self->GetOwner());
							Self->CurrentCompletedActor = Fallback;
							if (bAuthority)
							{
								if (UHBT_OrderReplicationComponent* OrderComp = Self->ResolveOrderComponent())
								{
									const FGuid Id = Fallback ? FGuid::NewGuid() : FGuid();
									OrderComp->ServerSetCompletedActorId(Id);
								}
							}
							else
							{
								Self->bReplicatedCompletedVisualHandled = true;
							}
							return;
						}

						UE_LOG(LogHomelandBuilder, Warning, TEXT("HBT_BuildArea: Failed to load CompletedActorClass; setting state to RepairNeeded."));
						if (bAuthority)
						{
							if (UHBT_OrderReplicationComponent* OrderComp = Self->ResolveOrderComponent())
							{
								FHBT_TemplateOrder RepairOrder = Order;
								RepairOrder.State = EHBT_OrderState::RepairNeeded;
								OrderComp->ServerSetOrder(RepairOrder);
							}
						}
						return;
					}

					const AActor* CDO = Cast<AActor>(ActorClass->GetDefaultObject());
					const bool bReplicatedClass = CDO && CDO->GetIsReplicated();

					// 若类已勾选 bReplicates，仅在服务端生成并通过网络自动复制到客户端；客户端跳过本地 Spawn 并标记已处理防定时器抖动
					if (bReplicatedClass && !bAuthority)
					{
						Self->bReplicatedCompletedVisualHandled = true;
						return;
					}

					AActor* Completed = W->SpawnActor<AActor>(ActorClass, CapturedTransform, CapturedParams);
					if (!Completed)
					{
						if (Order.bRepairedFallback)
						{
							Completed = SpawnRepairedFallbackActor(W, CapturedTransform, Self->GetOwner());
						}
						else if (bAuthority)
						{
							UE_LOG(LogHomelandBuilder, Warning, TEXT("HBT_BuildArea: SpawnActor failed for CompletedActorClass; setting state to RepairNeeded."));
							if (UHBT_OrderReplicationComponent* OrderComp = Self->ResolveOrderComponent())
							{
								FHBT_TemplateOrder RepairOrder = Order;
								RepairOrder.State = EHBT_OrderState::RepairNeeded;
								OrderComp->ServerSetOrder(RepairOrder);
							}
							return;
						}
					}

					if (Completed && !bReplicatedClass)
					{
						Completed->SetReplicates(false);
					}

					Self->CurrentCompletedActor = Completed;
					if (bAuthority)
					{
						if (UHBT_OrderReplicationComponent* OrderComp = Self->ResolveOrderComponent())
						{
							const FGuid Id = Completed ? FGuid::NewGuid() : FGuid();
							OrderComp->ServerSetCompletedActorId(Id);
						}
					}
				});
				break;
			}

			// 路径 2：CompletedTemplateLevel（每端本地 LoadLevelInstance；不参与复制）。
			if (TemplateDef->HasCompletedTemplateLevel())
			{
				const TSoftObjectPtr<UWorld>& LevelPtr = TemplateDef->CompletedTemplateLevel;
				const FString LongLevelName = LevelPtr.ToSoftObjectPath().GetLongPackageName();
				if (!LongLevelName.IsEmpty())
				{
					bool bSuccess = false;
					ULevelStreamingDynamic* Streaming = ULevelStreamingDynamic::LoadLevelInstance(
						World, LongLevelName,
						SpawnTransform.GetLocation(),
						SpawnTransform.Rotator(),
						bSuccess);
					if (bSuccess && Streaming)
					{
						CurrentStreamingLevel = Streaming;
					}
					else
					{
						HandleCompletedVisualFailure(*FString::Printf(TEXT("LoadLevelInstance failed for %s"), *LongLevelName));
					}
				}
				else
				{
					HandleCompletedVisualFailure(TEXT("CompletedTemplateLevel resolved to empty package name"));
				}
				break;
			}

			// 路径 3：CompletedActorClass 与 CompletedTemplateLevel 均为空（配置缺失）
			HandleCompletedVisualFailure(TEXT("Template has neither CompletedActorClass nor CompletedTemplateLevel"));
		}
		break;

	case EHBT_OrderState::RepairNeeded:
		{
			TSubclassOf<AActor> ActorClass = nullptr;
			if (UHBT_TemplateRegistry* Registry = UHBT_TemplateRegistry::Get(this))
			{
				if (UHBT_TemplateAssetDefinition* TemplateDef = Registry->FindByAssetId(Order.TemplateAssetId))
				{
					ActorClass = TemplateDef->ConstructionStageActorClass.LoadSynchronous();
				}
			}
			if (!ActorClass)
			{
				ActorClass = DefaultConstructionStageActorClass.LoadSynchronous();
			}
			if (ActorClass)
			{
				AActor* Stage = World->SpawnActor<AActor>(ActorClass, SpawnTransform, SpawnParams);
				if (Stage) Stage->SetReplicates(false);
				CurrentStageActor = Stage;
			}
		}
		break;

	default:
		break;
	}
}

void UHBT_BuildAreaComponent::DestroyStageActor()
{
	if (AActor* Stage = CurrentStageActor.Get())
	{
		Stage->Destroy();
	}
	CurrentStageActor.Reset();
}

void UHBT_BuildAreaComponent::DestroyCompletedActor()
{
	if (UWorld* W = GetWorld())
	{
		W->GetTimerManager().ClearTimer(CompletedSpawnTimerHandle);
	}
	CompletedSpawnTimerHandle.Invalidate();

	// 完成态 Actor 若可复制仅 Authority 端 Destroy，不可复制则两端各自本地 Destroy。
	if (AActor* Completed = CurrentCompletedActor.Get())
	{
		if (!Completed->GetIsReplicated() || Completed->HasAuthority())
		{
			Completed->Destroy();
		}
	}
	CurrentCompletedActor.Reset();
	bPendingCompletedSpawn = false;
	bReplicatedCompletedVisualHandled = false;
}

void UHBT_BuildAreaComponent::UnloadStreamingLevel()
{
	if (ULevelStreamingDynamic* Streaming = CurrentStreamingLevel.Get())
	{
		Streaming->SetShouldBeLoaded(false);
		Streaming->SetShouldBeVisible(false);
		// 只置 ShouldBeLoaded/Visible 的话，LoadLevelInstance 造出来的 ULevelStreamingDynamic
		// 仍然挂在 World->StreamingLevels 里。玩家反复「下单 → 完成 → 取消」会不断堆积这些实例，
		// 每次 UpdateLevelStreaming 都要遍历它们。请求卸载并从世界移除才是完整清理。
		Streaming->SetIsRequestingUnloadAndRemoval(true);
	}
	CurrentStreamingLevel.Reset();
}

void UHBT_BuildAreaComponent::UpdateAirWall(EHBT_OrderState NewState)
{
	AHBT_TemplateParcelActor* Parcel = GetOwningParcel();
	if (!Parcel)
	{
		return;
	}

	const bool bShouldBlock = bUseAirWallBlocker && (NewState != EHBT_OrderState::Completed);
	Parcel->SetParcelBlockerEnabled(bShouldBlock);
}
