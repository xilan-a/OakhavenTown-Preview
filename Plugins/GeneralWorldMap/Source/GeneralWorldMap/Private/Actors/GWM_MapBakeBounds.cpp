// Copyright @Xilan

#include "Actors/GWM_MapBakeBounds.h"
#include "Components/BoxComponent.h"
#include "Data/GWM_MapDataAsset.h"

#if WITH_EDITORONLY_DATA
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#endif

#if WITH_EDITOR
#include "ImageCore.h"
#include "ImageUtils.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/Volume.h"
#endif

AGWM_MapBakeBounds::AGWM_MapBakeBounds()
{
	// 这是一个工具类 Actor，不需要 Tick
	PrimaryActorTick.bCanEverTick = false;

	// 创建用于定义边界的 BoxComponent
	BoundsBox = CreateDefaultSubobject<UBoxComponent>(TEXT("MapBounds"));
	RootComponent = BoundsBox;
	
	// 设置默认尺寸（例如：500000 = 5km 半径 = 10km 直径，Z 轴默认给个 1km 半径即可）
	BoundsBox->SetBoxExtent(FVector(500000.f, 500000.f, 100000.f));
	// 仅用于逻辑边界，不参与物理碰撞
	BoundsBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// 在游戏中隐藏，只在编辑器中可见
	BoundsBox->bHiddenInGame = true;

#if WITH_EDITORONLY_DATA
	// 创建场景捕获组件（摄像机，仅编辑器环境存在，避免打包运行期与专用服显存驻留）
	SceneCapture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("SceneCapture"));
	SceneCapture->SetupAttachment(RootComponent);
	
	// 设置为正交投影，用于捕获 2D 平面图
	SceneCapture->ProjectionType = ECameraProjectionMode::Orthographic;
	
	// 默认俯视 (-90度 Pitch)
	SceneCapture->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
	
	// 捕获设置：不每一帧捕获，也不在移动时捕获，仅在需要时手动触发，以节约性能
	SceneCapture->bCaptureEveryFrame = false;
	SceneCapture->bCaptureOnMovement = false;
	
	// 推荐使用 BaseColor 或者 SceneColor。使用 BaseColor 可以直接获取材质的基础颜色，完全无视光照和阴影。
	SceneCapture->CaptureSource = ESceneCaptureSource::SCS_BaseColor; 
	// 默认关闭持久化渲染状态以节约空闲显存，仅在执行 CaptureMap / 多通道烘焙期间按需开启
	SceneCapture->bAlwaysPersistRenderingState = false;

	// 明确隐藏边界框，防止它在正交摄像机前变成一个巨大的黑色遮挡物
	SceneCapture->HiddenComponents.Add(BoundsBox);

	// 优化：强行关闭所有可能影响地图纯净度的渲染特性（雾、后处理、光照、大气等）
	SceneCapture->ShowFlags.SetFog(false);
	SceneCapture->ShowFlags.SetPostProcessing(false);
	SceneCapture->ShowFlags.SetLighting(false);
	SceneCapture->ShowFlags.SetEyeAdaptation(false);
	SceneCapture->ShowFlags.SetColorGrading(false);
	SceneCapture->ShowFlags.SetTonemapper(false);
#endif
}

void AGWM_MapBakeBounds::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

#if WITH_EDITORONLY_DATA
	if (BoundsBox && SceneCapture)
	{
		// 自动根据 BoxExtent 调整摄像机的高度和正交宽度
		const FVector Extent = BoundsBox->GetScaledBoxExtent();
		
		// 将摄像机放置在 Box 的顶部中心向下看
		SceneCapture->SetRelativeLocation(FVector(0.f, 0.f, Extent.Z));
		
		const float AspectRatio = (RT_BaseColor && RT_BaseColor->SizeY > 0) ? static_cast<float>(RT_BaseColor->SizeX) / static_cast<float>(RT_BaseColor->SizeY) : 1.0f;
		SceneCapture->OrthoWidth = FMath::Max(Extent.Y * 2.0f, (Extent.X * 2.0f) * AspectRatio);
	}

	// 仅在非游戏世界（编辑器视口）中按需关联默认 RT_BaseColor
	const UWorld* World = GetWorld();
	const bool bIsGameOrDedicated = World && (World->IsGameWorld() || World->IsNetMode(NM_DedicatedServer));
	if (SceneCapture && !bIsGameOrDedicated && RT_BaseColor)
	{
		SceneCapture->TextureTarget = RT_BaseColor;
	}
#endif
}

