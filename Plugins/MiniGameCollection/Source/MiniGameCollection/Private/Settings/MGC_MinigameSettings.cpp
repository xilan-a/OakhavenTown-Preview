// Copyright @Cooker Dev

#include "Settings/MGC_MinigameSettings.h"

#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "InputAction.h"
#include "Misc/ConfigCacheIni.h"
#include "Modules/MGC_BlackjackSettingSection.h"
#include "Modules/MGC_ChessSettingSection.h"
#include "Modules/MGC_DDZSettingSection.h"
#include "Modules/MGC_FloorSettingSection.h"
#include "Modules/MGC_JPSettingSection.h"
#include "Modules/MGC_PHSettingSection.h"
#include "Modules/MGC_SDSettingSection.h"
#include "Modules/MGC_ShooterSettingSection.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/Paths.h"
#endif

const TCHAR* UMGC_MinigameSettings::DefaultCollectionPath = TEXT("/MiniGameCollection/Settings/DA_MGC_Settings.DA_MGC_Settings");

void UMGC_MinigameSettings::EnsureDefaultSections()
{
	bool bAdded = false;
	auto EnsureTyped = [this, &bAdded](TSubclassOf<UMGC_MinigameSettingSection> SectionClass)
	{
		if (!SectionClass) return;
		for (const TObjectPtr<UMGC_MinigameSettingSection>& Existing : Sections)
		{
			if (Existing && Existing->IsA(SectionClass)) return;
		}
		UMGC_MinigameSettingSection* NewSec = NewObject<UMGC_MinigameSettingSection>(this, SectionClass, NAME_None, GetMaskedFlags(RF_PropagateToSubObjects));
		Sections.Add(NewSec);
		bAdded = true;
	};

#if WITH_EDITOR
	if (!FindSection<UMGC_ShooterSettingSection>())
	{
		UPackage* Pkg = GetOutermost();
		const FString PkgName = Pkg ? Pkg->GetName() : FString();
		if (Pkg && Pkg != GetTransientPackage() && PkgName.StartsWith(TEXT("/")) && !PkgName.StartsWith(TEXT("/Engine/Transient")) && !PkgName.StartsWith(TEXT("/Script/")))
		{
			const FString SettingsDir = FPaths::GetPath(PkgName);
			Sections.Add(UMGC_ShooterSettingSection::MakeDefaultForEditor(this, SettingsDir));
			bAdded = true;
		}
		else
		{
			EnsureTyped(UMGC_ShooterSettingSection::StaticClass());
		}
	}
#else
	EnsureTyped(UMGC_ShooterSettingSection::StaticClass());
#endif
	EnsureTyped(UMGC_FloorSettingSection::StaticClass());
	EnsureTyped(UMGC_ChessSettingSection::StaticClass());
	EnsureTyped(UMGC_DDZSettingSection::StaticClass());
	EnsureTyped(UMGC_BlackjackSettingSection::StaticClass());
	EnsureTyped(UMGC_JPSettingSection::StaticClass());
	EnsureTyped(UMGC_SDSettingSection::StaticClass());
	EnsureTyped(UMGC_PHSettingSection::StaticClass());

#if WITH_EDITOR
	if (bAdded) MarkPackageDirty();
#endif
}

UMGC_MinigameSettingSection* UMGC_MinigameSettings::FindSectionById(FName InGameId) const
{
	for (const TObjectPtr<UMGC_MinigameSettingSection>& Section : Sections)
	{
		if (Section && Section->GameId == InGameId) return Section;
	}
	return nullptr;
}

FString UMGC_MinigameSettings::ResolveLobbyTravelURL(const FString& OverrideURL, const UMGC_MinigameSettings* Settings)
{
	if (!OverrideURL.IsEmpty()) return OverrideURL;
	if (Settings && !Settings->DefaultLobbyTravelURL.IsEmpty()) return Settings->DefaultLobbyTravelURL;

	const FMGC_FeatureConfig& ActiveConfig = UMGC_DeveloperSettings::GetActiveConfig();
	if (!ActiveConfig.DefaultLobbyTravelURL.IsEmpty()) return ActiveConfig.DefaultLobbyTravelURL;

	FString ConfigURL;
	if (GConfig && GConfig->GetString(TEXT("MiniGameCollection"), TEXT("DefaultLobbyTravelURL"), ConfigURL, GGameIni) && !ConfigURL.IsEmpty())
	{
		return ConfigURL;
	}
	return FString();
}

