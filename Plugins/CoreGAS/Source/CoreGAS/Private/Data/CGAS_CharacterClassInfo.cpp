// Copyright Cooker. All Rights Reserved.

#include "Data/CGAS_CharacterClassInfo.h"
#include "CoreGAS.h"

#include "Actors/SGAS_NPCPawn.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimationAsset.h"
#include "Animation/AnimMontage.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInterface.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Data/SGAS_TagRegistry.h"
#include "AssetRegistry/AssetBundleData.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/ScopeExit.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif
#include "UObject/AssetRegistryTagsContext.h"

FCGAS_PawnConfig::FCGAS_PawnConfig()
	: PawnClass(FSoftClassPath(TEXT("/Script/CoreGAS.SGAS_NPCPawn")))
{
}

FText FCGAS_CharacterPersonaConfig::ResolveConcreteFullName(const FText& FallbackDisplayName) const
{
	if (!FullNameOverride.IsEmptyOrWhitespace()) return FullNameOverride;

	const bool bHasSurname = !Surname.IsEmptyOrWhitespace();
	const bool bHasGivenName = !GivenName.IsEmptyOrWhitespace();
	if (bHasSurname && bHasGivenName)
	{
		return FText::FromString(FString::Printf(
			TEXT("%s%s%s"),
			*Surname.ToString().TrimStartAndEnd(),
			bSpaceBetweenNameParts ? TEXT(" ") : TEXT(""),
			*GivenName.ToString().TrimStartAndEnd()));
	}
	if (bHasSurname) return Surname;
	if (bHasGivenName) return GivenName;
	return FallbackDisplayName;
}

const FPrimaryAssetType UCGAS_CharacterClassInfo::PrimaryAssetType(TEXT("CGAS_CharacterClass"));
const FName UCGAS_CharacterClassInfo::Bundle_Server(TEXT("Server"));
const FName UCGAS_CharacterClassInfo::Bundle_Client(TEXT("Client"));
const FName UCGAS_CharacterClassInfo::Bundle_Sim(TEXT("Sim"));

const FName UCGAS_CharacterClassInfo::CharacterTagAssetRegistryTag(TEXT("CharacterTag"));
const FName UCGAS_CharacterClassInfo::RuntimeModeAssetRegistryTag(TEXT("RuntimeMode"));
const FName UCGAS_CharacterClassInfo::ArchetypeModeAssetRegistryTag(TEXT("ArchetypeMode"));

void UCGAS_CharacterClassInfo::SetArchetypeMode(ECGAS_CharacterArchetypeMode NewArchetypeMode)
{
	if (ArchetypeMode == NewArchetypeMode) return;
#if WITH_EDITOR
	Modify();
#else
	UE_LOG(LogCoreGAS, Warning, TEXT("[CoreGAS] SetArchetypeMode called at runtime on shared CharacterClassInfo '%s'; mutating DataAssets outside Editor is discouraged."), *GetName());
#endif
	ArchetypeMode = NewArchetypeMode;
	SchemaVersion = FMath::Max(SchemaVersion, 4);
#if WITH_EDITOR
	PostEditChange();
	MarkPackageDirty();
#endif
}

FPrimaryAssetId UCGAS_CharacterClassInfo::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(PrimaryAssetType, GetFName());
}

#if WITH_EDITORONLY_DATA
void UCGAS_CharacterClassInfo::UpdateAssetBundleData()
{
	Super::UpdateAssetBundleData();

	if (Profile) Profile->UpdateAssetBundleData(AssetBundleData);

	auto AddAllBundles = [this](const FSoftObjectPath& SoftPath)
	{
		if (!SoftPath.IsValid()) return;
		const FTopLevelAssetPath AssetPath = SoftPath.GetAssetPath();
		AssetBundleData.AddBundleAsset(Bundle_Client, AssetPath);
		AssetBundleData.AddBundleAsset(Bundle_Server, AssetPath);
		AssetBundleData.AddBundleAsset(Bundle_Sim, AssetPath);
	};

	auto AddClientAndSim = [this](const FSoftObjectPath& SoftPath)
	{
		if (!SoftPath.IsValid()) return;
		const FTopLevelAssetPath AssetPath = SoftPath.GetAssetPath();
		AssetBundleData.AddBundleAsset(Bundle_Client, AssetPath);
		AssetBundleData.AddBundleAsset(Bundle_Sim, AssetPath);
	};

	if (!AvatarIcon.IsNull())
	{
		const FSoftObjectPath IconPath = AvatarIcon.ToSoftObjectPath();
		if (IconPath.IsValid()) AssetBundleData.AddBundleAsset(Bundle_Client, IconPath.GetAssetPath());
	}

	if (!PawnConfig.PawnClass.IsNull()) AddAllBundles(PawnConfig.PawnClass.ToSoftObjectPath());
	if (!PawnConfig.AIControllerClass.IsNull()) AssetBundleData.AddBundleAsset(Bundle_Server, PawnConfig.AIControllerClass.ToSoftObjectPath().GetAssetPath());
	if (!PawnConfig.SkeletalMesh.IsNull()) AddAllBundles(PawnConfig.SkeletalMesh.ToSoftObjectPath());
	if (!PawnConfig.AnimClass.IsNull()) AddAllBundles(PawnConfig.AnimClass.ToSoftObjectPath());
	for (const TPair<int32, TSoftObjectPtr<UMaterialInterface>>& Pair : PawnConfig.MaterialOverrides)
	{
		if (!Pair.Value.IsNull()) AddClientAndSim(Pair.Value.ToSoftObjectPath());
	}
	for (const FCGAS_SocketAttachmentEntry& Attach : PawnConfig.SocketAttachments)
	{
		if (!Attach.StaticMesh.IsNull()) AddClientAndSim(Attach.StaticMesh.ToSoftObjectPath());
		if (!Attach.SkeletalMesh.IsNull()) AddClientAndSim(Attach.SkeletalMesh.ToSoftObjectPath());
	}
	for (const TPair<FGameplayTag, TSoftObjectPtr<UAnimMontage>>& Pair : PawnConfig.ActionMontages)
	{
		if (!Pair.Value.IsNull()) AddAllBundles(Pair.Value.ToSoftObjectPath());
	}
	if (ArchetypeMode == ECGAS_CharacterArchetypeMode::RandomTemplate)
	{
		for (const FCGAS_WeightedMeshEntry& Entry : RandomGeneration.WeightedMeshPool)
		{
			if (!Entry.SkeletalMesh.IsNull()) AddAllBundles(Entry.SkeletalMesh.ToSoftObjectPath());
			if (!Entry.AnimClassOverride.IsNull()) AddAllBundles(Entry.AnimClassOverride.ToSoftObjectPath());
			for (const TPair<int32, TSoftObjectPtr<UMaterialInterface>>& MatPair : Entry.MaterialOverrides)
			{
				if (!MatPair.Value.IsNull()) AddClientAndSim(MatPair.Value.ToSoftObjectPath());
			}
		}
		for (const FCGAS_SocketAttachmentEntry& Attach : RandomGeneration.OptionalAttachmentPool)
		{
			if (!Attach.StaticMesh.IsNull()) AddClientAndSim(Attach.StaticMesh.ToSoftObjectPath());
			if (!Attach.SkeletalMesh.IsNull()) AddClientAndSim(Attach.SkeletalMesh.ToSoftObjectPath());
		}
	}

	for (const FCGAS_AssociatedDataAssetEntry& Entry : AssociatedDataAssets)
	{
		if (Entry.AssociatedAsset.IsNull()) continue;
		const FSoftObjectPath AssetPath = Entry.AssociatedAsset.ToSoftObjectPath();
		if (!AssetPath.IsValid()) continue;

		const bool bAllowServer = (Entry.BundleGroup == TEXT("Default") || Entry.BundleGroup == NAME_None || Entry.BundleGroup == Bundle_Server);
		const bool bAllowClient = (Entry.BundleGroup == TEXT("Default") || Entry.BundleGroup == NAME_None || Entry.BundleGroup == Bundle_Client);
		const bool bAllowSim    = (Entry.BundleGroup == TEXT("Default") || Entry.BundleGroup == NAME_None || Entry.BundleGroup == Bundle_Sim);

		if (Entry.Scope == ECGAS_AssociatedAssetScope::Always)
		{
			if (bAllowServer) AssetBundleData.AddBundleAsset(Bundle_Server, AssetPath.GetAssetPath());
			if (bAllowClient) AssetBundleData.AddBundleAsset(Bundle_Client, AssetPath.GetAssetPath());
			if (bAllowSim)    AssetBundleData.AddBundleAsset(Bundle_Sim, AssetPath.GetAssetPath());
		}
		else if (Entry.Scope == ECGAS_AssociatedAssetScope::FullGASOnly)
		{
			if (bAllowServer) AssetBundleData.AddBundleAsset(Bundle_Server, AssetPath.GetAssetPath());
			if (bAllowClient) AssetBundleData.AddBundleAsset(Bundle_Client, AssetPath.GetAssetPath());
		}
		else if (Entry.Scope == ECGAS_AssociatedAssetScope::SimNPCOnly)
		{
			if (bAllowSim)    AssetBundleData.AddBundleAsset(Bundle_Sim, AssetPath.GetAssetPath());
		}
	}
}
#endif

