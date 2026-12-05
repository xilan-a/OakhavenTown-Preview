// Copyright @Xilan

#include "Types/CCB_CombatTypes.h"
#include "CoreCombat.h"
#include "Curves/CurveVector.h"
#include "Engine/PackageMapClient.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "UObject/CoreNet.h"
#include "UObject/Package.h"

bool FCCB_AttackRequest::NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = true;

	if (Ar.IsSaving())
	{
		if (AimOrigin.ContainsNaN() || AimDirection.ContainsNaN() || !FMath::IsFinite(ClientWorldTimeSeconds))
		{
			bOutSuccess = false;
			return false;
		}
	}

	// 1. Session and Shot ordinal (2B + 2B low words; high 16 bits packed conditionally via bit 6)
	uint16 PackedSessionId = static_cast<uint16>(FireSessionId & 0xFFFFu);
	uint16 PackedShotIndex = static_cast<uint16>(ShotIndexInSession & 0xFFFFu);
	Ar << PackedSessionId;
	Ar << PackedShotIndex;
	if (Ar.IsLoading())
	{
		FireSessionId = PackedSessionId;
		ShotIndexInSession = PackedShotIndex;
	}

	// 2. Authoritative client world time estimate in milliseconds (4B)
	uint32 TimeMs = CCB_SecondsToMs(ClientWorldTimeSeconds);
	Ar << TimeMs;
	if (Ar.IsLoading()) ClientWorldTimeSeconds = CCB_MsToSeconds(TimeMs);

	// 3. Weapon Revision placeholder (2B)
	Ar << WeaponRevision;

	// 4. Flags bitmask (1B)
	const double OriginScale = 10.0; // 0.1cm resolution
	const double MaxCompactCoord = 3276.7; // 32767 / 10.0
	const bool bNeedsExtendedOrigin = FMath::Abs(AimOrigin.X) > MaxCompactCoord ||
	                                  FMath::Abs(AimOrigin.Y) > MaxCompactCoord ||
	                                  FMath::Abs(AimOrigin.Z) > MaxCompactCoord;
	const bool bNeedsExtendedSessionOrShot = (FireSessionId > 0xFFFFu) || (ShotIndexInSession > 0xFFFFu);

	uint8 PackedFlags = 0;
	if (Ar.IsSaving())
	{
		if (bInputHeld) PackedFlags |= (1 << 0);
		if (bNeedsExtendedOrigin) PackedFlags |= (1 << 1);
		if (AttackTag.IsValid()) PackedFlags |= (1 << 2);
		// BUG-03: bit 3 marks non-zero ClientSequence (preserves 21-byte compact default budget)
		if (ClientSequence > 0) PackedFlags |= (1 << 3);
		// M1: bit 4 marks non-zero ClientInterpDelayMs (0..255ms)
		if (ClientInterpDelayMs > 0) PackedFlags |= (1 << 4);
		// DATA-07: bit 5 marks non-zero AimSampleSequence; bit 6 marks high 16 bits of SessionId/ShotIndex
		if (AimSampleSequence > 0) PackedFlags |= (1 << 5);
		if (bNeedsExtendedSessionOrShot) PackedFlags |= (1 << 6);
	}
	Ar << PackedFlags;
	if (Ar.IsLoading())
	{
		Flags = PackedFlags;
		bInputHeld = (PackedFlags & (1 << 0)) != 0;
	}

	const bool bIsExtendedOrigin = (PackedFlags & (1 << 1)) != 0;
	const bool bHasAttackTag = (PackedFlags & (1 << 2)) != 0;
	const bool bHasClientSequence = (PackedFlags & (1 << 3)) != 0;
	const bool bHasInterpDelay = (PackedFlags & (1 << 4)) != 0;
	const bool bHasAimSampleSequence = (PackedFlags & (1 << 5)) != 0;
	const bool bHasExtendedSessionOrShot = (PackedFlags & (1 << 6)) != 0;

	if (bHasClientSequence)
	{
		Ar.SerializeIntPacked(ClientSequence);
	}
	else if (Ar.IsLoading())
	{
		ClientSequence = 0;
	}

	if (bHasInterpDelay)
	{
		Ar << ClientInterpDelayMs;
	}
	else if (Ar.IsLoading())
	{
		ClientInterpDelayMs = 0;
	}

	if (bHasAimSampleSequence)
	{
		Ar.SerializeIntPacked(AimSampleSequence);
	}
	else if (Ar.IsLoading())
	{
		AimSampleSequence = 0;
	}

	if (bHasExtendedSessionOrShot)
	{
		uint32 HighSessionId = FireSessionId >> 16;
		uint32 HighShotIndex = ShotIndexInSession >> 16;
		Ar.SerializeIntPacked(HighSessionId);
		Ar.SerializeIntPacked(HighShotIndex);
		if (Ar.IsLoading())
		{
			FireSessionId = ((HighSessionId & 0xFFFFu) << 16) | PackedSessionId;
			ShotIndexInSession = ((HighShotIndex & 0xFFFFu) << 16) | PackedShotIndex;
		}
	}

	// 5. AimOrigin (6B compact or full precision)
	if (bIsExtendedOrigin)
	{
		bool bOriginSuccess = true;
		AimOrigin.NetSerialize(Ar, Map, bOriginSuccess);
		bOutSuccess &= bOriginSuccess;
		if (Ar.IsLoading() && AimOrigin.ContainsNaN())
		{
			bOutSuccess = false;
			return false;
		}
	}
	else
	{
		int16 QX = 0;
		int16 QY = 0;
		int16 QZ = 0;
		if (Ar.IsSaving())
		{
			QX = static_cast<int16>(FMath::Clamp(FMath::RoundToInt(AimOrigin.X * OriginScale), -32768, 32767));
			QY = static_cast<int16>(FMath::Clamp(FMath::RoundToInt(AimOrigin.Y * OriginScale), -32768, 32767));
			QZ = static_cast<int16>(FMath::Clamp(FMath::RoundToInt(AimOrigin.Z * OriginScale), -32768, 32767));
		}
		Ar << QX;
		Ar << QY;
		Ar << QZ;
		if (Ar.IsLoading())
		{
			AimOrigin = FVector(static_cast<double>(QX) / OriginScale,
			                    static_cast<double>(QY) / OriginScale,
			                    static_cast<double>(QZ) / OriginScale);
		}
	}

	// 6. AimDirection (4B: 2B Pitch + 2B Yaw)
	uint16 PackedPitch = 0;
	uint16 PackedYaw = 0;
	if (Ar.IsSaving())
	{
		const FRotator Rot = AimDirection.Rotation();
		const float NormalizedPitch = FMath::Clamp((Rot.Pitch + 90.0f) / 180.0f, 0.0f, 1.0f);
		const float NormalizedYaw = FMath::Clamp((Rot.Yaw + 180.0f) / 360.0f, 0.0f, 1.0f);
		PackedPitch = static_cast<uint16>(FMath::RoundToInt(NormalizedPitch * 65535.0f));
		PackedYaw = static_cast<uint16>(FMath::RoundToInt(NormalizedYaw * 65535.0f));
	}
	Ar << PackedPitch;
	Ar << PackedYaw;
	if (Ar.IsLoading())
	{
		const float UnpackedPitch = (static_cast<float>(PackedPitch) / 65535.0f) * 180.0f - 90.0f;
		const float UnpackedYaw = (static_cast<float>(PackedYaw) / 65535.0f) * 360.0f - 180.0f;
		AimDirection = FRotator(UnpackedPitch, UnpackedYaw, 0.0f).Vector();
		if (!AimDirection.IsNormalized() || AimDirection.ContainsNaN())
		{
			bOutSuccess = false;
			return false;
		}
	}

	// 7. Optional AttackTag
	if (bHasAttackTag)
	{
		bool bTagSuccess = true;
		AttackTag.NetSerialize(Ar, Map, bTagSuccess);
		bOutSuccess &= bTagSuccess;
	}
	else if (Ar.IsLoading())
	{
		AttackTag = FGameplayTag::EmptyTag;
	}

	bOutSuccess &= !Ar.IsError();
	return bOutSuccess;
}