void AGWM_MapBakeBounds::BeginPlay()
{
	Super::BeginPlay();

#if WITH_EDITORONLY_DATA
	if (SceneCapture)
	{
		// 游戏运行期（含 PIE / PIE DedicatedServer）主动解除 RT 绑定与持久化渲染状态
		SceneCapture->bAlwaysPersistRenderingState = false;
		SceneCapture->TextureTarget = nullptr;
	}
#endif
}

#if WITH_EDITOR
void AGWM_MapBakeBounds::CaptureMap()
{
	if (!SceneCapture)
	{
		UE_LOG(LogTemp, Warning, TEXT("AGWM_MapBakeBounds: 无法捕获，SceneCapture 无效！"));
		return;
	}

	// 仅在未指定 TextureTarget 时回退使用 RT_BaseColor，避免覆写外部多通道已设置的当前 RT
	if (!SceneCapture->TextureTarget && RT_BaseColor)
	{
		SceneCapture->TextureTarget = RT_BaseColor;
	}

	const bool bPrevPersistState = SceneCapture->bAlwaysPersistRenderingState;
	SceneCapture->bAlwaysPersistRenderingState = true;
	SceneCapture->CaptureScene();
	SceneCapture->bAlwaysPersistRenderingState = bPrevPersistState;
	UE_LOG(LogTemp, Log, TEXT("AGWM_MapBakeBounds: 地图捕获完成。"));
}

#endif // WITH_EDITOR

FGWM_MapBounds AGWM_MapBakeBounds::GetMapBounds() const
{
	FGWM_MapBounds Bounds;
	if (BoundsBox)
	{
		const FVector Center = BoundsBox->GetComponentLocation();
		const FVector Extent = BoundsBox->GetScaledBoxExtent();
		Bounds.Center = FVector2D(Center.X, Center.Y);

		float HalfExtentY = Extent.Y;
		float HalfExtentX = Extent.X;
#if WITH_EDITORONLY_DATA
		if (SceneCapture && SceneCapture->ProjectionType == ECameraProjectionMode::Orthographic && SceneCapture->OrthoWidth > 0.0f)
		{
			const UTextureRenderTarget2D* InitialRT = SceneCapture->TextureTarget ? SceneCapture->TextureTarget.Get() : RT_BaseColor.Get();
			const float AspectRatio = (InitialRT && InitialRT->SizeY > 0) ? static_cast<float>(InitialRT->SizeX) / static_cast<float>(InitialRT->SizeY) : 1.0f;
			if (AspectRatio > 0.0f)
			{
				HalfExtentY = SceneCapture->OrthoWidth * 0.5f;
				HalfExtentX = HalfExtentY / AspectRatio;
			}
		}
#endif

		Bounds.Extent = FVector2D(HalfExtentX, HalfExtentY);
		return Bounds;
	}

	const FVector Center = GetActorLocation();
	Bounds.Center = FVector2D(Center.X, Center.Y);
	Bounds.Extent = FVector2D::ZeroVector;
	return Bounds;
}

float AGWM_MapBakeBounds::GetWorldMinX() const
{
	const FGWM_MapBounds Bounds = GetMapBounds();
	return Bounds.Center.X - Bounds.Extent.X;
}

float AGWM_MapBakeBounds::GetWorldMaxX() const
{
	const FGWM_MapBounds Bounds = GetMapBounds();
	return Bounds.Center.X + Bounds.Extent.X;
}

float AGWM_MapBakeBounds::GetWorldMinY() const
{
	const FGWM_MapBounds Bounds = GetMapBounds();
	return Bounds.Center.Y - Bounds.Extent.Y;
}

float AGWM_MapBakeBounds::GetWorldMaxY() const
{
	const FGWM_MapBounds Bounds = GetMapBounds();
	return Bounds.Center.Y + Bounds.Extent.Y;
}