void UCGAS_CharacterClassInfo::GetAssetPathsForBundles(TArray<FSoftObjectPath>& OutPaths, const TArray<FName>& Bundles) const
{
	if (Profile) Profile->GetAssetPathsForBundles(OutPaths, Bundles);

	const bool bIncludeAll = Bundles.Num() == 0;
	const bool bServer = bIncludeAll || Bundles.Contains(Bundle_Server);
	const bool bClient = bIncludeAll || Bundles.Contains(Bundle_Client);
	const bool bSim = bIncludeAll || Bundles.Contains(Bundle_Sim);

	if (bClient && !AvatarIcon.IsNull())
	{
		OutPaths.AddUnique(AvatarIcon.ToSoftObjectPath());
	}

	if (bServer || bClient || bSim)
	{
		if (!PawnConfig.PawnClass.IsNull()) OutPaths.AddUnique(PawnConfig.PawnClass.ToSoftObjectPath());
		if (!PawnConfig.SkeletalMesh.IsNull()) OutPaths.AddUnique(PawnConfig.SkeletalMesh.ToSoftObjectPath());
		if (!PawnConfig.AnimClass.IsNull()) OutPaths.AddUnique(PawnConfig.AnimClass.ToSoftObjectPath());
		for (const TPair<FGameplayTag, TSoftObjectPtr<UAnimMontage>>& Pair : PawnConfig.ActionMontages)
		{
			if (!Pair.Value.IsNull()) OutPaths.AddUnique(Pair.Value.ToSoftObjectPath());
		}
		if (ArchetypeMode == ECGAS_CharacterArchetypeMode::RandomTemplate)
		{
			for (const FCGAS_WeightedMeshEntry& Entry : RandomGeneration.WeightedMeshPool)
			{
				if (!Entry.SkeletalMesh.IsNull()) OutPaths.AddUnique(Entry.SkeletalMesh.ToSoftObjectPath());
				if (!Entry.AnimClassOverride.IsNull()) OutPaths.AddUnique(Entry.AnimClassOverride.ToSoftObjectPath());
			}
		}
	}
	if (bClient || bSim)
	{
		for (const TPair<int32, TSoftObjectPtr<UMaterialInterface>>& Pair : PawnConfig.MaterialOverrides)
		{
			if (!Pair.Value.IsNull()) OutPaths.AddUnique(Pair.Value.ToSoftObjectPath());
		}
		for (const FCGAS_SocketAttachmentEntry& Attach : PawnConfig.SocketAttachments)
		{
			if (!Attach.StaticMesh.IsNull()) OutPaths.AddUnique(Attach.StaticMesh.ToSoftObjectPath());
			if (!Attach.SkeletalMesh.IsNull()) OutPaths.AddUnique(Attach.SkeletalMesh.ToSoftObjectPath());
		}
		if (ArchetypeMode == ECGAS_CharacterArchetypeMode::RandomTemplate)
		{
			for (const FCGAS_WeightedMeshEntry& Entry : RandomGeneration.WeightedMeshPool)
			{
				for (const TPair<int32, TSoftObjectPtr<UMaterialInterface>>& MatPair : Entry.MaterialOverrides)
				{
					if (!MatPair.Value.IsNull()) OutPaths.AddUnique(MatPair.Value.ToSoftObjectPath());
				}
			}
			for (const FCGAS_SocketAttachmentEntry& Attach : RandomGeneration.OptionalAttachmentPool)
			{
				if (!Attach.StaticMesh.IsNull()) OutPaths.AddUnique(Attach.StaticMesh.ToSoftObjectPath());
				if (!Attach.SkeletalMesh.IsNull()) OutPaths.AddUnique(Attach.SkeletalMesh.ToSoftObjectPath());
			}
		}
	}
	if (bServer && !PawnConfig.AIControllerClass.IsNull())
	{
		OutPaths.AddUnique(PawnConfig.AIControllerClass.ToSoftObjectPath());
	}

	for (const FCGAS_AssociatedDataAssetEntry& Entry : AssociatedDataAssets)
	{
		if (Entry.AssociatedAsset.IsNull()) continue;
		const FSoftObjectPath AssetPath = Entry.AssociatedAsset.ToSoftObjectPath();
		if (!AssetPath.IsValid()) continue;

		const bool bAllowServer = (Entry.BundleGroup == TEXT("Default") || Entry.BundleGroup == NAME_None || Entry.BundleGroup == Bundle_Server);
		const bool bAllowClient = (Entry.BundleGroup == TEXT("Default") || Entry.BundleGroup == NAME_None || Entry.BundleGroup == Bundle_Client);
		const bool bAllowSim    = (Entry.BundleGroup == TEXT("Default") || Entry.BundleGroup == NAME_None || Entry.BundleGroup == Bundle_Sim);

		bool bShouldInclude = false;
		if (Entry.Scope == ECGAS_AssociatedAssetScope::Always)
		{
			bShouldInclude = (bServer && bAllowServer) || (bClient && bAllowClient) || (bSim && bAllowSim);
		}
		else if (Entry.Scope == ECGAS_AssociatedAssetScope::FullGASOnly)
		{
			bShouldInclude = (bServer && bAllowServer) || (bClient && bAllowClient);
		}
		else if (Entry.Scope == ECGAS_AssociatedAssetScope::SimNPCOnly)
		{
			bShouldInclude = (bSim && bAllowSim);
		}

		if (bShouldInclude)
		{
			OutPaths.AddUnique(AssetPath);
		}
	}
}

