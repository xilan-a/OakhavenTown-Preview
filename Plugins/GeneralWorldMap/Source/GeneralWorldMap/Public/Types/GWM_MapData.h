// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Fonts/SlateFontInfo.h"
#include "UObject/ObjectKey.h"
#include "GWM_MapData.generated.h"

/**
 * POI 注册结果枚举，提供强类型校验与诊断
 */
UENUM(BlueprintType)
enum class EGWM_POIRegisterResult : uint8
{
	Success UMETA(DisplayName = "Success"),
	InvalidComponent UMETA(DisplayName = "Invalid Component"),
	InvalidOwner UMETA(DisplayName = "Invalid Owner"),
	WorldMismatch UMETA(DisplayName = "World Mismatch"),
	InvalidId UMETA(DisplayName = "Invalid ID"),
	InvalidPOIType UMETA(DisplayName = "Invalid POI Type"),
	AlreadyRegistered UMETA(DisplayName = "Already Registered"),
	DuplicateId UMETA(DisplayName = "Duplicate ID")
};

// 地图逻辑包围盒边界结构，用于描述正交投影覆盖的物理世界范围
USTRUCT(BlueprintType)
struct FGWM_MapBounds
{
    GENERATED_BODY()

    // 地图正交投影的中心点 (仅需要X, Y)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem")
    FVector2D Center = FVector2D::ZeroVector;

    // 地图正交投影的半径/范围 (即宽高的一半, 仅需要X, Y)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem")
    FVector2D Extent = FVector2D(10000.f, 10000.f);
};

// 自定义/不规则地图切片配置
USTRUCT(BlueprintType)
struct FGWM_MapTileConfig
{
    GENERATED_BODY()

    // 这块切片所属的区域标签 (用于战争迷雾解锁，如果为空则默认一直解锁)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tile", meta = (Categories = "Map.Region"))
    FGameplayTag RegionTag;

    // 烘焙出的这块区域的切片图片
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tile")
    TSoftObjectPtr<class UTexture2D> TileTexture;

    // 这块区域在世界中的中心坐标 (对应 BoundsActor 的 Center)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tile")
    FVector2D WorldCenter = FVector2D::ZeroVector;

    // 这块区域在世界中的覆盖半径/范围 (对应 BoundsActor 的 Extent，宽高的一半)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tile")
    FVector2D WorldExtent = FVector2D(50000.f, 50000.f);

    // 图层渲染权重（值越小越在底层）
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tile")
    int32 ZOrder = 0;
};

/**
 * 关卡静态烘焙 POI 条目（解决 World Partition 卸载态下大地图不可见与无法传送的问题）
 */
USTRUCT(BlueprintType)
struct GENERALWORLDMAP_API FGWM_BakedPOIEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	FGuid StablePOIId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI", meta = (Categories = "Map.POI"))
	FGameplayTag POIType;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	FText LocationName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI", meta = (Categories = "Map.Region"))
	FGameplayTag RegionTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	FVector WorldLocation = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	FVector2D Normalized2D = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	bool bCanFastTravel = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	bool bCanTrack = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	bool bShowOnMiniMap = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	bool bShowWhenUnrevealed = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	FVector TeleportOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	int32 DisplayPriority = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	float ArrivalRadius = 500.0f;

	// 最小可见缩放层级（<=0 表示不设下限）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "5.0"))
	float MinVisibleZoom = 0.0f;

	// 最大可见缩放层级（<=0 表示不设上限）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "5.0"))
	float MaxVisibleZoom = 0.0f;

	/** 检查指定缩放层级是否在当前烘焙 POI 的可见范围内（<=0 表示不设限制，与 UGWM_MapPOIComponent::IsZoomVisible 一致） */
	bool IsZoomVisible(float CurrentZoom) const
	{
		if (MinVisibleZoom > 0.0f && CurrentZoom < MinVisibleZoom) return false;
		if (MaxVisibleZoom > 0.0f && CurrentZoom > MaxVisibleZoom) return false;
		return true;
	}
};

/**
 * 文本测量缓存哈希键（包含字体对象、字形族、字号、描边与缩放，避免跨字体碰撞）
 */
struct FGWM_TextMeasureKey
{
	FString Text;
	FObjectKey FontObject;
	FName TypefaceFontName = NAME_None;
	int32 FontSize = 0;
	int32 OutlineSize = 0;
	float FontScale = 1.0f;

	FGWM_TextMeasureKey() = default;
	FGWM_TextMeasureKey(const FString& InText, FName InTypeface, int32 InSize)
		: Text(InText), TypefaceFontName(InTypeface), FontSize(InSize) {}
	FGWM_TextMeasureKey(const FString& InText, const FSlateFontInfo& InFontInfo, float InFontScale = 1.0f)
		: Text(InText)
		, FontObject(InFontInfo.FontObject.Get())
		, TypefaceFontName(InFontInfo.TypefaceFontName)
		, FontSize(FMath::RoundToInt(InFontInfo.Size))
		, OutlineSize(InFontInfo.OutlineSettings.OutlineSize)
		, FontScale(InFontScale)
	{}

	static FGWM_TextMeasureKey Make(const FString& InText, const FSlateFontInfo& InFontInfo)
	{
		return FGWM_TextMeasureKey(InText, InFontInfo, 1.0f);
	}

	static FGWM_TextMeasureKey Make(const FString& InText, const FSlateFontInfo& InFontInfo, float InFontScale)
	{
		return FGWM_TextMeasureKey(InText, InFontInfo, InFontScale);
	}

	bool operator==(const FGWM_TextMeasureKey& Other) const
	{
		return FontSize == Other.FontSize
			&& OutlineSize == Other.OutlineSize
			&& FMath::RoundToInt(FontScale * 1000.0f) == FMath::RoundToInt(Other.FontScale * 1000.0f)
			&& FontObject == Other.FontObject
			&& TypefaceFontName == Other.TypefaceFontName
			&& Text == Other.Text;
	}

	friend uint32 GetTypeHash(const FGWM_TextMeasureKey& Key)
	{
		uint32 Hash = GetTypeHash(Key.Text);
		Hash = HashCombine(Hash, GetTypeHash(Key.FontObject));
		Hash = HashCombine(Hash, GetTypeHash(Key.TypefaceFontName));
		Hash = HashCombine(Hash, static_cast<uint32>(Key.FontSize));
		Hash = HashCombine(Hash, static_cast<uint32>(Key.OutlineSize));
		Hash = HashCombine(Hash, static_cast<uint32>(FMath::RoundToInt(Key.FontScale * 1000.0f)));
		return Hash;
	}
};