ECollisionChannel UMGC_MinigameSettings::ResolveInteractableTraceChannel(FName ChannelName)
{
	if (GConfig && !ChannelName.IsNone())
	{
		TArray<FString> ChannelLines;
		if (GConfig->GetArray(TEXT("/Script/Engine.CollisionProfile"), TEXT("DefaultChannelResponses"), ChannelLines, GEngineIni))
		{
			const FString NameToken = FString::Printf(TEXT("Name=\"%s\""), *ChannelName.ToString());
			const UEnum* ChannelEnum = StaticEnum<ECollisionChannel>();
			for (const FString& Line : ChannelLines)
			{
				if (Line.Contains(NameToken))
				{
					int32 ChanStart = Line.Find(TEXT("Channel="));
					if (ChanStart != INDEX_NONE && ChannelEnum)
					{
						ChanStart += 8;
						int32 ChanEnd = Line.Find(TEXT(","), ESearchCase::IgnoreCase, ESearchDir::FromStart, ChanStart);
						const FString EnumName = (ChanEnd != INDEX_NONE) ? Line.Mid(ChanStart, ChanEnd - ChanStart) : Line.Mid(ChanStart);
						const int64 Val = ChannelEnum->GetValueByNameString(EnumName);
						if (Val != INDEX_NONE) return static_cast<ECollisionChannel>(Val);
					}
				}
			}
		}
	}
	return ECC_Visibility;
}

UClass* UMGC_MinigameSettings::ResolveEIInteractableClass()
{
	return FindObject<UClass>(nullptr, TEXT("/Script/ExampleInteraction.EI_InteractableComponent"));
}

UInputAction* UMGC_MinigameSettings::ResolveEIInteractInputAction()
{
	UClass* SettingsClass = FindObject<UClass>(nullptr, TEXT("/Script/ExampleInteraction.EI_InteractionSettings"));
	if (!SettingsClass) return nullptr;
	UObject* SettingsCDO = SettingsClass->GetDefaultObject();
	if (!SettingsCDO) return nullptr;

	FProperty* KeyProp = SettingsClass->FindPropertyByName(TEXT("DefaultInteractionKey"));
	if (!KeyProp) return nullptr;

	UObject* KeyAsset = nullptr;
	if (const FSoftObjectProperty* SoftProp = CastField<FSoftObjectProperty>(KeyProp))
	{
		KeyAsset = SoftProp->GetPropertyValue_InContainer(SettingsCDO).LoadSynchronous();
	}
	else if (const FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(KeyProp))
	{
		KeyAsset = ObjProp->GetObjectPropertyValue_InContainer(SettingsCDO);
	}
	else if (const FStructProperty* StructProp = CastField<FStructProperty>(KeyProp))
	{
		if (StructProp->Struct == TBaseStructure<FSoftObjectPath>::Get())
		{
			KeyAsset = StructProp->ContainerPtrToValuePtr<FSoftObjectPath>(SettingsCDO)->TryLoad();
		}
	}
	if (!KeyAsset) return nullptr;
	if (UInputAction* DirectAction = Cast<UInputAction>(KeyAsset)) return DirectAction;

	for (TFieldIterator<FProperty> It(KeyAsset->GetClass()); It; ++It)
	{
		if (const FObjectPropertyBase* SubObjProp = CastField<FObjectPropertyBase>(*It))
		{
			if (UInputAction* IA = Cast<UInputAction>(SubObjProp->GetObjectPropertyValue_InContainer(KeyAsset))) return IA;
		}
		else if (const FSoftObjectProperty* SubSoftProp = CastField<FSoftObjectProperty>(*It))
		{
			if (UInputAction* IA = Cast<UInputAction>(SubSoftProp->GetPropertyValue_InContainer(KeyAsset).LoadSynchronous())) return IA;
		}
	}
	return nullptr;
}

void UMGC_MinigameSettings::ConfigureEIInteractable(USceneComponent* Comp, const FText& DisplayText, uint8 InteractionTypeByte, float DurationSeconds)
{
	if (!IsValid(Comp)) return;
	if (UFunction* TextFunc = Comp->FindFunction(TEXT("SetDisplayText")))
	{
		struct FTextParms { FText InText; };
		FTextParms Parms{ DisplayText };
		Comp->ProcessEvent(TextFunc, &Parms);
	}
	if (UFunction* TypeFunc = Comp->FindFunction(TEXT("SetInteractionType")))
	{
		struct FTypeParms { uint8 NewType; };
		FTypeParms Parms{ InteractionTypeByte };
		Comp->ProcessEvent(TypeFunc, &Parms);
	}
	if (UFunction* DurFunc = Comp->FindFunction(TEXT("SetInteractionDuration")))
	{
		struct FDurParms { float NewDuration; };
		FDurParms Parms{ DurationSeconds };
		Comp->ProcessEvent(DurFunc, &Parms);
	}
}

