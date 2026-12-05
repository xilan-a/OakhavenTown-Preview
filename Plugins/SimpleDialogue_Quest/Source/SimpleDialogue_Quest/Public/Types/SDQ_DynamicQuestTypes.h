// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "SDQ_DynamicQuestTypes.generated.h"

class AActor;
class APlayerState;
class USDQ_WorldQuestComponent;

/**
 * 运行时动态任务 / 悬赏通缉分类。
 */
UENUM(BlueprintType)
enum class ESDQ_DynamicQuestCategory : uint8
{
	/** 物品采买与交付 */
	ItemDelivery      UMETA(DisplayName = "物品交付 (ItemDelivery)"),

	/** 官方城镇悬赏通缉令 */
	BountyWanted      UMETA(DisplayName = "悬赏通缉 (BountyWanted)"),

	/** 传话、交涉或情报调查 */
	SocialOrIntel     UMETA(DisplayName = "社交情报 (SocialOrIntel)"),

	/** 通用委托与跑腿 */
	GeneralCommission UMETA(DisplayName = "通用委托 (GeneralCommission)")
};

/**
 * 动态任务可见性与发布渠道。
 */
UENUM(BlueprintType)
enum class ESDQ_DynamicQuestVisibility : uint8
{
	/** 张贴于世界公共公告栏，所有符合条件的玩家与 NPC 均可查阅与接取 */
	NoticeBoardPublic UMETA(DisplayName = "公告栏公开 (NoticeBoardPublic)"),

	/** 对话中直接面向特定目标实体发起的私人委托 */
	DirectOffer       UMETA(DisplayName = "当面委托 (DirectOffer)")
};

/**
 * 动态任务生命周期状态。
 */
UENUM(BlueprintType)
enum class ESDQ_DynamicQuestStatus : uint8
{
	Open          UMETA(DisplayName = "待接取 (Open)"),
	Accepted      UMETA(DisplayName = "进行中 (Accepted)"),
	ReadyToTurnIn UMETA(DisplayName = "待交付 (ReadyToTurnIn)"),
	Completed     UMETA(DisplayName = "已完成 (Completed)"),
	Failed        UMETA(DisplayName = "已失败 (Failed)"),
	Cancelled     UMETA(DisplayName = "已取消 (Cancelled)"),
	Expired       UMETA(DisplayName = "已过期 (Expired)")
};

/**
 * 动态任务服务端防刷与 RPC 校验硬限制常量。
 */
struct SIMPLEDIALOGUE_QUEST_API FSDQ_DynamicQuestLimits
{
	static constexpr int32 MaxOpenQuestsPerIssuer = 5;
	static constexpr int32 MaxActiveDynamicQuestsWorldWide = 40;
	static constexpr int32 MaxPromisedRewardGold = 2000;
	static constexpr int32 MinOfficialBountyGold = 10;
	static constexpr int32 MaxOfficialBountyGold = 500;
	static constexpr int32 MaxRequiredQuantity = 99;
	static constexpr int32 MaxTitleLength = 80;
	static constexpr int32 MaxDescriptionLength = 320;
	static constexpr int32 MaxItemQueryLength = 64;
	static constexpr int32 MaxReasonLength = 160;
};