bool FCCB_AttackResult::NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = true;

	uint8 ResultCodeByte = static_cast<uint8>(ResultCode);
	Ar << ResultCodeByte;
	if (Ar.IsLoading())
	{
		if (ResultCodeByte > static_cast<uint8>(ECCB_AttackResultCode::ActionBlocked))
		{
			Ar.SetError();
			bOutSuccess = false;
			ResultCode = ECCB_AttackResultCode::InvalidRequest;
			return false;
		}
		ResultCode = static_cast<ECCB_AttackResultCode>(ResultCodeByte);
	}

	Ar << ClientSequence;
	Ar << FireSessionId;
	Ar << ShotIndexInSession;
	Ar << AuthoritativeShotSequence;

	uint8 Flags = 0;
	if (Ar.IsSaving())
	{
		if (bWasAiming) Flags |= 1 << 0;
		if (bHasImpact) Flags |= 1 << 1;
		if (FailureTag.IsValid()) Flags |= 1 << 2;
		if (ValidatedHits.Num() > 0) Flags |= 1 << 3;
		if (IsSuccess()) Flags |= 1 << 4;
	}
	Ar << Flags;
	if (Ar.IsLoading())
	{
		bWasAiming = (Flags & (1 << 0)) != 0;
		bHasImpact = (Flags & (1 << 1)) != 0;
	}

	const bool bHasFailureTag = (Flags & (1 << 2)) != 0;
	const bool bHasHits = (Flags & (1 << 3)) != 0;
	const bool bSuccess = (Flags & (1 << 4)) != 0;

	if (bHasFailureTag)
	{
		bool bTagSuccess = true;
		FailureTag.NetSerialize(Ar, Map, bTagSuccess);
		bOutSuccess &= bTagSuccess;
	}
	else if (Ar.IsLoading())
	{
		FailureTag = FGameplayTag::EmptyTag;
	}

	// For rejected/failed attacks, skip all geometry, damage, feedback, and hits payload
	if (!bSuccess)
	{
		if (Ar.IsLoading())
		{
			ConsecutiveShotIndex = 0;
			AccuracyBloomDegrees = 0.0f;
			AimAlpha = 0.0f;
			ShotOrigin = FVector::ZeroVector;
			ShotDirection = FVector::ForwardVector;
			ImpactLocation = FVector::ZeroVector;
			ImpactNormal = FVector::UpVector;
			ValidatedHits.Reset();
			TotalHealthDamage = 0.0f;
			TotalPoiseDamage = 0.0f;
			bAnyCharacterHit = false;
			bAnyHeadshot = false;
			bAnyArmorHit = false;
			bAnyShieldBroken = false;
			bAnyKilledTarget = false;
			PrimarySurfaceType = 0;
		}
		bOutSuccess &= !Ar.IsError();
		return bOutSuccess;
	}

	// Success payload: serialize consecutive shots, bloom, aim, and geometry
	Ar << ConsecutiveShotIndex;
	Ar << AccuracyBloomDegrees;
	Ar << AimAlpha;

	bool bSubSuccess = true;
	ShotOrigin.NetSerialize(Ar, Map, bSubSuccess);
	bOutSuccess &= bSubSuccess;
	bSubSuccess = true;
	ShotDirection.NetSerialize(Ar, Map, bSubSuccess);
	bOutSuccess &= bSubSuccess;

	if (bHasImpact)
	{
		bSubSuccess = true;
		ImpactLocation.NetSerialize(Ar, Map, bSubSuccess);
		bOutSuccess &= bSubSuccess;
		bSubSuccess = true;
		ImpactNormal.NetSerialize(Ar, Map, bSubSuccess);
		bOutSuccess &= bSubSuccess;
	}
	else if (Ar.IsLoading())
	{
		ImpactLocation = FVector::ZeroVector;
		ImpactNormal = FVector::UpVector;
	}

	Ar << TotalHealthDamage;
	Ar << TotalPoiseDamage;

	// Top-level hit-confirm feedback flags & primary surface type (DATA-02)
	uint8 FeedbackFlags = 0;
	if (Ar.IsSaving())
	{
		if (bAnyCharacterHit) FeedbackFlags |= 1 << 0;
		if (bAnyHeadshot) FeedbackFlags |= 1 << 1;
		if (bAnyArmorHit) FeedbackFlags |= 1 << 2;
		if (bAnyShieldBroken) FeedbackFlags |= 1 << 3;
		if (bAnyKilledTarget) FeedbackFlags |= 1 << 4;
	}
	Ar << FeedbackFlags;
	Ar << PrimarySurfaceType;
	if (Ar.IsLoading())
	{
		bAnyCharacterHit = (FeedbackFlags & (1 << 0)) != 0;
		bAnyHeadshot = (FeedbackFlags & (1 << 1)) != 0;
		bAnyArmorHit = (FeedbackFlags & (1 << 2)) != 0;
		bAnyShieldBroken = (FeedbackFlags & (1 << 3)) != 0;
		bAnyKilledTarget = (FeedbackFlags & (1 << 4)) != 0;
	}

	// ValidatedHits — bounded compact payload with full hit-confirm & status payload fidelity
	uint8 HitCount = static_cast<uint8>(FMath::Min(ValidatedHits.Num(), MaxValidatedHits));
	if (bHasHits)
	{
		Ar << HitCount;
		if (Ar.IsLoading())
		{
			if (HitCount > MaxValidatedHits)
			{
				Ar.SetError();
				bOutSuccess = false;
				ValidatedHits.Reset();
				return false;
			}
			ValidatedHits.SetNum(HitCount);
		}
		for (int32 i = 0; i < HitCount; ++i)
		{
			FCCB_ValidatedHit& Hit = ValidatedHits[i];

			if (Map)
			{
				UObject* TargetActorObj = Hit.TargetActor.Get();
				Map->SerializeObject(Ar, AActor::StaticClass(), TargetActorObj);
				if (Ar.IsLoading())
				{
					Hit.TargetActor = Cast<AActor>(TargetActorObj);
				}
			}

			FVector_NetQuantize10 WireImpactPoint = FVector_NetQuantize10(Hit.HitResult.ImpactPoint);
			bSubSuccess = true;
			WireImpactPoint.NetSerialize(Ar, Map, bSubSuccess);
			bOutSuccess &= bSubSuccess;

			FCCB_OctahedralNormal WireImpactNormal(Hit.HitResult.ImpactNormal);
			bSubSuccess = true;
			WireImpactNormal.NetSerialize(Ar, Map, bSubSuccess);
			bOutSuccess &= bSubSuccess;

			uint8 HitFlags = 0;
			if (Ar.IsSaving())
			{
				if (Hit.HitResult.bBlockingHit) HitFlags |= 1 << 0;
				if (!Hit.HitResult.BoneName.IsNone()) HitFlags |= 1 << 1;
				if (Hit.bCriticalHit) HitFlags |= 1 << 2;
				if (Hit.bArmorHit) HitFlags |= 1 << 3;
				if (Hit.bShieldBroken) HitFlags |= 1 << 4;
				if (Hit.bKilledTarget) HitFlags |= 1 << 5;
				if (!Hit.PayloadTags.IsEmpty()) HitFlags |= 1 << 6;
			}
			Ar << HitFlags;

			FName WireBoneName = Hit.HitResult.BoneName;
			if ((HitFlags & (1 << 1)) != 0)
			{
				Ar << WireBoneName;
			}
			else if (Ar.IsLoading())
			{
				WireBoneName = NAME_None;
			}

			uint16 WireDistanceCm = 0;
			if (Ar.IsSaving())
			{
				WireDistanceCm = static_cast<uint16>(
					FMath::Clamp(FMath::RoundToInt(FMath::Max(Hit.HitResult.Distance, 0.0f)), 0, 65535));
			}
			Ar << WireDistanceCm;

			bSubSuccess = true;
			Hit.HitRegionTag.NetSerialize(Ar, Map, bSubSuccess);
			bOutSuccess &= bSubSuccess;
			Ar << Hit.HitRegionMultiplier;
			Ar << Hit.DamageScale;

			if ((HitFlags & (1 << 6)) != 0)
			{
				bSubSuccess = true;
				Hit.PayloadTags.NetSerialize(Ar, Map, bSubSuccess);
				bOutSuccess &= bSubSuccess;
			}
			else if (Ar.IsLoading())
			{
				Hit.PayloadTags.Reset();
			}

			if (Ar.IsLoading())
			{
				Hit.HitResult = FHitResult();
				Hit.HitResult.bBlockingHit = (HitFlags & (1 << 0)) != 0;
				Hit.HitResult.ImpactPoint = FVector(WireImpactPoint);
				Hit.HitResult.Location = Hit.HitResult.ImpactPoint;
				Hit.HitResult.ImpactNormal = WireImpactNormal.ToVector();
				Hit.HitResult.Normal = Hit.HitResult.ImpactNormal;
				Hit.HitResult.BoneName = WireBoneName;
				Hit.HitResult.Distance = static_cast<float>(WireDistanceCm);
				Hit.bCriticalHit = (HitFlags & (1 << 2)) != 0;
				Hit.bArmorHit = (HitFlags & (1 << 3)) != 0;
				Hit.bShieldBroken = (HitFlags & (1 << 4)) != 0;
				Hit.bKilledTarget = (HitFlags & (1 << 5)) != 0;
			}

			if (Ar.IsError())
			{
				bOutSuccess = false;
				return false;
			}
		}
	}
	else if (Ar.IsLoading())
	{
		ValidatedHits.Reset();
	}

	bOutSuccess &= !Ar.IsError();
	return bOutSuccess;
}

