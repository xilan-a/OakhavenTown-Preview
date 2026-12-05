// Copyright @Xilan

#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Settings/GWM_MapSettings.h"
#include "Data/GWM_MapDataAsset.h"
#include "Solvers/GWM_TrackingMath.h"
#include "GameplayTagAssetInterface.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "EngineUtils.h"

#define LOCTEXT_NAMESPACE "GWM_QuestTrackingSubsystem"

namespace GWM_QuestTrackingInternal
{
	static bool IsDedicatedServerWorld(const UWorld* World)
	{
		return IsRunningDedicatedServer() || (World && World->IsNetMode(NM_DedicatedServer));
	}

	static bool IsFiniteVector(const FVector& Vec)
	{
		return FMath::IsFinite(Vec.X) && FMath::IsFinite(Vec.Y) && FMath::IsFinite(Vec.Z);
	}

	static int32 NormalizePaletteIndex(int32 SlotIndex, int32 Count)
	{
		if (Count <= 0) return 0;
		return ((SlotIndex % Count) + Count) % Count;
	}

	static FGuid MakeUniqueDeterministicGuid(const FString& BaseSeed, TSet<FGuid>& UsedIds)
	{
		FGuid Candidate = FGuid::NewDeterministicGuid(BaseSeed);
		if (!UsedIds.Contains(Candidate))
		{
			UsedIds.Add(Candidate);
			return Candidate;
		}

		int32 Suffix = 1;
		while (true)
		{
			Candidate = FGuid::NewDeterministicGuid(FString::Printf(TEXT("%s_Dup_%d"), *BaseSeed, Suffix++));
			if (!UsedIds.Contains(Candidate))
			{
				UsedIds.Add(Candidate);
				return Candidate;
			}
		}
	}
}

// ===== KCD2 风格颜色调色盘（名称与 RGB 100% 一一对应） =====
const TArray<FLinearColor>& UGWM_QuestTrackingSubsystem::GetColorPalette()
{
	static const TArray<FLinearColor> Palette = {
		FLinearColor(1.0f, 0.78f, 0.15f, 1.0f),   // 0: 金色 (Golden)
		FLinearColor(0.28f, 0.63f, 0.96f, 1.0f),  // 1: 天蓝 (Sky Blue)
		FLinearColor(0.85f, 0.25f, 0.30f, 1.0f),  // 2: 深红 (Crimson)
		FLinearColor(0.38f, 0.80f, 0.42f, 1.0f),  // 3: 翠绿 (Emerald)
		FLinearColor(0.70f, 0.42f, 0.90f, 1.0f),  // 4: 紫罗兰 (Violet)
		FLinearColor(0.95f, 0.55f, 0.18f, 1.0f),  // 5: 琥珀 (Amber)
		FLinearColor(0.18f, 0.83f, 0.78f, 1.0f),  // 6: 青绿 (Teal)
		FLinearColor(0.92f, 0.42f, 0.65f, 1.0f),  // 7: 玫瑰 (Rose)
	};
	return Palette;
}

int32 UGWM_QuestTrackingSubsystem::GetQuestPaletteCount()
{
	return GetColorPalette().Num();
}

FLinearColor UGWM_QuestTrackingSubsystem::GetQuestPaletteColor(int32 SlotIndex)
{
	const TArray<FLinearColor>& Palette = GetColorPalette();
	if (Palette.Num() == 0) return FLinearColor::White;
	return Palette[GWM_QuestTrackingInternal::NormalizePaletteIndex(SlotIndex, Palette.Num())];
}

FText UGWM_QuestTrackingSubsystem::GetQuestPaletteColorName(int32 SlotIndex)
{
	const int32 Count = GetQuestPaletteCount();
	if (Count <= 0) return FText::GetEmpty();

	switch (GWM_QuestTrackingInternal::NormalizePaletteIndex(SlotIndex, Count))
	{
	case 0: return LOCTEXT("PaletteColor_Golden", "Golden");
	case 1: return LOCTEXT("PaletteColor_SkyBlue", "Sky Blue");
	case 2: return LOCTEXT("PaletteColor_Crimson", "Crimson");
	case 3: return LOCTEXT("PaletteColor_Emerald", "Emerald");
	case 4: return LOCTEXT("PaletteColor_Violet", "Violet");
	case 5: return LOCTEXT("PaletteColor_Amber", "Amber");
	case 6: return LOCTEXT("PaletteColor_Teal", "Teal");
	case 7: return LOCTEXT("PaletteColor_Rose", "Rose");
	default: return FText::GetEmpty();
	}
}

bool UGWM_QuestTrackingSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer)) return false;
	const UWorld* OuterWorld = Cast<UWorld>(Outer);
	if (GWM_QuestTrackingInternal::IsDedicatedServerWorld(OuterWorld)) return false;
	return true;
}

void UGWM_QuestTrackingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// 确保 MapManagerSubsystem 与 TrackingSubsystem 先初始化
	Collection.InitializeDependency<UGWM_MapManagerSubsystem>();
	Collection.InitializeDependency<UGWM_TrackingSubsystem>();

	ActiveConfigChangedHandle = UGWM_MapSettings::OnActiveConfigChanged.AddUObject(
		this, &UGWM_QuestTrackingSubsystem::HandleActiveConfigChanged);

	if (UWorld* World = GetWorld())
	{
		if (!GWM_QuestTrackingInternal::IsDedicatedServerWorld(World))
		{
			if (UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>())
			{
				TrackingSub->RegisterTrackingProvider(this);
			}
		}

		WorldBeginPlayHandle = World->OnWorldBeginPlay.AddUObject(
			this, &UGWM_QuestTrackingSubsystem::HandleWorldBeginPlay);

		if (World->HasBegunPlay())
		{
			RefreshDynamicTrackingTimer();
		}
	}
}

