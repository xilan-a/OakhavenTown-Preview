// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/Submodules/CCB_FireModeStateMachine.h"
#include "GameplayTagContainer.h"

/**
 * 开火会话、绝对射击节奏与开火模式管理子模块
 */
class CORECOMBAT_API FCCB_FireController
{
public:
	FCCB_FireController();

	uint32 GetFireSessionId() const { return CurrentFireSessionId; }
	uint32 BeginNewFireSession() { return ++CurrentFireSessionId; }

	bool IsTriggerHeld() const { return bTriggerHeld; }
	void SetTriggerHeld(bool bInHeld) { bTriggerHeld = bInHeld; }

	double GetCadenceDeadline() const { return CadenceDeadline; }
	void SetCadenceDeadline(double InDeadline) { CadenceDeadline = InDeadline; }

	/** 推进绝对射击节奏，抗浮点抖动与跳过积压射击 */
	static double AdvanceCadenceDeadline(double PreviousDeadline, double IntervalSeconds, double CurrentTimeSeconds);

	bool RequestSwitchFireMode(FGameplayTag NewFireModeTag, const TArray<FGameplayTag>& AllowedModes);
	FGameplayTag GetCurrentFireModeTag() const { return CurrentFireModeTag; }
	void SetCurrentFireModeTag(FGameplayTag NewTag) { CurrentFireModeTag = NewTag; }

	FCCB_FireModeStateMachine& GetStateMachine() { return StateMachine; }
	const FCCB_FireModeStateMachine& GetStateMachine() const { return StateMachine; }

private:
	uint32 CurrentFireSessionId = 0;
	bool bTriggerHeld = false;
	double CadenceDeadline = 0.0;

	FGameplayTag CurrentFireModeTag;
	FCCB_FireModeStateMachine StateMachine;
};
