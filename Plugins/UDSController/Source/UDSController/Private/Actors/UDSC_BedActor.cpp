// Copyright @Cooker Dev

#include "Actors/UDSC_BedActor.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Components/ActorComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CollisionShape.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "AUDSC_BedActor"

namespace
{
	UClass* ResolveEIInteractableClassForBed()
	{
		return FindObject<UClass>(nullptr, TEXT("/Script/ExampleInteraction.EI_InteractableComponent"));
	}

	void InvokeBedSetTextFunc(UObject* Target, const TCHAR* FuncName, const FText& Value)
	{
		if (!IsValid(Target)) return;
		UFunction* Func = Target->FindFunction(FuncName);
		if (!Func) return;

		FStructOnScope ParmsScope(Func);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return;

		bool bWroteText = false;
		for (TFieldIterator<FProperty> PropIt(Func); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (PropIt->PropertyFlags & CPF_ReturnParm) continue;
			if (FTextProperty* TextProp = CastField<FTextProperty>(*PropIt))
			{
				TextProp->SetPropertyValue_InContainer(ParmsMem, Value);
				bWroteText = true;
				break;
			}
		}

		if (bWroteText) Target->ProcessEvent(Func, ParmsMem);
	}

	void SendBedBlockedToast(APlayerController* PC, const FText& Message)
	{
		if (!IsValid(PC)) return;
		const TCHAR* FuncName = PC->IsLocalController() ? TEXT("BroadcastInfoMessage") : TEXT("ClientReceiveInfoMessage");
		UFunction* Func = PC->FindFunction(FuncName);
		if (!Func) Func = PC->FindFunction(TEXT("ClientReceiveInfoMessage"));
		if (!Func) Func = PC->FindFunction(TEXT("BroadcastInfoMessage"));
		if (!Func) return;

		FStructOnScope ParmsScope(Func);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return;

		bool bWroteMessage = false;
		for (TFieldIterator<FProperty> PropIt(Func); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (PropIt->PropertyFlags & CPF_ReturnParm) continue;
			if (FTextProperty* TextProp = CastField<FTextProperty>(*PropIt))
			{
				TextProp->SetPropertyValue_InContainer(ParmsMem, Message);
				bWroteMessage = true;
				break;
			}
		}

		if (bWroteMessage) PC->ProcessEvent(Func, ParmsMem);
	}

	bool InvokeEnterBedByPlacedId(APlayerController* PC, const FGuid& BedId, const FTransform& WakeTransform)
	{
		if (!IsValid(PC) || !BedId.IsValid() || WakeTransform.ContainsNaN() || !WakeTransform.IsValid()) return false;
		UFunction* Func = PC->FindFunction(TEXT("RequestEnterBedByPlacedId"));
		if (!Func) return false;

		FStructOnScope ParmsScope(Func);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return false;

		bool bSetGuid = false;
		bool bSetTransform = false;
		for (TFieldIterator<FProperty> PropIt(Func); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (PropIt->PropertyFlags & CPF_ReturnParm) continue;
			if (FStructProperty* StructProp = CastField<FStructProperty>(*PropIt))
			{
				if (!bSetGuid && StructProp->Struct == TBaseStructure<FGuid>::Get())
				{
					StructProp->CopyCompleteValue(StructProp->ContainerPtrToValuePtr<void>(ParmsMem), &BedId);
					bSetGuid = true;
				}
				else if (!bSetTransform && StructProp->Struct == TBaseStructure<FTransform>::Get())
				{
					StructProp->CopyCompleteValue(StructProp->ContainerPtrToValuePtr<void>(ParmsMem), &WakeTransform);
					bSetTransform = true;
				}
			}
		}

		const bool bInvoked = bSetGuid && bSetTransform;
		if (bInvoked) PC->ProcessEvent(Func, ParmsMem);
		return bInvoked;
	}