void UGWM_QuestTrackingSubsystem::Deinitialize()
{
	if (ActiveConfigChangedHandle.IsValid())
	{
		UGWM_MapSettings::OnActiveConfigChanged.Remove(ActiveConfigChangedHandle);
		ActiveConfigChangedHandle.Reset();
	}

	if (UWorld* World = GetWorld())
	{
		if (WorldBeginPlayHandle.IsValid())
		{
			World->OnWorldBeginPlay.Remove(WorldBeginPlayHandle);
			WorldBeginPlayHandle.Reset();
		}
		World->GetTimerManager().ClearTimer(DynamicTrackingTimerHandle);
		if (UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>())
		{
			TrackingSub->UnregisterTrackingProvider(this);
		}
	}

	RegisteredProviders.Empty();
	PushedQuestSources.Empty();
	RegisteredTrackableActors.Empty();
	CachedTrackableActors.Empty();
	CachedQuestPOIs.Empty();
	PendingDynamicQuests.Empty();
	QuestAssignments.Empty();
	FailedLookupCooldownMap.Empty();
	bCacheDirty = true;
	bIsRebuildingCache = false;

	Super::Deinitialize();
}

void UGWM_QuestTrackingSubsystem::RefreshDynamicTrackingTimer()
{
	UWorld* World = GetWorld();
	if (!World) return;

	if (GWM_QuestTrackingInternal::IsDedicatedServerWorld(World))
	{
		World->GetTimerManager().ClearTimer(DynamicTrackingTimerHandle);
		if (UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>())
		{
			TrackingSub->UnregisterTrackingProvider(this);
		}
		return;
	}

	const float RawScale = UGWM_MapSettings::GetActiveConfig().QuestDynamicTargetUpdateIntervalScale;
	const float SafeScale = FMath::IsFinite(RawScale) ? FMath::Max(0.1f, RawScale) : 1.0f;
	const float EffectiveInterval = FMath::Max(0.05f, 0.5f * SafeScale);
	World->GetTimerManager().SetTimer(
		DynamicTrackingTimerHandle,
		this,
		&UGWM_QuestTrackingSubsystem::UpdateDynamicTargetLocations,
		EffectiveInterval,
		true);
}

void UGWM_QuestTrackingSubsystem::HandleWorldBeginPlay()
{
	RefreshDynamicTrackingTimer();
}

void UGWM_QuestTrackingSubsystem::HandleActiveConfigChanged()
{
	if (UWorld* World = GetWorld())
	{
		if (World->GetTimerManager().IsTimerActive(DynamicTrackingTimerHandle) || World->HasBegunPlay())
		{
			RefreshDynamicTrackingTimer();
		}
	}

	bCacheDirty = true;
	RebuildQuestPOICacheInternal(/*bShouldBroadcast=*/ true);
}

float UGWM_QuestTrackingSubsystem::ResolveDefaultArrivalRadius() const
{
	constexpr float FallbackArrivalRadius = 500.0f;
	if (UWorld* World = GetWorld())
	{
		if (const UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			const UGWM_MapDataAsset* Asset = MapSub->GetMapDataAsset();
			if (IsValid(Asset) && FMath::IsFinite(Asset->TrackingArrivalDistance) && Asset->TrackingArrivalDistance > 0.0f) return Asset->TrackingArrivalDistance;
		}
	}
	return FallbackArrivalRadius;
}

void UGWM_QuestTrackingSubsystem::RegisterQuestProvider(TScriptInterface<IGWM_QuestPOIProviderInterface> Provider)
{
	if (!IsValid(Provider.GetObject())) return;

	if (!RegisteredProviders.Contains(Provider))
	{
		RegisteredProviders.Add(Provider);
		bCacheDirty = true;
		ForceRefresh();
	}
}

void UGWM_QuestTrackingSubsystem::UnregisterQuestProvider(TScriptInterface<IGWM_QuestPOIProviderInterface> Provider)
{
	if (!Provider.GetObject()) return;

	if (RegisteredProviders.Remove(Provider) > 0)
	{
		bCacheDirty = true;
		ForceRefresh();
	}
}

void UGWM_QuestTrackingSubsystem::UpdateQuestSources(UObject* SourceOwner, const TArray<FGWM_QuestSourceData>& InSources)
{
	if (!IsValid(SourceOwner)) return;

	PushedQuestSources.Add(SourceOwner, InSources);
	bCacheDirty = true;
	ForceRefresh();
}

void UGWM_QuestTrackingSubsystem::RemoveQuestSources(UObject* SourceOwner)
{
	if (!SourceOwner) return;

	if (PushedQuestSources.Remove(SourceOwner) > 0)
	{
		bCacheDirty = true;
		ForceRefresh();
	}
}

void UGWM_QuestTrackingSubsystem::RegisterTrackableActor(const FGameplayTag& TargetTag, AActor* TargetActor)
{
	if (!TargetTag.IsValid() || !IsValid(TargetActor)) return;

	RegisteredTrackableActors.Add(TargetTag, TargetActor);
	CachedTrackableActors.Add(TargetTag, TargetActor);
	FailedLookupCooldownMap.Remove(TargetTag);
	bCacheDirty = true;

	// 在写入口主动重建并广播，避免延迟到 Slate NativePaint 的 const Getter 中触发扫描
	if (RegisteredProviders.Num() > 0 || PushedQuestSources.Num() > 0 || CachedQuestPOIs.Num() > 0 || PendingDynamicQuests.Num() > 0)
	{
		RebuildQuestPOICacheInternal(/*bShouldBroadcast=*/ true);
	}
}

void UGWM_QuestTrackingSubsystem::UnregisterTrackableActor(const FGameplayTag& TargetTag, AActor* TargetActor)
{
	if (!TargetTag.IsValid()) return;

	if (TWeakObjectPtr<AActor>* Found = RegisteredTrackableActors.Find(TargetTag))
	{
		if (Found->Get() == TargetActor)
		{
			RegisteredTrackableActors.Remove(TargetTag);
		}
	}
	if (TWeakObjectPtr<AActor>* Cached = CachedTrackableActors.Find(TargetTag))
	{
		if (Cached->Get() == TargetActor)
		{
			CachedTrackableActors.Remove(TargetTag);
		}
	}
	bCacheDirty = true;

	if (RegisteredProviders.Num() > 0 || PushedQuestSources.Num() > 0 || CachedQuestPOIs.Num() > 0 || PendingDynamicQuests.Num() > 0)
	{
		RebuildQuestPOICacheInternal(/*bShouldBroadcast=*/ true);
	}
}

