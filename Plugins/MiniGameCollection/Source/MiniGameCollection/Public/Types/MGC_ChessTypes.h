// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Engine/StaticMesh.h"
#include "UObject/SoftObjectPath.h"
#include "MGC_ChessTypes.generated.h"

/**
 * CGCV3 蓝图转 C++：棋子等级。
 * 与 CGC 的 E_Rank 枚举序号保持一致（Pleb/Pawn/.../Shadow/None/FlankPawn），
 * 引擎核心只使用 Pawn..King 与 None；其余保留以兼容 CGC 数据。
 */
UENUM(BlueprintType)
enum class EMGC_ChessRank : uint8
{
	Pleb	  UMETA(DisplayName = "Pleb"),
	Pawn	  UMETA(DisplayName = "Pawn"),
	Bishop	  UMETA(DisplayName = "Bishop"),
	Knight	  UMETA(DisplayName = "Knight"),
	Rook	  UMETA(DisplayName = "Rook"),
	Queen	  UMETA(DisplayName = "Queen"),
	King	  UMETA(DisplayName = "King"),
	Shadow	  UMETA(DisplayName = "Shadow"),
	None	  UMETA(DisplayName = "None"),
	FlankPawn UMETA(DisplayName = "FlankPawn")
};

/** 走子类型（与 CGC ECGCMoveType 对齐） */
UENUM(BlueprintType)
enum class EMGC_ChessMoveType : uint8
{
	Add,
	Remove,
	Change,
	Reset
};

/** 终局原因 */
UENUM(BlueprintType)
enum class EMGC_ChessGameOverReason : uint8
{
	None UMETA(DisplayName = "进行中"),
	Checkmate UMETA(DisplayName = "将杀"),
	Stalemate UMETA(DisplayName = "逼和"),
	Resign UMETA(DisplayName = "认输"),
	Abort UMETA(DisplayName = "中止")
};

/**
 * 棋子数据（对应 CGC S_Piece：Rank / PlayerIndex / TotalMoves）。
 * TotalMoves == 0 表示未动过（王车易位资格、兵双步资格）。
 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_ChessPiece
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "MGC")
	EMGC_ChessRank Rank = EMGC_ChessRank::None;

	UPROPERTY(BlueprintReadWrite, Category = "MGC")
	int32 PlayerIndex = 0;

	UPROPERTY(BlueprintReadWrite, Category = "MGC")
	int32 TotalMoves = 0;

	bool IsEmpty() const { return Rank == EMGC_ChessRank::None || Rank == EMGC_ChessRank::Pleb; }
	bool IsKing() const { return Rank == EMGC_ChessRank::King; }
	bool operator==(const FMGC_ChessPiece& Other) const
	{
		return Rank == Other.Rank && PlayerIndex == Other.PlayerIndex && TotalMoves == Other.TotalMoves;
	}
};

/** 一步棋（对应 CGC S_Move / C++ FCGCMoveIndices 字段模型） */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_ChessMove
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "MGC")
	int32 StartIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadWrite, Category = "MGC")
	int32 DestinationIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadWrite, Category = "MGC")
	EMGC_ChessMoveType MoveType = EMGC_ChessMoveType::Change;

	/** 走动棋子的等级（含升变后等级，供记谱/表现） */
	UPROPERTY(BlueprintReadWrite, Category = "MGC")
	EMGC_ChessRank Rank = EMGC_ChessRank::None;

	/** 易位：车所在格；吃过路兵：被吃兵所在格；其余 -1 */
	UPROPERTY(BlueprintReadWrite, Category = "MGC")
	int32 SpecialIndex1 = INDEX_NONE;

	/** 升变目标等级（PromotionRank），无升变 = None */
	UPROPERTY(BlueprintReadWrite, Category = "MGC")
	EMGC_ChessRank SpecialIndex2 = EMGC_ChessRank::None;

	UPROPERTY(BlueprintReadWrite, Category = "MGC")
	bool bIsUndo = false;
};

/**
 * CGC（ChessGameCreator V3）3D 资产软引用常量：方格网格 + 12 个棋子网格（DT_GenericPieces 的网格映射）。
 * C++ 引擎复用 CGC 的美术资产；资产路径变动时仅需改这里。
 */