	bool InvokeEnterBedAt(APlayerController* PC, AUDSC_BedActor* BedActor)
	{
		if (!IsValid(PC) || !IsValid(BedActor)) return false;
		UFunction* Func = PC->FindFunction(TEXT("RequestEnterBedAt"));
		if (!Func) return false;

		FStructOnScope ParmsScope(Func);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return false;

		bool bSetBed = false;
		for (TFieldIterator<FProperty> PropIt(Func); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (PropIt->PropertyFlags & CPF_ReturnParm) continue;
			if (FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(*PropIt))
			{
				if (BedActor->IsA(ObjProp->PropertyClass))
				{
					ObjProp->SetObjectPropertyValue_InContainer(ParmsMem, BedActor);
					bSetBed = true;
					break;
				}
			}
		}

		if (bSetBed) PC->ProcessEvent(Func, ParmsMem);
		return bSetBed;
	}

	bool InvokeLeaveBed(APlayerController* PC)
	{
		if (!IsValid(PC)) return false;
		UFunction* Func = PC->FindFunction(TEXT("RequestLeaveBed"));
		if (!Func) return false;

		if (Func->ParmsSize > 0)
		{
			FStructOnScope ParmsScope(Func);
			if (uint8* ParmsMem = ParmsScope.GetStructMemory())
			{
				PC->ProcessEvent(Func, ParmsMem);
				return true;
			}
			return false;
		}

		PC->ProcessEvent(Func, nullptr);
		return true;
	}

	bool InvokeGetGuidByReflection(AActor* TargetActor, FGuid& OutGuid)
	{
		if (!IsValid(TargetActor)) return false;
		UFunction* Func = TargetActor->FindFunction(TEXT("GetPlacedObjectId"));
		if (!Func) return false;

		FStructOnScope ParmsScope(Func);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return false;

		TargetActor->ProcessEvent(Func, ParmsMem);

		for (TFieldIterator<FProperty> PropIt(Func); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (FStructProperty* StructProp = CastField<FStructProperty>(*PropIt))
			{
				if (StructProp->Struct == TBaseStructure<FGuid>::Get())
				{
					StructProp->CopyCompleteValue(&OutGuid, StructProp->ContainerPtrToValuePtr<void>(ParmsMem));
					return OutGuid.IsValid();
				}
			}
		}

		return false;
	}

	void InvokeSetSingleEnumOrByteParam(UObject* Target, const TCHAR* FuncName, uint8 Value)
	{
		if (!IsValid(Target)) return;
		UFunction* Func = Target->FindFunction(FuncName);
		if (!Func) return;

		FStructOnScope ParmsScope(Func);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return;

		bool bWrote = false;
		for (TFieldIterator<FProperty> PropIt(Func); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (PropIt->PropertyFlags & CPF_ReturnParm) continue;
			if (FEnumProperty* EnumProp = CastField<FEnumProperty>(*PropIt))
			{
				if (FNumericProperty* Underlying = EnumProp->GetUnderlyingProperty())
				{
					Underlying->SetIntPropertyValue(EnumProp->ContainerPtrToValuePtr<void>(ParmsMem), static_cast<int64>(Value));
					bWrote = true;
					break;
				}
			}
			else if (FByteProperty* ByteProp = CastField<FByteProperty>(*PropIt))
			{
				ByteProp->SetPropertyValue_InContainer(ParmsMem, Value);
				bWrote = true;
				break;
			}
		}

		if (bWrote) Target->ProcessEvent(Func, ParmsMem);
	}

	void InvokeSetSingleFloatParam(UObject* Target, const TCHAR* FuncName, float Value)
	{
		if (!IsValid(Target)) return;
		UFunction* Func = Target->FindFunction(FuncName);
		if (!Func) return;

		FStructOnScope ParmsScope(Func);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return;

		bool bWrote = false;
		for (TFieldIterator<FProperty> PropIt(Func); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (PropIt->PropertyFlags & CPF_ReturnParm) continue;
			if (FNumericProperty* NumProp = CastField<FNumericProperty>(*PropIt))
			{
				if (NumProp->IsFloatingPoint())
				{
					NumProp->SetFloatingPointPropertyValue(NumProp->ContainerPtrToValuePtr<void>(ParmsMem), static_cast<double>(Value));
					bWrote = true;
					break;
				}
			}
		}

		if (bWrote) Target->ProcessEvent(Func, ParmsMem);
	}
}

