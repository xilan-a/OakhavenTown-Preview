// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Math/BoxSphereBounds.h"
#include "UObject/SoftObjectPtr.h"
#include "MGC_PHTypes.generated.h"

class UStaticMesh;

/** 《物品躲猫猫》比赛阶段：躲藏（伪装者选物件变身）→ 猎杀（猎人搜猎）→ 结束 */
UENUM(BlueprintType)
enum class EMGC_PHPhase : uint8
{
	/** 躲藏期：伪装者寻找场景物件并变身 */
	Hiding	 UMETA(DisplayName = "躲藏"),
	/** 猎杀期：猎人搜猎，口哨周期性强制暴露存活伪装者 */
	Hunting	 UMETA(DisplayName = "猎杀"),
	/** 比赛结束 */
	Finished UMETA(DisplayName = "已结束")
};

/** 胜方 */
UENUM(BlueprintType)
enum class EMGC_PHWinner : uint8
{
	/** 未分胜负（比赛进行中） */
	None	 UMETA(DisplayName = "无"),
	/** 猎人胜：伪装者全灭 */
	Hunters	 UMETA(DisplayName = "猎人"),
	/** 伪装者胜：猎人全灭，或猎杀期倒计时归零存活 */
	Props	 UMETA(DisplayName = "伪装者")
};

/** 队伍（TeamId 约定：0=伪装者 1=猎人，与 SeatToTeam 的 int 值一致） */
UENUM(BlueprintType)
enum class EMGC_PHTeam : uint8
{
	Prop	 UMETA(DisplayName = "伪装者"),
	Hunter	 UMETA(DisplayName = "猎人")
};

/**
 * 《物品躲猫猫》配置（纯数值）。
 * 规则层读取流程/战斗/变身血量映射相关字段；
 * 变形的射线/距离/网格校验由表现层完成，本结构只承载结论换算所需的数值。
 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_PHConfig
{
	GENERATED_BODY()

	// ---------- 流程 ----------
	/** 躲藏期时长（秒）：伪装者变身窗口 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	float HidingSeconds = 25.f;

	/** 猎杀期时长（秒）：归零伪装者胜 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	float HuntingSeconds = 120.f;

	/** 口哨周期（秒）：猎杀期每隔该时长广播一次存活伪装者席位（强制暴露） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	float WhistleIntervalSeconds = 25.f;

	// ---------- 战斗 ----------
	/** 猎人每次命中伪装者的伤害 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	float HunterDamagePerShot = 25.f;

	/** 猎人误射惩罚（未命中伪装者自扣血） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	float MissPenaltyHp = 6.f;

	/** 猎人血量上限 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	float HunterMaxHp = 100.f;

	/** 伪装者未变身时的默认血量上限 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	float PropInitialMaxHp = 100.f;

	// ---------- 变身（体积 → 血量） ----------
	/** 伪装者可变身物件的最大距离（厘米，表现层校验用） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	float MorphRangeCm = 400.f;

	/** 变身血量上限的最小值（对应最小物件） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	float MinPropHp = 25.f;

	/** 变身血量上限的最大值（对应最大物件） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	float MaxPropHp = 100.f;

	/** 物件体积下限（立方厘米）→ 映射 MinPropHp */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	float VolumeMinCm3 = 1000.f;

	/** 物件体积上限（立方厘米）→ 映射 MaxPropHp */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	float VolumeMaxCm3 = 50000.f;
};

/**
 * 变身伪装信息（AMGC_PHCharacter::CurrentDisguise 的复制载荷）。
 * MeshPath 用引擎/地图内已存在的静态网格软引用，两端 LoadSynchronous 即得同一网格；
 * RelativeZ 由服务端按方案公式预计算（相对胶囊中心的 Z 偏移，使物件底面贴地），两端只管摆放。
 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_PHDisguiseInfo
{
	GENERATED_BODY()

	/** 目标静态网格软引用（引擎/地图内已存在资源；两端 LoadSynchronous 即得） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|PropHunt")
	TSoftObjectPtr<UStaticMesh> MeshPath;

	/** 世界缩放（取自目标网格组件的世界缩放） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|PropHunt")
	FVector WorldScale = FVector::OneVector;

	/** 相对胶囊中心的 Z 偏移（服务端按 bounds 预计算） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|PropHunt")
	float RelativeZ = 0.f;

	/** 是否为有效变身（false = 未变身/还原为占位身体） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|PropHunt")
	bool bValid = false;
};

/**
 * 口哨事件网络载荷：触发时刻 + 触发时刻的存活伪装者席位列表（升序，全场强制暴露）。
 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_PHWhistleEvent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MGC|PropHunt")
	float TriggerTime = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "MGC|PropHunt")
	TArray<int32> PropSeats;
};

/** 口哨（各端触发；原生委托，AMGC_PHCharacter 订阅做强制暴露表现） */
DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnPHWhistleNative, const TArray<int32>&);

/** 《物品躲猫猫》阶段变化（各端触发；蓝图 UI 订阅） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnPHPhaseChangedDyn, EMGC_PHPhase, NewPhase);

/**
 * 贴地枢轴补偿（纯函数，审计 P2/P7 共用）：把网格底面（世界 Z 最低点）对齐到给定地面 Z 时，
 * 枢轴（组件根）需要抬升的量 = 世界 Z 半高 - 枢轴世界偏移。
 * 与变身摆放（SubmitMorph）和默认道具场（EnsureDefaultPropField）共用，保证「真道具贴地」与「伪装者贴地」一致。
 * 负缩放（镜像）时 Z 半高取绝对值判向，枢轴偏移保留缩放符号（审计 P7）。
 */
FORCEINLINE float MGC_PHComputeGroundAlignDeltaZ(const FBoxSphereBounds& Bounds, const FVector& Scale)
{
	return FMath::Abs(Bounds.BoxExtent.Z) * FMath::Abs(Scale.Z) - Bounds.Origin.Z * Scale.Z;
}

/** 物件世界体积（纯函数）：局部 bounds 半轴 × 世界缩放，逐轴取绝对值（镜像缩放不产生负体积） */
FORCEINLINE float MGC_PHComputePropVolumeCm3(const FBoxSphereBounds& Bounds, const FVector& Scale)
{
	return FMath::Abs(Bounds.BoxExtent.X * Scale.X) *
		FMath::Abs(Bounds.BoxExtent.Y * Scale.Y) *
		FMath::Abs(Bounds.BoxExtent.Z * Scale.Z);
}
