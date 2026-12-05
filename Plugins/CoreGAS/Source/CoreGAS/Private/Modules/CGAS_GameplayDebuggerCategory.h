// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_GAMEPLAY_DEBUGGER
#include "GameplayDebuggerCategory.h"

class AActor;
class APlayerController;

/**
 * CoreGAS 专用的 Gameplay Debugger Category (P1 / 原草案 WP4.6)
 * 在调试模式下 (按 ' 键激活) 实时呈现选中 Actor 的 CoreGAS / SimGAS 属性与标签状态
 */
class FCGAS_GameplayDebuggerCategory : public FGameplayDebuggerCategory
{
public:
	FCGAS_GameplayDebuggerCategory();

	static TSharedRef<FGameplayDebuggerCategory> MakeInstance();

	virtual void CollectData(APlayerController* OwnerPC, AActor* DebugActor) override;
	virtual void DrawData(APlayerController* OwnerPC, FGameplayDebuggerCanvasContext& CanvasContext) override;

protected:
	struct FRepData
	{
		FString ActorName;
		FString ModeName;
		FString ClassInfoName;
		TArray<FString> StatLines;
		TArray<FString> TagLines;
		bool bValidActor = false;

		void Serialize(FArchive& Ar);
	} Data;
};

#endif // WITH_GAMEPLAY_DEBUGGER