#if WITH_EDITOR
void AGWM_MapBakeBounds::ExportMap(UTextureRenderTarget2D* TargetRT, const FString& FilePath, const FString& FileName)
{
	if (!TargetRT)
	{
		UE_LOG(LogTemp, Warning, TEXT("AGWM_MapBakeBounds: 无法导出，TargetRT 无效！"));
		return;
	}

	if (!FilePath.IsEmpty())
	{
		IFileManager::Get().MakeDirectory(*FilePath, true);
	}

	const FString FullPath = FPaths::Combine(FilePath, FileName);
	FImage ExportImage;
	if (!FImageUtils::GetRenderTargetImage(TargetRT, ExportImage))
	{
		UE_LOG(LogTemp, Warning, TEXT("AGWM_MapBakeBounds: GetRenderTargetImage 失败，无法导出 %s"), *FullPath);
		return;
	}

	const bool bIsJPEG = FileName.EndsWith(TEXT(".jpg"), ESearchCase::IgnoreCase) || FileName.EndsWith(TEXT(".jpeg"), ESearchCase::IgnoreCase);
	if (bIsJPEG)
	{
		// JPEG 不支持透明度，确保转换为 BGRA8 并将 Alpha 通道置为不透明
		if (ExportImage.Format != ERawImageFormat::BGRA8)
		{
			ExportImage.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		}
		for (FColor& Pixel : ExportImage.AsBGRA8())
		{
			Pixel.A = 255;
		}
	}

	if (FImageUtils::SaveImageByExtension(*FullPath, ExportImage))
	{
		UE_LOG(LogTemp, Log, TEXT("AGWM_MapBakeBounds: 成功导出地图至 %s"), *FullPath);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("AGWM_MapBakeBounds: 导出地图失败 %s"), *FullPath);
	}
}

void AGWM_MapBakeBounds::SetBakePass(EWorldMapBakePass Pass)
{
	if (BakeMPC && GetWorld())
	{
		UMaterialParameterCollectionInstance* MPCInstance = GetWorld()->GetParameterCollectionInstance(BakeMPC);
		if (MPCInstance)
		{
			MPCInstance->SetScalarParameterValue(TEXT("BakePass"), static_cast<float>(Pass));
		}
	}
}