bool UGWM_QuestTrackingSubsystem::FindTrackableTargetLocation(const FGameplayTag& TargetTag, FVector& OutLocation) const
{
	UWorld* World = GetWorld();
	if (!World || !TargetTag.IsValid()) return false;

	auto ResolveTrackableInterface = [](AActor* InActor, FGameplayTag& OutTag, bool& bOutActive, FVector& OutLoc) -> bool
	{
		if (!IsValid(InActor)) return false;

		// 1. 若为原生 C++ 实现了该接口 (或者继承了该接口基类)
		if (IGWM_TrackableTargetInterface* Native = Cast<IGWM_TrackableTargetInterface>(InActor))
		{
			static const FName TagFuncName(TEXT("GWM_GetTrackableTargetTag"));
			static const FName ActiveFuncName(TEXT("GWM_IsTrackableTargetActive"));
			static const FName LocFuncName(TEXT("GWM_GetTrackableTargetLocation"));

			UFunction* TagFunc = InActor->FindFunction(TagFuncName);
			OutTag = (TagFunc && !TagFunc->HasAnyFunctionFlags(FUNC_Native))
				? IGWM_TrackableTargetInterface::Execute_GWM_GetTrackableTargetTag(InActor)
				: Native->GWM_GetTrackableTargetTag_Implementation();

			UFunction* ActiveFunc = InActor->FindFunction(ActiveFuncName);
			bOutActive = (ActiveFunc && !ActiveFunc->HasAnyFunctionFlags(FUNC_Native))
				? IGWM_TrackableTargetInterface::Execute_GWM_IsTrackableTargetActive(InActor)
				: Native->GWM_IsTrackableTargetActive_Implementation();

			UFunction* LocFunc = InActor->FindFunction(LocFuncName);
			const FVector Loc = (LocFunc && !LocFunc->HasAnyFunctionFlags(FUNC_Native))
				? IGWM_TrackableTargetInterface::Execute_GWM_GetTrackableTargetLocation(InActor)
				: Native->GWM_GetTrackableTargetLocation_Implementation();

			const bool bUseActorLoc = Loc.IsZero() || !GWM_QuestTrackingInternal::IsFiniteVector(Loc);
			OutLoc = bUseActorLoc ? InActor->GetActorLocation() : Loc;
			return true;
		}

		// 2. 纯蓝图实现（无 C++ 原生接口基类）
		if (InActor->GetClass()->ImplementsInterface(UGWM_TrackableTargetInterface::StaticClass()))
		{
			OutTag = IGWM_TrackableTargetInterface::Execute_GWM_GetTrackableTargetTag(InActor);
			bOutActive = IGWM_TrackableTargetInterface::Execute_GWM_IsTrackableTargetActive(InActor);
			const FVector Loc = IGWM_TrackableTargetInterface::Execute_GWM_GetTrackableTargetLocation(InActor);
			const bool bUseActorLoc = Loc.IsZero() || !GWM_QuestTrackingInternal::IsFiniteVector(Loc);
			OutLoc = bUseActorLoc ? InActor->GetActorLocation() : Loc;
			return true;
		}

		return false;
	};

	auto TryResolveRegisteredActorLocation = [&ResolveTrackableInterface, &TargetTag](AActor* InActor, FVector& OutLoc) -> bool
	{
		if (!IsValid(InActor)) return false;

		FGameplayTag ResolvedTag;
		bool bActive = true;
		if (ResolveTrackableInterface(InActor, ResolvedTag, bActive, OutLoc))
		{
			if (!bActive) return false;
			if (ResolvedTag.IsValid() && !ResolvedTag.MatchesTagExact(TargetTag)) return false;
			return GWM_QuestTrackingInternal::IsFiniteVector(OutLoc);
		}

		OutLoc = InActor->GetActorLocation();
		return GWM_QuestTrackingInternal::IsFiniteVector(OutLoc);
	};

	// 对通过场景扫描发现（非显式注册）的 Actor，完整按 5 路统一精确匹配语义复检标签有效性
	auto DoesActorMatchTargetTag = [&ResolveTrackableInterface, &TargetTag](AActor* InActor, FVector& OutLoc) -> bool
	{
		if (!IsValid(InActor)) return false;

		// 3.1 检查 IGWM_TrackableTargetInterface (支持 C++ 原生实现与蓝图重写)
		FGameplayTag FoundInterfaceTag;
		bool bTargetActive = true;
		FVector FoundInterfaceLoc = FVector::ZeroVector;
		if (ResolveTrackableInterface(InActor, FoundInterfaceTag, bTargetActive, FoundInterfaceLoc))
		{
			if (!bTargetActive) return false;
			if (FoundInterfaceTag.MatchesTagExact(TargetTag))
			{
				OutLoc = FoundInterfaceLoc;
				return GWM_QuestTrackingInternal::IsFiniteVector(OutLoc);
			}
		}

		// 3.2 检查原生 GameplayTagAssetInterface（统一精确匹配 HasTagExact）
		if (const IGameplayTagAssetInterface* TagInterface = Cast<IGameplayTagAssetInterface>(InActor))
		{
			FGameplayTagContainer OwnedTags;
			TagInterface->GetOwnedGameplayTags(OwnedTags);
			if (OwnedTags.HasTagExact(TargetTag))
			{
				OutLoc = InActor->GetActorLocation();
				return GWM_QuestTrackingInternal::IsFiniteVector(OutLoc);
			}
		}

		// 3.3 反射检查 GetNPCTag 函数（补 !FUNC_Static 与严格签名校验）
		if (UFunction* Func = InActor->FindFunction(TEXT("GetNPCTag")))
		{
			const FStructProperty* ReturnProp = CastField<FStructProperty>(Func->GetReturnProperty());
			if (!Func->HasAnyFunctionFlags(FUNC_Static)
				&& Func->NumParms == 1
				&& ReturnProp
				&& ReturnProp->Struct == TBaseStructure<FGameplayTag>::Get()
				&& Func->ParmsSize == sizeof(FGameplayTag))
			{
				FGameplayTag FoundTag;
				InActor->ProcessEvent(Func, &FoundTag);
				if (FoundTag.MatchesTagExact(TargetTag))
				{
					OutLoc = InActor->GetActorLocation();
					return GWM_QuestTrackingInternal::IsFiniteVector(OutLoc);
				}
			}
		}

		// 3.4 反射检查 NPCTag 属性（严格校验属性类型是否为 FGameplayTag）
		if (FProperty* Prop = InActor->GetClass()->FindPropertyByName(TEXT("NPCTag")))
		{
			if (const FStructProperty* StructProp = CastField<FStructProperty>(Prop))
			{
				if (StructProp->Struct == TBaseStructure<FGameplayTag>::Get())
				{
					if (const FGameplayTag* PropTag = StructProp->ContainerPtrToValuePtr<FGameplayTag>(InActor))
					{
						if (PropTag->MatchesTagExact(TargetTag))
						{
							OutLoc = InActor->GetActorLocation();
							return GWM_QuestTrackingInternal::IsFiniteVector(OutLoc);
						}
					}
				}
			}
		}

		// 3.5 检查 Actor Tags
		if (InActor->ActorHasTag(TargetTag.GetTagName()))
		{
			OutLoc = InActor->GetActorLocation();
			return GWM_QuestTrackingInternal::IsFiniteVector(OutLoc);
		}

		return false;
	};

	const TWeakObjectPtr<AActor>* ExplicitRegPtr = RegisteredTrackableActors.Find(TargetTag);
	AActor* ExplicitRegActor = ExplicitRegPtr ? ExplicitRegPtr->Get() : nullptr;

	// 1. 尝试从动态缓存获取（显式注册目标走接口/坐标检验，扫描缓存目标复检标签有效性）
	if (TWeakObjectPtr<AActor>* CachedPtr = CachedTrackableActors.Find(TargetTag))
	{
		if (AActor* Actor = CachedPtr->Get())
		{
			const bool bIsExplicitRegistered = (ExplicitRegActor != nullptr && Actor == ExplicitRegActor);
			const bool bResolved = bIsExplicitRegistered
				? TryResolveRegisteredActorLocation(Actor, OutLocation)
				: DoesActorMatchTargetTag(Actor, OutLocation);
			if (bResolved) return true;
		}
		CachedTrackableActors.Remove(TargetTag);
	}

	// 2. 检查显式注册目标
	if (ExplicitRegActor && TryResolveRegisteredActorLocation(ExplicitRegActor, OutLocation))
	{
		CachedTrackableActors.Add(TargetTag, ExplicitRegActor);
		return true;
	}

	// 负缓存冷却守卫：若此前全场景扫描未找到该 Tag，则在 5.0 秒冷却期内直接跳过昂贵的遍历
	const double CurrentTime = World->GetTimeSeconds();
	if (const double* NextAllowedScanTime = FailedLookupCooldownMap.Find(TargetTag))
	{
		if (CurrentTime < *NextAllowedScanTime) return false;
	}

	// 3. 场景全局遍历查找与自适配解析
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor)) continue;

		if (DoesActorMatchTargetTag(Actor, OutLocation))
		{
			CachedTrackableActors.Add(TargetTag, Actor);
			FailedLookupCooldownMap.Remove(TargetTag);
			return true;
		}
	}

	// 未能找到目标，记录 5.0 秒负缓存，避免每 0.5 秒全表扫描造成卡顿尖峰
	FailedLookupCooldownMap.Add(TargetTag, CurrentTime + 5.0);
	return false;
}

