// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "MGC_ShooterTypes.generated.h"

/** 比赛阶段：配装 → 冻结 → 战斗 → 回合结算 → 比赛结束 */
UENUM(BlueprintType)
enum class EMGC_ShooterPhase : uint8
{
	/** 配装期：选主武器（手枪为固定副武器的概念简化为"默认武器兜底"） */
	Loadout	 UMETA(DisplayName = "配装"),
	/** 冻结期：锁定移动，展示对手配装 */
	Freeze	 UMETA(DisplayName = "冻结"),
	/** 战斗中 */
	Live	 UMETA(DisplayName = "战斗"),
	/** 回合结算展示 */
	RoundEnd UMETA(DisplayName = "回合结算"),
	/** 整场比赛结束 */
	MatchEnd UMETA(DisplayName = "比赛结束")
};

/** 弹道递送方式 */
UENUM(BlueprintType)
enum class EMGC_ShooterDelivery : uint8
{
	/** 即时弹道（射线） */
	Hitscan	 UMETA(DisplayName = "即时弹道"),
	/** 投射物（火箭等） */
	Projectile UMETA(DisplayName = "投射物")
};

/** 开火模式（栓动/泵动用 Semi + 低射速表达） */
UENUM(BlueprintType)
enum class EMGC_ShooterFireMode : uint8
{
	Semi UMETA(DisplayName = "半自动"),
	Auto UMETA(DisplayName = "全自动")
};

/** 命中部位 */
UENUM(BlueprintType)
enum class EMGC_ShooterHitZone : uint8
{
	Body UMETA(DisplayName = "身体"),
	Head UMETA(DisplayName = "头部")
};

/**
 * 单把武器的纯数值（数据驱动核心）。UMGC_ShooterWeaponDef 数据资产持有本结构；
 * 规则层（WeaponInstance/Rules/DamageModel）只依赖本结构，不依赖任何资产或引擎对象。
 * 距离单位厘米（UE 惯例），角度单位度。
 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_ShooterWeaponStats
{
	GENERATED_BODY()

	// ---------- 标识 ----------
	/** 武器 ID（配装/目录键） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon")
	FName WeaponId = TEXT("rifle");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon")
	FText DisplayName = NSLOCTEXT("MGC", "WeaponRifle", "步枪");

	/** 重武器：每队配装数量受限（狙击/RPG/重机枪） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon")
	bool bHeavy = false;

	// ---------- 射击 ----------
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon")
	EMGC_ShooterDelivery Delivery = EMGC_ShooterDelivery::Hitscan;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon")
	EMGC_ShooterFireMode FireMode = EMGC_ShooterFireMode::Auto;

	/** 射速（RPM）；栓动/泵动 = 60 / 循环时间 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon", meta = (ClampMin = "1.0"))
	float Rpm = 600.f;

	/** 每次扣扳机发出的弹丸数（霰弹枪 > 1） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon", meta = (ClampMin = "1"))
	int32 Pellets = 1;

	/** 每弹丸基础伤害 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon")
	float Damage = 18.f;

	/** 爆头倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon")
	float HeadMul = 1.5f;

	/** 最大射程（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon")
	float MaxRange = 6000.f;

	/** 距离衰减：FalloffStart 内全额伤害，线性衰减至 MaxRange 处 MinFalloffMul */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon")
	float FalloffStart = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MinFalloffMul = 0.6f;

	// ---------- 散布（度） ----------
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Spread")
	float BaseSpreadDeg = 0.5f;

	/** 移动时附加散布 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Spread")
	float MoveSpreadDeg = 1.5f;

	/** 开镜散布乘数 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Spread")
	float AdsSpreadMul = 0.4f;

	/** 每发连射累积散布 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Spread")
	float BloomPerShotDeg = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Spread")
	float MaxBloomDeg = 4.f;

	/** 每秒散布恢复 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Spread")
	float BloomRecoverPerSec = 6.f;

	// ---------- 弹药 ----------
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Ammo")
	int32 MagSize = 30;

	/** 备弹弹匣数（总备弹 = MagSize * ReserveMags） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Ammo")
	int32 ReserveMags = 3;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Ammo")
	float ReloadSeconds = 2.f;

	/** 逐发装填（霰弹枪）：可被开火打断 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Ammo")
	bool bReloadPerShell = false;

	// ---------- 手感 ----------
	/** 预热时间（重机枪）；0 = 无需预热 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Feel")
	float SpinUpSeconds = 0.f;

	/** 持枪移速乘数 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Feel")
	float MoveSpeedMul = 1.f;

	/** 开镜移速乘数 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Feel")
	float AdsMoveMul = 0.7f;

	// ---------- 投射物 / 爆炸 ----------
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Projectile")
	float ProjectileSpeed = 3500.f;

	/** 解除保险距离（厘米）：飞出该距离才会引爆 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Projectile")
	float ArmDistance = 200.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Projectile")
	float ExplosionRadius = 350.f;

	/** 爆炸边缘伤害比例 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Projectile", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SplashEdgeMul = 0.3f;

	/** 自伤乘数（RPG） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Weapon|Projectile", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SelfDamageMul = 0.5f;

	// ---------- 查询 ----------

	/** 开火循环时间（秒） */
	float GetCycleTime() const { return 60.f / FMath::Max(Rpm, 1.f); }

	/** 距离伤害乘数（FalloffStart 内全额，线性衰减至 MaxRange 处 MinFalloffMul） */
	float GetFalloffMul(float DistanceCm) const
	{
		if (DistanceCm <= FalloffStart) return 1.f;
		const float Span = FMath::Max(MaxRange - FalloffStart, 1.f);
		const float k = FMath::Clamp((DistanceCm - FalloffStart) / Span, 0.f, 1.f);
		return FMath::Lerp(1.f, MinFalloffMul, k);
	}
};

