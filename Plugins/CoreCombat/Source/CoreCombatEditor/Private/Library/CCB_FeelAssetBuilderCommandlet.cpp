// Copyright Cooker Game. All Rights Reserved.

#include "Library/CCB_FeelAssetBuilderCommandlet.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Audio/CCB_ProceduralFeelAudioBank.h"
#include "Data/CCB_FeelProfile.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant2Vector.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSphereMask.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Memory/SharedBuffer.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundWave.h"
#include "Types/CCB_Tags.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	template <typename AssetType>
	AssetType* FindOrCreatePluginAsset(const FString& PkgName, const TCHAR* AssetName, UPackage*& OutPkg, bool& bOutNewlyCreated)
	{
		OutPkg = FindPackage(nullptr, *PkgName);
		if (!OutPkg && FPackageName::DoesPackageExist(PkgName))
		{
			OutPkg = LoadPackage(nullptr, *PkgName, LOAD_None);
		}
		if (OutPkg)
		{
			OutPkg->FullyLoad();
		}
		else
		{
			OutPkg = CreatePackage(*PkgName);
		}
		if (!OutPkg) return nullptr;

		if (AssetType* Existing = FindObject<AssetType>(OutPkg, AssetName))
		{
			bOutNewlyCreated = false;
			return Existing;
		}

		bOutNewlyCreated = true;
		return NewObject<AssetType>(OutPkg, AssetName, RF_Public | RF_Standalone);
	}

	void FinalizeMaterial(UMaterial* Mat)
	{
		if (!Mat) return;
		if (FApp::CanEverRender())
		{
			UMaterialEditingLibrary::RecompileMaterial(Mat);
		}
		else
		{
			Mat->PreEditChange(nullptr);
			Mat->PostEditChange();
		}
	}

	bool SavePluginAssetPackage(UPackage* Package, UObject* Asset, bool bNewlyCreated)
	{
		if (!Package || !Asset) return false;
		Package->MarkPackageDirty();
		if (bNewlyCreated) FAssetRegistryModule::AssetCreated(Asset);

		const FString PackageFilename = FPackageName::LongPackageNameToFilename(
			Package->GetName(), FPackageName::GetAssetPackageExtension());

		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_None;
		return UPackage::SavePackage(Package, Asset, *PackageFilename, SaveArgs);
	}

	void BuildMono16BitWavBytes(const TArray<uint8>& PCMBytes, int32 SampleRate, TArray<uint8>& OutWavBytes)
	{
		const uint32 DataSize = static_cast<uint32>(PCMBytes.Num());
		const uint32 RiffChunkSize = 36u + DataSize;
		const uint16 AudioFormatPCM = 1u;
		const uint16 NumChannels = 1u;
		const uint32 SafeSampleRate = static_cast<uint32>(FMath::Max(SampleRate, 8000));
		const uint16 BitsPerSample = 16u;
		const uint16 BlockAlign = NumChannels * (BitsPerSample / 8u);
		const uint32 ByteRate = SafeSampleRate * BlockAlign;
		const uint32 FmtChunkSize = 16u;

		OutWavBytes.Reset(44 + PCMBytes.Num());
		auto AppendRaw = [&OutWavBytes](const void* Ptr, int32 NumBytes)
		{
			const int32 Offset = OutWavBytes.AddUninitialized(NumBytes);
			FMemory::Memcpy(OutWavBytes.GetData() + Offset, Ptr, NumBytes);
		};

		AppendRaw("RIFF", 4);
		AppendRaw(&RiffChunkSize, 4);
		AppendRaw("WAVE", 4);
		AppendRaw("fmt ", 4);
		AppendRaw(&FmtChunkSize, 4);
		AppendRaw(&AudioFormatPCM, 2);
		AppendRaw(&NumChannels, 2);
		AppendRaw(&SafeSampleRate, 4);
		AppendRaw(&ByteRate, 4);
		AppendRaw(&BlockAlign, 2);
		AppendRaw(&BitsPerSample, 2);
		AppendRaw("data", 4);
		AppendRaw(&DataSize, 4);
		if (PCMBytes.Num() > 0) AppendRaw(PCMBytes.GetData(), PCMBytes.Num());
	}

	bool BuildVFXMaterials(int32& OutSavedCount)
	{
		{
			const FString PkgName = TEXT("/CoreCombat/VFX/Materials/M_CCB_UnlitEmissive");
			UPackage* Pkg = nullptr;
			bool bNewlyCreated = false;
			UMaterial* Mat = FindOrCreatePluginAsset<UMaterial>(PkgName, TEXT("M_CCB_UnlitEmissive"), Pkg, bNewlyCreated);
			if (!Mat) return false;

			UMaterialEditingLibrary::DeleteAllMaterialExpressions(Mat);
			Mat->MaterialDomain = MD_Surface;
			Mat->BlendMode = BLEND_Opaque;
			Mat->SetShadingModel(MSM_Unlit);
			Mat->TwoSided = true;

			auto* GlowColor = Cast<UMaterialExpressionVectorParameter>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionVectorParameter::StaticClass(), -420, -80));
			if (!GlowColor) return false;
			GlowColor->ParameterName = TEXT("GlowColor");
			GlowColor->DefaultValue = FLinearColor(1.0f, 0.72f, 0.25f, 1.0f);

			auto* GlowIntensity = Cast<UMaterialExpressionScalarParameter>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionScalarParameter::StaticClass(), -420, 120));
			if (!GlowIntensity) return false;
			GlowIntensity->ParameterName = TEXT("GlowIntensity");
			GlowIntensity->DefaultValue = 16.0f;

			auto* Mul = Cast<UMaterialExpressionMultiply>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -160, 0));
			if (!Mul) return false;

			UMaterialEditingLibrary::ConnectMaterialExpressions(GlowColor, TEXT(""), Mul, TEXT("A"));
			UMaterialEditingLibrary::ConnectMaterialExpressions(GlowIntensity, TEXT(""), Mul, TEXT("B"));
			UMaterialEditingLibrary::ConnectMaterialProperty(Mul, TEXT(""), MP_EmissiveColor);
			FinalizeMaterial(Mat);
			if (!SavePluginAssetPackage(Pkg, Mat, bNewlyCreated)) return false;
			++OutSavedCount;
		}

		{
			const FString PkgName = TEXT("/CoreCombat/VFX/Materials/M_CCB_BrassShell");
			UPackage* Pkg = nullptr;
			bool bNewlyCreated = false;
			UMaterial* Mat = FindOrCreatePluginAsset<UMaterial>(PkgName, TEXT("M_CCB_BrassShell"), Pkg, bNewlyCreated);
			if (!Mat) return false;

			UMaterialEditingLibrary::DeleteAllMaterialExpressions(Mat);
			Mat->MaterialDomain = MD_Surface;
			Mat->BlendMode = BLEND_Opaque;
			Mat->SetShadingModel(MSM_DefaultLit);

			auto* BaseColor = Cast<UMaterialExpressionVectorParameter>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionVectorParameter::StaticClass(), -360, -120));
			if (!BaseColor) return false;
			BaseColor->ParameterName = TEXT("BaseColor");
			BaseColor->DefaultValue = FLinearColor(0.88f, 0.67f, 0.24f, 1.0f);

			auto* Metallic = Cast<UMaterialExpressionConstant>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionConstant::StaticClass(), -360, 40));
			if (!Metallic) return false;
			Metallic->R = 0.92f;

			auto* Roughness = Cast<UMaterialExpressionConstant>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionConstant::StaticClass(), -360, 140));
			if (!Roughness) return false;
			Roughness->R = 0.22f;

			UMaterialEditingLibrary::ConnectMaterialProperty(BaseColor, TEXT(""), MP_BaseColor);
			UMaterialEditingLibrary::ConnectMaterialProperty(Metallic, TEXT(""), MP_Metallic);
			UMaterialEditingLibrary::ConnectMaterialProperty(Roughness, TEXT(""), MP_Roughness);
			FinalizeMaterial(Mat);
			if (!SavePluginAssetPackage(Pkg, Mat, bNewlyCreated)) return false;
			++OutSavedCount;
		}

		{
			const FString PkgName = TEXT("/CoreCombat/VFX/Materials/M_CCB_ScorchedBulletHole");
			UPackage* Pkg = nullptr;
			bool bNewlyCreated = false;
			UMaterial* Mat = FindOrCreatePluginAsset<UMaterial>(PkgName, TEXT("M_CCB_ScorchedBulletHole"), Pkg, bNewlyCreated);
			if (!Mat) return false;

			UMaterialEditingLibrary::DeleteAllMaterialExpressions(Mat);
			Mat->MaterialDomain = MD_DeferredDecal;
			Mat->BlendMode = BLEND_Translucent;

			auto* SootColor = Cast<UMaterialExpressionConstant3Vector>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionConstant3Vector::StaticClass(), -360, -160));
			if (!SootColor) return false;
			SootColor->Constant = FLinearColor(0.025f, 0.022f, 0.020f, 1.0f);

			auto* Roughness = Cast<UMaterialExpressionConstant>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionConstant::StaticClass(), -360, -40));
			if (!Roughness) return false;
			Roughness->R = 0.88f;

			auto* UV = Cast<UMaterialExpressionTextureCoordinate>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionTextureCoordinate::StaticClass(), -580, 120));
			if (!UV) return false;

			auto* Center = Cast<UMaterialExpressionConstant2Vector>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionConstant2Vector::StaticClass(), -580, 220));
			if (!Center) return false;
			Center->R = 0.5f;
			Center->G = 0.5f;

			auto* Mask = Cast<UMaterialExpressionSphereMask>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionSphereMask::StaticClass(), -340, 150));
			if (!Mask) return false;
			Mask->AttenuationRadius = 0.44f;
			Mask->HardnessPercent = 38.0f;

			auto* OpacityScale = Cast<UMaterialExpressionConstant>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionConstant::StaticClass(), -340, 290));
			if (!OpacityScale) return false;
			OpacityScale->R = 0.88f;

			auto* OpacityMul = Cast<UMaterialExpressionMultiply>(
				UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -140, 180));
			if (!OpacityMul) return false;

			UMaterialEditingLibrary::ConnectMaterialExpressions(UV, TEXT(""), Mask, TEXT("A"));
			UMaterialEditingLibrary::ConnectMaterialExpressions(Center, TEXT(""), Mask, TEXT("B"));
			UMaterialEditingLibrary::ConnectMaterialExpressions(Mask, TEXT(""), OpacityMul, TEXT("A"));
			UMaterialEditingLibrary::ConnectMaterialExpressions(OpacityScale, TEXT(""), OpacityMul, TEXT("B"));

			UMaterialEditingLibrary::ConnectMaterialProperty(SootColor, TEXT(""), MP_BaseColor);
			UMaterialEditingLibrary::ConnectMaterialProperty(Roughness, TEXT(""), MP_Roughness);
			UMaterialEditingLibrary::ConnectMaterialProperty(OpacityMul, TEXT(""), MP_Opacity);
			FinalizeMaterial(Mat);
			if (!SavePluginAssetPackage(Pkg, Mat, bNewlyCreated)) return false;
			++OutSavedCount;
		}

		return true;
	}

	bool BuildAudioSettingsAndWaves(int32& OutSavedCount)
	{
		auto SaveConcurrency = [&OutSavedCount](const TCHAR* AssetName, int32 MaxCount, EMaxConcurrentResolutionRule::Type Rule, float RetriggerSec) -> bool
		{
			const FString PkgName = FString::Printf(TEXT("/CoreCombat/Audio/Settings/%s"), AssetName);
			UPackage* Pkg = nullptr;
			bool bNewlyCreated = false;
			USoundConcurrency* Obj = FindOrCreatePluginAsset<USoundConcurrency>(PkgName, AssetName, Pkg, bNewlyCreated);
			if (!Obj) return false;

			Obj->Concurrency.MaxCount = MaxCount;
			Obj->Concurrency.ResolutionRule = Rule;
			Obj->Concurrency.RetriggerTime = RetriggerSec;
			if (!SavePluginAssetPackage(Pkg, Obj, bNewlyCreated)) return false;
			++OutSavedCount;
			return true;
		};

		if (!SaveConcurrency(TEXT("SC_CCB_WeaponFire"), 10, EMaxConcurrentResolutionRule::StopOldest, 0.0f)) return false;
		if (!SaveConcurrency(TEXT("SC_CCB_Hitmarker"), 3, EMaxConcurrentResolutionRule::StopOldest, 0.016f)) return false;
		if (!SaveConcurrency(TEXT("SC_CCB_ShellBounce"), 6, EMaxConcurrentResolutionRule::StopQuietest, 0.02f)) return false;

		{
			UPackage* Pkg = nullptr;
			bool bNewlyCreated = false;
			USoundAttenuation* Att = FindOrCreatePluginAsset<USoundAttenuation>(
				TEXT("/CoreCombat/Audio/Settings/SA_CCB_WeaponClose3D"), TEXT("SA_CCB_WeaponClose3D"), Pkg, bNewlyCreated);
			if (!Att) return false;

			Att->Attenuation.bAttenuate = true;
			Att->Attenuation.bSpatialize = true;
			Att->Attenuation.AttenuationShapeExtents = FVector(280.0f, 0.0f, 0.0f);
			Att->Attenuation.FalloffDistance = 6500.0f;
			Att->Attenuation.bAttenuateWithLPF = true;
			Att->Attenuation.LPFRadiusMin = 800.0f;
			Att->Attenuation.LPFRadiusMax = 5500.0f;
			Att->Attenuation.LPFFrequencyAtMin = 20000.0f;
			Att->Attenuation.LPFFrequencyAtMax = 2400.0f;
			if (!SavePluginAssetPackage(Pkg, Att, bNewlyCreated)) return false;
			++OutSavedCount;
		}

		{
			UPackage* Pkg = nullptr;
			bool bNewlyCreated = false;
			USoundAttenuation* Att = FindOrCreatePluginAsset<USoundAttenuation>(
				TEXT("/CoreCombat/Audio/Settings/SA_CCB_WeaponTail3D"), TEXT("SA_CCB_WeaponTail3D"), Pkg, bNewlyCreated);
			if (!Att) return false;

			Att->Attenuation.bAttenuate = true;
			Att->Attenuation.bSpatialize = true;
			Att->Attenuation.AttenuationShapeExtents = FVector(650.0f, 0.0f, 0.0f);
			Att->Attenuation.FalloffDistance = 14000.0f;
			if (!SavePluginAssetPackage(Pkg, Att, bNewlyCreated)) return false;
			++OutSavedCount;
		}

		TArray<FName> CueKeys;
		UCCB_ProceduralFeelAudioBank::GetAllStandardCueKeys(CueKeys);
		for (const FName& CueKey : CueKeys)
		{
			TArray<uint8> PCMBytes;
			int32 SampleRate = 44100;
			float DurationSec = 0.0f;
			if (!UCCB_ProceduralFeelAudioBank::GetSynthesizedPCM(CueKey, PCMBytes, SampleRate, DurationSec)) return false;

			TArray<uint8> WavBytes;
			BuildMono16BitWavBytes(PCMBytes, SampleRate, WavBytes);

			const FString CueName = CueKey.ToString();
			const FString PkgName = FString::Printf(TEXT("/CoreCombat/Audio/Waves/%s"), *CueName);
			UPackage* Pkg = nullptr;
			bool bNewlyCreated = false;
			USoundWave* Wave = FindOrCreatePluginAsset<USoundWave>(PkgName, *CueName, Pkg, bNewlyCreated);
			if (!Wave) return false;

			const int32 NumFrames = PCMBytes.Num() / sizeof(int16);
			Wave->RawData.UpdatePayload(FSharedBuffer::Clone(WavBytes.GetData(), WavBytes.Num()));
			Wave->Duration = DurationSec;
			Wave->SetImportedSampleRate(SampleRate);
			Wave->SetSampleRate(SampleRate);
			Wave->NumChannels = 1;
			Wave->TotalSamples = NumFrames;
			Wave->bLooping = false;
			Wave->VirtualizationMode = EVirtualizationMode::Disabled;
			Wave->SetSoundAssetCompressionType(ESoundAssetCompressionType::PCM, true);
			Wave->InvalidateCompressedData(true);
			Wave->PostImport();

			if (!SavePluginAssetPackage(Pkg, Wave, bNewlyCreated)) return false;
			++OutSavedCount;
		}

		return true;
	}

	TSoftObjectPtr<USoundBase> MakeWaveSoftPtr(const TCHAR* WaveName)
	{
		return TSoftObjectPtr<USoundBase>(FSoftObjectPath(
			FString::Printf(TEXT("/CoreCombat/Audio/Waves/%s.%s"), WaveName, WaveName)));
	}

	bool BuildCalibratedFeelProfiles(int32& OutSavedCount)
	{
		struct FFeelSpec
		{
			const TCHAR* AssetName;
			FGameplayTag Tag;
			const TCHAR* PrimaryWave;
		};

		const FFeelSpec Specs[] = {
			{ TEXT("DA_CCB_Feel_AssaultRifle"),    CCB_Tags::Weapon_AssaultRifle,    TEXT("SW_CCB_Fire_AR") },
			{ TEXT("DA_CCB_Feel_SubmachineGun"),   CCB_Tags::Weapon_SubmachineGun,   TEXT("SW_CCB_Fire_SMG") },
			{ TEXT("DA_CCB_Feel_HeavyMachineGun"), CCB_Tags::Weapon_HeavyMachineGun, TEXT("SW_CCB_Fire_HMG") },
			{ TEXT("DA_CCB_Feel_Pistol"),          CCB_Tags::Weapon_Pistol,          TEXT("SW_CCB_Fire_Pistol") },
			{ TEXT("DA_CCB_Feel_Shotgun"),         CCB_Tags::Weapon_Shotgun,         TEXT("SW_CCB_Fire_Shotgun") },
			{ TEXT("DA_CCB_Feel_SniperRifle"),     CCB_Tags::Weapon_SniperRifle,     TEXT("SW_CCB_Fire_Sniper") },
			{ TEXT("DA_CCB_Feel_RocketLauncher"),  CCB_Tags::Weapon_RocketLauncher,  TEXT("SW_CCB_Fire_Rocket") },
			{ TEXT("DA_CCB_Feel_Melee"),           CCB_Tags::Weapon_FryingPan,       TEXT("SW_CCB_Fire_Melee") }
		};

		for (const FFeelSpec& Spec : Specs)
		{
			const FString PkgName = FString::Printf(TEXT("/CoreCombat/Data/FeelProfiles/%s"), Spec.AssetName);
			UPackage* Pkg = nullptr;
			bool bNewlyCreated = false;
			UCCB_FeelProfile* Profile = FindOrCreatePluginAsset<UCCB_FeelProfile>(PkgName, Spec.AssetName, Pkg, bNewlyCreated);
			if (!Profile) return false;
			Profile->ApplyCaliberDefaults(Spec.Tag);

			FCCB_WeaponAudioLayers& Audio = Profile->AudioLayers;
			Audio.CloseFireSound = MakeWaveSoftPtr(Spec.PrimaryWave);
			Audio.SilencedFireSound = MakeWaveSoftPtr(TEXT("SW_CCB_Fire_Silenced"));
			Audio.MechanicalLayerSound = MakeWaveSoftPtr(TEXT("SW_CCB_Fire_MechBolt"));
			Audio.DistantFireSound = MakeWaveSoftPtr(TEXT("SW_CCB_Fire_DistantTail"));
			Audio.TailSound = MakeWaveSoftPtr(TEXT("SW_CCB_Fire_DistantTail"));
			Audio.DryFireSound = MakeWaveSoftPtr(TEXT("SW_CCB_Foley_DryFire"));
			Audio.MagOutSound = MakeWaveSoftPtr(TEXT("SW_CCB_Foley_MagOut"));
			Audio.MagInSound = MakeWaveSoftPtr(TEXT("SW_CCB_Foley_MagIn"));
			Audio.BoltRackSound = MakeWaveSoftPtr(TEXT("SW_CCB_Foley_BoltRack"));
			Audio.ShellInsertSound = MakeWaveSoftPtr(TEXT("SW_CCB_Foley_ShellInsert"));
			Audio.FireModeSwitchSound = MakeWaveSoftPtr(TEXT("SW_CCB_Foley_FireMode"));
			Audio.AimInSound = MakeWaveSoftPtr(TEXT("SW_CCB_Foley_AimIn"));
			Audio.AimOutSound = MakeWaveSoftPtr(TEXT("SW_CCB_Foley_AimOut"));
			Audio.ShellBounceSound = MakeWaveSoftPtr(TEXT("SW_CCB_Foley_ShellBounce"));
			Audio.BulletWhizSound = MakeWaveSoftPtr(TEXT("SW_CCB_Foley_BulletWhiz"));
			Audio.HitNormalSound = MakeWaveSoftPtr(TEXT("SW_CCB_Hit_Normal"));
			Audio.HitArmorSound = MakeWaveSoftPtr(TEXT("SW_CCB_Hit_Armor"));
			Audio.HitArmorBreakSound = MakeWaveSoftPtr(TEXT("SW_CCB_Hit_ArmorBreak"));
			Audio.HitHeadshotSound = MakeWaveSoftPtr(TEXT("SW_CCB_Hit_Headshot"));
			Audio.HitKillConfirmSound = MakeWaveSoftPtr(TEXT("SW_CCB_Hit_KillConfirm"));

			if (!SavePluginAssetPackage(Pkg, Profile, bNewlyCreated)) return false;
			++OutSavedCount;
		}

		return true;
	}
}

UCCB_FeelAssetBuilderCommandlet::UCCB_FeelAssetBuilderCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UCCB_FeelAssetBuilderCommandlet::Main(const FString& Params)
{
	(void)Params;
	int32 SavedCount = 0;

	if (!BuildVFXMaterials(SavedCount))
	{
		UE_LOG(LogTemp, Error, TEXT("[CCB_FeelAssetBuilder] Failed while building VFX materials."));
		return 1;
	}

	if (!BuildAudioSettingsAndWaves(SavedCount))
	{
		UE_LOG(LogTemp, Error, TEXT("[CCB_FeelAssetBuilder] Failed while building audio waves/settings."));
		return 1;
	}

	if (!BuildCalibratedFeelProfiles(SavedCount))
	{
		UE_LOG(LogTemp, Error, TEXT("[CCB_FeelAssetBuilder] Failed while building FeelProfile DataAssets."));
		return 1;
	}

	UE_LOG(LogTemp, Display, TEXT("[CCB_FeelAssetBuilder] Successfully generated %d self-contained CoreCombat feel assets."), SavedCount);
	return 0;
}