ECGAS_CharacterRuntimeMode UCGAS_CharacterClassInfo::GetRuntimeMode() const
{
	if (Profile) return Profile->GetRuntimeMode();
	return ECGAS_CharacterRuntimeMode::FullGAS;
}

UCGAS_FullProfile* UCGAS_CharacterClassInfo::GetFullProfile() const
{
	return Cast<UCGAS_FullProfile>(Profile);
}

UCGAS_SimProfile* UCGAS_CharacterClassInfo::GetSimProfile() const
{
	return Cast<UCGAS_SimProfile>(Profile);
}

UCGAS_FullProfile* UCGAS_CharacterClassInfo::GetOrCreateFullProfile()
{
	if (UCGAS_FullProfile* Existing = Cast<UCGAS_FullProfile>(Profile)) return Existing;

	UCGAS_FullProfile* NewProfile = NewObject<UCGAS_FullProfile>(this, UCGAS_FullProfile::StaticClass(), NAME_None, RF_Public | RF_Transactional);
	Profile = NewProfile;
	SchemaVersion = FMath::Max(SchemaVersion, 4);
	return NewProfile;
}

UCGAS_SimProfile* UCGAS_CharacterClassInfo::GetOrCreateSimProfile()
{
	if (UCGAS_SimProfile* Existing = Cast<UCGAS_SimProfile>(Profile)) return Existing;

	UCGAS_SimProfile* NewProfile = NewObject<UCGAS_SimProfile>(this, UCGAS_SimProfile::StaticClass(), NAME_None, RF_Public | RF_Transactional);
	Profile = NewProfile;
	SchemaVersion = FMath::Max(SchemaVersion, 4);
	return NewProfile;
}

UDataAsset* UCGAS_CharacterClassInfo::FindAssociatedDataAsset(TSubclassOf<UDataAsset> InAssetClass, bool bLoadIfPending) const
{
	if (!InAssetClass) return nullptr;

	for (const FCGAS_AssociatedDataAssetEntry& Entry : AssociatedDataAssets)
	{
		if (!Entry.AssetClass || !Entry.AssetClass->IsChildOf(InAssetClass)) continue;
		if (Entry.AssociatedAsset.IsNull()) continue;

		UDataAsset* Loaded = Entry.AssociatedAsset.Get();
		if (!Loaded && bLoadIfPending) Loaded = Entry.AssociatedAsset.LoadSynchronous();
		if (Loaded && Loaded->IsA(InAssetClass)) return Loaded;
	}
	return nullptr;
}

void UCGAS_CharacterClassInfo::AddOrUpdateAssociatedDataAssetForEditor(TSubclassOf<UDataAsset> InAssetClass, UDataAsset* NewAsset, ECGAS_AssociatedAssetScope InScope, FName InBundleGroup)
{
	if (!InAssetClass) return;

	// 与 FindAssociatedDataAsset 保持一致：先精确匹配，再支持子类匹配（CGAS-P1-30 / P1-39）
	FCGAS_AssociatedDataAssetEntry* MatchedEntry = nullptr;
	for (FCGAS_AssociatedDataAssetEntry& Entry : AssociatedDataAssets)
	{
		if (Entry.AssetClass == InAssetClass)
		{
			MatchedEntry = &Entry;
			break;
		}
		if (!MatchedEntry && Entry.AssetClass && Entry.AssetClass->IsChildOf(InAssetClass))
		{
			MatchedEntry = &Entry;
		}
	}

	const TSubclassOf<UDataAsset> EffectiveClass = (NewAsset && NewAsset->IsA(InAssetClass)) ? NewAsset->GetClass() : InAssetClass.Get();
	if (MatchedEntry)
	{
		MatchedEntry->AssetClass = EffectiveClass;
		MatchedEntry->AssociatedAsset = NewAsset;
		MatchedEntry->Scope = InScope;
		MatchedEntry->BundleGroup = InBundleGroup;
		return;
	}

	FCGAS_AssociatedDataAssetEntry NewEntry;
	NewEntry.AssetClass = EffectiveClass;
	NewEntry.AssociatedAsset = NewAsset;
	NewEntry.Scope = InScope;
	NewEntry.BundleGroup = InBundleGroup;
	AssociatedDataAssets.Add(NewEntry);
}

void UCGAS_CharacterClassInfo::RemoveAssociatedDataAssetForEditor(TSubclassOf<UDataAsset> InAssetClass)
{
	if (!InAssetClass) return;
	AssociatedDataAssets.RemoveAll([InAssetClass](const FCGAS_AssociatedDataAssetEntry& Entry)
	{
		return Entry.AssetClass && Entry.AssetClass->IsChildOf(InAssetClass);
	});
}