/**
 * 《射击对决》比赛配置（纯数值，复制载体 GS 持有）。
 * 缩圈只同步"回合开始时间"，各端按时间自行推导半径与圈外伤害，不逐帧同步状态。
 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_ShooterConfig
{
	GENERATED_BODY()

	// ---------- 回合流程 ----------
	/** 先赢 N 回合获胜 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Flow", meta = (ClampMin = "1"))
	int32 RoundsToWin = 4;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Flow", meta = (ClampMin = "0.0"))
	float LoadoutSeconds = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Flow", meta = (ClampMin = "0.0"))
	float FreezeSeconds = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Flow", meta = (ClampMin = "0.0"))
	float RoundEndSeconds = 4.f;

	/** 统一血量（首版无护甲） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Flow")
	float MaxHp = 100.f;

	/** 每队重武器上限（防全员重武器） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Flow", meta = (ClampMin = "0"))
	int32 MaxHeavyPerTeam = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Flow", meta = (ClampMin = "2", ClampMax = "4"))
	int32 NumTeams = 2;

	/** 默认武器（未提交配装时使用） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Flow")
	FName DefaultWeaponId = TEXT("rifle");

	// ---------- 缩圈（防龟缩） ----------
	/** Live 开始多少秒后开始缩圈 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Ring")
	float RingStartTime = 40.f;

	/** 缩圈结束时间点 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Ring")
	float RingEndTime = 80.f;

	/** 回合硬上限：超时比较队伍总血量判定 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Ring")
	float RoundHardCapSeconds = 120.f;

	/** 缩圈基础每秒伤害 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Ring")
	float RingBaseDps = 5.f;

	/** 缩圈伤害随进度增幅（Dps = Base + Ramp * 进度） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Ring")
	float RingDpsRamp = 15.f;

	/** 缩圈中心（世界坐标；灰盒地图以原点为中心） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Ring")
	FVector RingCenter = FVector::ZeroVector;

	/** 缩圈起始半径（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Ring")
	float RingRadiusStart = 2200.f;

	/** 缩圈终态半径（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Ring")
	float RingRadiusEnd = 350.f;

	// ---------- 玩家（表现层，厘米制） ----------
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Player")
	float MoveSpeed = 600.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Player")
	float JumpHeight = 160.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Player", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float AirControl = 0.35f;

	/** 基础视场角（角色从 GS 配置读取；随预设复制到各端） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Player", meta = (ClampMin = "50.0", ClampMax = "120.0"))
	float BaseFov = 90.f;

	/** 开镜视场角 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Player", meta = (ClampMin = "20.0", ClampMax = "120.0"))
	float AdsFov = 60.f;

	// ---------- 查询 ----------

	/** 缩圈进度 0..1（回合内时间驱动） */
	float RingProgress(float RoundTime) const
	{
		return FMath::Clamp((RoundTime - RingStartTime) / FMath::Max(RingEndTime - RingStartTime, 1.f), 0.f, 1.f);
	}

	/** 圈外每秒伤害（缩圈未开始为 0） */
	float RingDps(float RoundTime) const
	{
		return RoundTime < RingStartTime ? 0.f : RingBaseDps + RingDpsRamp * RingProgress(RoundTime);
	}

	/** 当前安全圈半径（厘米） */
	float RingRadius(float RoundTime) const
	{
		return FMath::Lerp(RingRadiusStart, RingRadiusEnd, RingProgress(RoundTime));
	}
};