void UGWM_QuestTrackingSubsystem::EnsureQuestAssignment(const FGameplayTag& QuestTag, int32 StageOrdinal)
{
	const TArray<FLinearColor>& Palette = GetColorPalette();
	const int32 SafeOffset = FMath::Max(0, PaletteIndexOffset);

	if (!QuestAssignments.Contains(QuestTag))
	{
		// 颜色槽位与阶段编号彻底分离，避免不同阶段号或启用 StageNumberOverride 时多任务撞色
		TSet<int32> UsedColorSlots;
		UsedColorSlots.Reserve(QuestAssignments.Num());
		for (const auto& Pair : QuestAssignments)
		{
			UsedColorSlots.Add(Pair.Value.ColorSlotIndex);
		}

		int32 AssignedColorSlot = 0;
		while (UsedColorSlots.Contains(AssignedColorSlot))
		{
			AssignedColorSlot++;
		}

		const FLinearColor Color = Palette.Num() > 0
			? Palette[GWM_QuestTrackingInternal::NormalizePaletteIndex(AssignedColorSlot + SafeOffset, Palette.Num())]
			: FLinearColor::White;
		const int32 FinalStage = (StageNumberOverride > 0)
			? StageNumberOverride
			: ((StageOrdinal > 0) ? StageOrdinal : (AssignedColorSlot + 1));

		FQuestAssignment NewAssignment;
		NewAssignment.ColorSlotIndex = AssignedColorSlot;
		NewAssignment.Color = Color;
		NewAssignment.StageNumber = FinalStage;
		QuestAssignments.Add(QuestTag, NewAssignment);
	}
	else
	{
		FQuestAssignment& Existing = QuestAssignments[QuestTag];
		if (StageNumberOverride > 0)
		{
			Existing.StageNumber = StageNumberOverride;
		}
		else if (StageOrdinal > 0)
		{
			Existing.StageNumber = StageOrdinal;
		}
	}
}

