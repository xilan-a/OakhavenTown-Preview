// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Engine/StaticMesh.h"
#include "Modules/MGC_MinigameSettingSection.h"
#include "Types/MGC_ChessTypes.h"
#include "MGC_ChessSettingSection.generated.h"

/**
 * 《国际象棋（C++ 引擎）》设置分区：CGCV3 蓝图栈已由 FMGC_ChessRules 纯 C++ 引擎替代，
 * 本分区只保留表现与流程配置；棋子/方格网格默认引用 CGC 的 3D 资产（可整体换皮）。
 */
UCLASS(EditInlineNew, BlueprintType)
class MINIGAMECOLLECTION_API UMGC_ChessSettingSection : public UMGC_MinigameSettingSection
{
	GENERATED_BODY()

public:
	UMGC_ChessSettingSection()
	{
		GameId = TEXT("Chess");
		DisplayName = FText::AsCultureInvariant(TEXT("国际象棋（C++ 引擎）"));
		WhitePieceMeshes = MGC_ChessAssets::MakeWhiteMeshes();
		BlackPieceMeshes = MGC_ChessAssets::MakeBlackMeshes();
	}

	virtual FText GetSectionDescription() const override
	{
		return FText::AsCultureInvariant(TEXT("纯 C++ 规则引擎（走位/易位/吃过路兵/升变/将杀逼和）；方格尺寸与棋子/方格网格软引用（默认 CGC 美术，可整体换皮）；棋盘落位与结算流程。"));
	}

	virtual FText GetSectionSummary() const override
	{
		return FText::AsCultureInvariant(FString::Printf(TEXT("8×8 · 方格 %.0fcm · 席位 0=白 1=黑"), SquareSize));
	}

	// ---------------- 表现 ----------------

	/** 方格边长（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Chess", meta = (ClampMin = "20.0"))
	float SquareSize = 100.f;

	/** 棋子缩放（相对方格尺寸基准） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Chess", meta = (ClampMin = "0.1"))
	float PieceScale = 1.f;

	/** 方格网格（默认 CGC BasicBoard/Square，材质 color 参数驱动浅深/高亮） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Chess|Visual")
	TSoftObjectPtr<UStaticMesh> SquareMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(MGC_ChessAssets::SquareMesh));

	/** 白方棋子网格（下标 = Rank-1：Pawn/Bishop/Knight/Rook/Queen/King） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Chess|Visual")
	TArray<TSoftObjectPtr<UStaticMesh>> WhitePieceMeshes;

	/** 黑方棋子网格（下标同上） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Chess|Visual")
	TArray<TSoftObjectPtr<UStaticMesh>> BlackPieceMeshes;

	// ---------------- 流程 ----------------

	/** 棋盘生成落位变换（默认世界原点） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Chess")
	FTransform BoardSpawnTransform = FTransform::Identity;
};