void UMGC_MinigameSettings::UpgradeEIInteractableIfNeeded(AActor* Owner, TObjectPtr<USceneComponent>& Comp, USceneComponent* ParentComp, const FVector& RelLoc, const FText& DisplayText, uint8 InteractionTypeByte, float DurationSeconds)
{
	if (!IsValid(Owner)) return;
	UClass* InteractableClass = ResolveEIInteractableClass();
	if (InteractableClass && (!Comp || !Comp->GetClass()->IsChildOf(InteractableClass)))
	{
		if (UActorComponent* Existing = Owner->GetComponentByClass(InteractableClass))
		{
			if (USceneComponent* ExistingScene = Cast<USceneComponent>(Existing))
			{
				if (Comp && Comp != ExistingScene)
				{
					Comp->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
					Comp->DestroyComponent();
				}
				Comp = ExistingScene;
			}
		}
		if (!Comp || !Comp->GetClass()->IsChildOf(InteractableClass))
		{
			if (Comp)
			{
				Comp->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
				Comp->DestroyComponent();
			}
			Comp = NewObject<USceneComponent>(Owner, InteractableClass, TEXT("Interaction"));
			if (Comp)
			{
				if (ParentComp && ParentComp != Comp) Comp->SetupAttachment(ParentComp);
				Comp->SetRelativeLocation(RelLoc);
				Comp->RegisterComponent();
			}
		}
	}
	ConfigureEIInteractable(Comp, DisplayText, InteractionTypeByte, DurationSeconds);
}

void UMGC_MinigameSettings::BindEIOnInteractDelegate(AActor* Owner, USceneComponent* Comp, const FName& FuncName)
{
	if (!IsValid(Owner) || !IsValid(Comp)) return;
	if (FMulticastDelegateProperty* DelegateProp = FindFProperty<FMulticastDelegateProperty>(Comp->GetClass(), TEXT("OnInteract")))
	{
		FScriptDelegate ScriptDel;
		ScriptDel.BindUFunction(Owner, FuncName);
		DelegateProp->AddDelegate(MoveTemp(ScriptDel), Comp);
	}
}

#if WITH_EDITOR
namespace
{
	template <typename T>
	void EnsureSection(UMGC_MinigameSettings* Collection)
	{
		if (!Collection->FindSection<T>())
		{
			T* NewSection = NewObject<T>(Collection);
			Collection->Sections.Add(NewSection);
			Collection->MarkPackageDirty();
		}
	}
}

UMGC_MinigameSettings* UMGC_MinigameSettings::CreateDefaultCollectionForEditor(const FString& InPackagePath)
{
	// 作者化桥（NI ApplyEditorDefaults 同款思路）：各游戏 Section 的默认组装在此收敛
	FString PackagePath = InPackagePath;
	if (int32 DotPos = INDEX_NONE; PackagePath.FindChar(TEXT('.'), DotPos))
	{
		PackagePath = PackagePath.Left(DotPos); // 容忍带对象后缀的完整路径
	}
	const FString ObjectName = FPaths::GetBaseFilename(PackagePath);
	const FString SettingsDir = FPaths::GetPath(PackagePath);

	UMGC_MinigameSettings* Collection = LoadObject<UMGC_MinigameSettings>(nullptr, *(PackagePath + TEXT(".") + ObjectName));
	if (!Collection)
	{
		UPackage* Package = CreatePackage(*PackagePath);
		Collection = NewObject<UMGC_MinigameSettings>(Package, FName(*ObjectName), RF_Public | RF_Standalone);
	}

	if (!Collection->FindSection<UMGC_ShooterSettingSection>())
	{
		Collection->Sections.Add(UMGC_ShooterSettingSection::MakeDefaultForEditor(Collection, SettingsDir));
		Collection->MarkPackageDirty();
	}
	EnsureSection<UMGC_FloorSettingSection>(Collection);
	EnsureSection<UMGC_ChessSettingSection>(Collection);
	EnsureSection<UMGC_DDZSettingSection>(Collection);
	EnsureSection<UMGC_BlackjackSettingSection>(Collection);
	EnsureSection<UMGC_JPSettingSection>(Collection);
	EnsureSection<UMGC_SDSettingSection>(Collection);
	EnsureSection<UMGC_PHSettingSection>(Collection);

	FAssetRegistryModule::AssetCreated(Collection);
	return Collection;
}
#endif