/**
 * 单条运行时动态任务 / 官方通缉令条目（支持 FastArray 增量同步与 SaveGame v7 持久化）。
 * 玩家与 NPC 统一通过 FName EntityId 参与发布与接取，100% 平权且零跨插件硬耦合。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_DynamicQuestEntry : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FGuid DynamicQuestId;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FString Title;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FString Description;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	ESDQ_DynamicQuestCategory Category = ESDQ_DynamicQuestCategory::GeneralCommission;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	ESDQ_DynamicQuestVisibility Visibility = ESDQ_DynamicQuestVisibility::NoticeBoardPublic;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	ESDQ_DynamicQuestStatus Status = ESDQ_DynamicQuestStatus::Open;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FName BoardId = NAME_None;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FName IssuerEntityId = NAME_None;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FText IssuerDisplayName;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	bool bIssuerIsPlayer = false;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FName DirectOfferTargetEntityId = NAME_None;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FName AssigneeEntityId = NAME_None;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FText AssigneeDisplayName;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	bool bAssigneeIsPlayer = false;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FName ObjectiveTargetEntityId = NAME_None;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FString ObjectiveItemQuery;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	int32 RequiredQuantity = 1;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	int32 CurrentProgress = 0;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	int32 PromisedRewardGold = 0;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	bool bIsOfficialTownBounty = false;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FString BountyCrimeReason;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	double CreatedSimTimeHours = 0.0;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	double DeadlineSimTimeHours = 0.0;

	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FString ResolutionNote;

	FORCEINLINE bool IsActiveStatus() const
	{
		return Status == ESDQ_DynamicQuestStatus::Open
			|| Status == ESDQ_DynamicQuestStatus::Accepted
			|| Status == ESDQ_DynamicQuestStatus::ReadyToTurnIn;
	}

	FORCEINLINE bool IsTerminalStatus() const
	{
		return Status == ESDQ_DynamicQuestStatus::Completed
			|| Status == ESDQ_DynamicQuestStatus::Failed
			|| Status == ESDQ_DynamicQuestStatus::Cancelled
			|| Status == ESDQ_DynamicQuestStatus::Expired;
	}

	FORCEINLINE bool IsOpenForAcceptance() const
	{
		return Status == ESDQ_DynamicQuestStatus::Open && AssigneeEntityId.IsNone();
	}

	void SanitizeInPlace()
	{
		Title = Title.TrimStartAndEnd().Left(FSDQ_DynamicQuestLimits::MaxTitleLength);
		Description = Description.TrimStartAndEnd().Left(FSDQ_DynamicQuestLimits::MaxDescriptionLength);
		ObjectiveItemQuery = ObjectiveItemQuery.TrimStartAndEnd().Left(FSDQ_DynamicQuestLimits::MaxItemQueryLength);
		BountyCrimeReason = BountyCrimeReason.TrimStartAndEnd().Left(FSDQ_DynamicQuestLimits::MaxReasonLength);
		ResolutionNote = ResolutionNote.TrimStartAndEnd().Left(FSDQ_DynamicQuestLimits::MaxReasonLength);

		RequiredQuantity = FMath::Clamp(RequiredQuantity, 1, FSDQ_DynamicQuestLimits::MaxRequiredQuantity);
		CurrentProgress = FMath::Clamp(CurrentProgress, 0, RequiredQuantity);

		const int32 MaxGold = bIsOfficialTownBounty
			? FSDQ_DynamicQuestLimits::MaxOfficialBountyGold
			: FSDQ_DynamicQuestLimits::MaxPromisedRewardGold;
		const int32 MinGold = bIsOfficialTownBounty ? FSDQ_DynamicQuestLimits::MinOfficialBountyGold : 0;
		PromisedRewardGold = FMath::Clamp(PromisedRewardGold, MinGold, MaxGold);

		CreatedSimTimeHours = FMath::IsFinite(CreatedSimTimeHours) ? FMath::Max(0.0, CreatedSimTimeHours) : 0.0;
		DeadlineSimTimeHours = FMath::IsFinite(DeadlineSimTimeHours) ? FMath::Max(0.0, DeadlineSimTimeHours) : 0.0;
	}

	FText GetFormattedBadgeAndTitle() const
	{
		const FString Prefix = (Category == ESDQ_DynamicQuestCategory::BountyWanted || bIsOfficialTownBounty)
			? TEXT("[通缉令] ")
			: TEXT("[委托] ");
		return FText::FromString(Prefix + Title);
	}

	FString GetProgressSummaryString() const
	{
		return FString::Printf(TEXT("%d/%d"), FMath::Clamp(CurrentProgress, 0, FMath::Max(1, RequiredQuantity)), FMath::Max(1, RequiredQuantity));
	}

	// FastArraySerializer callbacks (implemented in SDQ_DynamicQuestTypes.cpp)
	void PreReplicatedRemove(const struct FSDQ_DynamicQuestArray& InArraySerializer);
	void PostReplicatedAdd(const struct FSDQ_DynamicQuestArray& InArraySerializer);
	void PostReplicatedChange(const struct FSDQ_DynamicQuestArray& InArraySerializer);
};

/**
 * 动态任务 FastArray 增量复制容器（挂载于 USDQ_WorldQuestComponent）。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_DynamicQuestArray : public FFastArraySerializer
{
	GENERATED_BODY()

	FSDQ_DynamicQuestArray()
		: OwningComponent(nullptr)
	{}

	UPROPERTY()
	TArray<FSDQ_DynamicQuestEntry> Items;

	UPROPERTY(NotReplicated, Transient)
	TObjectPtr<USDQ_WorldQuestComponent> OwningComponent;

	int32 Num() const { return Items.Num(); }
	bool IsEmpty() const { return Items.IsEmpty(); }
	bool IsValidIndex(int32 Index) const { return Items.IsValidIndex(Index); }
	FSDQ_DynamicQuestEntry& operator[](int32 Index) { return Items[Index]; }
	const FSDQ_DynamicQuestEntry& operator[](int32 Index) const { return Items[Index]; }
	auto begin() { return Items.begin(); }
	auto end() { return Items.end(); }
	auto begin() const { return Items.begin(); }
	auto end() const { return Items.end(); }

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FSDQ_DynamicQuestEntry, FSDQ_DynamicQuestArray>(Items, DeltaParms, *this);
	}
};

template<>
struct TStructOpsTypeTraits<FSDQ_DynamicQuestArray> : public TStructOpsTypeTraitsBase2<FSDQ_DynamicQuestArray>
{
	enum
	{
		WithNetDeltaSerializer = true,
	};
};

/**
 * 轻量化动态任务发布请求结构（供 Server RPC 与服务端权威 PublishDynamicQuest 复用）。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_DynamicQuestPublishRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FString Title;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FString Description;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	ESDQ_DynamicQuestCategory Category = ESDQ_DynamicQuestCategory::GeneralCommission;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	ESDQ_DynamicQuestVisibility Visibility = ESDQ_DynamicQuestVisibility::NoticeBoardPublic;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FName BoardId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FName DirectOfferTargetEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FName ObjectiveTargetEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FString ObjectiveItemQuery;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	int32 RequiredQuantity = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	int32 PromisedRewardGold = 0;

	/** 可选过期模拟小时数（<= 0 表示无限期） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	double DeadlineSimTimeHours = 0.0;

	/** 仅服务端权威守卫工具允许设为 true；玩家普通 Server RPC 必须拒绝或强置 false */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	bool bIsOfficialTownBounty = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FString BountyCrimeReason;

	/** 基础格式与反 DoS 边界校验（供 Server RPC _Validate 与 PublishDynamicQuest 共用） */
	bool ValidateBasicFormat(FString* OutError = nullptr) const
	{
		const FString TrimmedTitle = Title.TrimStartAndEnd();
		if (TrimmedTitle.IsEmpty())
		{
			if (OutError) *OutError = TEXT("EmptyTitle");
			return false;
		}
		if (Title.Len() > FSDQ_DynamicQuestLimits::MaxTitleLength * 2)
		{
			if (OutError) *OutError = TEXT("TitleTooLong");
			return false;
		}
		if (Description.Len() > FSDQ_DynamicQuestLimits::MaxDescriptionLength * 2)
		{
			if (OutError) *OutError = TEXT("DescriptionTooLong");
			return false;
		}
		if (ObjectiveItemQuery.Len() > FSDQ_DynamicQuestLimits::MaxItemQueryLength * 2)
		{
			if (OutError) *OutError = TEXT("ItemQueryTooLong");
			return false;
		}
		if (BountyCrimeReason.Len() > FSDQ_DynamicQuestLimits::MaxReasonLength * 2)
		{
			if (OutError) *OutError = TEXT("CrimeReasonTooLong");
			return false;
		}
		if (RequiredQuantity < 1 || RequiredQuantity > FSDQ_DynamicQuestLimits::MaxRequiredQuantity)
		{
			if (OutError) *OutError = TEXT("InvalidRequiredQuantity");
			return false;
		}
		if (PromisedRewardGold < 0 || PromisedRewardGold > FSDQ_DynamicQuestLimits::MaxPromisedRewardGold)
		{
			if (OutError) *OutError = TEXT("InvalidPromisedRewardGold");
			return false;
		}
		if (!FMath::IsFinite(DeadlineSimTimeHours) || DeadlineSimTimeHours < 0.0)
		{
			if (OutError) *OutError = TEXT("InvalidDeadline");
			return false;
		}
		if (Visibility == ESDQ_DynamicQuestVisibility::DirectOffer && DirectOfferTargetEntityId.IsNone())
		{
			if (OutError) *OutError = TEXT("MissingDirectOfferTarget");
			return false;
		}
		if (Category == ESDQ_DynamicQuestCategory::BountyWanted && ObjectiveTargetEntityId.IsNone())
		{
			if (OutError) *OutError = TEXT("MissingBountyTarget");
			return false;
		}
		return true;
	}
};