void UCGAS_CharacterClassInfo::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);

	const FName TagName = CharacterTag.GetTagName();
	Context.AddTag(FAssetRegistryTag(CharacterTagAssetRegistryTag,
		TagName.IsNone() ? FString() : TagName.ToString(),
		FAssetRegistryTag::TT_Alphabetical));

	const UEnum* ModeEnum = StaticEnum<ECGAS_CharacterRuntimeMode>();
	const FString ModeStr = ModeEnum ? ModeEnum->GetNameStringByValue(static_cast<int64>(GetRuntimeMode())) : TEXT("FullGAS");
	Context.AddTag(FAssetRegistryTag(RuntimeModeAssetRegistryTag,
		ModeStr,
		FAssetRegistryTag::TT_Alphabetical));

	const UEnum* ArchEnum = StaticEnum<ECGAS_CharacterArchetypeMode>();
	const FString ArchStr = ArchEnum ? ArchEnum->GetNameStringByValue(static_cast<int64>(ArchetypeMode)) : TEXT("ConcreteCharacter");
	Context.AddTag(FAssetRegistryTag(ArchetypeModeAssetRegistryTag,
		ArchStr,
		FAssetRegistryTag::TT_Alphabetical));
}

USGAS_StatRegistry* UCGAS_CharacterClassInfo::ResolveSimStatRegistry() const
{
	if (USGAS_StatRegistry* AssociatedReg = FindAssociatedDataAsset<USGAS_StatRegistry>(true)) return AssociatedReg;

	if (const UCGAS_SimProfile* Sim = GetSimProfile())
	{
		if (USGAS_StatRegistry* SimReg = Sim->ResolveStatRegistry()) return SimReg;
	}

	const UCGAS_DeveloperSettings* Settings = GetDefault<UCGAS_DeveloperSettings>();
	return Settings ? Settings->LoadDefaultSimStatRegistry() : nullptr;
}

void UCGAS_CharacterClassInfo::PostLoad()
{
	Super::PostLoad();
}

void UCGAS_CharacterClassInfo::ResetProfileForMode(ECGAS_CharacterRuntimeMode NewMode)
{
#if WITH_EDITOR
	Modify();
#else
	UE_LOG(LogCoreGAS, Warning, TEXT("[CoreGAS] ResetProfileForMode called at runtime on shared CharacterClassInfo '%s'; mutating DataAssets outside Editor is discouraged."), *GetName());
#endif

	if (NewMode == ECGAS_CharacterRuntimeMode::FullGAS)
	{
		Profile = nullptr;
		UCGAS_FullProfile* Full = GetOrCreateFullProfile();
		Full->AttributeSets.Add(UCGAS_VitalSet::StaticClass());
		Full->AttributeSets.Add(UCGAS_ResourceSet::StaticClass());
		Full->AttributeSets.Add(UCGAS_CombatSet::StaticClass());
		Full->AttributeSets.Add(UCGAS_MovementSet::StaticClass());
		Full->AttributeSets.Add(UCGAS_MetaSet::StaticClass());
		Full->ReplicationMode = EGameplayEffectReplicationMode::Mixed;
	}
	else
	{
		Profile = nullptr;
		UCGAS_SimProfile* Sim = GetOrCreateSimProfile();
		Sim->bAutoSimulate = true;
	}

	SchemaVersion = FMath::Max(SchemaVersion, 4);
#if WITH_EDITOR
	PostEditChange();
	MarkPackageDirty();
#endif
}