namespace MGC_ChessAssets
{
	// 基础引擎几何体兜底路径（零外部依赖）
	constexpr TCHAR FallbackCylinder[] = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
	constexpr TCHAR FallbackCone[]     = TEXT("/Engine/BasicShapes/Cone.Cone");
	constexpr TCHAR FallbackSphere[]   = TEXT("/Engine/BasicShapes/Sphere.Sphere");
	constexpr TCHAR FallbackPlane[]    = TEXT("/Engine/BasicShapes/Plane.Plane");
	constexpr TCHAR FallbackMaterial[] = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");

	inline const TCHAR* GetFallbackMeshPath(EMGC_ChessRank Rank)
	{
		switch (Rank)
		{
		case EMGC_ChessRank::Pawn:
		case EMGC_ChessRank::Bishop:
		case EMGC_ChessRank::Knight:
		case EMGC_ChessRank::Rook:
			return FallbackCylinder;
		case EMGC_ChessRank::Queen:
			return FallbackCone;
		case EMGC_ChessRank::King:
			return FallbackSphere;
		default:
			return FallbackCylinder;
		}
	}

	// 方格（棋盘格）
	constexpr TCHAR SquareMesh[] = TEXT("/CGCV3/3D_Art/Boards/BasicBoard/Square.Square");

	// 白方棋子（下标 = Rank-1：Pawn/Bishop/Knight/Rook/Queen/King）
	constexpr TCHAR WhitePawn[]   = TEXT("/CGCV3/3D_Art/Pieces/GenericPieces/Pawn/White_pawn.White_pawn");
	constexpr TCHAR WhiteBishop[] = TEXT("/CGCV3/3D_Art/Pieces/GenericPieces/Bishop/White_Bishop.White_Bishop");
	constexpr TCHAR WhiteKnight[] = TEXT("/CGCV3/3D_Art/Pieces/GenericPieces/Knight/White_Knight.White_Knight");
	constexpr TCHAR WhiteRook[]   = TEXT("/CGCV3/3D_Art/Pieces/GenericPieces/Rook/White_Rook.White_Rook");
	constexpr TCHAR WhiteQueen[]  = TEXT("/CGCV3/3D_Art/Pieces/GenericPieces/Queen/White_Queen.White_Queen");
	constexpr TCHAR WhiteKing[]   = TEXT("/CGCV3/3D_Art/Pieces/GenericPieces/King/White_King.White_King");

	// 黑方棋子
	constexpr TCHAR BlackPawn[]   = TEXT("/CGCV3/3D_Art/Pieces/GenericPieces/Pawn/Black_Pawn.Black_Pawn");
	constexpr TCHAR BlackBishop[] = TEXT("/CGCV3/3D_Art/Pieces/GenericPieces/Bishop/Black_Bishop.Black_Bishop");
	constexpr TCHAR BlackKnight[] = TEXT("/CGCV3/3D_Art/Pieces/GenericPieces/Knight/Black_Knight.Black_Knight");
	constexpr TCHAR BlackRook[]   = TEXT("/CGCV3/3D_Art/Pieces/GenericPieces/Rook/Black_Rook.Black_Rook");
	constexpr TCHAR BlackQueen[]  = TEXT("/CGCV3/3D_Art/Pieces/GenericPieces/Queen/Black_Queen.Black_Queen");
	constexpr TCHAR BlackKing[]   = TEXT("/CGCV3/3D_Art/Pieces/GenericPieces/King/Black_King.Black_King");

	inline TArray<TSoftObjectPtr<UStaticMesh>> MakeWhiteMeshes()
	{
		return {
			TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(WhitePawn)),
			TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(WhiteBishop)),
			TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(WhiteKnight)),
			TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(WhiteRook)),
			TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(WhiteQueen)),
			TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(WhiteKing)),
		};
	}

	inline TArray<TSoftObjectPtr<UStaticMesh>> MakeBlackMeshes()
	{
		return {
			TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(BlackPawn)),
			TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(BlackBishop)),
			TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(BlackKnight)),
			TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(BlackRook)),
			TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(BlackQueen)),
			TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(BlackKing)),
		};
	}
}
