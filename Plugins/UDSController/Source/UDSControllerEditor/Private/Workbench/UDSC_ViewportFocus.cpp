// Copyright @Cooker Dev

#include "Workbench/UDSC_ViewportFocus.h"

#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Editor.h"
#include "EditorViewportClient.h"
#include "LevelEditorViewport.h"
#include "Workbench/UDSC_PreviewSession.h"

#define LOCTEXT_NAMESPACE "UDSC_ViewportFocus"

namespace
{
	FText GetRealtimeOverrideName()
	{
		return LOCTEXT("RealtimeOverride", "UDSC 环境工作台");
	}
}

FUDSC_ViewportFocus::~FUDSC_ViewportFocus()
{
	Shutdown();
}

FLevelEditorViewportClient* FUDSC_ViewportFocus::FindClient() const
{
	if (!GEditor || !IsValid(GEditor)) return nullptr;
	FLevelEditorViewportClient* Fallback = nullptr;
	FViewport* Active = GEditor->GetActiveViewport();
	for (FLevelEditorViewportClient* Client : GEditor->GetLevelViewportClients())
	{
		if (!Client || !Client->IsPerspective()) continue;
		if (Active && Client->Viewport == Active) return Client;
		if (!Fallback) Fallback = Client;
	}
	return Fallback;
}

bool FUDSC_ViewportFocus::ComputeTargetRotation(EUDSC_Focus Kind, const FRotator& CurrentRotation, const FRotator& SunLightRotation, const FRotator& MoonLightRotation, FRotator& OutRotation)
{
	switch (Kind)
	{
	case EUDSC_Focus::SkyZenith:  OutRotation = FRotator(70.0f, CurrentRotation.Yaw, 0.0f); return true;
	case EUDSC_Focus::SkyHorizon: OutRotation = FRotator(8.0f, CurrentRotation.Yaw, 0.0f); return true;
	case EUDSC_Focus::Ground:     OutRotation = FRotator(-55.0f, CurrentRotation.Yaw, 0.0f); return true;
	case EUDSC_Focus::MidAir:     OutRotation = FRotator(0.0f, CurrentRotation.Yaw, 0.0f); return true;
	// 光源的 Forward 是光线传播方向（从天体指向地面），看向天体要取反。
	case EUDSC_Focus::Sun:        OutRotation = (-SunLightRotation.Vector()).Rotation(); return true;
	case EUDSC_Focus::Moon:       OutRotation = (-MoonLightRotation.Vector()).Rotation(); return true;
	default:                      return false;
	}
}

void FUDSC_ViewportFocus::EnsureTicker()
{
	if (TickHandle.IsValid()) return;
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FUDSC_ViewportFocus::Tick), 0.0f);
}

void FUDSC_ViewportFocus::StartMoveTo(const FRotator& Target)
{
	FLevelEditorViewportClient* Client = FindClient();
	if (!Client) return;
	StartRotation = Client->GetViewRotation();
	TargetRotation = Target;
	Elapsed = 0.0f;
	bMoving = true;
	EnsureTicker();
}

void FUDSC_ViewportFocus::Begin(EUDSC_Focus Kind, const TSharedPtr<FUDSC_PreviewSession>& Session)
{
	if (!GEditor || !IsValid(GEditor)) return;
	FLevelEditorViewportClient* Client = FindClient();
	if (!Client) return;

	FRotator SunRot = FRotator::ZeroRotator;
	FRotator MoonRot = FRotator::ZeroRotator;
	bool bHasCelestialRotations = false;
	if (Session.IsValid())
	{
		if (UUDSC_ControlSubsystem* Control = Session->GetControl())
		{
			bHasCelestialRotations = Control->GetSunAndMoonRotation(SunRot, MoonRot);
		}
	}

	// 需要日月方向但关卡无有效 UDS 旋转时直接跳过，避免强转到默认角度或锁存原机位。
	if ((Kind == EUDSC_Focus::Sun || Kind == EUDSC_Focus::Moon) && !bHasCelestialRotations) return;

	const FRotator ReferenceRotation = bHasOriginal ? OriginalRotation : Client->GetViewRotation();
	FRotator Target;
	if (!ComputeTargetRotation(Kind, ReferenceRotation, SunRot, MoonRot, Target)) return;

	// 仅在确认需要移动机位后才锁存原机位，避免 Wide/None 污染原机位。
	if (!bHasOriginal)
	{
		OriginalRotation = Client->GetViewRotation();
		bHasOriginal = true;
	}
	bReturningToOriginal = false;

	if (!bRealtimeOverridden)
	{
		Client->AddRealtimeOverride(true, GetRealtimeOverrideName());
		bRealtimeOverridden = true;
	}
	StartMoveTo(Target);
}

void FUDSC_ViewportFocus::End()
{
	if (bLocked || !bHasOriginal) return;
	bReturningToOriginal = true;
	StartMoveTo(OriginalRotation);
}