// ------------------------------------------------------------------------------------------------
// FCCB_ClockSync implementation
// ------------------------------------------------------------------------------------------------

FCCB_ClockSync::FCCB_ClockSync()
{
	Reset();
}

void FCCB_ClockSync::Reset()
{
	Samples.Reset();
	Samples.Reserve(MaxSampleCount);
	SampleCount = 0;
	NextSampleIndex = 0;
	SmoothedOffset = 0.0;
	SmoothedRTT = 0.0;
	MinRTT = 0.0;
	NextPingId = 1;
	PendingPingId = 0;
	LastPingSendTime = -100.0;
	bWaitingForPong = false;
	TotalSuccessfulPongs = 0;
}

bool FCCB_ClockSync::ShouldSendPing(double CurrentLocalTimeSeconds, uint8& OutPingId)
{
	const double Interval = (TotalSuccessfulPongs < InitialFastSampleTarget)
		? FastSampleInterval
		: RegularSampleInterval;

	if (bWaitingForPong && (CurrentLocalTimeSeconds - LastPingSendTime >= PingTimeoutDuration))
	{
		bWaitingForPong = false;
	}

	if (bWaitingForPong) return false;
	if (CurrentLocalTimeSeconds - LastPingSendTime < Interval) return false;

	OutPingId = NextPingId++;
	if (NextPingId == 0) NextPingId = 1;

	PendingPingId = OutPingId;
	LastPingSendTime = CurrentLocalTimeSeconds;
	bWaitingForPong = true;
	return true;
}

void FCCB_ClockSync::RegisterPingSent(uint8 PingId, double ClientSendTimeSeconds)
{
	PendingPingId = PingId;
	LastPingSendTime = ClientSendTimeSeconds;
	bWaitingForPong = true;
}

