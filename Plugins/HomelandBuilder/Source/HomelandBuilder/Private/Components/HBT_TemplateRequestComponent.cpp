// Copyright @Xilan

#include "Components/HBT_TemplateRequestComponent.h"

#include "Types/HBT_Tags.h"
#include "Containers/StringConv.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Engine/World.h"
#include "Misc/SecureHash.h"
#include "Types/HBT_InfoMessageTags.h"
#include "HomelandBuilderLog.h"
#include "Settings/HB_BuildModeSettings.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Subsystems/HBT_TemplateAuthorityService.h"
#include "Subsystems/HB_BuildAuthorityService.h"

namespace
{
	bool MakeLockedTemplateResult(const UObject* WorldContext, EHBT_OrderActionType ActionType, FHBT_TemplateResult& OutResult)
	{
		const UHB_BuildAuthorityService* BuildAuthority = UHB_BuildAuthorityService::Get(WorldContext);
		if (!BuildAuthority || !BuildAuthority->IsExternalBuildEditLocked()) return false;

		OutResult = FHBT_TemplateResult();
		OutResult.bSuccess = false;
		OutResult.ActionType = ActionType;
		OutResult.ResultTag = HBT_Tags::Result::TemplateRejected;
		OutResult.Message = BuildAuthority->GetExternalBuildEditLockReasonText();
		return true;
	}
}

UHBT_TemplateRequestComponent::UHBT_TemplateRequestComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UHBT_TemplateRequestComponent* UHBT_TemplateRequestComponent::GetOrCreate(APlayerController* OwningPlayerController, bool bAddIfMissing)
{
	if (!OwningPlayerController) return nullptr;

	UHBT_TemplateRequestComponent* Component = OwningPlayerController->FindComponentByClass<UHBT_TemplateRequestComponent>();
	if (Component || !bAddIfMissing) return Component;

	if (!OwningPlayerController->HasAuthority())
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("UHBT_TemplateRequestComponent::GetOrCreate: PlayerController '%s' lacks UHBT_TemplateRequestComponent on client. Clients cannot dynamically create RPC sub-objects. Ensure CreateDefaultSubobject is called in the PlayerController constructor."),
			*OwningPlayerController->GetName());
		return nullptr;
	}

	Component = NewObject<UHBT_TemplateRequestComponent>(OwningPlayerController, UHBT_TemplateRequestComponent::StaticClass(),
		TEXT("HBT_TemplateRequestComponent"));
	if (!Component) return nullptr;

	Component->RegisterComponent();
	return Component;
}

APlayerController* UHBT_TemplateRequestComponent::GetOwningPlayerController() const
{
	return Cast<APlayerController>(GetOwner());
}

FGuid UHBT_TemplateRequestComponent::ResolvePlayerPersistentId(const APlayerController* OwningPC)
{
	if (!OwningPC) return FGuid();

	FString IdentitySeed;
	if (const APlayerState* PS = OwningPC->PlayerState)
	{
		const FUniqueNetIdRepl UniqueId = PS->GetUniqueId();
		if (UniqueId.IsValid())
		{
			IdentitySeed = FString::Printf(TEXT("UniqueId:%s"), *UniqueId.ToString());
		}
		else if (!PS->GetPlayerName().IsEmpty())
		{
			IdentitySeed = FString::Printf(TEXT("PlayerName:%s"), *PS->GetPlayerName());
		}
		else
		{
			IdentitySeed = FString::Printf(TEXT("PlayerId:%d"), PS->GetPlayerId());
		}
	}
	else
	{
		IdentitySeed = FString::Printf(TEXT("Controller:%u"), OwningPC->GetUniqueID());
	}

	if (IdentitySeed.IsEmpty()) return FGuid();

	FTCHARToUTF8 Utf8Identity(*IdentitySeed);
	FMD5 Md5Gen;
	Md5Gen.Update(reinterpret_cast<const uint8*>(Utf8Identity.Get()), Utf8Identity.Length());
	uint8 Digest[16] = {};
	Md5Gen.Final(Digest);

	const uint32 A = static_cast<uint32>(Digest[0]) | (static_cast<uint32>(Digest[1]) << 8) | (static_cast<uint32>(Digest[2]) << 16) | (static_cast<uint32>(Digest[3]) << 24);
	const uint32 B = static_cast<uint32>(Digest[4]) | (static_cast<uint32>(Digest[5]) << 8) | (static_cast<uint32>(Digest[6]) << 16) | (static_cast<uint32>(Digest[7]) << 24);
	const uint32 C = static_cast<uint32>(Digest[8]) | (static_cast<uint32>(Digest[9]) << 8) | (static_cast<uint32>(Digest[10]) << 16) | (static_cast<uint32>(Digest[11]) << 24);
	const uint32 D = static_cast<uint32>(Digest[12]) | (static_cast<uint32>(Digest[13]) << 8) | (static_cast<uint32>(Digest[14]) << 16) | (static_cast<uint32>(Digest[15]) << 24);
	return FGuid(A, B, C, D);
}

