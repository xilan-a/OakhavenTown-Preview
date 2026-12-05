// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Framework/C_GameModeBase.h"
#include "C_TownShowcaseGameMode.generated.h"

/**
 * 橡木港开放世界综合展示关卡专用 GameMode。
 * 继承 AC_GameModeBase（保留 MultiNetArch 联机登录/重连、UDSController 昼夜天气与全部 CookerBridge 桥接），
 * 仅在当前城镇关卡运行期间通过引用计数与快照恢复机制施加运行时覆写，静默餐厅模拟经营与 24:00 强制昏厥，不影响主项目其余关卡。
 */
UCLASS(Blueprintable)
class OAKHAVENTOWN_API AC_TownShowcaseGameMode : public AC_GameModeBase
{
	GENERATED_BODY()

public:
	AC_TownShowcaseGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	float GetShowcaseTownDayRealSeconds() const { return ShowcaseTownDayRealSeconds; }
	float GetShowcaseStartTimeOfDay() const { return ShowcaseStartTimeOfDay; }

	/** 引用计数式施加展示配置覆写（兼容 SeamlessTravel、Multi-PIE 与远端客户端，退出时无损恢复先前快照） */
	static uint64 AcquireShowcaseConfigOverride(float StartTimeOfDay, float DayRealSeconds, bool bUpdateIfActive = false);
	static void ReleaseShowcaseConfigOverride(uint64& InOutToken);

protected:
	/** 展示关卡单个游戏日对应的现实秒数（默认 600s = 10 分钟，便于完整体验日出/正午/黄昏/夜景与天气变幻） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TownShowcase|Time", meta = (ClampMin = "60.0"))
	float ShowcaseTownDayRealSeconds = 600.0f;

	/** 进入关卡时的初始时刻（默认 09:30 清晨阳光时段，单位 0..2400） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TownShowcase|Time", meta = (ClampMin = "0.0", ClampMax = "2400.0"))
	float ShowcaseStartTimeOfDay = 930.0f;

private:
	uint64 ShowcaseConfigToken = 0;
};
