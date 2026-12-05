// Copyright @Xilan. Showcase Level & QA Testbed Shared Automation Test Fixtures.

#pragma once

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "CoreGlobals.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Settings/GWM_MapSettings.h"
#include "TimerManager.h"

namespace GWM_LevelTest
{
	/**
	 * RAII SaveGame 槽位守卫（P1-51）：
	 * 构造与析构时双端清理指定磁盘槽位（默认 GWM_QASlot），
	 * 杜绝历史残留干扰测试，且保证测试退出后零磁盘文件污染。
	 */
	struct FScopedGWMQASaveSlotGuard
	{
		FString SlotName;
		int32 UserIndex;

		explicit FScopedGWMQASaveSlotGuard(const FString& InSlotName = TEXT("GWM_QASlot"), int32 InUserIndex = 0)
			: SlotName(InSlotName)
			, UserIndex(InUserIndex)
		{
			CleanupSlot();
		}

		~FScopedGWMQASaveSlotGuard()
		{
			CleanupSlot();
		}

		void CleanupSlot() const
		{
			if (UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
			{
				UGameplayStatics::DeleteGameInSlot(SlotName, UserIndex);
			}
		}

		FScopedGWMQASaveSlotGuard(const FScopedGWMQASaveSlotGuard&) = delete;
		FScopedGWMQASaveSlotGuard& operator=(const FScopedGWMQASaveSlotGuard&) = delete;
	};

	/**
	 * RAII 展示关卡自动化测试世界夹具（P1-52）：
	 * 统一托管 FGWM_ScopedFeatureConfigOverride、UWorld、可选 FWorldContext 与 ULocalPlayer 双向解绑，
	 * 确保任意早退（return false）均零内存泄漏、零全局配置污染、零 ULocalPlayer 悬挂残留。
	 */
	struct FScopedLevelTestWorld
	{
		struct FAttachedLocalPlayer
		{
			TWeakObjectPtr<APlayerController> PC;
			TWeakObjectPtr<ULocalPlayer> LP;
		};

		FGWM_ScopedFeatureConfigOverride ConfigOverride;
		UWorld* World = nullptr;
		bool bHasWorldContext = false;
		TArray<FAttachedLocalPlayer> AttachedLocalPlayers;

		explicit FScopedLevelTestWorld(
			bool bCreateWorldContext = false,
			EWorldType::Type InWorldType = EWorldType::Game,
			bool bInitActorsForPlay = true,
			const FGWM_FeatureConfig& InFeatureConfig = FGWM_FeatureConfig())
			: ConfigOverride(InFeatureConfig)
		{
			World = UWorld::CreateWorld(InWorldType, /*bInformEngineOfWorld*/ false);
			if (!World) return;

			if (bCreateWorldContext && GEngine)
			{
				FWorldContext& WorldContext = GEngine->CreateNewWorldContext(InWorldType);
				WorldContext.SetCurrentWorld(World);
				bHasWorldContext = true;
			}

			if (bInitActorsForPlay) World->InitializeActorsForPlay(FURL());
		}

		~FScopedLevelTestWorld()
		{
			DetachAllLocalPlayers();

			if (bHasWorldContext && GEngine && World)
			{
				GEngine->DestroyWorldContext(World);
				bHasWorldContext = false;
			}

			if (World)
			{
				World->DestroyWorld(false);
				World = nullptr;
			}
		}

		UWorld* Get() const { return World; }
		operator UWorld*() const { return World; }
		bool IsValidWorld() const { return IsValid(World); }

		/** 为指定 PC 挂载并托管一个 ULocalPlayer，夹具析构时在 DestroyWorld 前自动双向解绑 */
		ULocalPlayer* AttachLocalPlayer(APlayerController* PC)
		{
			if (!IsValid(PC)) return nullptr;

			UObject* LPOuter = GEngine ? static_cast<UObject*>(GEngine) : static_cast<UObject*>(World);
			ULocalPlayer* LP = NewObject<ULocalPlayer>(LPOuter);
			if (!LP) return nullptr;

			PC->SetPlayer(LP);
			AttachedLocalPlayers.Add({ PC, LP });
			return LP;
		}

		void DetachAllLocalPlayers()
		{
			for (const FAttachedLocalPlayer& Entry : AttachedLocalPlayers)
			{
				if (APlayerController* PC = Entry.PC.Get()) PC->Player = nullptr;
				if (ULocalPlayer* LP = Entry.LP.Get())
				{
					LP->PlayerController = nullptr;
					LP->MarkAsGarbage();
				}
			}
			AttachedLocalPlayers.Reset();
		}

		/** 按指定步数推进世界时间与 GFrameCounter，并真实驱动 World->GetTimerManager().Tick(...) */
		void AdvanceTimeAndTickTimers(float TotalDeltaSeconds, int32 Steps = 2) const
		{
			if (!World || Steps <= 0) return;

			// 先执行一次 0s 激活 Tick，将 PendingTimerSet 中新注册的定时器激活入堆，避免首步 Delta 被吞并
			++GFrameCounter;
			World->GetTimerManager().Tick(0.0f);

			const float StepDelta = TotalDeltaSeconds / static_cast<float>(Steps);
			for (int32 StepIdx = 0; StepIdx < Steps; ++StepIdx)
			{
				++GFrameCounter;
				World->TimeSeconds += static_cast<double>(StepDelta);
				World->GetTimerManager().Tick(StepDelta);
			}
		}

		template <typename TActor>
		TActor* SpawnActor(const FVector& Location = FVector::ZeroVector, const FRotator& Rotation = FRotator::ZeroRotator) const
		{
			if (!World) return nullptr;

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			return World->SpawnActor<TActor>(TActor::StaticClass(), Location, Rotation, SpawnParams);
		}

		FScopedLevelTestWorld(const FScopedLevelTestWorld&) = delete;
		FScopedLevelTestWorld& operator=(const FScopedLevelTestWorld&) = delete;
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