void UHBT_TemplateRequestComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!GetOwningPlayerController())
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("UHBT_TemplateRequestComponent must be attached to an APlayerController; current owner is '%s'."),
			GetOwner() ? *GetOwner()->GetName() : TEXT("<none>"));
	}
}

void UHBT_TemplateRequestComponent::SubmitPlaceOrder(const FParcelId& ParcelId, const FPrimaryAssetId& TemplateAssetId)
{
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!OwningPC || !OwningPC->IsLocalController())
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("HBT_TemplateRequest::SubmitPlaceOrder ignored: not a local controller."));
		return;
	}

	const FGuid OrderId = FGuid::NewGuid();
	if (OwningPC->HasAuthority())
	{
		if (Server_RequestPlaceOrder_Validate(ParcelId, TemplateAssetId, OrderId))
		{
			Server_RequestPlaceOrder_Implementation(ParcelId, TemplateAssetId, OrderId);
		}
	}
	else
	{
		Server_RequestPlaceOrder(ParcelId, TemplateAssetId, OrderId);
	}
}

void UHBT_TemplateRequestComponent::SubmitCancelOrder(const FParcelId& ParcelId)
{
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!OwningPC || !OwningPC->IsLocalController()) return;

	const FGuid RefundToken = FGuid::NewGuid();
	if (OwningPC->HasAuthority())
	{
		if (Server_RequestCancelOrder_Validate(ParcelId, RefundToken))
		{
			Server_RequestCancelOrder_Implementation(ParcelId, RefundToken);
		}
	}
	else
	{
		Server_RequestCancelOrder(ParcelId, RefundToken);
	}
}

void UHBT_TemplateRequestComponent::SubmitRepairOrder(const FParcelId& ParcelId)
{
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!OwningPC || !OwningPC->IsLocalController()) return;

	if (OwningPC->HasAuthority())
	{
		if (Server_RequestRepairOrder_Validate(ParcelId))
		{
			Server_RequestRepairOrder_Implementation(ParcelId);
		}
	}
	else
	{
		Server_RequestRepairOrder(ParcelId);
	}
}

bool UHBT_TemplateRequestComponent::ConsumeServerRequestBudget(const TCHAR* RequestKind)
{
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.NetworkAndSecurity.bEnableServerRateLimiting) return true;

	const UHB_BuildModeSettings* Settings = GetDefault<UHB_BuildModeSettings>();
	const int32 BaseMaxPerSecond = Settings ? Settings->MaxServerRequestsPerSecond : 0;
	if (BaseMaxPerSecond <= 0) return true; // 限流关闭

	const int32 MaxPerSecond = FMath::Max(1, FMath::RoundToInt(static_cast<float>(BaseMaxPerSecond) * FMath::Max(0.1f, ActiveConfig.NetworkAndSecurity.GlobalServerRateLimitScale)));

	const UWorld* World = GetWorld();
	if (!World) return true;

	const double Now = World->GetTimeSeconds();
	if (Now < ServerRateWindowStartSeconds || (Now - ServerRateWindowStartSeconds) >= 1.0)
	{
		ServerRateWindowStartSeconds = Now;
		ServerRequestsInWindow = 0;
	}

	if (ServerRequestsInWindow >= MaxPerSecond)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("HBT_Authority: throttled %s request from %s (%d/%d in the current second)."),
			RequestKind, *GetNameSafe(GetOwner()), ServerRequestsInWindow, MaxPerSecond);
		return false;
	}

	++ServerRequestsInWindow;
	return true;
}

bool UHBT_TemplateRequestComponent::Server_RequestPlaceOrder_Validate(const FParcelId& ParcelId, const FPrimaryAssetId& TemplateAssetId, const FGuid& OrderId)
{
	return ParcelId.IsValid() && TemplateAssetId.IsValid() && OrderId.IsValid();
}