bool AGWM_MapBakeBounds::BakeAllPassesForCurrentBounds(float CaptureHeight, const FString& OutputFolder, const FString& BaseFileName)
{
	UWorld* World = GetWorld();
	if (!World || !SceneCapture || !BoundsBox) return false;

	// 缓存捕获组件与外部 RT 的原始状态，确保烘焙完毕后准确还原，不污染外部资产与配置
	const FEngineShowFlags SavedShowFlags = SceneCapture->ShowFlags;
	const ESceneCaptureSource SavedCaptureSource = SceneCapture->CaptureSource;
	const auto SavedHiddenActors = SceneCapture->HiddenActors;
	const FVector SavedLocation = SceneCapture->GetComponentLocation();
	const FRotator SavedRotation = SceneCapture->GetComponentRotation();
	const float SavedOrthoWidth = SceneCapture->OrthoWidth;
	UTextureRenderTarget2D* SavedTextureTarget = SceneCapture->TextureTarget;
	const bool bSavedPersistState = SceneCapture->bAlwaysPersistRenderingState;

	const FIntPoint SavedBaseColorSize = RT_BaseColor ? FIntPoint(RT_BaseColor->SizeX, RT_BaseColor->SizeY) : FIntPoint::ZeroValue;
	const FIntPoint SavedHeightSize = RT_Height ? FIntPoint(RT_Height->SizeX, RT_Height->SizeY) : FIntPoint::ZeroValue;
	const FIntPoint SavedMaskSize = RT_Mask ? FIntPoint(RT_Mask->SizeX, RT_Mask->SizeY) : FIntPoint::ZeroValue;

	// 清理并填充隐藏列表，彻底隐藏角色、NPC、触发器等
	SceneCapture->HiddenActors.Empty();
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (Actor && (Actor->IsA<ACharacter>() || Actor->IsA<APawn>() || Actor->IsA<AVolume>()))
		{
			SceneCapture->HiddenActors.Add(Actor);
		}
	}
	
	// 基础显示标志优化
	SceneCapture->bAlwaysPersistRenderingState = true;
	SceneCapture->ShowFlags.SetEyeAdaptation(false);
	SceneCapture->ShowFlags.SetFog(false);
	SceneCapture->ShowFlags.SetPostProcessing(false);

	const FVector Center = BoundsBox->GetComponentLocation();
	const FVector Extent = BoundsBox->GetScaledBoxExtent();

	SceneCapture->SetWorldLocationAndRotation(FVector(Center.X, Center.Y, CaptureHeight), FRotator(-90.f, 0.f, 0.f));
	const UTextureRenderTarget2D* InitialRT = SavedTextureTarget ? SavedTextureTarget : RT_BaseColor.Get();
	const int32 BaseSize = (InitialRT && InitialRT->SizeX > 0) ? FMath::Max(InitialRT->SizeX, InitialRT->SizeY) : 2048;
	const float TileAspect = (Extent.X > 0.0f) ? (Extent.Y / Extent.X) : 1.0f;

	int32 TargetSizeX = BaseSize;
	int32 TargetSizeY = BaseSize;
	if (TileAspect >= 1.0f)
	{
		TargetSizeX = BaseSize;
		TargetSizeY = FMath::Max(16, FMath::RoundToInt(BaseSize / TileAspect));
	}
	else
	{
		TargetSizeX = FMath::Max(16, FMath::RoundToInt(BaseSize * TileAspect));
		TargetSizeY = BaseSize;
	}

	auto SafeResizeRT = [](UTextureRenderTarget2D* RT, int32 NewX, int32 NewY)
	{
		if (RT && NewX > 0 && NewY > 0 && (RT->SizeX != NewX || RT->SizeY != NewY))
		{
			RT->ResizeTarget(NewX, NewY);
		}
	};
	SafeResizeRT(RT_BaseColor, TargetSizeX, TargetSizeY);
	SafeResizeRT(RT_Height, TargetSizeX, TargetSizeY);
	SafeResizeRT(RT_Mask, TargetSizeX, TargetSizeY);

	SceneCapture->OrthoWidth = Extent.Y * 2.0f;

	const TArray<EWorldMapBakePass> Passes = {
		EWorldMapBakePass::BaseColor,
		EWorldMapBakePass::Height,
		EWorldMapBakePass::RoadMask,
		EWorldMapBakePass::WaterMask,
		EWorldMapBakePass::BuildingMask,
		EWorldMapBakePass::ForestMask,
		EWorldMapBakePass::ExplorableMask
	};

	for (EWorldMapBakePass Pass : Passes)
	{
		// 1. 设置材质参数
		SetBakePass(Pass);

		// 为底层图像和遮罩图分别设置渲染模式
		if (Pass == EWorldMapBakePass::BaseColor)
		{
			// 基础颜色通道：开启光照，确保捕捉到阴影和色彩细节
			SceneCapture->ShowFlags.SetLighting(true);
			SceneCapture->ShowFlags.SetTonemapper(true);
		}
		else
		{
			// 遮罩与高度图通道：必须关闭光照和色调映射，否则阴影会导致遮罩变黑
			SceneCapture->ShowFlags.SetLighting(false);
			SceneCapture->ShowFlags.SetTonemapper(false);
		}
		
		// 刷新渲染线程，确保场景材质参数应用生效
		FlushRenderingCommands();

		FString Suffix;
		FString Extension = TEXT(".png");
		UTextureRenderTarget2D* CurrentRT = nullptr;
		FString SubFolder = TEXT("");

		// 2. 根据 Pass 切换不同的渲染目标和输出配置
		switch (Pass)
		{
			case EWorldMapBakePass::BaseColor:
				Suffix = TEXT("_Base");
				CurrentRT = RT_BaseColor;
				SubFolder = TEXT("Base");
				SceneCapture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
				break;
			case EWorldMapBakePass::Height:
				Suffix = TEXT("_Height");
				Extension = TEXT(".exr"); // 高度图使用 EXR 避免精度丢失
				CurrentRT = RT_Height;
				SubFolder = TEXT("Height");
				SceneCapture->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR;
				break;
			case EWorldMapBakePass::RoadMask:
				Suffix = TEXT("_Road");
				CurrentRT = RT_Mask;
				SubFolder = TEXT("Masks/Road");
				SceneCapture->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR;
				break;
			case EWorldMapBakePass::WaterMask:
				Suffix = TEXT("_Water");
				CurrentRT = RT_Mask;
				SubFolder = TEXT("Masks/Water");
				SceneCapture->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR;
				break;
			case EWorldMapBakePass::BuildingMask:
				Suffix = TEXT("_Building");
				CurrentRT = RT_Mask;
				SubFolder = TEXT("Masks/Building");
				SceneCapture->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR;
				break;
			case EWorldMapBakePass::ForestMask:
				Suffix = TEXT("_Forest");
				CurrentRT = RT_Mask;
				SubFolder = TEXT("Masks/Forest");
				SceneCapture->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR;
				break;
			case EWorldMapBakePass::ExplorableMask:
				Suffix = TEXT("_Explorable");
				CurrentRT = RT_Mask;
				SubFolder = TEXT("Masks/Explorable");
				SceneCapture->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR;
				break;
		}

		if (CurrentRT)
		{
			// 直接对当前通道 RT 执行 CaptureScene()，杜绝 CaptureMap() 覆写 RT_BaseColor 损坏高度图与遮罩图
			SceneCapture->TextureTarget = CurrentRT;
			SceneCapture->CaptureScene();
			FlushRenderingCommands();

			const FString FullFileName = BaseFileName + Suffix + Extension;
			const FString PassOutputFolder = FPaths::Combine(OutputFolder, SubFolder);
			
			ExportMap(CurrentRT, PassOutputFolder, FullFileName);
		}
	}

	// 恢复外部 RT 尺寸、烘焙材质参数为 BaseColor (0) 与场景捕获原始状态
	SafeResizeRT(RT_BaseColor, SavedBaseColorSize.X, SavedBaseColorSize.Y);
	SafeResizeRT(RT_Height, SavedHeightSize.X, SavedHeightSize.Y);
	SafeResizeRT(RT_Mask, SavedMaskSize.X, SavedMaskSize.Y);

	SetBakePass(EWorldMapBakePass::BaseColor);
	SceneCapture->ShowFlags = SavedShowFlags;
	SceneCapture->CaptureSource = SavedCaptureSource;
	SceneCapture->HiddenActors = SavedHiddenActors;
	SceneCapture->SetWorldLocationAndRotation(SavedLocation, SavedRotation);
	SceneCapture->OrthoWidth = SavedOrthoWidth;
	SceneCapture->TextureTarget = SavedTextureTarget;
	SceneCapture->bAlwaysPersistRenderingState = bSavedPersistState;
	FlushRenderingCommands();

	return true;
}