AUDSC_BedActor::AUDSC_BedActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	bAlwaysRelevant = false;

	InteractionDisplayText = LOCTEXT("BedInteractDisplay", "睡觉");
	InteractionTooltipText = LOCTEXT("BedInteractTooltip", "上床睡觉并推进到下一天");

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	RootMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RootMeshComponent"));
	RootMeshComponent->SetupAttachment(SceneRoot);
	RootMeshComponent->SetMobility(EComponentMobility::Movable);
	RootMeshComponent->SetGenerateOverlapEvents(false);
	RootMeshComponent->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	RootMeshComponent->SetCanEverAffectNavigation(false);

	UClass* InteractableClass = ResolveEIInteractableClassForBed();
	BedInteractableComponent = Cast<USceneComponent>(
		CreateDefaultSubobject(
			TEXT("BedInteractableComponent"),
			USceneComponent::StaticClass(),
			InteractableClass ? InteractableClass : USceneComponent::StaticClass(),
			/*bIsRequired=*/true,
			/*bIsTransient=*/false));
	if (BedInteractableComponent)
	{
		BedInteractableComponent->SetupAttachment(RootMeshComponent);
		BedInteractableComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 55.0f));
	}
}

void AUDSC_BedActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	UClass* InteractableClass = ResolveEIInteractableClassForBed();
	if (!InteractableClass) return;
	if (!BedInteractableComponent || BedInteractableComponent->GetClass() == USceneComponent::StaticClass())
	{
		if (BedInteractableComponent)
		{
			// Move and rename placeholder out of this Outer before destroying so NewObject with the same name cannot hit StaticAllocateObject class-mismatch Fatal.
			BedInteractableComponent->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
			BedInteractableComponent->DestroyComponent();
			BedInteractableComponent = nullptr;
		}
		BedInteractableComponent = NewObject<USceneComponent>(this, InteractableClass, TEXT("BedInteractableComponent"));
		if (BedInteractableComponent)
		{
			AddInstanceComponent(BedInteractableComponent);
			BedInteractableComponent->SetupAttachment(RootMeshComponent);
			BedInteractableComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 55.0f));
			BedInteractableComponent->RegisterComponent();
		}
	}
}

void AUDSC_BedActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

#if WITH_EDITOR
	if (GIsEditor && !FApp::IsGame() && !PlacedObjectId.IsValid())
	{
		PlacedObjectId = FGuid::NewGuid();
		Modify();
		MarkPackageDirty();
	}
#endif
}

#if WITH_EDITOR
void AUDSC_BedActor::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);
	if (DuplicateMode == EDuplicateMode::Normal || DuplicateMode == EDuplicateMode::World)
	{
		PlacedObjectId = FGuid::NewGuid();
		Modify();
		MarkPackageDirty();
	}
}
#endif

void AUDSC_BedActor::BeginPlay()
{
	Super::BeginPlay();
	if (!BedInteractableComponent) return;

	const TCHAR* TargetDelegateName = HasAuthority() ? TEXT("OnInteract") : TEXT("OnPredictedInteract");
	FMulticastDelegateProperty* DelegateProp = FindFProperty<FMulticastDelegateProperty>(BedInteractableComponent->GetClass(), TargetDelegateName);
	if (!DelegateProp && HasAuthority())
	{
		DelegateProp = FindFProperty<FMulticastDelegateProperty>(BedInteractableComponent->GetClass(), TEXT("OnPredictedInteract"));
	}
	if (DelegateProp)
	{
		FScriptDelegate ScriptDel;
		ScriptDel.BindUFunction(this, TEXT("HandleInteract"));
		DelegateProp->AddDelegate(MoveTemp(ScriptDel), BedInteractableComponent);
	}

	InvokeSetSingleEnumOrByteParam(BedInteractableComponent, TEXT("SetInteractionType"), 0);
	InvokeSetSingleFloatParam(BedInteractableComponent, TEXT("SetInteractionDuration"), 0.0f);

	// UEI_InteractableComponent exposes InteractionPriority as an integer UPROPERTY (no SetPriority UFUNCTION).
	if (FNumericProperty* PriorityProp = CastField<FNumericProperty>(FindFProperty<FProperty>(BedInteractableComponent->GetClass(), TEXT("InteractionPriority"))))
	{
		if (PriorityProp->IsInteger())
		{
			PriorityProp->SetIntPropertyValue(PriorityProp->ContainerPtrToValuePtr<void>(BedInteractableComponent), static_cast<int64>(InteractPriority));
		}
	}

	InvokeBedSetTextFunc(BedInteractableComponent, TEXT("SetDisplayText"), InteractionDisplayText);
	InvokeBedSetTextFunc(BedInteractableComponent, TEXT("SetTooltipText"), InteractionTooltipText);
}