/** 客户端开火命令（意图上报：客户端只发"我想开枪"，射速/弹药/命中全部服务器裁决） */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_ShooterFireCommand
{
	GENERATED_BODY()

	/** 瞄准方向（客户端控制器旋转） */
	UPROPERTY(BlueprintReadOnly)
	FRotator Aim = FRotator::ZeroRotator;

	/** 本帧刚按下扳机（Semi 模式的边沿） */
	UPROPERTY(BlueprintReadOnly)
	bool bTriggerDown = false;

	/** 扳机按住中（Auto 模式 + 预热推进） */
	UPROPERTY(BlueprintReadOnly)
	bool bTriggerHeld = false;

	/** 开镜中 */
	UPROPERTY(BlueprintReadOnly)
	bool bAds = false;

	/** 移动中（散布判定用）。客户端可不填：服务器以 Pawn 实际速度覆盖，不信任该位 */
	UPROPERTY(BlueprintReadOnly)
	bool bMoving = false;

	/** 命令序号：丢包/乱序时丢弃过期命令 */
	UPROPERTY(BlueprintReadOnly)
	int32 Seq = 0;
};

/** 击杀播报（复制；GameState 滚动保留最近若干条。FeedId 服务器单调递增，客户端据此去重） */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_ShooterKillFeedEntry
{
	GENERATED_BODY()

	/** 单调递增事件号（滚动数组平移后仍可正确去重） */
	UPROPERTY(BlueprintReadOnly)
	int32 FeedId = 0;

	UPROPERTY(BlueprintReadOnly)
	int32 VictimSeat = INDEX_NONE;

	/** 击杀者席位；INDEX_NONE = 环境（缩圈等） */
	UPROPERTY(BlueprintReadOnly)
	int32 KillerSeat = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly)
	FName WeaponId;

	UPROPERTY(BlueprintReadOnly)
	bool bHeadshot = false;

	/** 服务器比赛时间 */
	UPROPERTY(BlueprintReadOnly)
	float MatchTime = 0.f;
};

/** 射击弹道事件（复制；轻量化：射手/武器/枪口/方向，各端本地画曳光。FeedId 同上） */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_ShooterShotNet
{
	GENERATED_BODY()

	/** 单调递增事件号 */
	UPROPERTY(BlueprintReadOnly)
	int32 FeedId = 0;

	UPROPERTY(BlueprintReadOnly)
	int32 ShooterSeat = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly)
	FName WeaponId;

	UPROPERTY(BlueprintReadOnly)
	FVector MuzzleLoc = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly)
	FVector AimDir = FVector::ForwardVector;

	/** 弹着点（本枪命中墙/命中体时的终点，各端本地弹着闪光用；未命中任何物体为 ZeroVector，表现层据此跳过） */
	UPROPERTY(BlueprintReadOnly)
	FVector ImpactLoc = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly)
	float MatchTime = 0.f;
};

/** 受击反馈包（接口桥的载荷：表现层/项目系统据此做受击表现，可桥接 CCB 反应） */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_ShooterDamageFeedback
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	int32 VictimSeat = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly)
	int32 AttackerSeat = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly)
	float Damage = 0.f;

	UPROPERTY(BlueprintReadOnly)
	float HpAfter = 0.f;

	UPROPERTY(BlueprintReadOnly)
	FName WeaponId;

	UPROPERTY(BlueprintReadOnly)
	FVector HitLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly)
	EMGC_ShooterHitZone HitZone = EMGC_ShooterHitZone::Body;

	UPROPERTY(BlueprintReadOnly)
	bool bKilled = false;
};
