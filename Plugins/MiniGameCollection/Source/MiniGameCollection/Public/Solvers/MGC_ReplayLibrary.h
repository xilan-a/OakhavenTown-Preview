// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "MGC_ReplayLibrary.generated.h"

/**
 * 回放（Replay）辅助库：包装 UGameInstance 的 DemoNetDriver 录制/回放接口。
 * 框架在 GameMode 开启 bAutoRecordReplay 时会自动录制整场比赛；本库供手动控制使用。
 * 录制在服务端进行；回放文件位于 Saved/Demos/。
 */
UCLASS()
class MINIGAMECOLLECTION_API UMGC_ReplayLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 开始录制回放。返回是否成功启动。
	 * @param ReplayName  回放文件名（不含扩展名），录制结果为 Saved/Demos/<ReplayName>.replay
	 * @param FriendlyName 回放的显示名称
	 */
	UFUNCTION(BlueprintCallable, Category = "MGC|Replay", meta = (WorldContext = "WorldContextObject"))
	static bool StartReplayRecording(const UObject* WorldContextObject, const FString& ReplayName, const FString& FriendlyName);

	/** 停止录制回放 */
	UFUNCTION(BlueprintCallable, Category = "MGC|Replay", meta = (WorldContext = "WorldContextObject"))
	static void StopReplayRecording(const UObject* WorldContextObject);

	/** 播放回放（会断开当前会话并加载回放世界） */
	UFUNCTION(BlueprintCallable, Category = "MGC|Replay", meta = (WorldContext = "WorldContextObject"))
	static bool PlayReplay(const UObject* WorldContextObject, const FString& ReplayName);

	/** 当前世界是否正在录制回放 */
	UFUNCTION(BlueprintPure, Category = "MGC|Replay", meta = (WorldContext = "WorldContextObject"))
	static bool IsRecordingReplay(const UObject* WorldContextObject);
};