void AUDSC_BedActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (BedInteractableComponent)
	{
		FScriptDelegate ScriptDel;
		ScriptDel.BindUFunction(this, TEXT("HandleInteract"));
		if (FMulticastDelegateProperty* InteractProp = FindFProperty<FMulticastDelegateProperty>(BedInteractableComponent->GetClass(), TEXT("OnInteract")))
		{
			InteractProp->RemoveDelegate(ScriptDel, BedInteractableComponent);
		}
		if (FMulticastDelegateProperty* PredictedProp = FindFProperty<FMulticastDelegateProperty>(BedInteractableComponent->GetClass(), TEXT("OnPredictedInteract")))
		{
			PredictedProp->RemoveDelegate(ScriptDel, BedInteractableComponent);
		}
	}
	Super::EndPlay(EndPlayReason);
}

FGuid AUDSC_BedActor::ResolvePlacedObjectId() const
{
	if (PlacedObjectId.IsValid()) return PlacedObjectId;

	FGuid ResolvedId;
	if (AActor* ParentActor = GetAttachParentActor())
	{
		if (InvokeGetGuidByReflection(ParentActor, ResolvedId)) return ResolvedId;
	}
	return FGuid();
}

FTransform AUDSC_BedActor::GetWakeUpWorldTransform() const
{
	const FVector WorldLoc = GetActorTransform().TransformPosition(WakeLocOffset);
	const FRotator WorldRot = (GetActorQuat() * WakeRotOffset.Quaternion()).Rotator();
	return FTransform(WorldRot, WorldLoc, FVector::OneVector);
}

