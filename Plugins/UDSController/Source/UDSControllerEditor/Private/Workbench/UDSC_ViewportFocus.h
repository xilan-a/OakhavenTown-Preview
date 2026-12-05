// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Workbench/UDSC_WorkbenchCommon.h"

class FLevelEditorViewportClient;
class FUDSC_PreviewSession;

/**
 * 拖动参数时把关卡视口平滑转到合适机位（调云→仰拍天空，调地面湿度→俯拍地面），
 * 松手后回到原机位；开启“锁定机位”则松手后保持。
 * 只旋转视口摄像机（地面机位原地俯视），不移动位置，不修改任何关卡内容。
 */
class FUDSC_ViewportFocus
{
public:
	FUDSC_ViewportFocus() = default;
	~FUDSC_ViewportFocus();

	/** 开始看向某个机位。首次调用会记录原机位。 */
	void Begin(EUDSC_Focus Kind, const TSharedPtr<FUDSC_PreviewSession>& Session);

	/** 松手：未锁定时回到原机位。 */
	void End();

	/** 立刻回到原机位并释放所有覆盖（工作台关闭时调用）。 */
	void Shutdown();

	void SetLocked(bool bInLocked);
	bool IsLocked() const { return bLocked; }
	bool HasOriginalRotation() const { return bHasOriginal; }
	bool IsMoving() const { return bMoving; }
	bool IsReturningToOriginal() const { return bReturningToOriginal; }
	bool IsRealtimeOverridden() const { return bRealtimeOverridden; }

	/** 计算机位的目标旋转（供测试和 Begin 共用）。 */
	static bool ComputeTargetRotation(EUDSC_Focus Kind, const FRotator& CurrentRotation, const FRotator& SunLightRotation, const FRotator& MoonLightRotation, FRotator& OutRotation);

#if WITH_DEV_AUTOMATION_TESTS
	/** 供自动化测试驱动状态机（不依赖真实关卡视口客户端）。 */
	bool BeginWithExplicitStateForTests(EUDSC_Focus Kind, const FRotator& CurrentViewRotation, bool bHasCelestialRotations, const FRotator& SunLightRotation, const FRotator& MoonLightRotation, FRotator& OutTargetRotation);
	void EndForTests();
	bool AdvanceAnimationForTests(float DeltaTime, FRotator& OutBlendedRotation);
#endif

private:
	FLevelEditorViewportClient* FindClient() const;
	bool Tick(float DeltaTime);
	void StartMoveTo(const FRotator& Target);
	void EnsureTicker();
	void ReleaseRealtime();

	bool bLocked = false;
	bool bHasOriginal = false;
	bool bRealtimeOverridden = false;
	bool bMoving = false;
	bool bReturningToOriginal = false;

	FRotator OriginalRotation = FRotator::ZeroRotator;
	FRotator StartRotation = FRotator::ZeroRotator;
	FRotator TargetRotation = FRotator::ZeroRotator;
	float Elapsed = 0.0f;
	float Duration = 0.35f;

	FTSTicker::FDelegateHandle TickHandle;
};