FLinearColor UGWM_QuestTrackingSubsystem::GetQuestColor(const FGameplayTag& QuestTag) const
{
	if (bCacheDirty && !bIsRebuildingCache)
	{
		const_cast<UGWM_QuestTrackingSubsystem*>(this)->RebuildQuestPOICacheInternal(/*bShouldBroadcast=*/ false);
	}

	if (const FQuestAssignment* Assignment = QuestAssignments.Find(QuestTag)) return Assignment->Color;
	return FLinearColor::White;
}

int32 UGWM_QuestTrackingSubsystem::GetQuestNumber(const FGameplayTag& QuestTag) const
{
	if (bCacheDirty && !bIsRebuildingCache)
	{
		const_cast<UGWM_QuestTrackingSubsystem*>(this)->RebuildQuestPOICacheInternal(/*bShouldBroadcast=*/ false);
	}

	if (const FQuestAssignment* Assignment = QuestAssignments.Find(QuestTag)) return Assignment->StageNumber;
	return 0;
}

const TArray<FGWM_QuestPOIEntry>& UGWM_QuestTrackingSubsystem::GetQuestPOIs() const
{
	if (bCacheDirty && !bIsRebuildingCache)
	{
		const_cast<UGWM_QuestTrackingSubsystem*>(this)->RebuildQuestPOICacheInternal(/*bShouldBroadcast=*/ false);
	}
	return CachedQuestPOIs;
}

void UGWM_QuestTrackingSubsystem::ForceRefresh()
{
	FailedLookupCooldownMap.Empty();
	RebuildQuestPOICacheInternal(/*bShouldBroadcast=*/ true);
}

void UGWM_QuestTrackingSubsystem::SetQuestVisualOverride(int32 InPaletteOffset, int32 InStageOverride)
{
	PaletteIndexOffset = FMath::Max(0, InPaletteOffset);
	StageNumberOverride = FMath::Max(0, InStageOverride);
	QuestAssignments.Empty();
	bCacheDirty = true;
	ForceRefresh();
}

void UGWM_QuestTrackingSubsystem::RebuildQuestPOICache()
{
	RebuildQuestPOICacheInternal(/*bShouldBroadcast=*/ true);
}

