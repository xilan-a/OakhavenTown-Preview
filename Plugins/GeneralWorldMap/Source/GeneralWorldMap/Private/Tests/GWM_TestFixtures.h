// Copyright @Xilan

#pragma once

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Data/GWM_MapDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Settings/GWM_ConfigDataAsset.h"
#include "Settings/GWM_MapSettings.h"
#include "Templates/UniquePtr.h"
#include "UObject/SoftObjectPtr.h"

namespace GWM_TestFixtures
{
	/**
	 * 构造隔离项目 OverrideConfigAsset 与磁盘资产路径的干净默认测试配置
	 */
	inline FGWM_FeatureConfig MakeCleanTestFeatureConfig()
	{
		FGWM_FeatureConfig Config = UGWM_ConfigDataAsset::MakeDefaultPreset();
		Config.DefaultMapDataAsset.Reset();
		Config.DefaultTileFogMaterial.Reset();
		return Config;
	}

	/**
	 * RAII 隔离并临时设置 UGWM_MapSettings::DefaultConfig.DefaultMapDataAsset，
	 * 同时暂存并屏蔽项目 OverrideConfigAsset 与运行期覆盖，析构时完整还原。
	 */
	struct FGWM_ScopedSettingsDefaultMapAsset
	{
		explicit FGWM_ScopedSettingsDefaultMapAsset(const TSoftObjectPtr<UGWM_MapDataAsset>& InAsset)
			: bHadRuntimeOverride(UGWM_MapSettings::HasRuntimeConfigOverride())
			, PreviousRuntimeConfig(UGWM_MapSettings::GetActiveConfig())
		{
			Settings = GetMutableDefault<UGWM_MapSettings>();
			if (Settings)
			{
				PreviousOverrideAsset = Settings->OverrideConfigAsset;
				PreviousDefaultMapAsset = Settings->DefaultConfig.DefaultMapDataAsset;
				Settings->OverrideConfigAsset.Reset();
				Settings->DefaultConfig.DefaultMapDataAsset = InAsset;
			}
			UGWM_MapSettings::ClearRuntimeConfigOverride();
		}

		~FGWM_ScopedSettingsDefaultMapAsset()
		{
			if (Settings)
			{
				Settings->OverrideConfigAsset = PreviousOverrideAsset;
				Settings->DefaultConfig.DefaultMapDataAsset = PreviousDefaultMapAsset;
			}

			if (bHadRuntimeOverride)
			{
				UGWM_MapSettings::SetRuntimeFeatureConfigOverride(PreviousRuntimeConfig);
			}
			else
			{
				UGWM_MapSettings::ClearRuntimeConfigOverride();
			}
		}

		FGWM_ScopedSettingsDefaultMapAsset(const FGWM_ScopedSettingsDefaultMapAsset&) = delete;
		FGWM_ScopedSettingsDefaultMapAsset& operator=(const FGWM_ScopedSettingsDefaultMapAsset&) = delete;

	private:
		UGWM_MapSettings* Settings = nullptr;
		TSoftObjectPtr<UGWM_ConfigDataAsset> PreviousOverrideAsset;
		TSoftObjectPtr<UGWM_MapDataAsset> PreviousDefaultMapAsset;
		bool bHadRuntimeOverride = false;
		FGWM_FeatureConfig PreviousRuntimeConfig;
	};

	/**
	 * RAII 清理磁盘 SaveGame 测试槽位，确保测试前后均不残留临时 .sav 文件
	 */
	struct FGWM_ScopedSaveSlotGuard
	{
		explicit FGWM_ScopedSaveSlotGuard(const FString& InSlotName, int32 InUserIndex = 0)
			: SlotName(InSlotName)
			, UserIndex(InUserIndex)
		{
			DeleteSlotIfPresent();
		}

		~FGWM_ScopedSaveSlotGuard()
		{
			DeleteSlotIfPresent();
		}

		FGWM_ScopedSaveSlotGuard(const FGWM_ScopedSaveSlotGuard&) = delete;
		FGWM_ScopedSaveSlotGuard& operator=(const FGWM_ScopedSaveSlotGuard&) = delete;