bool FCCB_ClockSync::ProcessPong(uint8 PingId, double ClientSendTimeSeconds, double ServerTimeSeconds, double ClientReceiveTimeSeconds)
{
	if (!bWaitingForPong || PingId != PendingPingId) return false;
	if (!FMath::IsFinite(ClientSendTimeSeconds) || !FMath::IsFinite(ServerTimeSeconds) || !FMath::IsFinite(ClientReceiveTimeSeconds)) return false;

	bWaitingForPong = false;
	if (ClientReceiveTimeSeconds < ClientSendTimeSeconds - 0.001) return false;
	const double RawRTT = FMath::Max(0.0, ClientReceiveTimeSeconds - ClientSendTimeSeconds);
	if (RawRTT > 5.0) return false;
	const double SampleRTT = FMath::Max(RawRTT, 0.0005);

	const double SampleOffset = ServerTimeSeconds - (ClientSendTimeSeconds + ClientReceiveTimeSeconds) * 0.5;
	CCB_FIRE_LOG(LogCoreCombat, TEXT("[ClockSync][ProcessPong] Accepted! PingId=%u, RawRTT=%.4f, EffectiveRTT=%.4f, Offset=%.4f"),
		PingId, RawRTT, SampleRTT, SampleOffset);

	FCCB_ClockSyncSample NewSample;
	NewSample.PingId = PingId;
	NewSample.RTT = SampleRTT;
	NewSample.ServerTimeOffset = SampleOffset;
	NewSample.ClientReceiveTime = ClientReceiveTimeSeconds;

	if (Samples.Num() < MaxSampleCount)
	{
		Samples.Add(NewSample);
		SampleCount = Samples.Num();
	}
	else
	{
		Samples[NextSampleIndex] = NewSample;
		NextSampleIndex = (NextSampleIndex + 1) % MaxSampleCount;
		SampleCount = MaxSampleCount;
	}

	bWaitingForPong = false;
	++TotalSuccessfulPongs;

	UpdateEstimation();
	return true;
}

void FCCB_ClockSync::UpdateEstimation()
{
	if (SampleCount <= 0) return;

	int32 BestIndex = 0;
	double LowestRTT = Samples[0].RTT;
	for (int32 i = 1; i < SampleCount; ++i)
	{
		if (Samples[i].RTT < LowestRTT)
		{
			LowestRTT = Samples[i].RTT;
			BestIndex = i;
		}
	}

	MinRTT = LowestRTT;
	const double BestOffset = Samples[BestIndex].ServerTimeOffset;
	const double LatestRTT = Samples[(NextSampleIndex - 1 + Samples.Num()) % Samples.Num()].RTT;

	if (TotalSuccessfulPongs == 1 || FMath::Abs(BestOffset - SmoothedOffset) > DiscontinuityThreshold)
	{
		SmoothedOffset = BestOffset;
	}
	else
	{
		SmoothedOffset = FMath::Lerp(SmoothedOffset, BestOffset, 0.2);
	}

	if (SmoothedRTT <= 0.0)
	{
		SmoothedRTT = LatestRTT;
	}
	else
	{
		SmoothedRTT = FMath::Lerp(SmoothedRTT, LatestRTT, 0.1);
	}
}

double FCCB_ClockSync::EstimateServerTime(double CurrentLocalTimeSeconds, double FallbackServerTimeSeconds) const
{
	if (SampleCount <= 0) return FallbackServerTimeSeconds;
	return CurrentLocalTimeSeconds + SmoothedOffset;
}

// ------------------------------------------------------------------------------------------------
// FCCB_FireRateValidator implementation
// ------------------------------------------------------------------------------------------------

FCCB_FireRateValidator::FCCB_FireRateValidator()
{
	Reset();
}

void FCCB_FireRateValidator::Reset()
{
	RPM = 600.0f;
	CycleSeconds = 0.1;
	LastClientShotTime = -1.0;
	LastServerRefillTime = 0.0;
	CurrentTokens = DefaultBurstCapacity;
	ConsecutiveViolations = 0;
	TotalViolations = 0;
	bSuspectedSpeedHack = false;
}

void FCCB_FireRateValidator::SetRPM(float InRPM)
{
	RPM = FMath::Max(InRPM, 1.0f);
	CycleSeconds = 60.0 / static_cast<double>(RPM);
}

void FCCB_FireRateValidator::Initialize(float InRPM, double ServerStartTimeSeconds)
{
	RPM = FMath::Max(InRPM, 1.0f);
	CycleSeconds = 60.0 / static_cast<double>(RPM);
	LastClientShotTime = -1.0;
	LastServerRefillTime = ServerStartTimeSeconds;
	CurrentTokens = DefaultBurstCapacity;
	ConsecutiveViolations = 0;
	TotalViolations = 0;
	bSuspectedSpeedHack = false;
}

bool FCCB_FireRateValidator::ValidateShot(double ClientShotTimeSeconds, double ServerReceiveTimeSeconds, FText& OutFailureReason)
{
	// Layer 1: Validate client interval between adjacent shots
	if (LastClientShotTime >= 0.0)
	{
		const double ClientDelta = ClientShotTimeSeconds - LastClientShotTime;
		const double MinAllowedInterval = CycleSeconds * static_cast<double>(1.0f - DefaultIntervalTolerance);
		if (ClientDelta < MinAllowedInterval)
		{
			++ConsecutiveViolations;
			++TotalViolations;
			if (ConsecutiveViolations >= SuspiciousViolationThreshold || TotalViolations >= SuspiciousViolationThreshold)
			{
				bSuspectedSpeedHack = true;
			}
			// 报告 Bug 4: 校验失败时绝不能更新 LastClientShotTime，否则异常时间戳会导致后续正常射击被永久锁死
			OutFailureReason = FText::FromString(TEXT("Shot interval below minimum cadence tolerance"));
			return false;
		}
	}

	// Layer 2: Server-side token bucket based on server arrival time
	const double ElapsedServerTime = FMath::Max(ServerReceiveTimeSeconds - LastServerRefillTime, 0.0);
	const double RefillRate = (static_cast<double>(RPM) / 60.0) * static_cast<double>(1.0f + DefaultRateTolerance);
	CurrentTokens = FMath::Min(static_cast<float>(CurrentTokens + ElapsedServerTime * RefillRate), DefaultBurstCapacity);
	LastServerRefillTime = ServerReceiveTimeSeconds;

	if (CurrentTokens < 1.0f)
	{
		++ConsecutiveViolations;
		++TotalViolations;
		if (ConsecutiveViolations >= SuspiciousViolationThreshold || TotalViolations >= SuspiciousViolationThreshold)
		{
			bSuspectedSpeedHack = true;
		}
		// 报告 Bug 4: 令牌桶耗尽时同样不更新 LastClientShotTime
		OutFailureReason = FText::FromString(TEXT("Server fire rate token bucket exhausted"));
		return false;
	}

	// Consume 1 token
	CurrentTokens -= 1.0f;
	ConsecutiveViolations = 0;
	LastClientShotTime = ClientShotTimeSeconds;
	return true;
}

// ------------------------------------------------------------------------------------------------
// FCCB_FireModeValidator implementation
// ------------------------------------------------------------------------------------------------

void FCCB_FireModeValidator::Reset()
{
	ActiveSessionId = 0;
	ShotsInCurrentSession = 0;
	LastShotTimeSeconds = -1.0;
	LastBurstEndTime = -1.0;
	bActiveSessionWasBurst = false;
}