void UGWM_QuestTrackingSubsystem::RebuildQuestPOICacheInternal(bool bShouldBroadcast)
{
	if (bIsRebuildingCache) return;
	TGuardValue<bool> RebuildGuard(bIsRebuildingCache, true);

	CachedQuestPOIs.Reset();
	PendingDynamicQuests.Reset();

	if (!UGWM_MapSettings::GetActiveConfig().bEnableQuestTracking)
	{
		bCacheDirty = false;
		if (bShouldBroadcast) OnQuestPOIDataUpdated.Broadcast();
		return;
	}

	UWorld* World = GetWorld();
	if (!World) return;
	if (GWM_QuestTrackingInternal::IsDedicatedServerWorld(World)) return;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!MapSub) return;

	TArray<FGWM_QuestSourceData> AllSources;

	// 1. 先清理失效 Provider 并快照有效弱引用，避免蓝图回调内修改数组导致迭代崩溃
	TArray<TWeakObjectPtr<UObject>> ValidProviders;
	ValidProviders.Reserve(RegisteredProviders.Num());
	for (int32 i = RegisteredProviders.Num() - 1; i >= 0; --i)
	{
		UObject* ProviderObj = RegisteredProviders[i].GetObject();
		if (IsValid(ProviderObj))
		{
			ValidProviders.Add(ProviderObj);
		}
		else
		{
			RegisteredProviders.RemoveAt(i);
		}
	}

	for (const TWeakObjectPtr<UObject>& ProviderWeak : ValidProviders)
	{
		if (UObject* ProviderObj = ProviderWeak.Get())
		{
			if (!IsValid(ProviderObj)) continue;
			TArray<FGWM_QuestSourceData> ProviderSources;
			IGWM_QuestPOIProviderInterface::Execute_GWM_GatherQuestTrackingSources(ProviderObj, ProviderSources);
			AllSources.Append(ProviderSources);
		}
	}

	// 2. 收集外部直接推送的数据源
	for (auto It = PushedQuestSources.CreateIterator(); It; ++It)
	{
		if (It.Key().IsValid())
		{
			AllSources.Append(It.Value());
		}
		else
		{
			It.RemoveCurrent();
		}
	}

	TSet<FGameplayTag> ActiveQuestTags;
	TMap<FGameplayTag, int32> QuestSourceOccurrences;
	TSet<FGuid> UsedSubTargetIds;

	for (const FGWM_QuestSourceData& Source : AllSources)
	{
		if (!Source.QuestTag.IsValid()) continue;

		EnsureQuestAssignment(Source.QuestTag, Source.StageOrdinal);
		const FQuestAssignment& Assignment = QuestAssignments[Source.QuestTag];
		ActiveQuestTags.Add(Source.QuestTag);

		const int32 SourceOccurrence = QuestSourceOccurrences.FindOrAdd(Source.QuestTag)++;
		const FString QuestSeedPrefix = (SourceOccurrence == 0)
			? Source.QuestTag.ToString()
			: FString::Printf(TEXT("%s_Src_%d"), *Source.QuestTag.ToString(), SourceOccurrence);

		const int32 DisplayNumber = (StageNumberOverride > 0)
			? StageNumberOverride
			: ((Source.StageOrdinal > 0) ? Source.StageOrdinal : Assignment.StageNumber);

		// 静态位置或区域搜索
		if (Source.bIsSearchArea && Source.WorldLocations.Num() >= 3)
		{
			TArray<FVector> ValidWorldVerts;
			ValidWorldVerts.Reserve(Source.WorldLocations.Num());
			for (const FVector& Location : Source.WorldLocations)
			{
				if (GWM_QuestTrackingInternal::IsFiniteVector(Location)) ValidWorldVerts.Add(Location);
			}

			if (ValidWorldVerts.Num() >= 3)
			{
				FGWM_QuestPOIEntry POIEntry;
				POIEntry.SubTargetId = GWM_QuestTrackingInternal::MakeUniqueDeterministicGuid(
					FString::Printf(TEXT("%s_Area"), *QuestSeedPrefix), UsedSubTargetIds);
				POIEntry.QuestColor = Assignment.Color;
				POIEntry.QuestNumber = DisplayNumber;
				POIEntry.QuestTag = Source.QuestTag;
				POIEntry.QuestTitle = Source.QuestTitle;
				POIEntry.ObjectiveText = Source.ObjectiveText;
				POIEntry.bIsDynamicNPCTarget = false;
				POIEntry.bIsSearchArea = true;

				FVector CenterWorld(0.0, 0.0, 0.0);
				FVector2D CenterUV(0.0, 0.0);
				for (const FVector& Location : ValidWorldVerts)
				{
					const FVector2D UV = MapSub->ConvertWorldToNormalized2D(Location);
					POIEntry.AreaVertices.Add(UV);
					CenterUV += UV;
					CenterWorld += Location;
				}
				const double VertexCount = static_cast<double>(POIEntry.AreaVertices.Num());
				POIEntry.Normalized2D = CenterUV / VertexCount;
				POIEntry.WorldLocation = CenterWorld / VertexCount;
				UGWM_TrackingMath::TriangulatePolygonEarClipping(POIEntry.AreaVertices, POIEntry.AreaTriangleIndices);
				CachedQuestPOIs.Add(POIEntry);
			}
		}
		else
		{
			for (int32 LocIdx = 0; LocIdx < Source.WorldLocations.Num(); ++LocIdx)
			{
				const FVector& Location = Source.WorldLocations[LocIdx];
				if (!GWM_QuestTrackingInternal::IsFiniteVector(Location)) continue;

				FGWM_QuestPOIEntry POIEntry;
				POIEntry.SubTargetId = GWM_QuestTrackingInternal::MakeUniqueDeterministicGuid(
					FString::Printf(TEXT("%s_Loc_%d"), *QuestSeedPrefix, LocIdx), UsedSubTargetIds);
				POIEntry.Normalized2D = MapSub->ConvertWorldToNormalized2D(Location);
				POIEntry.WorldLocation = Location;
				POIEntry.QuestColor = Assignment.Color;
				POIEntry.QuestNumber = DisplayNumber;
				POIEntry.QuestTag = Source.QuestTag;
				POIEntry.QuestTitle = Source.QuestTitle;
				POIEntry.ObjectiveText = Source.ObjectiveText;
				POIEntry.bIsDynamicNPCTarget = false;
				POIEntry.bIsSearchArea = false;
				CachedQuestPOIs.Add(POIEntry);
			}
		}

		// 动态目标 (如 NPC)
		for (const FGameplayTag& DynamicTag : Source.DynamicTargetTags)
		{
			if (!DynamicTag.IsValid()) continue;

			const FGuid DynSubTargetId = GWM_QuestTrackingInternal::MakeUniqueDeterministicGuid(
				FString::Printf(TEXT("%s_Dyn_%s"), *QuestSeedPrefix, *DynamicTag.ToString()), UsedSubTargetIds);

			FVector TargetLocation = FVector::ZeroVector;
			if (FindTrackableTargetLocation(DynamicTag, TargetLocation))
			{
				FGWM_QuestPOIEntry POIEntry;
				POIEntry.SubTargetId = DynSubTargetId;
				POIEntry.Normalized2D = MapSub->ConvertWorldToNormalized2D(TargetLocation);
				POIEntry.WorldLocation = TargetLocation;
				POIEntry.QuestColor = Assignment.Color;
				POIEntry.QuestNumber = DisplayNumber;
				POIEntry.QuestTag = Source.QuestTag;
				POIEntry.QuestTitle = Source.QuestTitle;
				POIEntry.ObjectiveText = Source.ObjectiveText;
				POIEntry.bIsDynamicNPCTarget = true;
				POIEntry.bIsSearchArea = false;
				POIEntry.NPCTag = DynamicTag;
				CachedQuestPOIs.Add(POIEntry);
			}
			else
			{
				FPendingDynamicQuest Pending;
				Pending.SubTargetId = DynSubTargetId;
				Pending.DynamicTag = DynamicTag;
				Pending.QuestTag = Source.QuestTag;
				Pending.DisplayNumber = DisplayNumber;
				Pending.QuestColor = Assignment.Color;
				Pending.QuestTitle = Source.QuestTitle;
				Pending.ObjectiveText = Source.ObjectiveText;
				PendingDynamicQuests.Add(Pending);
			}
		}
	}

	// 清理已结束任务的颜色与编号分配，回收颜色槽位
	TArray<FGameplayTag> TagsToRemove;
	for (const auto& Pair : QuestAssignments)
	{
		if (!ActiveQuestTags.Contains(Pair.Key))
		{
			TagsToRemove.Add(Pair.Key);
		}
	}
	for (const FGameplayTag& Tag : TagsToRemove)
	{
		QuestAssignments.Remove(Tag);
	}

	bCacheDirty = false;
	if (bShouldBroadcast) OnQuestPOIDataUpdated.Broadcast();
}

