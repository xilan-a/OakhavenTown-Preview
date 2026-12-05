// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "SaveGame/HB_BuildSaveData.h"
#include "SaveGame/HB_SaveRecoveryTypes.h"

class AParcelRuntimeActor;
class UHB_LayoutPresentationSubsystem;

class HOMELANDBUILDER_API FHB_SaveRecovery
{
public:
	/**
	 * 阶段 1：权威数据清洗与修复 (Sanitize and Validate Authority Snapshot)
	 * 检查并修复坏数据：
	 * 1. 坏 Transform (NaN/Inf/非正或极端 Scale3D) -> 归一化/钳位；
	 * 2. 空或无效 AssetId -> 剔除并记录日志；
	 * 3. 重复的 ObjectId -> 重新分配唯一 GUID 并传播更新子物体 AttachedSocketHandle.ProviderId；
	 * 4. 损坏或超长 RuntimeState 字节流 -> 清空并告警；
	 * 5. 悬空 ProviderId 或吸附环 -> 清理/断环；负值预算与修订号 -> 钳位；
	 * 不会因为一条损坏记录导致整块地皮加载失败。
	 */
	static bool SanitizeParcelSaveEntry(
		FHB_ParcelSaveEntry& InOutEntry,
		FHB_CorruptionReport& OutReport);

	/**
	 * 计算地皮存档条目的确定性跨进程 CRC32 校验和（返回非零值；0 保留表示旧档无校验和）。
	 */
	static uint32 ComputeParcelEntryChecksum(const FHB_ParcelSaveEntry& Entry);

	/**
	 * 阶段 2：表现层两阶段重建 (Two-Stage Presentation Rebuild)
	 * 在权威数据成功加载到 BuildReplicationComponent 之后，调用表现协调层重新拉起所有 Actor/ISM 表现。
	 */
	static bool RebuildPresentationForParcel(
		AParcelRuntimeActor* ParcelActor,
		UHB_LayoutPresentationSubsystem* PresentationSubsystem);
};