bool FCCB_FireModeValidator::ValidateModeShot(const FCCB_FireModeConfig& ModeConfig, uint32 FireSessionId, uint32 ShotIndexInSession,
	double ClientShotTimeSeconds, double SessionStartTimeSeconds, FText& OutFailureReason)
{
	if (FireSessionId == 0)
	{
		OutFailureReason = FText::FromString(TEXT("Invalid FireSessionId 0"));
		return false;
	}

	if (!FMath::IsFinite(ClientShotTimeSeconds) || !FMath::IsFinite(SessionStartTimeSeconds))
	{
		OutFailureReason = FText::FromString(TEXT("Non-finite shot or session timestamp"));
		return false;
	}

	const bool bIsNewSession = (ActiveSessionId == 0) || (ActiveSessionId != FireSessionId);

	// Reject replayed/older session IDs using wrap-around safe signed difference (DATA-01)
	if (ActiveSessionId != 0 && FireSessionId != ActiveSessionId)
	{
		if (static_cast<int32>(FireSessionId - ActiveSessionId) <= 0)
		{
			OutFailureReason = FText::FromString(TEXT("FireSessionId is older than active session"));
			return false;
		}
	}

	// Enforce monotonic ShotIndexInSession without mutating state before validation passes
	if (bIsNewSession)
	{
		if (ShotIndexInSession != 0)
		{
			OutFailureReason = FText::FromString(TEXT("New fire session must start with ShotIndexInSession 0"));
			return false;
		}
	}
	else if (ShotIndexInSession < static_cast<uint32>(ShotsInCurrentSession))
	{
		OutFailureReason = FText::FromString(TEXT("Duplicate or out-of-order ShotIndexInSession"));
		return false;
	}

	const int32 PrevShotsInSession = bIsNewSession ? 0 : ShotsInCurrentSession;

	switch (ModeConfig.ModeType)
	{
	case ECCB_FireModeType::Semi:
	{
		if (ShotIndexInSession > 0 || PrevShotsInSession > 0)
		{
			OutFailureReason = FText::FromString(TEXT("Semi-automatic mode permits only 1 shot per trigger session"));
			return false;
		}
		break;
	}

	case ECCB_FireModeType::Burst:
	{
		const int32 MaxBurst = FMath::Max(ModeConfig.BurstCount, 1);
		if (ShotIndexInSession >= static_cast<uint32>(MaxBurst) || PrevShotsInSession >= MaxBurst)
		{
			OutFailureReason = FText::FromString(FString::Printf(TEXT("Burst shot index %u exceeds maximum burst count %d"),
				ShotIndexInSession, MaxBurst));
			return false;
		}

		if (bIsNewSession)
		{
			// Enforce cooldown even if the previous burst session was aborted mid-burst
			const double EffectivePrevBurstEnd = (bActiveSessionWasBurst && ShotsInCurrentSession > 0 && LastShotTimeSeconds >= 0.0)
				? FMath::Max(LastBurstEndTime, LastShotTimeSeconds)
				: LastBurstEndTime;
			if (EffectivePrevBurstEnd >= 0.0)
			{
				const double CooldownRequired = FMath::Max(0.0,
					static_cast<double>(ModeConfig.BurstCooldownSeconds) - static_cast<double>(DefaultTimingToleranceSeconds));
				if (ClientShotTimeSeconds < EffectivePrevBurstEnd + CooldownRequired)
				{
					OutFailureReason = FText::FromString(TEXT("Burst fire initiated before post-burst cooldown expired"));
					return false;
				}
			}
		}
		else
		{
			if (ShotIndexInSession != static_cast<uint32>(PrevShotsInSession))
			{
				OutFailureReason = FText::FromString(TEXT("Burst shot index must advance sequentially"));
				return false;
			}

			const double EffectiveInterval = ModeConfig.GetEffectiveBurstIntervalSeconds();
			const double IntraTolerance = FMath::Min(static_cast<double>(DefaultTimingToleranceSeconds), EffectiveInterval * 0.25);
			const double MinIntraInterval = FMath::Max(0.0, EffectiveInterval - IntraTolerance);
			if (LastShotTimeSeconds >= 0.0 && (ClientShotTimeSeconds - LastShotTimeSeconds) < MinIntraInterval)
			{
				OutFailureReason = FText::FromString(TEXT("Intra-burst shot interval below minimum cadence"));
				return false;
			}
		}
		break;
	}

	case ECCB_FireModeType::Charge:
	{
		if (ShotIndexInSession > 0 || PrevShotsInSession > 0)
		{
			OutFailureReason = FText::FromString(TEXT("Charge mode permits only 1 shot per trigger session"));
			return false;
		}
		const double RequiredCharge = FMath::Max(0.0,
			static_cast<double>(ModeConfig.ChargeDurationSeconds) - static_cast<double>(DefaultTimingToleranceSeconds));
		const double ChargeTime = ClientShotTimeSeconds - SessionStartTimeSeconds;
		if (ChargeTime < RequiredCharge)
		{
			OutFailureReason = FText::FromString(FString::Printf(TEXT("Charge shot fired prematurely: elapsed %.3fs < required %.3fs"),
				ChargeTime, RequiredCharge));
			return false;
		}
		break;
	}

	case ECCB_FireModeType::SpinUp:
	{
		// Enforce spin-up warmup unconditionally on every shot (prevents ShotIndex > 0 bypass)
		const double RequiredSpinUp = FMath::Max(0.0,
			static_cast<double>(ModeConfig.SpinUpDurationSeconds) - static_cast<double>(DefaultTimingToleranceSeconds));
		const double SpinUpTime = ClientShotTimeSeconds - SessionStartTimeSeconds;
		if (SpinUpTime < RequiredSpinUp)
		{
			OutFailureReason = FText::FromString(FString::Printf(TEXT("SpinUp shot fired prematurely: elapsed %.3fs < required %.3fs"),
				SpinUpTime, RequiredSpinUp));
			return false;
		}
		break;
	}

	case ECCB_FireModeType::Auto:
	default:
		break;
	}

	// Commit state ONLY after all validation checks pass
	if (bIsNewSession)
	{
		if (bActiveSessionWasBurst && ShotsInCurrentSession > 0 && LastShotTimeSeconds >= 0.0)
		{
			LastBurstEndTime = FMath::Max(LastBurstEndTime, LastShotTimeSeconds);
		}
		ActiveSessionId = FireSessionId;
		ShotsInCurrentSession = 0;
		LastShotTimeSeconds = -1.0;
		bActiveSessionWasBurst = (ModeConfig.ModeType == ECCB_FireModeType::Burst);
	}

	++ShotsInCurrentSession;
	LastShotTimeSeconds = ClientShotTimeSeconds;

	if (ModeConfig.ModeType == ECCB_FireModeType::Burst && ShotsInCurrentSession >= FMath::Max(ModeConfig.BurstCount, 1))
	{
		LastBurstEndTime = ClientShotTimeSeconds;
	}

	return true;
}