void UGWM_QuestTrackingSubsystem::UpdateDynamicTargetLocations()
{
	UWorld* World = GetWorld();
	if (!World) return;
	if (GWM_QuestTrackingInternal::IsDedicatedServerWorld(World))
	{
		World->GetTimerManager().ClearTimer(DynamicTrackingTimerHandle);
		return;
	}
	if (!UGWM_MapSettings::GetActiveConfig().bEnableQuestTracking) return;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!MapSub) return;

	if (bCacheDirty)
	{
		RebuildQuestPOICacheInternal(/*bShouldBroadcast=*/ true);
		return;
	}

	bool bHasChanges = false;

	// 快照原有长度：避免本帧刚从 CachedQuestPOIs 退回 PendingDynamicQuests 的目标在同帧被重复查询
	const int32 InitialCachedCount = CachedQuestPOIs.Num();
	const int32 InitialPendingCount = PendingDynamicQuests.Num();

	// 1. 更新已存在动态目标的位置
	for (int32 Idx = InitialCachedCount - 1; Idx >= 0; --Idx)
	{
		FGWM_QuestPOIEntry& Entry = CachedQuestPOIs[Idx];
		if (Entry.bIsDynamicNPCTarget && Entry.NPCTag.IsValid())
		{
			FVector TargetLocation = FVector::ZeroVector;
			if (FindTrackableTargetLocation(Entry.NPCTag, TargetLocation))
			{
				Entry.WorldLocation = TargetLocation;
				const FVector2D NewUV = MapSub->ConvertWorldToNormalized2D(TargetLocation);
				if (!Entry.Normalized2D.Equals(NewUV, 0.0001f))
				{
					Entry.Normalized2D = NewUV;
					bHasChanges = true;
				}
			}
			else
			{
				// 动态目标已失效或死亡：从已缓存 POI 中移除，回退到 PendingDynamicQuests 待重新解析
				FPendingDynamicQuest Pending;
				Pending.SubTargetId = Entry.SubTargetId;
				Pending.QuestTag = Entry.QuestTag;
				Pending.DynamicTag = Entry.NPCTag;
				Pending.QuestColor = Entry.QuestColor;
				Pending.DisplayNumber = Entry.QuestNumber;
				Pending.QuestTitle = Entry.QuestTitle;
				Pending.ObjectiveText = Entry.ObjectiveText;
				PendingDynamicQuests.Add(Pending);
				CachedQuestPOIs.RemoveAt(Idx);
				bHasChanges = true;
			}
		}
	}

	// 2. 仅检查本帧前就已在待解析队列中的动态 NPC（不重复查询步骤 1 刚退回的项）
	for (int32 i = InitialPendingCount - 1; i >= 0; --i)
	{
		const FPendingDynamicQuest& Pending = PendingDynamicQuests[i];
		FVector TargetLocation = FVector::ZeroVector;
		if (FindTrackableTargetLocation(Pending.DynamicTag, TargetLocation))
		{
			FGWM_QuestPOIEntry POIEntry;
			POIEntry.SubTargetId = Pending.SubTargetId.IsValid()
				? Pending.SubTargetId
				: FGuid::NewDeterministicGuid(FString::Printf(TEXT("%s_Dyn_%s"), *Pending.QuestTag.ToString(), *Pending.DynamicTag.ToString()));
			POIEntry.Normalized2D = MapSub->ConvertWorldToNormalized2D(TargetLocation);
			POIEntry.WorldLocation = TargetLocation;
			POIEntry.QuestColor = Pending.QuestColor;
			POIEntry.QuestNumber = Pending.DisplayNumber;
			POIEntry.QuestTag = Pending.QuestTag;
			POIEntry.QuestTitle = Pending.QuestTitle;
			POIEntry.ObjectiveText = Pending.ObjectiveText;
			POIEntry.bIsDynamicNPCTarget = true;
			POIEntry.bIsSearchArea = false;
			POIEntry.NPCTag = Pending.DynamicTag;
			CachedQuestPOIs.Add(POIEntry);
			PendingDynamicQuests.RemoveAt(i);
			bHasChanges = true;
		}
	}

	if (bHasChanges)
	{
		OnQuestPOIDataUpdated.Broadcast();
	}
}