void UHBT_TemplateRequestComponent::Server_RequestPlaceOrder_Implementation(const FParcelId& ParcelId, const FPrimaryAssetId& TemplateAssetId, const FGuid& OrderId)
{
	if (!ConsumeServerRequestBudget(TEXT("PlaceOrder")))
	{
		FHBT_TemplateResult Throttled;
		Throttled.bSuccess = false;
		Throttled.ActionType = EHBT_OrderActionType::Place;
		Throttled.ResultTag = HBT_Tags::Result::TemplateRejected;
		Throttled.Message = NSLOCTEXT("HBT_TemplateRequest", "Throttled", "Too many order requests; please slow down.");
		Client_NotifyOrderResult(ParcelId, Throttled);
		return;
	}

	FHBT_TemplateResult LockedResult;
	if (MakeLockedTemplateResult(this, EHBT_OrderActionType::Place, LockedResult))
	{
		Client_NotifyOrderResult(ParcelId, LockedResult);
		return;
	}

	APlayerController* OwningPC = GetOwningPlayerController();
	UHBT_TemplateAuthorityService* Authority = UHBT_TemplateAuthorityService::Get(this);

	if (!Authority)
	{
		FHBT_TemplateResult NoService;
		NoService.bSuccess = false;
		NoService.ActionType = EHBT_OrderActionType::Place;
		NoService.Message = NSLOCTEXT("HBT_TemplateRequest", "NoAuthority",
			"Template authority service unavailable on server.");
		Client_NotifyOrderResult(ParcelId, NoService);
		return;
	}

	const FGuid PlayerPersistentId = ResolvePlayerPersistentId(OwningPC);
	const FHBT_TemplateResult Result = Authority->TryPlaceOrderWithId(ParcelId, TemplateAssetId, OrderId, PlayerPersistentId, OwningPC);
	Client_NotifyOrderResult(ParcelId, Result);
}

bool UHBT_TemplateRequestComponent::Server_RequestCancelOrder_Validate(const FParcelId& ParcelId, const FGuid& RefundToken)
{
	return ParcelId.IsValid() && RefundToken.IsValid();
}

void UHBT_TemplateRequestComponent::Server_RequestCancelOrder_Implementation(const FParcelId& ParcelId, const FGuid& RefundToken)
{
	if (!ConsumeServerRequestBudget(TEXT("CancelOrder")))
	{
		FHBT_TemplateResult Throttled;
		Throttled.bSuccess = false;
		Throttled.ActionType = EHBT_OrderActionType::Cancel;
		Throttled.ResultTag = HBT_Tags::Result::TemplateRejected;
		Throttled.Message = NSLOCTEXT("HBT_TemplateRequest", "Throttled", "Too many order requests; please slow down.");
		Client_NotifyOrderResult(ParcelId, Throttled);
		return;
	}

	FHBT_TemplateResult LockedResult;
	if (MakeLockedTemplateResult(this, EHBT_OrderActionType::Cancel, LockedResult))
	{
		Client_NotifyOrderResult(ParcelId, LockedResult);
		return;
	}

	APlayerController* OwningPC = GetOwningPlayerController();
	UHBT_TemplateAuthorityService* Authority = UHBT_TemplateAuthorityService::Get(this);

	if (!Authority)
	{
		FHBT_TemplateResult NoService;
		NoService.bSuccess = false;
		NoService.ActionType = EHBT_OrderActionType::Cancel;
		NoService.Message = NSLOCTEXT("HBT_TemplateRequest", "NoAuthority",
			"Template authority service unavailable on server.");
		Client_NotifyOrderResult(ParcelId, NoService);
		return;
	}

	const FHBT_TemplateResult Result = Authority->TryCancelOrderWithToken(ParcelId, RefundToken, OwningPC);
	Client_NotifyOrderResult(ParcelId, Result);
}

bool UHBT_TemplateRequestComponent::Server_RequestRepairOrder_Validate(const FParcelId& ParcelId)
{
	return ParcelId.IsValid();
}

