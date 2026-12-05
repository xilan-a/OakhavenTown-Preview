// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Data/UDSC_UserSettings.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class UObject;
class UWorld;
class UUDSC_ControlSubsystem;
class UUDSC_SkyWeatherProfile;
struct FUDSC_WeatherPaletteEntry;

/**
 * 环境工作台的“预览会话”：把 Profile 的参数实时推给编辑器关卡里的 UDS/UDW，
 * 开始时快照原值，结束（或点“还原预览”/保存关卡/进入 PIE）时写回并恢复冲突灯光，
 * 避免预览值或隐藏灯光残留在关卡里。只操作编辑器世界，不碰 PIE 世界。
 */
class FUDSC_PreviewSession : public TSharedFromThis<FUDSC_PreviewSession>
{
public:
	~FUDSC_PreviewSession();

	/** 找到编辑器世界里的 UDS/UDW 并快照当前值。已经开始时只刷新引用，不重复快照。 */
	void Begin();

	/** 针对指定编辑器世界启动预览会话（供自动化测试和内部共用）。 */
	void Begin(UWorld* InWorld);

	/** 还原快照并结束会话。 */
	void End();

	/** 把快照写回关卡并恢复被隐藏的环境灯光（不结束会话）。 */
	void Restore();

	bool IsActive() const { return bActive; }
	bool HasDesignSettings() const { return DesignSettings.IsValid(); }
	bool HasSnapshot() const { return bHasSnapshot; }
	bool HasSnapshotTime() const { return bHasSnapshotTime; }
	bool IsWeatherMutated() const { return bWeatherMutated; }
	bool IsBoundToPreSaveExternalActors() const { return PreSaveExternalActorsHandle.IsValid(); }
	AActor* GetSky() const { return SkyActor.Get(); }
	AActor* GetWeather() const { return WeatherActor.Get(); }
	UWorld* GetWorld() const;
	UUDSC_ControlSubsystem* GetControl() const;

	/** 预览还原或结束时广播，供工作台停止昼夜播放并同步状态栏。 */
	FSimpleMulticastDelegate OnSessionRestored;
	FSimpleMulticastDelegate OnSessionEnded;

	/** 关卡里有没有 UDS / UDW。 */
	bool HasSky() const { return SkyActor.IsValid(); }
	bool HasWeather() const { return WeatherActor.IsValid(); }

	/** 绑定审计：返回未绑定数量，OutUnbound 为明细。 */
	int32 CountUnbound(TArray<FString>& OutUnbound) const;

	/** 把 Profile 实时写入 UDS/UDW（不经过用户画质设置缩放，工作台看的是设计值）。 */
	void ApplyProfile(const UUDSC_SkyWeatherProfile* Profile);

	/** 预览时间，Hours 为 0~24。 */
	void SetTimeHours(float Hours);
	float GetTimeHours() const { return PreviewHours; }

	/** 预览天气预设。 */
	bool SetWeather(const FUDSC_WeatherPaletteEntry& Entry, float TransitionSeconds);

	/** 完整刷新（Hard Reset Cache），拖动结束时调用。 */
	void HardRefresh();

private:
	struct FSnapshotValue
	{
		FString RealName;
		FString RefreshFunction;
		bool bOnWeather = false;
		bool bBool = false;
		double Number = 0.0;
		bool bFlag = false;
		bool bValid = false;
	};

	void EnsureSnapshot();
	void RestoreInternal(bool bBroadcastRestored);
	void ClearWeatherPresetOnTarget(UUDSC_ControlSubsystem* Sub, AActor* TargetWeather);
	void RefreshSkyActive() const;
	const UUDSC_UserSettings* GetDesignSettings();

	void BindEditorDelegates();
	void UnbindEditorDelegates();
	void HandlePreBeginPIE(const bool bIsSimulating);
	void HandleMapChange(uint32 MapChangeFlags);
	void HandlePreSaveWorld(UWorld* InWorld, FObjectPreSaveContext ObjectSaveContext);
	void HandlePreSaveExternalActors(UWorld* InWorld);

	bool bActive = false;
	bool bHasSnapshot = false;
	bool bHasSkySnapshot = false;
	bool bHasWeatherSnapshot = false;
	bool bHasSnapshotTime = false;
	bool bWeatherMutated = false;
	float PreviewHours = 8.0f;
	float SavedTimeHours = 8.0f;
	double SnapshotTimeOfDay = 800.0;

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<AActor> SkyActor;
	TWeakObjectPtr<AActor> WeatherActor;
	TWeakObjectPtr<UObject> SavedWeatherPreset;
	TWeakObjectPtr<const UUDSC_SkyWeatherProfile> SavedProfile;
	TStrongObjectPtr<UUDSC_UserSettings> DesignSettings;
	TArray<FSnapshotValue> Snapshot;

	FDelegateHandle PreBeginPIEHandle;
	FDelegateHandle MapChangeHandle;
	FDelegateHandle PreSaveWorldHandle;
	FDelegateHandle PreSaveExternalActorsHandle;
};
