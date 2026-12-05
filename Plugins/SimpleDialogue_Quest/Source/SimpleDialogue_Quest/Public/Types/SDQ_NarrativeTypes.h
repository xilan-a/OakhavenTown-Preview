// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "SDQ_NarrativeTypes.generated.h"

class AActor;
class APlayerController;
class APlayerState;
class USDQ_DialogueAsset;
class USDQ_DialogueComponent;
class USDQ_PlayerQuestComponent;
class USDQ_QuestAsset;
class USDQ_WorldQuestComponent;

/** Determines who owns play-once and played-node memory for a dialogue asset. */
UENUM(BlueprintType)
enum class ESDQ_DialogueMemoryScope : uint8
{
	PerPlayer UMETA(DisplayName = "每名玩家独立"),
	SharedWorld UMETA(DisplayName = "全世界共享")
};

/** Explicit quest state scope used by conditions, actions and execution context. */
UENUM(BlueprintType)
enum class ESDQ_QuestScope : uint8
{
	Personal UMETA(DisplayName = "个人任务"),
	World UMETA(DisplayName = "世界任务")
};

/** Machine on which an action is allowed to perform side effects. */
UENUM(BlueprintType)
enum class ESDQ_ActionExecutionDomain : uint8
{
	Authority UMETA(DisplayName = "服务端权威"),
	OwningClient UMETA(DisplayName = "所属客户端")
};

/** Behaviour when an action cannot be preflighted or executed. */
UENUM(BlueprintType)
enum class ESDQ_ActionFailurePolicy : uint8
{
	AbortBatch UMETA(DisplayName = "中止整批"),
	SkipAndContinue UMETA(DisplayName = "跳过并继续")
};

/** Strongly typed, non-persistent context shared by dialogue and quest execution. */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_NarrativeExecutionContext
{
	GENERATED_BODY()

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Narrative|Context")
	TObjectPtr<APlayerController> PlayerController;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Narrative|Context")
	TObjectPtr<APlayerState> PlayerState;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Narrative|Context")
	TObjectPtr<AActor> Interactor;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Narrative|Context")
	TObjectPtr<AActor> Speaker;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Narrative|Context")
	TObjectPtr<USDQ_DialogueComponent> DialogueComponent;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Narrative|Context")
	TObjectPtr<USDQ_DialogueAsset> DialogueAsset;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Narrative|Context")
	TObjectPtr<USDQ_QuestAsset> QuestAsset;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Narrative|Context")
	TObjectPtr<USDQ_PlayerQuestComponent> PlayerQuestComponent;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Narrative|Context")
	TObjectPtr<USDQ_WorldQuestComponent> WorldQuestComponent;

	UPROPERTY(BlueprintReadOnly, Category = "Narrative|Context")
	FGuid DialogueGuid;

	UPROPERTY(BlueprintReadOnly, Category = "Narrative|Context")
	FGuid NodeGuid;

	UPROPERTY(BlueprintReadOnly, Category = "Narrative|Context")
	FGuid OptionGuid;

	UPROPERTY(BlueprintReadOnly, Category = "Narrative|Context")
	FGuid SessionGuid;

	UPROPERTY(BlueprintReadOnly, Category = "Narrative|Context")
	ESDQ_QuestScope QuestScope = ESDQ_QuestScope::Personal;

	UPROPERTY(BlueprintReadOnly, Category = "Narrative|Context")
	bool bAuthority = false;
};

/** 编辑器图表中的注释框持久化数据（保存时自动同步，打开图表时自动恢复） */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_GraphCommentData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Comment")
	FString CommentText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Comment")
	int32 NodePosX = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Comment")
	int32 NodePosY = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Comment")
	int32 NodeWidth = 400;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Comment")
	int32 NodeHeight = 200;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Comment")
	FLinearColor CommentColor = FLinearColor::White;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Comment")
	int32 FontSize = 18;
};

namespace SDQ
{
	/** 格式化叙事文本中的动态占位符（如 {PlayerName}、{SpeakerName}、{Gold} 等） */
	SIMPLEDIALOGUE_QUEST_API FText FormatNarrativeTokens(
		const FText& InText,
		const UObject* ContextObject,
		const AActor* SpeakerActor = nullptr,
		const FText& InSpeakerDisplayName = FText::GetEmpty());
}

