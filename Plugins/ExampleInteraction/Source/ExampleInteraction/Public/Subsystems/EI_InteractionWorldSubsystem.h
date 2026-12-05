// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Delegates/IDelegateInstance.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "EI_InteractionWorldSubsystem.generated.h"

class AActor;
class UAnimMontage;
class USkeletalMeshComponent;
class UEI_InteractableComponent;
class UEI_InteractorComponent;

/** 按 SkeletalMeshComponent + Notify 实例严格隔离的运行期 QTE 键 */
struct FEI_AnimNotifyQTEKey
{
	TObjectKey<USkeletalMeshComponent> MeshCompKey;
	TObjectKey<const UObject> NotifyKey;

	bool operator==(const FEI_AnimNotifyQTEKey& Other) const
	{
		return MeshCompKey == Other.MeshCompKey && NotifyKey == Other.NotifyKey;
	}

	friend uint32 GetTypeHash(const FEI_AnimNotifyQTEKey& Key)
	{
		return HashCombine(GetTypeHash(Key.MeshCompKey), GetTypeHash(Key.NotifyKey));
	}
};

/** 下沉至世界子系统的 AnimNotify QTE 运行期每网格状态（随 World 自动销毁，杜绝资产级共享污染） */
struct FEI_AnimNotifyQTEState
{
	TWeakObjectPtr<USkeletalMeshComponent> MeshComp;
	TWeakObjectPtr<UEI_InteractableComponent> TargetInteractable;
	TWeakObjectPtr<UEI_InteractorComponent> TargetInteractor;
	TWeakObjectPtr<UAnimMontage> Montage;
	FDelegateHandle OnInteractNativeHandle;
	uint64 TimeDilationTokenId = 0;
	float ElapsedDuration = 0.f;
	float TotalDuration = 1.f;
	bool bCompleted = false;
	bool bTimeDilationPushed = false;
	bool bSectionJumped = false;
	bool bLocalPredictedStarted = false;
	bool bAuthorityStarted = false;

	const void* GetTimeDilationToken() const
	{
		return reinterpret_cast<const void*>(static_cast<uintptr_t>(TimeDilationTokenId));
	}
};

/**
 * 3A 工业级世界交互子系统 (UEI_InteractionWorldSubsystem)。
 * 利用 UWorldSubsystem 的引擎标准生命周期，统一基于 TObjectKey 安全管理：
 * 1. 无组件纯接口 Actor 的服务端并发占用互斥锁与全局冷却；
 * 2. AnimNotify QTE 窗口的每角色/每网格运行期状态；
 * 3. 单机模式下的引用计数 QTE 全局时间膨胀栈（销毁或热关开关时强制归还）。
 */
UCLASS()
class EXAMPLEINTERACTION_API UEI_InteractionWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UEI_InteractionWorldSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	bool TryOccupyActor(AActor* Actor, UEI_InteractorComponent* Interactor);
	bool ReleaseActorOccupancy(AActor* Actor, UEI_InteractorComponent* Interactor = nullptr);
	void ReleaseAllOccupanciesForInteractor(UEI_InteractorComponent* Interactor);
	bool IsActorOccupiedByOther(const AActor* Actor, const UEI_InteractorComponent* Interactor) const;
	UEI_InteractorComponent* GetActorOccupant(const AActor* Actor) const;

	void SetActorLastInteractionTime(AActor* Actor, double TimeSeconds);
	double GetActorLastInteractionTime(const AActor* Actor) const;
	bool IsActorInCooldown(const AActor* Actor, float CooldownDuration, double CurrentTimeSeconds) const;

	/** 引用计数全局时间膨胀栈：仅 NM_Standalone 生效，多人模式安全跳过；Pop 无视热开关强制归还 */
	void PushQTETimeDilation(const void* Token, float CustomTimeDilation);
	void PopQTETimeDilation(const void* Token);
	bool HasActiveQTETimeDilation() const { return !QTETimeDilationStack.IsEmpty(); }

	/** AnimNotify QTE 每网格运行期状态管理 API */
	FEI_AnimNotifyQTEState& BeginAnimNotifyQTEState(USkeletalMeshComponent* MeshComp, const UObject* NotifyInstance, float TotalDuration);
	FEI_AnimNotifyQTEState* FindAnimNotifyQTEState(const USkeletalMeshComponent* MeshComp, const UObject* NotifyInstance);
	const FEI_AnimNotifyQTEState* FindAnimNotifyQTEState(const USkeletalMeshComponent* MeshComp, const UObject* NotifyInstance) const;
	bool ConsumeAnimNotifyQTEState(const USkeletalMeshComponent* MeshComp, const UObject* NotifyInstance, FEI_AnimNotifyQTEState& OutState);

	void CleanStaleEntries(double CurrentTimeSeconds, double MaxAgeSeconds = 60.0);
	void ResetAllStates();

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FEI_TimeDilationEntry
	{
		const void* Token = nullptr;
		float Dilation = 1.0f;
	};

	void HandleActorDestroyed(AActor* DestroyedActor);
	void ApplyTopQTETimeDilation();
	void RestoreAllQTETimeDilations();
	void CleanupQTEStateResources(FEI_AnimNotifyQTEState& State, const AActor* BeingDestroyedActor = nullptr);

	TMap<TObjectKey<AActor>, double> LastInteractionTimes;
	TMap<TObjectKey<AActor>, TWeakObjectPtr<UEI_InteractorComponent>> Occupants;
	TMap<FEI_AnimNotifyQTEKey, FEI_AnimNotifyQTEState> ActiveAnimNotifyQTEStates;
	TArray<FEI_TimeDilationEntry> QTETimeDilationStack;
	FDelegateHandle ActorDestroyedHandle;
	uint64 NextQTETimeDilationTokenId = 0;
	float BaseTimeDilationBeforeQTE = 1.0f;
	bool bHasSavedBaseTimeDilation = false;
};