/**
 * 动态任务多维过滤条件（供 UI、宿主桥接层与自动化测试查询）。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_DynamicQuestQueryFilter
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	bool bFilterByCategory = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	ESDQ_DynamicQuestCategory Category = ESDQ_DynamicQuestCategory::GeneralCommission;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	bool bFilterByStatus = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	ESDQ_DynamicQuestStatus Status = ESDQ_DynamicQuestStatus::Open;

	/** 为 true 时仅返回未终结任务（Open / Accepted / ReadyToTurnIn） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	bool bActiveOnly = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	bool bFilterByVisibility = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	ESDQ_DynamicQuestVisibility Visibility = ESDQ_DynamicQuestVisibility::NoticeBoardPublic;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FName BoardId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FName IssuerEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FName AssigneeEntityId = NAME_None;

	/** 若非空，过滤出该实体可见的任务（公告栏公开 + 发给/由其发布/由其接取的当面委托） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FName VisibleToEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FName ObjectiveTargetEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	bool bOfficialBountiesOnly = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	int32 MaxResults = 32;

	bool MatchesEntry(const FSDQ_DynamicQuestEntry& Entry) const
	{
		if (bFilterByCategory && Entry.Category != Category) return false;
		if (bFilterByStatus && Entry.Status != Status) return false;
		if (bActiveOnly && !Entry.IsActiveStatus()) return false;
		if (bFilterByVisibility && Entry.Visibility != Visibility) return false;
		if (!BoardId.IsNone() && Entry.BoardId != BoardId) return false;
		if (!IssuerEntityId.IsNone() && Entry.IssuerEntityId != IssuerEntityId) return false;
		if (!AssigneeEntityId.IsNone() && Entry.AssigneeEntityId != AssigneeEntityId) return false;
		if (!ObjectiveTargetEntityId.IsNone() && Entry.ObjectiveTargetEntityId != ObjectiveTargetEntityId) return false;
		if (bOfficialBountiesOnly && !Entry.bIsOfficialTownBounty) return false;
		if (!VisibleToEntityId.IsNone())
		{
			const bool bPublic = (Entry.Visibility == ESDQ_DynamicQuestVisibility::NoticeBoardPublic);
			const bool bInvolved = (Entry.DirectOfferTargetEntityId == VisibleToEntityId)
				|| (Entry.IssuerEntityId == VisibleToEntityId)
				|| (Entry.AssigneeEntityId == VisibleToEntityId);
			if (!bPublic && !bInvolved) return false;
		}
		return true;
	}
};

/**
 * 动态任务交付校验与非托管赏金/债务结算结果（由宿主回调或独立回退逻辑返回）。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_DynamicQuestSettlementResult
{
	GENERATED_BODY()

	/** true 表示交割验证通过，允许将任务状态权威结案为 Completed */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	bool bApproved = false;

	/** 实际即时支付的金币 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	int32 PaidGold = 0;

	/** 因发布者资金不足而自动转为债务账本的差额金币 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	int32 ConvertedDebtGold = 0;

	/** 结案说明或拒绝详情 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FString ResolutionNote;

	/** 失败错误码（成功时为空） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Dynamic")
	FString ErrorCode;

	static FSDQ_DynamicQuestSettlementResult MakeApproved(int32 InPaidGold, int32 InConvertedDebtGold, const FString& InNote)
	{
		FSDQ_DynamicQuestSettlementResult Result;
		Result.bApproved = true;
		Result.PaidGold = FMath::Max(0, InPaidGold);
		Result.ConvertedDebtGold = FMath::Max(0, InConvertedDebtGold);
		Result.ResolutionNote = InNote;
		return Result;
	}

	static FSDQ_DynamicQuestSettlementResult MakeRejected(const FString& InErrorCode, const FString& InNote)
	{
		FSDQ_DynamicQuestSettlementResult Result;
		Result.bApproved = false;
		Result.ErrorCode = InErrorCode;
		Result.ResolutionNote = InNote;
		return Result;
	}
};

// ---- Dynamic multicast delegates (UI & Blueprint listeners on Server + Clients) ----

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FSDQOnDynamicQuestsChanged,
	FGuid,
	ChangedQuestId);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FSDQOnTrackedDynamicQuestChanged,
	FGuid,
	TrackedDynamicQuestGuid);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FSDQOnDynamicQuestActionFeedback,
	FGuid,
	QuestId,
	bool,
	bSuccess,
	const FString&,
	Message);

// ---- Native host-extension & Slate multicast delegates (Decoupled host bridge & non-UObject UI hooks) ----

/** OnDynamicQuestsChanged 的原生多播镜像（供纯 Slate 控件与非 UObject 监听器在服务端/客户端绑定） */
DECLARE_MULTICAST_DELEGATE_OneParam(
	FSDQ_OnDynamicQuestsChangedNative,
	const FGuid& /*ChangedQuestId*/);