void FUDSC_ViewportFocus::SetLocked(bool bInLocked)
{
	const bool bWasLocked = bLocked;
	bLocked = bInLocked;
	// 解锁时回到原机位。
	if (bWasLocked && !bLocked && bHasOriginal)
	{
		bReturningToOriginal = true;
		StartMoveTo(OriginalRotation);
	}
}

void FUDSC_ViewportFocus::ReleaseRealtime()
{
	if (!bRealtimeOverridden) return;
	if (GEditor && IsValid(GEditor))
	{
		const FText OverrideName = GetRealtimeOverrideName();
		for (FLevelEditorViewportClient* Client : GEditor->GetLevelViewportClients())
		{
			if (!Client) continue;
			if (Client->HasRealtimeOverride(OverrideName)) Client->RemoveRealtimeOverride(OverrideName, /*bCheckMissingOverride*/ false);
		}
	}
	bRealtimeOverridden = false;
}

bool FUDSC_ViewportFocus::Tick(float DeltaTime)
{
	FLevelEditorViewportClient* Client = FindClient();
	if (!Client)
	{
		bMoving = false;
		bReturningToOriginal = false;
		TickHandle.Reset();
		return false;
	}

	if (bMoving)
	{
		Elapsed += DeltaTime;
		const float Alpha = FMath::Clamp(Elapsed / Duration, 0.0f, 1.0f);
		const float Eased = FMath::SmoothStep(0.0f, 1.0f, Alpha);
		const FQuat Blended = FQuat::Slerp(StartRotation.Quaternion(), TargetRotation.Quaternion(), Eased);
		Client->SetViewRotation(Blended.Rotator());
		Client->Invalidate();
		if (Alpha >= 1.0f)
		{
			bMoving = false;
			// 仅在显式回位结束后释放 Realtime 覆盖并清除原机位记录（避免 MidAir 与原机位重合时误释放）。
			if (bReturningToOriginal && bHasOriginal && !bLocked)
			{
				bReturningToOriginal = false;
				bHasOriginal = false;
				ReleaseRealtime();
			}
		}
		return true;
	}

	TickHandle.Reset();
	return false;
}

void FUDSC_ViewportFocus::Shutdown()
{
	if (TickHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
		TickHandle.Reset();
	}
	if (bHasOriginal)
	{
		if (FLevelEditorViewportClient* Client = FindClient())
		{
			Client->SetViewRotation(OriginalRotation);
			Client->Invalidate();
		}
		bHasOriginal = false;
	}
	bMoving = false;
	bReturningToOriginal = false;
	ReleaseRealtime();
}

#if WITH_DEV_AUTOMATION_TESTS
bool FUDSC_ViewportFocus::BeginWithExplicitStateForTests(EUDSC_Focus Kind, const FRotator& CurrentViewRotation, bool bHasCelestialRotations, const FRotator& SunLightRotation, const FRotator& MoonLightRotation, FRotator& OutTargetRotation)
{
	if ((Kind == EUDSC_Focus::Sun || Kind == EUDSC_Focus::Moon) && !bHasCelestialRotations) return false;

	const FRotator ReferenceRotation = bHasOriginal ? OriginalRotation : CurrentViewRotation;
	FRotator Target;
	if (!ComputeTargetRotation(Kind, ReferenceRotation, SunLightRotation, MoonLightRotation, Target)) return false;

	if (!bHasOriginal)
	{
		OriginalRotation = CurrentViewRotation;
		bHasOriginal = true;
	}
	bReturningToOriginal = false;
	bRealtimeOverridden = true;
	StartRotation = CurrentViewRotation;
	TargetRotation = Target;
	Elapsed = 0.0f;
	bMoving = true;
	OutTargetRotation = Target;
	return true;
}

void FUDSC_ViewportFocus::EndForTests()
{
	if (bLocked || !bHasOriginal) return;
	bReturningToOriginal = true;
	StartRotation = TargetRotation;
	TargetRotation = OriginalRotation;
	Elapsed = 0.0f;
	bMoving = true;
}

bool FUDSC_ViewportFocus::AdvanceAnimationForTests(float DeltaTime, FRotator& OutBlendedRotation)
{
	if (!bMoving)
	{
		OutBlendedRotation = TargetRotation;
		return false;
	}
	Elapsed += DeltaTime;
	const float Alpha = FMath::Clamp(Elapsed / Duration, 0.0f, 1.0f);
	const float Eased = FMath::SmoothStep(0.0f, 1.0f, Alpha);
	OutBlendedRotation = FQuat::Slerp(StartRotation.Quaternion(), TargetRotation.Quaternion(), Eased).Rotator();
	if (Alpha >= 1.0f)
	{
		bMoving = false;
		if (bReturningToOriginal && bHasOriginal && !bLocked)
		{
			bReturningToOriginal = false;
			bHasOriginal = false;
			bRealtimeOverridden = false;
		}
	}
	return bMoving;
}
#endif

#undef LOCTEXT_NAMESPACE