bool FCCB_ShotBatch::NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = true;
	Ar << FireSessionId;

	uint8 ShotCount = static_cast<uint8>(FMath::Min(Shots.Num(), MaxShotsPerBatch));
	Ar << ShotCount;
	if (Ar.IsLoading())
	{
		if (ShotCount > MaxShotsPerBatch)
		{
			Ar.SetError();
			bOutSuccess = false;
			Shots.Reset();
			return false;
		}
		Shots.SetNum(ShotCount);
	}

	for (int32 i = 0; i < ShotCount; ++i)
	{
		bool bShotSuccess = true;
		Shots[i].NetSerialize(Ar, Map, bShotSuccess);
		bOutSuccess &= bShotSuccess;
		if (!bOutSuccess || Ar.IsError())
		{
			bOutSuccess = false;
			return false;
		}
	}

	bOutSuccess &= !Ar.IsError();
	return bOutSuccess;
}

void CCB_ComputeRecoilStep(
	int32 ShotIndex,
	uint32 Seed,
	const FCCB_RecoilModelConfiguration& ResolvedStats,
	const FCCB_RecoilState& State,
	float& OutDeltaPitch,
	float& OutDeltaYaw)
{
	OutDeltaPitch = 0.0f;
	OutDeltaYaw = 0.0f;

	const FCCB_SpreadAndRecoilFeatureConfig& RecoilCfg = UCCB_DeveloperSettings::GetActiveConfig().SpreadAndRecoil;
	if (!RecoilCfg.bEnableCameraRecoil) return;

	const int32 SafeShotIndex = FMath::Max(ShotIndex, 0);
	FRandomStream RandomStream(Seed);

	const float EffectiveRandomness = FMath::Max(ResolvedStats.RecoilRandomness * ResolvedStats.RulesetRandomnessScale, 0.0f);

	if (ResolvedStats.RecoilPatternCurve != nullptr)
	{
		const FVector BaseVector = ResolvedStats.RecoilPatternCurve->GetVectorValue(static_cast<float>(SafeShotIndex));
		OutDeltaYaw = static_cast<float>(BaseVector.X);
		OutDeltaPitch = FMath::Max(static_cast<float>(BaseVector.Y), 0.0f);

		// Burst climb
		OutDeltaPitch += SafeShotIndex * FMath::Max(ResolvedStats.BurstClimbPerShot, 0.0f);

		if (ResolvedStats.bAddProceduralJitterToPattern)
		{
			const uint32 ShotSeed = HashCombine(Seed, ::GetTypeHash(SafeShotIndex));
			FRandomStream ShotRandomStream(ShotSeed);
			const float PitchJitter = ShotRandomStream.FRandRange(
				-FMath::Max(ResolvedStats.RandomPitchJitterDegrees, 0.0f),
				FMath::Max(ResolvedStats.RandomPitchJitterDegrees, 0.0f)) * EffectiveRandomness;
			const float YawJitter = ShotRandomStream.FRandRange(
				-FMath::Max(ResolvedStats.RandomYawJitterDegrees, 0.0f),
				FMath::Max(ResolvedStats.RandomYawJitterDegrees, 0.0f)) * EffectiveRandomness;

			OutDeltaPitch = FMath::Max(OutDeltaPitch + PitchJitter, 0.0f);
			OutDeltaYaw += YawJitter;
		}
	}
	else if (!ResolvedStats.RecoilPattern.IsEmpty())
	{
		const FVector2D PatternPoint = ResolvedStats.RecoilPattern[
			FMath::Min(SafeShotIndex, ResolvedStats.RecoilPattern.Num() - 1)];
		OutDeltaYaw = PatternPoint.X;
		OutDeltaPitch = FMath::Max(PatternPoint.Y, 0.0f);
		OutDeltaPitch += SafeShotIndex * FMath::Max(ResolvedStats.BurstClimbPerShot, 0.0f);

		if (ResolvedStats.bAddProceduralJitterToPattern)
		{
			OutDeltaPitch = FMath::Max(OutDeltaPitch + RandomStream.FRandRange(
				-FMath::Max(ResolvedStats.RandomPitchJitterDegrees, 0.0f),
				FMath::Max(ResolvedStats.RandomPitchJitterDegrees, 0.0f)) * EffectiveRandomness, 0.0f);
			OutDeltaYaw += RandomStream.FRandRange(
				-FMath::Max(ResolvedStats.RandomYawJitterDegrees, 0.0f),
				FMath::Max(ResolvedStats.RandomYawJitterDegrees, 0.0f)) * EffectiveRandomness;
		}
	}
	else
	{
		// --- Vertical Recoil (Pitch) ---
		const float MinPitch = FMath::Min(ResolvedStats.VerticalRecoilMinDegrees, ResolvedStats.VerticalRecoilMaxDegrees);
		const float MaxPitch = FMath::Max(ResolvedStats.VerticalRecoilMinDegrees, ResolvedStats.VerticalRecoilMaxDegrees);
		const float PitchPerShot = ResolvedStats.VerticalRecoilPerShotDegrees + ResolvedStats.BurstClimbPerShot;
		const float MaxPitchClamp = ResolvedStats.MaxVerticalRecoilDegrees;

		const float BasePitch = RandomStream.FRandRange(MinPitch, MaxPitch);
		float PitchKick = BasePitch + SafeShotIndex * FMath::Max(PitchPerShot, 0.0f);
		PitchKick += RandomStream.FRandRange(
			-FMath::Max(ResolvedStats.RandomPitchJitterDegrees, 0.0f),
			FMath::Max(ResolvedStats.RandomPitchJitterDegrees, 0.0f)) * EffectiveRandomness;
		OutDeltaPitch = FMath::Clamp(PitchKick, 0.0f, FMath::Max(MaxPitchClamp, 0.0f));

		// --- Horizontal Recoil (Yaw) ---
		const float MinYaw = FMath::Min(ResolvedStats.HorizontalRecoilMinDegrees, ResolvedStats.HorizontalRecoilMaxDegrees);
		const float MaxYaw = FMath::Max(ResolvedStats.HorizontalRecoilMinDegrees, ResolvedStats.HorizontalRecoilMaxDegrees);
		const float YawPerShot = ResolvedStats.HorizontalRecoilPerShotDegrees;
		const float MaxYawClamp = ResolvedStats.MaxHorizontalRecoilDegrees;

		float Alpha = RandomStream.FRand();
		if (!FMath::IsNearlyZero(ResolvedStats.HorizontalRecoilBias))
		{
			const float ClampedBias = FMath::Clamp(ResolvedStats.HorizontalRecoilBias, -1.0f, 1.0f);
			if (ClampedBias > 0.0f)
			{
				Alpha = FMath::Lerp(Alpha, 1.0f - FMath::Square(1.0f - Alpha), ClampedBias);
			}
			else
			{
				Alpha = FMath::Lerp(Alpha, FMath::Square(Alpha), -ClampedBias);
			}
		}
		const float BaseYaw = FMath::Lerp(MinYaw, MaxYaw, Alpha);
		float YawKick = BaseYaw + (SafeShotIndex * FMath::Max(YawPerShot, 0.0f)) * (Alpha * 2.0f - 1.0f);
		YawKick += RandomStream.FRandRange(
			-FMath::Max(ResolvedStats.RandomYawJitterDegrees, 0.0f),
			FMath::Max(ResolvedStats.RandomYawJitterDegrees, 0.0f)) * EffectiveRandomness;
		OutDeltaYaw = FMath::Clamp(YawKick, -FMath::Max(MaxYawClamp, 0.0f), FMath::Max(MaxYawClamp, 0.0f));
	}

	// First shot scale
	if (SafeShotIndex == 0)
	{
		const float FirstShotMult = FMath::Max(ResolvedStats.FirstShotScale, 0.0f);
		OutDeltaPitch *= FirstShotMult;
		OutDeltaYaw *= FirstShotMult;
	}

	const float AimScale = State.bIsAiming
		? FMath::Clamp(ResolvedStats.AimingMultiplier, 0.0f, 1.0f)
		: FMath::Max(ResolvedStats.HipFireMultiplier, 0.0f);

	const float WeaponControlScale = FMath::Max(ResolvedStats.RecoilControlMultiplier, 0.05f);
	const float WeaponStabilizationScale = FMath::Max(ResolvedStats.RecoilStabilizationMultiplier, 0.05f);

	OutDeltaPitch = FMath::Max(OutDeltaPitch * AimScale * WeaponControlScale * FMath::Max(RecoilCfg.GlobalVerticalRecoilScale, 0.0f), 0.0f);
	OutDeltaYaw = OutDeltaYaw * AimScale * WeaponStabilizationScale * FMath::Max(RecoilCfg.GlobalHorizontalRecoilScale, 0.0f);
}