/** OnTrackedDynamicQuestChanged 的原生多播镜像（供纯 Slate 控件绑定） */
DECLARE_MULTICAST_DELEGATE_OneParam(
	FSDQ_OnTrackedDynamicQuestChangedNative,
	const FGuid& /*TrackedDynamicQuestGuid*/);

/** OnDynamicQuestActionFeedback 的原生多播镜像（供纯 Slate 控件实时展示 RPC 反馈） */
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FSDQ_OnDynamicQuestActionFeedbackNative,
	const FGuid& /*QuestId*/,
	bool /*bSuccess*/,
	const FString& /*Message*/);

/** 服务端发布新动态任务或官方通缉令后广播（供宿主触发自下而上公告栏唤醒） */
DECLARE_MULTICAST_DELEGATE_OneParam(
	FSDQ_OnDynamicQuestPublishedDelegate,
	const FSDQ_DynamicQuestEntry& /*PublishedEntry*/);

/** 服务端变更动态任务生命周期状态时广播 */
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FSDQ_OnDynamicQuestStateChangedDelegate,
	const FSDQ_DynamicQuestEntry& /*Entry*/,
	ESDQ_DynamicQuestStatus /*OldStatus*/,
	ESDQ_DynamicQuestStatus /*NewStatus*/);

/**
 * 宿主交付验证与非托管结算钩子（服务端权威，可选绑定）：
 * 绑定后由宿主桥接层统一校验物品/通缉目标状态并完成金币转移或欠债兜底；
 * 未绑定时由 SDQ 执行独立进度校验（CurrentProgress >= RequiredQuantity）。
 */
DECLARE_DELEGATE_RetVal_ThreeParams(
	FSDQ_DynamicQuestSettlementResult,
	FSDQ_OnDynamicQuestTurnInVerifyDelegate,
	const FSDQ_DynamicQuestEntry& /*Entry*/,
	AActor* /*TurnInActor*/,
	FName /*TurnInEntityId*/);

/**
 * 可选宿主身份解析回调：将 APlayerState 映射为跨系统统一实体 ID 与展示名。
 */
DECLARE_DELEGATE_RetVal_TwoParams(
	FName,
	FSDQ_ResolvePlayerEntityIdDelegate,
	const APlayerState* /*PlayerState*/,
	FText& /*OutDisplayName*/);