		const FString& GetSlotName() const { return SlotName; }

	private:
		void DeleteSlotIfPresent() const
		{
			if (!SlotName.IsEmpty() && UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
			{
				UGameplayStatics::DeleteGameInSlot(SlotName, UserIndex);
			}
		}

		FString SlotName;
		int32 UserIndex = 0;
	};

	/**
	 * 共享 RAII 测试世界夹具：
	 * 1. 先激活 FGWM_ScopedFeatureConfigOverride 隔离项目配置，最后析构恢复；
	 * 2. 自动创建并绑定 FWorldContext（支持 Standalone / ListenServer），避免销毁 Actor 时触发 "World has no context"；
	 * 3. 托管 ULocalPlayer 与 APlayerController 的双向解绑与 MarkAsGarbage()，防止跨测试滞留 GEngine 泄漏。
	 */
	struct FGWM_ScopedTestWorld
	{
		explicit FGWM_ScopedTestWorld(bool bInListenServer = false, bool bApplyCleanConfig = true)
		{
			if (bApplyCleanConfig)
			{
				ConfigOverride = MakeUnique<FGWM_ScopedFeatureConfigOverride>(MakeCleanTestFeatureConfig());
			}

			World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false);
			if (World)
			{
				const FURL InitURL = bInListenServer
					? FURL(nullptr, TEXT("/Game/TestMap?listen"), TRAVEL_Absolute)
					: FURL();

				if (GEngine)
				{
					FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
					WorldContext.SetCurrentWorld(World);
					bHasWorldContext = true;

					if (bInListenServer)
					{
						WorldContext.LastURL = FURL(nullptr, TEXT("/Game/TestMap"), TRAVEL_Absolute);
						World->NextURL = TEXT("/Game/TestMap?listen");
					}
				}

				// 必须在 SpawnActor<APlayerController> 前初始化世界，使 PostInitializeComponents() 执行 World->AddController() 与 SpawnPlayerCameraManager()
				World->InitializeActorsForPlay(InitURL);
			}
		}

		~FGWM_ScopedTestWorld()
		{
			for (int32 i = BoundLocalPlayers.Num() - 1; i >= 0; --i)
			{
				ULocalPlayer* LP = BoundLocalPlayers[i].Key.Get();
				APlayerController* PC = BoundLocalPlayers[i].Value.Get();
				if (PC && PC->Player == LP) PC->Player = nullptr;
				if (LP)
				{
					if (LP->PlayerController == PC) LP->PlayerController = nullptr;
					LP->MarkAsGarbage();
				}
			}
			BoundLocalPlayers.Reset();

			if (World)
			{
				if (bHasWorldContext && GEngine) GEngine->DestroyWorldContext(World);
				World->DestroyWorld(false);
				World = nullptr;
			}
		}

		FGWM_ScopedTestWorld(const FGWM_ScopedTestWorld&) = delete;
		FGWM_ScopedTestWorld& operator=(const FGWM_ScopedTestWorld&) = delete;

		UWorld* Get() const { return World; }
		operator UWorld*() const { return World; }
		bool IsValidWorld() const { return World != nullptr; }

		/** 为测试用 PlayerController 创建并托管本地 ULocalPlayer，析构时自动双向解绑并标记回收 */
		ULocalPlayer* AttachLocalPlayer(APlayerController* PC)
		{
			if (!PC || !GEngine) return nullptr;

			ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
			if (!LocalPlayer) return nullptr;

			PC->SetPlayer(LocalPlayer);
			BoundLocalPlayers.Emplace(LocalPlayer, PC);
			return LocalPlayer;
		}

	private:
		TUniquePtr<FGWM_ScopedFeatureConfigOverride> ConfigOverride;
		UWorld* World = nullptr;
		bool bHasWorldContext = false;
		TArray<TPair<TWeakObjectPtr<ULocalPlayer>, TWeakObjectPtr<APlayerController>>> BoundLocalPlayers;
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