FTransform AUDSC_BedActor::ResolveSafeWakeUpWorldTransform(const APawn* TargetPawn, const FTransform* FallbackStandingTransform) const
{
	const FTransform RawWakeTransform = GetWakeUpWorldTransform();
	UWorld* World = GetWorld();
	if (!World || !IsValid(TargetPawn)) return RawWakeTransform;

	float CapsuleRadius = 34.0f;
	float CapsuleHalfHeight = 88.0f;
	if (const ACharacter* TargetChar = Cast<ACharacter>(TargetPawn))
	{
		if (const UCapsuleComponent* Capsule = TargetChar->GetCapsuleComponent())
		{
			CapsuleRadius = FMath::Max(16.0f, Capsule->GetScaledCapsuleRadius());
			CapsuleHalfHeight = FMath::Max(32.0f, Capsule->GetScaledCapsuleHalfHeight());
		}
	}
	else
	{
		float SimpleRadius = 0.0f;
		float SimpleHalfHeight = 0.0f;
		TargetPawn->GetSimpleCollisionCylinder(SimpleRadius, SimpleHalfHeight);
		if (SimpleRadius > 1.0f) CapsuleRadius = SimpleRadius;
		if (SimpleHalfHeight > 1.0f) CapsuleHalfHeight = SimpleHalfHeight;
	}

	const FTransform ActorXform = GetActorTransform();
	const FVector BedOrigin = ActorXform.GetLocation();

	// 探测床底参考地板高度（空测试世界无地板几何时自动退化为轻量重叠校验，兼容既有单测）
	FCollisionQueryParams BedFloorParams(SCENE_QUERY_STAT(UDSC_BedFloorProbe), false, TargetPawn);
	BedFloorParams.AddIgnoredActor(this);
	FHitResult BedFloorHit;
	const bool bWorldHasFloor = World->LineTraceSingleByChannel(
		BedFloorHit,
		BedOrigin + FVector(0.0f, 0.0f, 110.0f),
		BedOrigin - FVector(0.0f, 0.0f, 80.0f),
		ECC_Pawn,
		BedFloorParams);
	const float BedFloorZ = bWorldHasFloor ? BedFloorHit.ImpactPoint.Z : BedOrigin.Z;

	// 计算床铺局部半尺寸，构造贴合资产外缘的候选落点列表（优先配置偏移，其次两侧、错位两侧、床尾/床头、远端）
	FVector LocalHalfExtent(75.0f, 110.0f, 55.0f);
	if (IsValid(RootMeshComponent) && IsValid(RootMeshComponent->GetStaticMesh()))
	{
		const FBox LocalBox = RootMeshComponent->GetStaticMesh()->GetBoundingBox();
		if (LocalBox.IsValid)
		{
			const FVector MeshExt = LocalBox.GetExtent();
			LocalHalfExtent.X = FMath::Clamp(MeshExt.X, 45.0f, 160.0f);
			LocalHalfExtent.Y = FMath::Clamp(MeshExt.Y, 45.0f, 180.0f);
		}
	}

	const float SideDist = LocalHalfExtent.X + CapsuleRadius + 34.0f;
	const float EndDist = LocalHalfExtent.Y + CapsuleRadius + 34.0f;
	const float SideShift = LocalHalfExtent.Y * 0.55f;

	TArray<FVector, TInlineAllocator<12>> CandidateLocalOffsets;
	CandidateLocalOffsets.Add(WakeLocOffset);
	CandidateLocalOffsets.Add(FVector(SideDist, 0.0f, 0.0f));
	CandidateLocalOffsets.Add(FVector(-SideDist, 0.0f, 0.0f));
	CandidateLocalOffsets.Add(FVector(SideDist, SideShift, 0.0f));
	CandidateLocalOffsets.Add(FVector(SideDist, -SideShift, 0.0f));
	CandidateLocalOffsets.Add(FVector(-SideDist, SideShift, 0.0f));
	CandidateLocalOffsets.Add(FVector(-SideDist, -SideShift, 0.0f));
	CandidateLocalOffsets.Add(FVector(0.0f, EndDist, 0.0f));
	CandidateLocalOffsets.Add(FVector(0.0f, -EndDist, 0.0f));
	CandidateLocalOffsets.Add(FVector(SideDist + 40.0f, 0.0f, 0.0f));
	CandidateLocalOffsets.Add(FVector(-SideDist - 40.0f, 0.0f, 0.0f));

	FCollisionQueryParams OverlapParams(SCENE_QUERY_STAT(UDSC_BedWakeOverlap), false, TargetPawn);
	FCollisionQueryParams WallTraceParams(SCENE_QUERY_STAT(UDSC_BedWakeWallLOS), false, TargetPawn);
	WallTraceParams.AddIgnoredActor(this);

	const FCollisionShape PaddedCapsule = FCollisionShape::MakeCapsule(CapsuleRadius + 6.0f, FMath::Max(12.0f, CapsuleHalfHeight - 4.0f));
	const FCollisionShape EscapeCapsule = FCollisionShape::MakeCapsule(CapsuleRadius + 2.0f, FMath::Max(12.0f, CapsuleHalfHeight - 8.0f));

	const auto TryEvaluateCandidate = [&](const FVector& LocalOffset, bool bIsConfiguredDefault, FTransform& OutTransform) -> bool
	{
		const FVector CandidateWorldRaw = ActorXform.TransformPosition(LocalOffset);
		if (CandidateWorldRaw.ContainsNaN()) return false;

		if (!bWorldHasFloor)
		{
			const float SafeZ = bIsConfiguredDefault
				? CandidateWorldRaw.Z
				: FMath::Max(CandidateWorldRaw.Z, BedOrigin.Z + CapsuleHalfHeight + 4.0f);
			const FVector TestPos(CandidateWorldRaw.X, CandidateWorldRaw.Y, SafeZ);
			if (World->OverlapBlockingTestByChannel(TestPos, FQuat::Identity, ECC_Pawn, PaddedCapsule, OverlapParams)) return false;
			OutTransform = FTransform(RawWakeTransform.Rotator(), TestPos, FVector::OneVector);
			return true;
		}

		// 1) 视线/隔墙校验：防止选到墙体另一侧（屋外草地/隔壁房间）
		const FVector BedWaist(BedOrigin.X, BedOrigin.Y, BedFloorZ + 90.0f);
		const FVector CandWaist(CandidateWorldRaw.X, CandidateWorldRaw.Y, BedFloorZ + 90.0f);
		FHitResult WallHit;
		if (World->LineTraceSingleByChannel(WallHit, BedWaist, CandWaist, ECC_Pawn, WallTraceParams)) return false;

		// 2) 可站立地板高度校验：避免落到家具顶部或掉下低洼室外地面
		FHitResult FloorHit;
		const FVector FloorStart(CandidateWorldRaw.X, CandidateWorldRaw.Y, BedFloorZ + 125.0f);
		const FVector FloorEnd(CandidateWorldRaw.X, CandidateWorldRaw.Y, BedFloorZ - 65.0f);
		if (!World->LineTraceSingleByChannel(FloorHit, FloorStart, FloorEnd, ECC_Pawn, WallTraceParams)) return false;
		if (FloorHit.ImpactNormal.Z < 0.7f) return false;
		const float FloorDeltaZ = FloorHit.ImpactPoint.Z - BedFloorZ;
		if (FloorDeltaZ < -35.0f || FloorDeltaZ > 45.0f) return false;

		// 3) 膨胀胶囊体无碰撞校验（包含本床与周边婴儿床/柜体/墙面）
		const FVector StandPos(CandidateWorldRaw.X, CandidateWorldRaw.Y, FloorHit.ImpactPoint.Z + CapsuleHalfHeight + 4.0f);
		if (World->OverlapBlockingTestByChannel(StandPos, FQuat::Identity, ECC_Pawn, PaddedCapsule, OverlapParams)) return false;

		// 4) 脱困通道扫描：至少存在 1 个水平方向可自由走出 55cm，杜绝被卡进床+婴儿床/墙角死胡同
		FVector OutwardDir = (StandPos - BedOrigin).GetSafeNormal2D();
		if (OutwardDir.IsNearlyZero()) OutwardDir = ActorXform.GetUnitAxis(EAxis::X).GetSafeNormal2D();

		bool bHasClearExit = false;
		for (int32 DirIdx = 0; DirIdx < 8; ++DirIdx)
		{
			const float AngleDeg = static_cast<float>(DirIdx) * 45.0f;
			const FVector TestDir = OutwardDir.RotateAngleAxis(AngleDeg, FVector::UpVector);
			FHitResult EscapeHit;
			if (!World->SweepSingleByChannel(EscapeHit, StandPos, StandPos + TestDir * 55.0f, FQuat::Identity, ECC_Pawn, EscapeCapsule, OverlapParams))
			{
				bHasClearExit = true;
				break;
			}
		}
		if (!bHasClearExit) return false;

		const FRotator FacingRot = bIsConfiguredDefault
			? RawWakeTransform.Rotator()
			: FRotator(0.0f, OutwardDir.Rotation().Yaw, 0.0f);
		OutTransform = FTransform(FacingRot, StandPos, FVector::OneVector);
		return true;
	};

	for (int32 Idx = 0; Idx < CandidateLocalOffsets.Num(); ++Idx)
	{
		FTransform ValidXform;
		if (TryEvaluateCandidate(CandidateLocalOffsets[Idx], Idx == 0, ValidXform)) return ValidXform;
	}

	// 5) 黄金兜底：退回玩家睡前最后站立位置（玩家能走过去按 F 说明该位置必在室内且无卡死）
	if (FallbackStandingTransform && FallbackStandingTransform->IsValid() && !FallbackStandingTransform->ContainsNaN())
	{
		FVector FallbackLoc = FallbackStandingTransform->GetLocation();
		const FRotator FallbackRot = FallbackStandingTransform->Rotator();
		if (World->FindTeleportSpot(TargetPawn, FallbackLoc, FallbackRot))
		{
			return FTransform(FallbackRot, FallbackLoc, FVector::OneVector);
		}
	}

	// 最终保底：以抬升至正常胶囊高度的原始醒来点执行 FindTeleportSpot
	FVector LastResortLoc = RawWakeTransform.GetLocation();
	LastResortLoc.Z = FMath::Max(LastResortLoc.Z, BedFloorZ + CapsuleHalfHeight + 6.0f);
	const FRotator LastResortRot = RawWakeTransform.Rotator();
	if (World->FindTeleportSpot(TargetPawn, LastResortLoc, LastResortRot))
	{
		return FTransform(LastResortRot, LastResortLoc, FVector::OneVector);
	}

	return TargetPawn->GetActorTransform();
}