int32 AGWM_MapBakeBounds::BakeGridTiles(UGWM_MapDataAsset* InDataAsset, float CaptureHeight, const FString& OutputFolder, const FString& BaseFileName)
{
	if (!SceneCapture || !BoundsBox) return 0;

	const int32 GridX = FMath::Clamp(TileGridX, 1, 16);
	const int32 GridY = FMath::Clamp(TileGridY, 1, 16);

	const FVector SavedBoxLocation = BoundsBox->GetComponentLocation();
	const FVector SavedBoxExtent = BoundsBox->GetUnscaledBoxExtent();
	const FVector Scale = BoundsBox->GetComponentScale();
	const float AbsScaleX = FMath::Abs(Scale.X);
	const float AbsScaleY = FMath::Abs(Scale.Y);

	const FGWM_MapBounds GlobalBounds = GetMapBounds();

	if (InDataAsset)
	{
		InDataAsset->Modify();
		InDataAsset->MapTiles.Empty();
	}

	int32 BakedTileCount = 0;

	for (int32 Row = 0; Row < GridY; ++Row)
	{
		for (int32 Col = 0; Col < GridX; ++Col)
		{
			FVector2D TileCenter;
			FVector2D TileExtent;
			UGWM_MapDataAsset::CalculateGridTilePlacement(GlobalBounds, GridX, GridY, Col, Row, TileCenter, TileExtent);

			// 临时调整 BoundsBox 位置与尺寸到当前分块（使用 Abs 兼容负缩放）
			BoundsBox->SetWorldLocation(FVector(TileCenter.X, TileCenter.Y, SavedBoxLocation.Z));
			BoundsBox->SetBoxExtent(FVector(
				(AbsScaleX > KINDA_SMALL_NUMBER) ? (TileExtent.X / AbsScaleX) : TileExtent.X,
				(AbsScaleY > KINDA_SMALL_NUMBER) ? (TileExtent.Y / AbsScaleY) : TileExtent.Y,
				SavedBoxExtent.Z
			));

			const FString TileFileName = FString::Printf(TEXT("%s_Tile_%d_%d"), *BaseFileName, Col, Row);
			const bool bSuccess = BakeAllPassesForCurrentBounds(CaptureHeight, OutputFolder, TileFileName);
			if (bSuccess)
			{
				BakedTileCount++;
			}

			if (InDataAsset)
			{
				FGWM_MapTileConfig TileConfig;
				TileConfig.WorldCenter = TileCenter;
				TileConfig.WorldExtent = TileExtent;
				TileConfig.ZOrder = 0;
				InDataAsset->MapTiles.Add(TileConfig);
			}
		}
	}

	// 还原 BoundsBox 空间变换
	BoundsBox->SetWorldLocation(SavedBoxLocation);
	BoundsBox->SetBoxExtent(SavedBoxExtent);

	if (InDataAsset)
	{
		InDataAsset->GlobalMapBounds = GlobalBounds;
		InDataAsset->UpdateBakedPOIsNormalized2D();
		InDataAsset->MarkPackageDirty();
	}

	UE_LOG(LogTemp, Log, TEXT("AGWM_MapBakeBounds: 成功批量烘焙 %d / %d 块网格切片至 %s"), BakedTileCount, GridX * GridY, *OutputFolder);
	return BakedTileCount;
}

#endif // WITH_EDITOR