void UHBT_TemplateRequestComponent::Server_RequestRepairOrder_Implementation(const FParcelId& ParcelId)
{
	if (!ConsumeServerRequestBudget(TEXT("RepairOrder")))
	{
		FHBT_TemplateResult Throttled;
		Throttled.bSuccess = false;
		Throttled.ActionType = EHBT_OrderActionType::Repair;
		Throttled.ResultTag = HBT_Tags::Result::TemplateRejected;
		Throttled.Message = NSLOCTEXT("HBT_TemplateRequest", "Throttled", "Too many order requests; please slow down.");
		Client_NotifyOrderResult(ParcelId, Throttled);
		return;
	}

	FHBT_TemplateResult LockedResult;
	if (MakeLockedTemplateResult(this, EHBT_OrderActionType::Repair, LockedResult))
	{
		Client_NotifyOrderResult(ParcelId, LockedResult);
		return;
	}

	APlayerController* OwningPC = GetOwningPlayerController();
	UHBT_TemplateAuthorityService* Authority = UHBT_TemplateAuthorityService::Get(this);

	if (!Authority)
	{
		FHBT_TemplateResult NoService;
		NoService.bSuccess = false;
		NoService.ActionType = EHBT_OrderActionType::Repair;
		NoService.Message = NSLOCTEXT("HBT_TemplateRequest", "NoAuthority",
			"Template authority service unavailable on server.");
		Client_NotifyOrderResult(ParcelId, NoService);
		return;
	}

	const FHBT_TemplateResult Result = Authority->TryRepairOrder(ParcelId, OwningPC);
	Client_NotifyOrderResult(ParcelId, Result);
}

void UHBT_TemplateRequestComponent::Client_NotifyOrderResult_Implementation(const FParcelId& ParcelId, const FHBT_TemplateResult& Result)
{
	OnOrderResult.Broadcast(ParcelId, Result);

	const FGameplayTag InfoTag = MapResultToInfoMessageTag(Result);
	if (InfoTag.IsValid())
	{
		OnInfoMessageRequested.Broadcast(InfoTag);
	}
}

FGameplayTag UHBT_TemplateRequestComponent::MapResultToInfoMessageTag(const FHBT_TemplateResult& Result)
{
	if (Result.bSuccess && Result.ResultTag == HBT_Tags::Result::Success.GetTag())
	{
		switch (Result.ActionType)
		{
		case EHBT_OrderActionType::Cancel:
			return HBT_InfoMessageTags::Order_Cancelled;
		case EHBT_OrderActionType::Repair:
			return HBT_InfoMessageTags::Order_Repaired;
		case EHBT_OrderActionType::Place:
		default:
			return HBT_InfoMessageTags::Order_Placed;
		}
	}
	return MapResultTagToInfoMessageTag(Result.ResultTag, Result.bSuccess);
}

FGameplayTag UHBT_TemplateRequestComponent::MapResultTagToInfoMessageTag(const FGameplayTag& ResultTag, bool bSuccess)
{
	if (bSuccess)
	{
		// 业务成功路径：Place（开工）和 Cancel（已取消）共用 Success ResultTag，但 InfoMessage 不同。
		// AuthorityService 在 Cancel 路径会把 Result.Message 设成「已取消…」，但 ResultTag 都是 Success，
		// 因此暂时统一映射为 Order_Placed（更常见）；如果未来需要分开，给 Result 增加一个 sub-tag。
		if (ResultTag == HBT_Tags::Result::Success.GetTag())
		{
			return HBT_InfoMessageTags::Order_Placed;
		}
		return FGameplayTag::EmptyTag;
	}

	if (ResultTag == HBT_Tags::Result::InvalidParcel.GetTag())
	{
		return HBT_InfoMessageTags::Order_Failure_InvalidParcel;
	}
	if (ResultTag == HBT_Tags::Result::OwnershipDenied.GetTag())
	{
		return HBT_InfoMessageTags::Order_Failure_OwnershipDenied;
	}
	if (ResultTag == HBT_Tags::Result::AlreadyOccupied.GetTag())
	{
		return HBT_InfoMessageTags::Order_Failure_AlreadyOccupied;
	}
	if (ResultTag == HBT_Tags::Result::TemplateRejected.GetTag())
	{
		return HBT_InfoMessageTags::Order_Failure_TemplateRejected;
	}
	if (ResultTag == HBT_Tags::Result::InsufficientMoney.GetTag())
	{
		return HBT_InfoMessageTags::Order_Failure_InsufficientMoney;
	}
	if (ResultTag == HBT_Tags::Result::InsufficientItems.GetTag())
	{
		return HBT_InfoMessageTags::Order_Failure_InsufficientItems;
	}
	if (ResultTag == HBT_Tags::Result::NoActiveOrder.GetTag())
	{
		return HBT_InfoMessageTags::Order_Failure_NoActiveOrder;
	}
	return HBT_InfoMessageTags::Order_Failure_Generic;
}