bool UGWM_QuestTrackingSubsystem::GWM_ResolveTrackableTarget_Implementation(const FGWM_TrackableId& TargetId, FGWM_TrackingTarget& OutTarget)
{
	if (!UGWM_MapSettings::GetActiveConfig().bEnableQuestTracking) return false;
	if (!TargetId.IsValid()) return false;

	const float DefaultArrivalRadius = ResolveDefaultArrivalRadius();

	// 1. 优先从已缓存的任务 POI 列表查找（直接读取静态与已知目标坐标，杜绝 10Hz 轮询触发全场景 TActorIterator 遍历）
	if (TargetId.SemanticTag.IsValid() || TargetId.StableId.IsValid())
	{
		const TArray<FGWM_QuestPOIEntry>& CachedPOIs = GetQuestPOIs();
		for (const FGWM_QuestPOIEntry& Entry : CachedPOIs)
		{
			const bool bMatchesSubTarget = TargetId.StableId.IsValid() && Entry.SubTargetId.IsValid() && (Entry.SubTargetId == TargetId.StableId);
			const bool bMatchesQuest = TargetId.SemanticTag.IsValid() && Entry.QuestTag.IsValid() && Entry.QuestTag.MatchesTagExact(TargetId.SemanticTag);
			const bool bMatchesNPC = TargetId.SemanticTag.IsValid() && Entry.bIsDynamicNPCTarget && Entry.NPCTag.IsValid() && Entry.NPCTag.MatchesTagExact(TargetId.SemanticTag);
			if (bMatchesSubTarget || (!TargetId.StableId.IsValid() && (bMatchesQuest || bMatchesNPC)))
			{
				FVector ResolvedLoc = Entry.WorldLocation;
				if (Entry.bIsDynamicNPCTarget && Entry.NPCTag.IsValid())
				{
					if (!FindTrackableTargetLocation(Entry.NPCTag, ResolvedLoc)) continue;
				}

				OutTarget = FGWM_TrackingTarget();
				OutTarget.WorldLocation = ResolvedLoc;
				OutTarget.TrackableId = TargetId;
				OutTarget.DisplayName = !Entry.QuestTitle.IsEmpty()
					? Entry.QuestTitle
					: (!Entry.ObjectiveText.IsEmpty()
						? Entry.ObjectiveText
						: FText::FromName(TargetId.SemanticTag.IsValid() ? TargetId.SemanticTag.GetTagName() : Entry.QuestTag.GetTagName()));
				OutTarget.IconTag = Entry.NPCTag.IsValid() ? Entry.NPCTag : Entry.QuestTag;
				OutTarget.DisplayColor = Entry.QuestColor;
				OutTarget.SourceType = EGWM_TrackingSourceType::Quest;
				OutTarget.bCanTrack = true;
				OutTarget.ArrivalRadius = DefaultArrivalRadius;
				return true;
			}
		}

		// 2. 缓存中未命中时，仅允许纯语义 Tag 查询（无具体 StableId）回退扫描动态场景目标，
		// 严禁截胡携带 StableId 的普通 POI / BakedPOI / CustomMarker（防止击穿迷雾 Hidden 状态）
		if (TargetId.StableId.IsValid()) return false;
		if (!TargetId.SemanticTag.IsValid()) return false;

		FVector FoundLocation = FVector::ZeroVector;
		if (FindTrackableTargetLocation(TargetId.SemanticTag, FoundLocation))
		{
			OutTarget = FGWM_TrackingTarget();
			OutTarget.TrackableId = TargetId;
			OutTarget.DisplayName = FText::GetEmpty();
			FLinearColor ResolvedColor = GetQuestColor(TargetId.SemanticTag);
			bool bMatchedSourceColor = false;

			// 优先从 Pending 动态任务中匹配本地化标题与对应任务颜色
			for (const FPendingDynamicQuest& Pending : PendingDynamicQuests)
			{
				if (Pending.DynamicTag.MatchesTagExact(TargetId.SemanticTag) || Pending.QuestTag.MatchesTagExact(TargetId.SemanticTag))
				{
					if (!Pending.QuestTitle.IsEmpty()) OutTarget.DisplayName = Pending.QuestTitle;
					else if (!Pending.ObjectiveText.IsEmpty()) OutTarget.DisplayName = Pending.ObjectiveText;
					ResolvedColor = Pending.QuestColor;
					bMatchedSourceColor = true;
					break;
				}
			}

			// 其次从已推送的源数据中寻找本地化标题与对应任务颜色（补 Pair.Key.IsValid() 守卫）
			if (OutTarget.DisplayName.IsEmpty() || !bMatchedSourceColor)
			{
				for (const auto& Pair : PushedQuestSources)
				{
					if (!Pair.Key.IsValid()) continue;
					for (const FGWM_QuestSourceData& Src : Pair.Value)
					{
						if (Src.QuestTag.MatchesTagExact(TargetId.SemanticTag) || Src.DynamicTargetTags.Contains(TargetId.SemanticTag))
						{
							if (OutTarget.DisplayName.IsEmpty())
							{
								if (!Src.QuestTitle.IsEmpty()) OutTarget.DisplayName = Src.QuestTitle;
								else if (!Src.ObjectiveText.IsEmpty()) OutTarget.DisplayName = Src.ObjectiveText;
							}
							if (!bMatchedSourceColor && Src.QuestTag.IsValid())
							{
								ResolvedColor = GetQuestColor(Src.QuestTag);
								bMatchedSourceColor = true;
							}
							if (!OutTarget.DisplayName.IsEmpty() && bMatchedSourceColor) break;
						}
					}
					if (!OutTarget.DisplayName.IsEmpty() && bMatchedSourceColor) break;
				}
			}

			// 兜底回退至 TagName
			if (OutTarget.DisplayName.IsEmpty())
			{
				OutTarget.DisplayName = FText::FromName(TargetId.SemanticTag.GetTagName());
			}

			OutTarget.IconTag = TargetId.SemanticTag;
			OutTarget.DisplayColor = ResolvedColor;
			OutTarget.SourceType = EGWM_TrackingSourceType::Quest;
			OutTarget.WorldLocation = FoundLocation;
			OutTarget.bCanTrack = true;
			OutTarget.ArrivalRadius = DefaultArrivalRadius;
			return true;
		}
	}

	return false;
}

void UGWM_QuestTrackingSubsystem::GWM_GetAllTrackableTargets_Implementation(TArray<FGWM_TrackingTarget>& OutTargets)
{
	if (!UGWM_MapSettings::GetActiveConfig().bEnableQuestTracking) return;

	const float DefaultArrivalRadius = ResolveDefaultArrivalRadius();
	const TArray<FGWM_QuestPOIEntry>& CachedPOIs = GetQuestPOIs();
	OutTargets.Reserve(OutTargets.Num() + CachedPOIs.Num());

	for (const FGWM_QuestPOIEntry& Entry : CachedPOIs)
	{
		FVector ResolvedLocation = Entry.WorldLocation;
		if (Entry.bIsDynamicNPCTarget && Entry.NPCTag.IsValid())
		{
			if (!FindTrackableTargetLocation(Entry.NPCTag, ResolvedLocation)) continue;
		}

		FGWM_TrackingTarget Target;
		Target.TrackableId.StableId = Entry.SubTargetId;
		Target.TrackableId.SemanticTag = Entry.QuestTag.IsValid() ? Entry.QuestTag : Entry.NPCTag;
		Target.DisplayName = !Entry.QuestTitle.IsEmpty()
			? Entry.QuestTitle
			: (!Entry.ObjectiveText.IsEmpty()
				? Entry.ObjectiveText
				: FText::FromName(Target.TrackableId.SemanticTag.IsValid() ? Target.TrackableId.SemanticTag.GetTagName() : Entry.QuestTag.GetTagName()));
		Target.IconTag = Entry.NPCTag.IsValid() ? Entry.NPCTag : Entry.QuestTag;
		Target.DisplayColor = Entry.QuestColor;
		Target.SourceType = EGWM_TrackingSourceType::Quest;
		Target.WorldLocation = ResolvedLocation;
		Target.bCanTrack = true;
		Target.ArrivalRadius = DefaultArrivalRadius;
		OutTargets.Add(MoveTemp(Target));
	}
}

#undef LOCTEXT_NAMESPACE