#if WITH_EDITOR
EDataValidationResult UCGAS_CharacterClassInfo::IsDataValid(FDataValidationContext& Context) const
{
	// [CGAS-P1-30] 防 AssociatedDataAssets 自引用/互相引用引发级联校验栈溢出
	static thread_local TSet<const UDataAsset*> ActiveValidationSet;
	if (ActiveValidationSet.Contains(this)) return EDataValidationResult::Valid;
	ActiveValidationSet.Add(this);
	ON_SCOPE_EXIT { ActiveValidationSet.Remove(this); };

	EDataValidationResult Result = Super::IsDataValid(Context);

	auto AddError = [&Context, this](const FText& Text)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("CGASValidation", "AssetPrefixFmt", "{0}: {1}"),
			FText::FromString(GetName()),
			Text));
	};

	auto AddWarning = [&Context, this](const FText& Text)
	{
		Context.AddWarning(FText::Format(
			NSLOCTEXT("CGASValidation", "AssetPrefixFmt", "{0}: {1}"),
			FText::FromString(GetName()),
			Text));
	};

	// 1. CharacterTag 唯一性与格式校验
	if (!CharacterTag.IsValid())
	{
		AddWarning(NSLOCTEXT("CGASValidation", "MissingCharacterTag", "角色唯一标签 (CharacterTag) 尚未配置。建议通过工作台顶部一键注册规范的 Characters.* 标签。"));
	}
	else
	{
		// 校验全工程重名冲突 (基于 AssetRegistry 免加载扫描)
		if (FModuleManager::Get().IsModuleLoaded(TEXT("AssetRegistry")))
		{
			IAssetRegistry& AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
			TArray<FAssetData> AssetList;
			AssetRegistry.GetAssetsByClass(UCGAS_CharacterClassInfo::StaticClass()->GetClassPathName(), AssetList);
			const FString CurrentTagStr = CharacterTag.ToString();
			const FSoftObjectPath CurrentPath(this);

			for (const FAssetData& OtherAsset : AssetList)
			{
				if (OtherAsset.GetSoftObjectPath() == CurrentPath) continue;
				FString OtherTagValue;
				if (const UCGAS_CharacterClassInfo* LoadedOther = Cast<UCGAS_CharacterClassInfo>(OtherAsset.FastGetAsset(false)))
				{
					OtherTagValue = LoadedOther->CharacterTag.ToString();
				}
				else
				{
					OtherAsset.GetTagValue(CharacterTagAssetRegistryTag, OtherTagValue);
				}

				if (OtherTagValue == CurrentTagStr)
				{
					AddError(FText::Format(
						NSLOCTEXT("CGASValidation", "DuplicateCharacterTag", "角色标签 [{0}] 与资产 [{1}] 发生冲突！标签必须在全工程保持全局唯一。"),
						FText::FromString(CurrentTagStr),
						FText::FromName(OtherAsset.AssetName)));
					break;
				}
			}
		}
	}

	// 2. 关联 DataAssets 级联校验与重复键检查
	TSet<TSubclassOf<UDataAsset>> SeenClasses;
	for (const FCGAS_AssociatedDataAssetEntry& Entry : AssociatedDataAssets)
	{
		if (!Entry.AssetClass)
		{
			AddError(NSLOCTEXT("CGASValidation", "NullAssociatedAssetClass", "关联数据资产列表中存在未指定 AssetClass 的条目。"));
			continue;
		}

		if (SeenClasses.Contains(Entry.AssetClass))
		{
			AddError(FText::Format(
				NSLOCTEXT("CGASValidation", "DuplicateAssociatedAssetClass", "关联数据资产列表中存在重复的类型 [{0}]。每种业务 DA 每角色只能关联一个。"),
				FText::FromString(Entry.AssetClass->GetName())));
		}
		SeenClasses.Add(Entry.AssetClass);

		// 级联校验关联 DA（由 ClassInfo 统一级联负责，LoadSynchronous 确保无论通过内容浏览器右键还是工作台均能深度校验子 DA）
		if (!Entry.AssociatedAsset.IsNull())
		{
			if (UDataAsset* DA = Entry.AssociatedAsset.LoadSynchronous())
			{
				if (Entry.AssetClass && !DA->IsA(Entry.AssetClass))
				{
					AddError(FText::Format(
						NSLOCTEXT("CGASValidation", "AssociatedAssetClassMismatch", "关联数据资产 [{0}] 的类型 [{1}] 与期望类型 [{2}] 不匹配。"),
						FText::FromString(DA->GetName()),
						FText::FromString(DA->GetClass()->GetName()),
						FText::FromString(Entry.AssetClass->GetName())));
				}

				if (ActiveValidationSet.Contains(DA))
				{
					AddError(FText::Format(
						NSLOCTEXT("CGASValidation", "CircularAssociatedAsset", "关联数据资产 [{0}] 存在循环引用（直接或间接引用了自身），已中断递归校验。"),
						FText::FromString(DA->GetName())));
				}
				else
				{
					ActiveValidationSet.Add(DA);
					ON_SCOPE_EXIT { ActiveValidationSet.Remove(DA); };
					DA->IsDataValid(Context);
				}
			}
			else
			{
				AddError(FText::Format(
					NSLOCTEXT("CGASValidation", "MissingAssociatedAsset", "关联数据资产 [{0}] 无法加载，引用的资产可能已被移动或删除。"),
					FText::FromString(Entry.AssociatedAsset.GetAssetName())));
			}
		}
	}

	// 2.5 PawnConfig、PersonaConfig 与 RandomGeneration 合法性校验
	if (PawnConfig.CollisionRadius <= 0.f)
	{
		AddError(NSLOCTEXT("CGASValidation", "InvalidCollisionRadius", "PawnConfig.CollisionRadius 必须大于 0。"));
	}
	if (PawnConfig.CollisionHalfHeight <= 0.f)
	{
		AddError(NSLOCTEXT("CGASValidation", "InvalidCollisionHalfHeight", "PawnConfig.CollisionHalfHeight 必须大于 0。"));
	}
	if (PawnConfig.MaxMoveSpeed < 0.f || PawnConfig.MoveAcceleration < 0.f || PawnConfig.MoveDeceleration < 0.f || PawnConfig.TurningBoost < 0.f)
	{
		AddError(NSLOCTEXT("CGASValidation", "InvalidMovementParams", "PawnConfig 的移动速度、加减速度及转向助力系数均不能为负数。"));
	}

	auto ValidateSocketAttachments = [&](const TArray<FCGAS_SocketAttachmentEntry>& Attachments, const TCHAR* ListLabel)
	{
		for (int32 AttachIdx = 0; AttachIdx < Attachments.Num(); ++AttachIdx)
		{
			const FCGAS_SocketAttachmentEntry& Attach = Attachments[AttachIdx];
			const bool bHasSM = !Attach.StaticMesh.IsNull();
			const bool bHasSK = !Attach.SkeletalMesh.IsNull();
			if (!bHasSM && !bHasSK)
			{
				AddError(FText::Format(
					NSLOCTEXT("CGASValidation", "EmptySocketAttachment", "{0} 第 {1} 项未指定 StaticMesh 或 SkeletalMesh 挂件资产。"),
					FText::FromString(ListLabel),
					FText::AsNumber(AttachIdx)));
			}
			else if (bHasSM && bHasSK)
			{
				AddWarning(FText::Format(
					NSLOCTEXT("CGASValidation", "BothSocketMeshesSet", "{0} 第 {1} 项同时配置了 StaticMesh 与 SkeletalMesh，运行时仅优先使用 StaticMesh。"),
					FText::FromString(ListLabel),
					FText::AsNumber(AttachIdx)));
			}
			if (Attach.SocketName.IsNone())
			{
				AddWarning(FText::Format(
					NSLOCTEXT("CGASValidation", "EmptySocketName", "{0} 第 {1} 项未配置 SocketName，将挂载到网格体根节点。"),
					FText::FromString(ListLabel),
					FText::AsNumber(AttachIdx)));
			}
		}
	};
	ValidateSocketAttachments(PawnConfig.SocketAttachments, TEXT("PawnConfig.SocketAttachments"));

	if (PersonaConfig.HeightCm <= 0.f || PersonaConfig.ReferenceHeightCm <= 0.f)
	{
		AddError(NSLOCTEXT("CGASValidation", "InvalidPersonaHeight", "PersonaConfig.HeightCm 与 ReferenceHeightCm 必须大于 0。"));
	}
	if (PersonaConfig.WeightKg <= 0.f)
	{
		AddError(NSLOCTEXT("CGASValidation", "InvalidPersonaWeight", "PersonaConfig.WeightKg 必须大于 0。"));
	}
	if (PersonaConfig.Age < 0)
	{
		AddError(NSLOCTEXT("CGASValidation", "InvalidPersonaAge", "PersonaConfig.Age 不能为负数。"));
	}
	if (ArchetypeMode == ECGAS_CharacterArchetypeMode::RandomTemplate)
	{
		if (RandomGeneration.ScaleRange.X <= 0.f || RandomGeneration.ScaleRange.Y < RandomGeneration.ScaleRange.X)
		{
			AddError(NSLOCTEXT("CGASValidation", "InvalidRandomScaleRange", "RandomGeneration.ScaleRange 必须满足 0 < MinScale <= MaxScale。"));
		}
		if (RandomGeneration.AttachmentSpawnChance < 0.f || RandomGeneration.AttachmentSpawnChance > 1.f)
		{
			AddError(NSLOCTEXT("CGASValidation", "InvalidAttachmentChance", "RandomGeneration.AttachmentSpawnChance 必须在 [0.0, 1.0] 范围内。"));
		}
		if (RandomGeneration.bRandomizeGender && (RandomGeneration.MaleGenderWeight + RandomGeneration.FemaleGenderWeight) <= 0.f)
		{
			AddError(NSLOCTEXT("CGASValidation", "InvalidGenderWeights", "RandomGeneration 启用随机性别时，男性与女性权重之和必须大于 0。"));
		}
		if (RandomGeneration.bRandomizeAge && (RandomGeneration.AgeRange.X < 0 || RandomGeneration.AgeRange.Y < RandomGeneration.AgeRange.X))
		{
			AddError(NSLOCTEXT("CGASValidation", "InvalidRandomAgeRange", "RandomGeneration.AgeRange 必须满足 0 <= MinAge <= MaxAge。"));
		}
		if (RandomGeneration.bRandomizeHeight && (RandomGeneration.HeightCmRange.X <= 0.f || RandomGeneration.HeightCmRange.Y < RandomGeneration.HeightCmRange.X))
		{
			AddError(NSLOCTEXT("CGASValidation", "InvalidRandomHeightRange", "RandomGeneration.HeightCmRange 必须满足 0 < MinHeightCm <= MaxHeightCm。"));
		}
		if (RandomGeneration.bRandomizeWeight && (RandomGeneration.WeightKgRange.X <= 0.f || RandomGeneration.WeightKgRange.Y < RandomGeneration.WeightKgRange.X))
		{
			AddError(NSLOCTEXT("CGASValidation", "InvalidRandomWeightRange", "RandomGeneration.WeightKgRange 必须满足 0 < MinWeightKg <= MaxWeightKg。"));
		}
		for (int32 MeshIdx = 0; MeshIdx < RandomGeneration.WeightedMeshPool.Num(); ++MeshIdx)
		{
			const FCGAS_WeightedMeshEntry& MeshEntry = RandomGeneration.WeightedMeshPool[MeshIdx];
			if (MeshEntry.Weight <= 0.f)
			{
				AddError(FText::Format(
					NSLOCTEXT("CGASValidation", "InvalidMeshPoolWeight", "WeightedMeshPool 第 {0} 项的权重必须大于 0。"),
					FText::AsNumber(MeshIdx)));
			}
			if (MeshEntry.SkeletalMesh.IsNull())
			{
				AddWarning(FText::Format(
					NSLOCTEXT("CGASValidation", "EmptyMeshPoolEntry", "WeightedMeshPool 第 {0} 项未指定 SkeletalMesh，抽中时将回退到 PawnConfig.SkeletalMesh。"),
					FText::AsNumber(MeshIdx)));
			}
		}
		ValidateSocketAttachments(RandomGeneration.OptionalAttachmentPool, TEXT("RandomGeneration.OptionalAttachmentPool"));

		if (RandomGeneration.MinRandomPersonalityTags > RandomGeneration.MaxRandomPersonalityTags)
		{
			AddError(NSLOCTEXT("CGASValidation", "InvalidPersonalityTagCountRange", "RandomGeneration.MinRandomPersonalityTags 不能大于 MaxRandomPersonalityTags。"));
		}
		for (int32 TagIdx = 0; TagIdx < RandomGeneration.RandomPersonalityTagPool.Num(); ++TagIdx)
		{
			const FCGAS_WeightedPersonalityTagEntry& TagEntry = RandomGeneration.RandomPersonalityTagPool[TagIdx];
			if (!TagEntry.PersonalityTag.IsValid())
			{
				AddError(FText::Format(
					NSLOCTEXT("CGASValidation", "InvalidRandomPersonalityTag", "RandomPersonalityTagPool 第 {0} 项的 PersonalityTag 为空。"),
					FText::AsNumber(TagIdx)));
			}
			if (TagEntry.Weight <= 0.f)
			{
				AddError(FText::Format(
					NSLOCTEXT("CGASValidation", "InvalidRandomPersonalityTagWeight", "RandomPersonalityTagPool 第 {0} 项的权重必须大于 0。"),
					FText::AsNumber(TagIdx)));
			}
		}
	}

	// 3. Profile 深度校验
	if (!Profile)
	{
		AddError(NSLOCTEXT("CGASValidation", "NullProfile", "Profile 实例为空，角色无法被任何运行时路径初始化。"));
		return EDataValidationResult::Invalid;
	}

	if (const UCGAS_FullProfile* Full = GetFullProfile())
	{
		if (Full->AttributeSets.IsEmpty())
		{
			AddError(NSLOCTEXT("CGASValidation", "EmptyAttributeSets", "FullGAS 必须至少配置一个 AttributeSet (如 VitalSet)。"));
		}
		else if (Full->DefaultAttributes.IsNull())
		{
			AddWarning(NSLOCTEXT("CGASValidation", "EmptyAttributes", "FullGAS 未配置 DefaultAttributes GE。"));
		}

		if (Full->DefaultAbilities.IsEmpty())
		{
			AddWarning(NSLOCTEXT("CGASValidation", "EmptyAbilities", "FullGAS 未配置任何默认授予能力 (DefaultAbilities)。"));
		}

		for (int32 Index = 0; Index < Full->InitialAttributeOverrides.Num(); ++Index)
		{
			if (!Full->InitialAttributeOverrides[Index].Attribute.IsValid())
			{
				AddError(FText::Format(
					NSLOCTEXT("CGASValidation", "InvalidInitialAttribute", "InitialAttributeOverrides 第 {0} 项的属性 (Attribute) 无效。"),
					FText::AsNumber(Index)));
			}
		}

		for (int32 Index = 0; Index < Full->DefaultAbilities.Num(); ++Index)
		{
			const FCGAS_GrantedAbility& Ability = Full->DefaultAbilities[Index];
			if (Ability.AbilityClass.IsNull())
			{
				AddError(FText::Format(
					NSLOCTEXT("CGASValidation", "NullAbilityClass", "能力列表第 {0} 项的 AbilityClass 为空。"),
					FText::AsNumber(Index)));
			}
		}

		if (ArchetypeMode == ECGAS_CharacterArchetypeMode::RandomTemplate)
		{
			if (Full->MinRandomAbilitiesToGrant > Full->MaxRandomAbilitiesToGrant)
			{
				AddError(NSLOCTEXT("CGASValidation", "InvalidRandomAbilityCountRange", "FullProfile.MinRandomAbilitiesToGrant 不能大于 MaxRandomAbilitiesToGrant。"));
			}
			for (int32 Index = 0; Index < Full->RandomAbilityPool.Num(); ++Index)
			{
				const FCGAS_WeightedAbilityEntry& Entry = Full->RandomAbilityPool[Index];
				if (Entry.Ability.AbilityClass.IsNull())
				{
					AddError(FText::Format(
						NSLOCTEXT("CGASValidation", "NullRandomAbilityClass", "RandomAbilityPool 第 {0} 项的 AbilityClass 为空。"),
						FText::AsNumber(Index)));
				}
				if (Entry.Weight <= 0.f)
				{
					AddError(FText::Format(
						NSLOCTEXT("CGASValidation", "InvalidRandomAbilityWeight", "RandomAbilityPool 第 {0} 项的权重必须大于 0。"),
						FText::AsNumber(Index)));
				}
			}
		}
	}
	else if (const UCGAS_SimProfile* Sim = GetSimProfile())
	{
		const USGAS_StatRegistry* StatRegistry = Sim->ResolveStatRegistry();
		const USGAS_TagRegistry* TagRegistry = GetDefault<UCGAS_DeveloperSettings>()->LoadDefaultSimTagRegistry();

		if (!StatRegistry)
		{
			AddError(NSLOCTEXT("CGASValidation", "MissingStatRegistry", "SimGAS 无法解析 NPC 属性注册表 (StatRegistry)。"));
		}
		else
		{
			// [CGAS-P2-23] 统一校验所有旧版与自定义 StatId
			for (const TPair<FSGAS_StatId, uint8>& Pair : Sim->InitialStatOverrides)
			{
				if (!Pair.Key.IsValid())
				{
					AddError(NSLOCTEXT("CGASValidation", "InvalidSimStatOverrideKey", "SimProfile.InitialStatOverrides 中存在无效的空 StatId。"));
					continue;
				}
				if (!StatRegistry->HasStat(Pair.Key))
				{
					AddWarning(FText::Format(
						NSLOCTEXT("CGASValidation", "UnregisteredSimStatOverride", "NPC 初始属性覆盖 {0} 未在当前 StatRegistry 中注册。"),
						FText::FromString(Pair.Key.ToString())));
					continue;
				}
				const uint8 MaxVal = StatRegistry->GetMaxValueById(Pair.Key);
				if (Pair.Value > MaxVal)
				{
					AddError(FText::Format(
						NSLOCTEXT("CGASValidation", "SimStatAboveMax",
							"NPC 属性 {0} 的初始值 {1} 超过属性表最大值 {2}。"),
						FText::FromString(Pair.Key.ToString()),
						FText::AsNumber(Pair.Value),
						FText::AsNumber(MaxVal)));
				}
			}

			if (ArchetypeMode == ECGAS_CharacterArchetypeMode::RandomTemplate)
			{
				for (const TPair<FSGAS_StatId, FCGAS_SimStatRange>& RangePair : Sim->RandomStatRanges)
				{
					if (!RangePair.Key.IsValid())
					{
						AddError(NSLOCTEXT("CGASValidation", "InvalidSimRandomStatKey", "SimProfile.RandomStatRanges 中存在无效的空 StatId。"));
						continue;
					}
					if (RangePair.Value.MinValue > RangePair.Value.MaxValue)
					{
						AddError(FText::Format(
							NSLOCTEXT("CGASValidation", "InvalidSimRandomStatRange", "NPC 随机属性 {0} 的 MinValue ({1}) 大于 MaxValue ({2})。"),
							FText::FromString(RangePair.Key.ToString()),
							FText::AsNumber(RangePair.Value.MinValue),
							FText::AsNumber(RangePair.Value.MaxValue)));
					}
					if (StatRegistry->HasStat(RangePair.Key))
					{
						const uint8 MaxVal = StatRegistry->GetMaxValueById(RangePair.Key);
						if (RangePair.Value.MaxValue > MaxVal)
						{
							AddError(FText::Format(
								NSLOCTEXT("CGASValidation", "SimRandomStatAboveMax", "NPC 随机属性 {0} 的随机上限 ({1}) 超过属性表最大值 {2}。"),
								FText::FromString(RangePair.Key.ToString()),
								FText::AsNumber(RangePair.Value.MaxValue),
								FText::AsNumber(MaxVal)));
						}
					}
				}
			}
		}

		if (ArchetypeMode == ECGAS_CharacterArchetypeMode::RandomTemplate)
		{
			if (Sim->MinRandomTagsToGrant > Sim->MaxRandomTagsToGrant)
			{
				AddError(NSLOCTEXT("CGASValidation", "InvalidRandomSimTagCountRange", "SimProfile.MinRandomTagsToGrant 不能大于 MaxRandomTagsToGrant。"));
			}
			for (int32 TagIdx = 0; TagIdx < Sim->RandomSimTagPool.Num(); ++TagIdx)
			{
				const FCGAS_WeightedSimTagEntry& TagEntry = Sim->RandomSimTagPool[TagIdx];
				if (!TagEntry.Tag.IsValid())
				{
					AddError(FText::Format(
						NSLOCTEXT("CGASValidation", "InvalidRandomSimTag", "RandomSimTagPool 第 {0} 项的 Tag 为空。"),
						FText::AsNumber(TagIdx)));
				}
				else if (TagRegistry && TagRegistry->GetBitIndex(TagEntry.Tag) == INDEX_NONE)
				{
					AddError(FText::Format(
						NSLOCTEXT("CGASValidation", "UnmappedRandomSimTag", "RandomSimTagPool 第 {0} 项的标签 {1} 不在自动位图映射中。"),
						FText::AsNumber(TagIdx),
						FText::FromName(TagEntry.Tag.GetTagName())));
				}
				if (TagEntry.Weight <= 0.f)
				{
					AddError(FText::Format(
						NSLOCTEXT("CGASValidation", "InvalidRandomSimTagWeight", "RandomSimTagPool 第 {0} 项的权重必须大于 0。"),
						FText::AsNumber(TagIdx)));
				}
			}
		}

		if (TagRegistry)
		{
			for (const FGameplayTag& Tag : Sim->InitialTags)
			{
				if (TagRegistry->GetBitIndex(Tag) == INDEX_NONE)
				{
					AddError(FText::Format(
						NSLOCTEXT("CGASValidation", "UnmappedInitialTag",
							"NPC 初始标签 {0} 不在自动位图映射中。"),
						FText::FromName(Tag.GetTagName())));
				}
				else if (TagRegistry->IsTagDeprecated(Tag))
				{
					AddWarning(FText::Format(
						NSLOCTEXT("CGASValidation", "DeprecatedInitialTag",
							"NPC 初始标签 {0} 已被标记为废弃 (Deprecated)，请及时替换或移除。"),
						FText::FromName(Tag.GetTagName())));
				}
			}
		}

		// [CGAS-P2-23] ThresholdRuleSets 空资产与迟滞死锁校验独立于 TagRegistry 执行，避免缺失 TagRegistry 时漏检
		for (const TSoftObjectPtr<USGAS_StatThresholdRuleSet>& SoftRuleSet : Sim->ThresholdRuleSets)
		{
			const USGAS_StatThresholdRuleSet* RuleSet = SoftRuleSet.LoadSynchronous();
			if (!RuleSet)
			{
				AddError(NSLOCTEXT("CGASValidation", "NullThresholdRuleSet",
					"NPC 阈值规则集列表中存在空资产。"));
				continue;
			}

			for (const FSGAS_StatThreshold& Rule : RuleSet->ThresholdRules)
			{
				if (TagRegistry && Rule.TagToApply.IsValid())
				{
					if (TagRegistry->GetBitIndex(Rule.TagToApply) == INDEX_NONE)
					{
						AddError(FText::Format(
							NSLOCTEXT("CGASValidation", "UnmappedThresholdTag",
								"规则集 {0} 使用的标签 {1} 不在自动位图映射中。"),
							FText::FromString(RuleSet->GetName()),
							FText::FromName(Rule.TagToApply.GetTagName())));
					}
					else if (TagRegistry->IsTagDeprecated(Rule.TagToApply))
					{
						AddWarning(FText::Format(
							NSLOCTEXT("CGASValidation", "DeprecatedThresholdTag",
								"规则集 {0} 中的标签 {1} 已被标记为废弃 (Deprecated)。"),
							FText::FromString(RuleSet->GetName()),
							FText::FromName(Rule.TagToApply.GetTagName())));
					}
				}

				const FSGAS_StatId ResolvedStat = Rule.GetResolvedStatId();
				const FString StatDisplayStr = ResolvedStat.IsValid() ? ResolvedStat.ToString() : UEnum::GetValueAsString(Rule.Stat);

				// 迟滞防抖区间死锁/颠倒深度校验 (Hysteresis Inversion Check)
				if (Rule.Comparison == ESGAS_ThresholdComparison::GreaterOrEqual || Rule.Comparison == ESGAS_ThresholdComparison::Greater)
				{
					if (Rule.ExitThreshold > Rule.EnterThreshold)
					{
						AddError(FText::Format(
							NSLOCTEXT("CGASValidation", "HysteresisInversionGTE",
								"规则集 {0} 中属性 {1} 的规则退出阈值 ({2}) 大于进入阈值 ({3})，构成逻辑颠倒死锁！"),
							FText::FromString(RuleSet->GetName()),
							FText::FromString(StatDisplayStr),
							FText::AsNumber(Rule.ExitThreshold),
							FText::AsNumber(Rule.EnterThreshold)));
					}
				}
				else if (Rule.Comparison == ESGAS_ThresholdComparison::LessOrEqual || Rule.Comparison == ESGAS_ThresholdComparison::Less)
				{
					if (Rule.ExitThreshold < Rule.EnterThreshold)
					{
						AddError(FText::Format(
							NSLOCTEXT("CGASValidation", "HysteresisInversionLTE",
								"规则集 {0} 中属性 {1} 的规则退出阈值 ({2}) 小于进入阈值 ({3})，构成逻辑颠倒死锁！"),
							FText::FromString(RuleSet->GetName()),
							FText::FromString(StatDisplayStr),
							FText::AsNumber(Rule.ExitThreshold),
							FText::AsNumber(Rule.EnterThreshold)));
					}
				}

				if (Rule.EnterThreshold == Rule.ExitThreshold)
				{
					AddWarning(FText::Format(
						NSLOCTEXT("CGASValidation", "HysteresisZeroWarning",
							"规则集 {0} 中属性 {1} 的进入与退出阈值相同 ({2})，未开启迟滞死区，数值在边界微小波动时可能引发高频状态闪烁。"),
						FText::FromString(RuleSet->GetName()),
						FText::FromString(StatDisplayStr),
						FText::AsNumber(Rule.EnterThreshold)));
				}
			}
		}

		// 动态晋升 FullGAS 配置校验 (Schema V3 健壮性保障)
		if (Sim->bSupportsPromotionToFullGAS)
		{
			if (!Sim->PromotionFullProfile)
			{
				AddError(NSLOCTEXT("CGASValidation", "MissingPromotionFullProfile",
					"SimProfile 启用了动态晋升 (bSupportsPromotionToFullGAS)，但未配置 PromotionFullProfile 战斗配置。"));
			}
			else
			{
				if (Sim->PromotionFullProfile->AttributeSets.IsEmpty())
				{
					AddError(NSLOCTEXT("CGASValidation", "EmptyPromotionAttributeSets",
						"PromotionFullProfile 必须至少配置一个 AttributeSet (如 VitalSet)。"));
				}

				for (int32 Index = 0; Index < Sim->PromotionFullProfile->DefaultAbilities.Num(); ++Index)
				{
					const FCGAS_GrantedAbility& Ability = Sim->PromotionFullProfile->DefaultAbilities[Index];
					if (Ability.AbilityClass.IsNull())
					{
						AddError(FText::Format(
							NSLOCTEXT("CGASValidation", "NullPromotionAbilityClass",
								"PromotionFullProfile 能力列表第 {0} 项的 AbilityClass 为空。"),
							FText::AsNumber(Index)));
					}
				}
			}
		}
	}

	if (Context.GetNumErrors() > 0)
	{
		Result = EDataValidationResult::Invalid;
	}
	else
	{
		Result = EDataValidationResult::Valid;
	}

	return Result;
}
#endif