FVector2D CCB_ComputeRecoilStep(
	int32 ShotIndex,
	uint32 Seed,
	const FCCB_RecoilModelConfiguration& ResolvedStats,
	const FCCB_RecoilState& State)
{
	float Pitch = 0.0f;
	float Yaw = 0.0f;
	CCB_ComputeRecoilStep(ShotIndex, Seed, ResolvedStats, State, Pitch, Yaw);
	return FVector2D(Yaw, Pitch);
}

// ------------------------------------------------------------------------------------------------
// FCCB_OctahedralNormal implementation
// ------------------------------------------------------------------------------------------------

FCCB_OctahedralNormal::FCCB_OctahedralNormal(const FVector& UnitNormal)
{
	FVector N = UnitNormal.GetSafeNormal(1e-4f, FVector::UpVector);
	const double L1 = FMath::Abs(N.X) + FMath::Abs(N.Y) + FMath::Abs(N.Z);
	if (L1 > 0.0) N /= L1;
	if (N.Z < 0.0)
	{
		const double OldX = N.X;
		N.X = (1.0 - FMath::Abs(N.Y)) * (OldX >= 0.0 ? 1.0 : -1.0);
		N.Y = (1.0 - FMath::Abs(OldX)) * (N.Y >= 0.0 ? 1.0 : -1.0);
	}
	EncodedX = static_cast<int8>(FMath::Clamp(FMath::RoundToInt(N.X * 127.0), -127, 127));
	EncodedY = static_cast<int8>(FMath::Clamp(FMath::RoundToInt(N.Y * 127.0), -127, 127));
}

FVector FCCB_OctahedralNormal::ToVector() const
{
	const double X = static_cast<double>(EncodedX) / 127.0;
	const double Y = static_cast<double>(EncodedY) / 127.0;
	FVector N(X, Y, 1.0 - FMath::Abs(X) - FMath::Abs(Y));
	if (N.Z < 0.0)
	{
		const double OldX = N.X;
		N.X = (1.0 - FMath::Abs(N.Y)) * (OldX >= 0.0 ? 1.0 : -1.0);
		N.Y = (1.0 - FMath::Abs(OldX)) * (N.Y >= 0.0 ? 1.0 : -1.0);
	}
	return N.GetSafeNormal(1e-4f, FVector::UpVector);
}

bool FCCB_OctahedralNormal::NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess)
{
	Ar << EncodedX;
	Ar << EncodedY;
	bOutSuccess = !Ar.IsError();
	return bOutSuccess;
}

// ------------------------------------------------------------------------------------------------
// FCCB_CompactHitPoint implementation
// ------------------------------------------------------------------------------------------------

bool FCCB_CompactHitPoint::NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = true;
	bool bSubSuccess = true;
	ImpactLocation.NetSerialize(Ar, Map, bSubSuccess);
	bOutSuccess &= bSubSuccess;
	bSubSuccess = true;
	ImpactNormal.NetSerialize(Ar, Map, bSubSuccess);
	bOutSuccess &= bSubSuccess;
	Ar << SurfaceType;
	Ar << Flags;
	bOutSuccess &= !Ar.IsError();
	return bOutSuccess;
}

// ------------------------------------------------------------------------------------------------
// FCCB_CompactAttackPayload implementation
// ------------------------------------------------------------------------------------------------

bool FCCB_CompactAttackPayload::NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = true;
	Ar << FireSessionId;
	Ar << ShotIndexInSession;
	Ar << Seed;
	bool bSubSuccess = true;
	ShotOrigin.NetSerialize(Ar, Map, bSubSuccess);
	bOutSuccess &= bSubSuccess;
	bSubSuccess = true;
	ShotDirection.NetSerialize(Ar, Map, bSubSuccess);
	bOutSuccess &= bSubSuccess;
	Ar << Flags;
	if ((Flags & (1 << 7)) != 0)
	{
		Ar << MontageSection;
	}
	else if (Ar.IsLoading())
	{
		MontageSection = NAME_None;
	}

	uint8 HitCount = static_cast<uint8>(FMath::Min(HitPoints.Num(), MaxHitPoints));
	Ar << HitCount;
	if (Ar.IsLoading())
	{
		if (HitCount > MaxHitPoints)
		{
			Ar.SetError();
			bOutSuccess = false;
			HitPoints.Reset();
			return false;
		}
		HitPoints.SetNum(HitCount);
	}
	for (int32 i = 0; i < HitCount; ++i)
	{
		bSubSuccess = true;
		HitPoints[i].NetSerialize(Ar, Map, bSubSuccess);
		bOutSuccess &= bSubSuccess;
		if (!bOutSuccess || Ar.IsError())
		{
			bOutSuccess = false;
			return false;
		}
	}
	bOutSuccess &= !Ar.IsError();
	return bOutSuccess;
}