void AUDSC_BedActor::HandleInteract(
	UActorComponent* Interactor,
	USceneComponent* Interactable,
	bool bIsLocal)
{
	(void)Interactable;
	if (!Interactor) return;

	APawn* InteractorPawn = Cast<APawn>(Interactor->GetOwner());
	if (!InteractorPawn) return;

	APlayerController* PC = Cast<APlayerController>(InteractorPawn->GetController());
	if (!PC) return;

	UUDSC_TimeWeatherComponent* TimeComp = nullptr;
	if (UUDSC_ControlSubsystem* ControlSub = UUDSC_ControlSubsystem::Get(this))
	{
		TimeComp = ControlSub->GetTimeWeatherComponent();
	}
	if (!TimeComp)
	{
		if (UWorld* World = GetWorld())
		{
			if (AGameStateBase* GS = World->GetGameState())
			{
				TimeComp = GS->FindComponentByClass<UUDSC_TimeWeatherComponent>();
			}
		}
	}

	const bool bAlreadySleeping = TimeComp ? TimeComp->IsPlayerWaitingForSleep(PC->PlayerState) : false;
	const FGuid ResolvedBedId = ResolvePlacedObjectId();
	const bool bNetAddressable = HasAuthority() || IsNetStartupActor() || GetIsReplicated();

	if (HasAuthority())
	{
		OnBedInteracted.Broadcast(this, PC);

		if (!bAlreadySleeping && TimeComp && TimeComp->IsSleepBlocked())
		{
			SendBedBlockedToast(PC, LOCTEXT("BedSleepBlockedServer", "当前阶段无法使用床铺休息。"));
			return;
		}

		if (!bAlreadySleeping)
		{
			if (ResolvedBedId.IsValid() && InvokeEnterBedByPlacedId(PC, ResolvedBedId, GetWakeUpWorldTransform())) return;
			if (bNetAddressable && InvokeEnterBedAt(PC, this)) return;
		}

		if (TimeComp)
		{
			TimeComp->ServerSetPlayerWantsToSleepAtBed(PC, !bAlreadySleeping, ResolvedBedId, this);
		}
		return;
	}

	if (!bIsLocal || !PC->IsLocalController()) return;
	OnBedInteracted.Broadcast(this, PC);

	if (IsNetStartupActor()) return;

	if (bAlreadySleeping)
	{
		InvokeLeaveBed(PC);
		return;
	}

	if (TimeComp && TimeComp->IsSleepBlocked())
	{
		SendBedBlockedToast(PC, LOCTEXT("BedSleepBlockedClient", "当前阶段无法使用床铺休息。"));
		return;
	}

	if (ResolvedBedId.IsValid() && InvokeEnterBedByPlacedId(PC, ResolvedBedId, GetWakeUpWorldTransform())) return;

	if (bNetAddressable)
	{
		InvokeEnterBedAt(PC, this);
	}
}

#undef LOCTEXT_NAMESPACE
