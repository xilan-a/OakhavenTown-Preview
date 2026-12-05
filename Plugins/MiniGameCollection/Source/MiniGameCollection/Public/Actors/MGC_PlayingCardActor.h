// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Types/MGC_CardTypes.h"
#include "MGC_PlayingCardActor.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;

/**
 * 世界空间扑克牌（纯本地表现，不复制）：薄盒体 + TextRender 点数花色。
 * 由牌桌 Actor 在各端依本端可见信息本地生成/重建（服务端全量状态不外泄，防透视）。
 *
 * 动画（全部本地端，Tick 插值，不复制；棋盘 AMGC_ChessBoardActor 同款按需开/关 Tick 模式）：
 * - 选中/高亮/悬停的 Z 抬升平滑趋近（Tick 无活动动画时自动关闭省开销）
 * - PlayDealIn 发牌/出牌演出：从指定世界坐标滑入当前落位，到达后自动复位
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_PlayingCardActor : public AActor
{
	GENERATED_BODY()

public:
	AMGC_PlayingCardActor();

	virtual void Tick(float DeltaSeconds) override;

	/** 初始化牌面（每次重建时调用） */
	void InitCard(int32 InCardId, const FMGC_PlayingCard& InCard);

	/** 是否正面朝上（false = 背面） */
	void SetFaceUp(bool bFaceUp);

	/** 选中态（抬高 + 变色；Z 抬升由 Tick 平滑趋近） */
	void SetSelected(bool bSelected);

	/** 是否高亮（轮到你/可行动提示；Z 抬升由 Tick 平滑趋近） */
	void SetHighlight(bool bHighlight);

	/** 本地悬停微抬（PC 光标命中时逐帧调用；不复制） */
	void SetHovered(bool bHovered);

	/**
	 * 本地演出：卡牌从 FromLocation（世界坐标）滑入当前落位（发牌/出牌演出用），
	 * SmoothStep 缓入缓出，到达后自动精确复位落位。纯本地，不复制。
	 * 演出中再次调用：保持原落位目标不变、仅更换起点重掷；Duration <= 0 时直接落位。
	 */
	void PlayDealIn(const FVector& FromLocation, float Duration = 0.35f);

	/**
	 * 自定义牌面文字覆盖（小丑牌/商品卡等非标准牌面显示中文名用）。
	 * 空 FText 时回退 Card.ToLabel()；InitCard 会清空覆盖。
	 */
	UFUNCTION(BlueprintCallable, Category = "MGC|Card")
	void SetFaceLabel(const FText& InLabel);

	int32 GetCardId() const { return CardId; }
	const FMGC_PlayingCard& GetCard() const { return Card; }
	bool IsSelected() const { return bIsSelected; }
	bool IsHighlighted() const { return bIsHighlighted; }
	bool IsHovered() const { return bIsHovered; }
	bool IsDealingIn() const { return bDealInActive; }

private:
	UPROPERTY(VisibleAnywhere, Category = "MGC|Card")
	TObjectPtr<USceneComponent> CardRoot;

	UPROPERTY(VisibleAnywhere, Category = "MGC|Card")
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "MGC|Card")
	TObjectPtr<UTextRenderComponent> FaceText;

	/** Z 抬升平滑趋近速度（FInterpTo 每秒趋近率；<=0 立即到位） */
	UPROPERTY(EditAnywhere, Category = "MGC|Card|Anim", meta = (ClampMin = "0.0"))
	float ZInterpSpeed = 14.f;

	int32 CardId = INDEX_NONE;
	FMGC_PlayingCard Card;
	FText FaceLabelOverride;
	bool bFaceUp = true;
	bool bIsSelected = false;
	bool bIsHighlighted = false;

	// ---------------- 本地动画状态（不复制） ----------------
	bool bIsHovered = false;
	/** 当前 Body/FaceText 相对 Z 抬升（Tick 向 TargetZOffset 趋近） */
	float CurrentZOffset = 0.f;
	/** 目标相对 Z（选中/高亮 + 悬停微抬推导） */
	float TargetZOffset = 0.f;

	bool bDealInActive = false;
	float DealInElapsed = 0.f;
	float DealInDuration = 0.35f;
	FVector DealInStartLocation = FVector::ZeroVector; // 世界坐标起点
	FVector DealInEndLocation = FVector::ZeroVector; // 世界坐标落位（演出目标）

	void UpdateCardTransformAndColor();
	void RefreshVisuals();
	/** 把当前 Z 应用到 Body/FaceText 相对位置 */
	void ApplyZOffset();
	/** 仅在存在活动动画（Z 未收敛/发牌演出中）时开 Tick，否则关闭省开销 */
	void UpdateTickEnabled();
};