FCCB_CompactAttackPayload FCCB_CompactAttackPayload::FromAttackResult(const FCCB_AttackResult& Result, uint32 InSeed)
{
	FCCB_CompactAttackPayload Payload;
	Payload.FireSessionId = static_cast<uint16>(Result.FireSessionId & 0xFFFF);
	Payload.ShotIndexInSession = static_cast<uint16>(Result.ShotIndexInSession & 0xFFFF);
	Payload.Seed = InSeed;
	Payload.ShotOrigin = Result.ShotOrigin;
	Payload.ShotDirection = Result.ShotDirection;
	if (Result.bWasAiming) Payload.Flags |= (1 << 0);
	if (Result.bHasImpact) Payload.Flags |= (1 << 1);
	if (Result.bAnyCharacterHit) Payload.Flags |= (1 << 2);
	if (Result.bAnyHeadshot) Payload.Flags |= (1 << 3);
	if (Result.bAnyArmorHit) Payload.Flags |= (1 << 4);
	if (Result.bAnyShieldBroken) Payload.Flags |= (1 << 5);
	if (Result.bAnyKilledTarget) Payload.Flags |= (1 << 6);
	if (!Result.OverrideMontageSection.IsNone())
	{
		Payload.Flags |= (1 << 7);
		Payload.MontageSection = Result.OverrideMontageSection;
	}

	const int32 Count = FMath::Min(Result.ValidatedHits.Num(), MaxHitPoints);
	Payload.HitPoints.Reserve(Count);
	for (int32 i = 0; i < Count; ++i)
	{
		const FCCB_ValidatedHit& Hit = Result.ValidatedHits[i];
		FCCB_CompactHitPoint CompactHit;
		CompactHit.ImpactLocation = Hit.HitResult.ImpactPoint.IsZero() ? FVector_NetQuantize10(Hit.HitResult.Location) : FVector_NetQuantize10(Hit.HitResult.ImpactPoint);
		const FVector Normal = Hit.HitResult.ImpactNormal.IsZero() ? FVector::UpVector : Hit.HitResult.ImpactNormal;
		CompactHit.ImpactNormal = FCCB_OctahedralNormal(Normal);
		CompactHit.SurfaceType = Hit.HitResult.PhysMaterial.IsValid() ? static_cast<uint8>(Hit.HitResult.PhysMaterial->SurfaceType.GetValue()) : Result.PrimarySurfaceType;
		const bool bCharHit = (Hit.TargetActor != nullptr) || Hit.bCriticalHit || Hit.bArmorHit || Hit.bShieldBroken || Hit.bKilledTarget;
		CompactHit.SetCharacterHit(bCharHit);
		CompactHit.SetHeadshot(Hit.bCriticalHit);
		CompactHit.SetArmorHit(Hit.bArmorHit);
		CompactHit.SetShieldBroken(Hit.bShieldBroken);
		CompactHit.SetKilledTarget(Hit.bKilledTarget);
		if (bCharHit) Payload.Flags |= (1 << 2);
		if (Hit.bCriticalHit) Payload.Flags |= (1 << 3);
		if (Hit.bArmorHit) Payload.Flags |= (1 << 4);
		if (Hit.bShieldBroken) Payload.Flags |= (1 << 5);
		if (Hit.bKilledTarget) Payload.Flags |= (1 << 6);
		Payload.HitPoints.Add(CompactHit);
	}
	return Payload;
}

void FCCB_CompactAttackPayload::ToAttackResult(FCCB_AttackResult& OutResult) const
{
	OutResult.ResultCode = ECCB_AttackResultCode::Success;
	OutResult.FireSessionId = FireSessionId;
	OutResult.ShotIndexInSession = ShotIndexInSession;
	OutResult.ShotOrigin = ShotOrigin;
	OutResult.ShotDirection = ShotDirection;
	OutResult.bWasAiming = (Flags & (1 << 0)) != 0;
	OutResult.bHasImpact = (Flags & (1 << 1)) != 0;
	OutResult.bAnyCharacterHit = (Flags & (1 << 2)) != 0;
	OutResult.bAnyHeadshot = (Flags & (1 << 3)) != 0;
	OutResult.bAnyArmorHit = (Flags & (1 << 4)) != 0;
	OutResult.bAnyShieldBroken = (Flags & (1 << 5)) != 0;
	OutResult.bAnyKilledTarget = (Flags & (1 << 6)) != 0;
	OutResult.OverrideMontageSection = ((Flags & (1 << 7)) != 0) ? MontageSection : NAME_None;
	OutResult.PrimarySurfaceType = HitPoints.Num() > 0 ? HitPoints[0].SurfaceType : 0;

	OutResult.ValidatedHits.Reset();
	OutResult.ValidatedHits.Reserve(HitPoints.Num());
	for (const FCCB_CompactHitPoint& CompactHit : HitPoints)
	{
		FCCB_ValidatedHit Hit;
		Hit.HitResult.ImpactPoint = CompactHit.ImpactLocation;
		Hit.HitResult.Location = CompactHit.ImpactLocation;
		Hit.HitResult.ImpactNormal = CompactHit.ImpactNormal.ToVector();
		Hit.HitResult.Normal = Hit.HitResult.ImpactNormal;
		Hit.HitResult.bBlockingHit = true;
		Hit.bCriticalHit = CompactHit.IsHeadshot();
		Hit.bArmorHit = CompactHit.IsArmorHit();
		Hit.bShieldBroken = CompactHit.IsShieldBroken();
		Hit.bKilledTarget = CompactHit.IsKilledTarget();
		if (CompactHit.IsCharacterHit()) OutResult.bAnyCharacterHit = true;
		if (CompactHit.IsHeadshot()) OutResult.bAnyHeadshot = true;
		if (CompactHit.IsArmorHit()) OutResult.bAnyArmorHit = true;
		if (CompactHit.IsShieldBroken()) OutResult.bAnyShieldBroken = true;
		if (CompactHit.IsKilledTarget()) OutResult.bAnyKilledTarget = true;
		OutResult.ValidatedHits.Add(Hit);
	}
	if (HitPoints.Num() > 0)
	{
		OutResult.bHasImpact = true;
		OutResult.ImpactLocation = HitPoints[0].ImpactLocation;
		OutResult.ImpactNormal = HitPoints[0].ImpactNormal.ToVector();
	}
}
