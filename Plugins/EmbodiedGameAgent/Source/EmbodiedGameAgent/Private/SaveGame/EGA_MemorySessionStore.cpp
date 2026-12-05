// Copyright Cooker Project. All Rights Reserved.

#include "SaveGame/EGA_MemorySessionStore.h"

#include "EmbodiedGameAgent.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeRWLock.h"
#include "SQLiteDatabase.h"
#include "SQLitePreparedStatement.h"

namespace EGA_SQLiteStoreInternal
{
	static constexpr int32 MinValidSQLiteHeaderBytes = 100;
	static constexpr ANSICHAR SQLiteHeaderMagic[16] =
	{
		'S', 'Q', 'L', 'i', 't', 'e', ' ', 'f', 'o', 'r', 'm', 'a', 't', ' ', '3', '\0'
	};

	struct FRequiredTableSchema
	{
		const TCHAR* TableName;
		TArray<const TCHAR*> RequiredColumns;
	};

	static const TArray<FRequiredTableSchema>& GetRequiredSchemaSpec()
	{
		static const TArray<FRequiredTableSchema> Spec = {
			{
				TEXT("NPC_Cognitive_Profile"),
				{ TEXT("NPC_ID"), TEXT("Tomorrow_Goal_Tag"), TEXT("Needs_Consolidation"), TEXT("Last_Consolidated_Day") }
			},
			{
				TEXT("NPC_Subject_Relations"),
				{ TEXT("NPC_ID"), TEXT("Subject_Key"), TEXT("Impression_80"), TEXT("Fear"), TEXT("Respect"), TEXT("Disgust"), TEXT("Consecutive_Repeats"), TEXT("Ignore_Until_Sec") }
			},
			{
				TEXT("NPC_Episodic_Memory"),
				{ TEXT("NPC_ID"), TEXT("Slot_Index"), TEXT("Event_ID"), TEXT("Subject_Key"), TEXT("Summary"), TEXT("Initial_Importance"), TEXT("Current_Retention"), TEXT("Permanent_Locked"), TEXT("Source_Type"), TEXT("Source_Weight"), TEXT("Source_NPC_ID"), TEXT("Verb_Tag"), TEXT("Location_Tag"), TEXT("Appearance_Tags"), TEXT("Created_Day"), TEXT("Last_Reinforced_Day") }
			},
			{
				TEXT("NPC_Pending_Inbox"),
				{ TEXT("Inbox_ID"), TEXT("Receiver_NPC_ID"), TEXT("Sender_NPC_ID"), TEXT("Event_ID"), TEXT("Subject_Key"), TEXT("Rumor_Summary"), TEXT("Perceived_Importance"), TEXT("Source_Type"), TEXT("Verb_Tag"), TEXT("Location_Tag"), TEXT("Appearance_Tags"), TEXT("Conflicts_Existing"), TEXT("Received_Day") }
			},
			{
				TEXT("Region_Epithets"),
				{ TEXT("Region_Tag"), TEXT("Subject_Key"), TEXT("Epithet_Title"), TEXT("Reputation_Score"), TEXT("Appearance_Tags"), TEXT("Updated_Day") }
			}
		};
		return Spec;
	}

	static const TArray<FRequiredTableSchema>& GetRequiredSchemaSpecV2Additions()
	{
		static const TArray<FRequiredTableSchema> SpecV2 = {
			{
				TEXT("NPC_Episodic_Memory"),
				{ TEXT("Hearsay_Hop_Count"), TEXT("Rumor_Distortion_Tag") }
			},
			{
				TEXT("NPC_Commitments"),
				{ TEXT("Commitment_ID"), TEXT("Promisor_ID"), TEXT("Promisee_Key"), TEXT("Kind"), TEXT("Item_ID"), TEXT("Quantity"), TEXT("Agreed_Price"), TEXT("Location_Tag"), TEXT("Due_Day"), TEXT("Due_Hour"), TEXT("Status"), TEXT("Notes"), TEXT("Created_Day") }
			},
			{
				TEXT("NPC_Debt_Ledger"),
				{ TEXT("Debt_ID"), TEXT("Debtor_ID"), TEXT("Creditor_ID"), TEXT("Amount_Coins"), TEXT("Item_Reason"), TEXT("Created_Day"), TEXT("Due_Day"), TEXT("Status") }
			}
		};
		return SpecV2;
	}

	static FString MakeUniqueSiblingTempPath(const FString& BaseDbPath, const TCHAR* Tag)
	{
		return FString::Printf(TEXT("%s.%s_%s"), *BaseDbPath, Tag, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	}

	static void MoveSidecarFilesIfPresent(const FString& SourceDbPath, const FString& DestDbPath)
	{
		IFileManager& FileMgr = IFileManager::Get();
		static const TCHAR* Suffixes[] = { TEXT("-wal"), TEXT("-shm"), TEXT("-journal") };
		for (const TCHAR* Suffix : Suffixes)
		{
			const FString Src = SourceDbPath + Suffix;
			const FString Dst = DestDbPath + Suffix;
			if (FileMgr.FileExists(*Src))
			{
				FileMgr.Move(*Dst, *Src, true, true, false, false);
			}
		}
	}

	static bool VerifySchemaSpecList(FSQLiteDatabase& Db, const TArray<FRequiredTableSchema>& SpecList, FString& OutError)
	{
		for (const FRequiredTableSchema& TableSpec : SpecList)
		{
			const FString PragmaSql = FString::Printf(TEXT("PRAGMA table_info(%s);"), TableSpec.TableName);
			TSet<FString> FoundColumnsLower;
			const int64 RowCount = Db.Execute(
				*PragmaSql,
				[&FoundColumnsLower](const FSQLitePreparedStatement& Stmt)
				{
					FString ColName;
					Stmt.GetColumnValueByIndex(1, ColName);
					if (!ColName.IsEmpty()) FoundColumnsLower.Add(ColName.ToLower());
					return ESQLitePreparedStatementExecuteRowResult::Continue;
				});

			if (RowCount == INDEX_NONE || FoundColumnsLower.IsEmpty())
			{
				OutError = FString::Printf(TEXT("MissingRequiredTable: %s"), TableSpec.TableName);
				return false;
			}

			for (const TCHAR* RequiredCol : TableSpec.RequiredColumns)
			{
				if (!FoundColumnsLower.Contains(FString(RequiredCol).ToLower()))
				{
					OutError = FString::Printf(TEXT("MissingRequiredColumn: %s.%s"), TableSpec.TableName, RequiredCol);
					return false;
				}
			}
		}
		return true;
	}

	static bool VerifyRequiredTablesAndColumns(FSQLiteDatabase& Db, int32 DbUserVersion, FString& OutError)
	{
		if (!VerifySchemaSpecList(Db, GetRequiredSchemaSpec(), OutError)) return false;
		if (DbUserVersion >= 2 && !VerifySchemaSpecList(Db, GetRequiredSchemaSpecV2Additions(), OutError)) return false;
		return true;
	}

	static bool HasTableColumn(FSQLiteDatabase& Db, const TCHAR* TableName, const TCHAR* ColumnName)
	{
		const FString PragmaSql = FString::Printf(TEXT("PRAGMA table_info(%s);"), TableName);
		const FString TargetLower = FString(ColumnName).ToLower();
		bool bFound = false;
		Db.Execute(
			*PragmaSql,
			[&TargetLower, &bFound](const FSQLitePreparedStatement& Stmt)
			{
				FString ColName;
				Stmt.GetColumnValueByIndex(1, ColName);
				if (ColName.ToLower() == TargetLower)
				{
					bFound = true;
					return ESQLitePreparedStatementExecuteRowResult::Stop;
				}
				return ESQLitePreparedStatementExecuteRowResult::Continue;
			});
		return bFound;
	}

	static bool ValidateExistingDatabaseReadOnly(
		FSQLiteDatabase& Db,
		int32 ExpectedOuterVersionOrZero,
		FString& OutError,
		int32* OutDetectedUserVersion = nullptr)
	{
		if (OutDetectedUserVersion) *OutDetectedUserVersion = 0;

		int32 DbUserVersion = 0;
		if (!Db.GetUserVersion(DbUserVersion))
		{
			OutError = TEXT("FailedReadingUserVersion");
			return false;
		}
		if (OutDetectedUserVersion) *OutDetectedUserVersion = DbUserVersion;

		if (DbUserVersion < FEGA_SaveGameMemoryBlob::MinSupportedSchemaVersion
			|| DbUserVersion > FEGA_SaveGameMemoryBlob::CurrentSchemaVersion)
		{
			OutError = FString::Printf(
				TEXT("UnsupportedSchemaVersion: %d (supported %d..%d)"),
				DbUserVersion,
				FEGA_SaveGameMemoryBlob::MinSupportedSchemaVersion,
				FEGA_SaveGameMemoryBlob::CurrentSchemaVersion);
			return false;
		}

		if (ExpectedOuterVersionOrZero > 0 && DbUserVersion != ExpectedOuterVersionOrZero)
		{
			OutError = FString::Printf(
				TEXT("SchemaVersionMismatch: outer=%d inner=%d"),
				ExpectedOuterVersionOrZero,
				DbUserVersion);
			return false;
		}

		if (!Db.PerformQuickIntegrityCheck())
		{
			OutError = TEXT("IntegrityCheckFailed");
			return false;
		}

		return VerifyRequiredTablesAndColumns(Db, DbUserVersion, OutError);
	}

	static bool ExecuteV2LedgerTablesDdl(FSQLiteDatabase& Db)
	{
		return Db.Execute(TEXT(
				"CREATE TABLE IF NOT EXISTS NPC_Commitments ("
				"Commitment_ID TEXT PRIMARY KEY, "
				"Promisor_ID TEXT NOT NULL, "
				"Promisee_Key TEXT NOT NULL, "
				"Kind INTEGER NOT NULL, "
				"Item_ID TEXT NOT NULL DEFAULT '', "
				"Quantity INTEGER NOT NULL DEFAULT 1, "
				"Agreed_Price INTEGER NOT NULL DEFAULT 0, "
				"Location_Tag TEXT NOT NULL DEFAULT '', "
				"Due_Day INTEGER NOT NULL, "
				"Due_Hour REAL NOT NULL, "
				"Status INTEGER NOT NULL DEFAULT 0, "
				"Notes TEXT NOT NULL DEFAULT '', "
				"Created_Day INTEGER NOT NULL DEFAULT 1);"))
			&& Db.Execute(TEXT(
				"CREATE INDEX IF NOT EXISTS idx_commitments_promisor_status "
				"ON NPC_Commitments(Promisor_ID, Status);"))
			&& Db.Execute(TEXT(
				"CREATE INDEX IF NOT EXISTS idx_commitments_promisee_status "
				"ON NPC_Commitments(Promisee_Key, Status);"))
			&& Db.Execute(TEXT(
				"CREATE TABLE IF NOT EXISTS NPC_Debt_Ledger ("
				"Debt_ID TEXT PRIMARY KEY, "
				"Debtor_ID TEXT NOT NULL, "
				"Creditor_ID TEXT NOT NULL, "
				"Amount_Coins INTEGER NOT NULL, "
				"Item_Reason TEXT NOT NULL DEFAULT '', "
				"Created_Day INTEGER NOT NULL, "
				"Due_Day INTEGER NOT NULL, "
				"Status INTEGER NOT NULL DEFAULT 0);"))
			&& Db.Execute(TEXT(
				"CREATE INDEX IF NOT EXISTS idx_debt_creditor_status "
				"ON NPC_Debt_Ledger(Creditor_ID, Status);"))
			&& Db.Execute(TEXT(
				"CREATE INDEX IF NOT EXISTS idx_debt_debtor_status "
				"ON NPC_Debt_Ledger(Debtor_ID, Status);"));
	}

	static bool MigrateSchemaV1ToV2InTransaction(FSQLiteDatabase& Db, FString& OutError)
	{
		if (!Db.Execute(TEXT("BEGIN IMMEDIATE TRANSACTION;")))
		{
			OutError = FString::Printf(TEXT("BeginV1ToV2MigrationTxFailed: %s"), *Db.GetLastError());
			return false;
		}

		bool bMigrationOk = true;
		if (!HasTableColumn(Db, TEXT("NPC_Episodic_Memory"), TEXT("Hearsay_Hop_Count")))
		{
			bMigrationOk = bMigrationOk && Db.Execute(TEXT(
				"ALTER TABLE NPC_Episodic_Memory ADD COLUMN Hearsay_Hop_Count INTEGER NOT NULL DEFAULT 0;"));
		}
		if (!HasTableColumn(Db, TEXT("NPC_Episodic_Memory"), TEXT("Rumor_Distortion_Tag")))
		{
			bMigrationOk = bMigrationOk && Db.Execute(TEXT(
				"ALTER TABLE NPC_Episodic_Memory ADD COLUMN Rumor_Distortion_Tag TEXT NOT NULL DEFAULT '';"));
		}

		bMigrationOk = bMigrationOk
			&& ExecuteV2LedgerTablesDdl(Db)
			&& Db.SetUserVersion(FEGA_SaveGameMemoryBlob::CurrentSchemaVersion);

		if (!bMigrationOk || !Db.Execute(TEXT("COMMIT;")))
		{
			OutError = FString::Printf(TEXT("MigrateV1ToV2Failed: %s"), *Db.GetLastError());
			Db.Execute(TEXT("ROLLBACK;"));
			return false;
		}

		int32 VerifiedVersion = 0;
		if (!Db.GetUserVersion(VerifiedVersion) || VerifiedVersion != FEGA_SaveGameMemoryBlob::CurrentSchemaVersion)
		{
			OutError = TEXT("VerifyV1ToV2UserVersionFailed");
			return false;
		}

		return VerifyRequiredTablesAndColumns(Db, VerifiedVersion, OutError);
	}

	static bool InitializeEmptyDatabaseSchemaInTransaction(FSQLiteDatabase& Db, FString& OutError)
	{
		if (!Db.Execute(TEXT("BEGIN IMMEDIATE TRANSACTION;")))
		{
			OutError = FString::Printf(TEXT("BeginSchemaTxFailed: %s"), *Db.GetLastError());
			return false;
		}

		const bool bDdlOk =
			Db.Execute(TEXT(
				"CREATE TABLE IF NOT EXISTS NPC_Cognitive_Profile ("
				"NPC_ID TEXT PRIMARY KEY, "
				"Tomorrow_Goal_Tag TEXT NOT NULL DEFAULT '', "
				"Needs_Consolidation INTEGER NOT NULL DEFAULT 0, "
				"Last_Consolidated_Day INTEGER NOT NULL DEFAULT 0);"))
			&& Db.Execute(TEXT(
				"CREATE TABLE IF NOT EXISTS NPC_Subject_Relations ("
				"NPC_ID TEXT NOT NULL, "
				"Subject_Key TEXT NOT NULL, "
				"Impression_80 TEXT NOT NULL DEFAULT '', "
				"Fear REAL NOT NULL DEFAULT 0.0, "
				"Respect REAL NOT NULL DEFAULT 0.0, "
				"Disgust REAL NOT NULL DEFAULT 0.0, "
				"Consecutive_Repeats INTEGER NOT NULL DEFAULT 0, "
				"Ignore_Until_Sec REAL NOT NULL DEFAULT 0.0, "
				"PRIMARY KEY(NPC_ID, Subject_Key));"))
			&& Db.Execute(TEXT(
				"CREATE TABLE IF NOT EXISTS NPC_Episodic_Memory ("
				"NPC_ID TEXT NOT NULL, "
				"Slot_Index INTEGER NOT NULL CHECK(Slot_Index >= 0 AND Slot_Index < 8), "
				"Event_ID TEXT NOT NULL DEFAULT '', "
				"Subject_Key TEXT NOT NULL DEFAULT '', "
				"Summary TEXT NOT NULL DEFAULT '', "
				"Initial_Importance REAL NOT NULL DEFAULT 0.0, "
				"Current_Retention REAL NOT NULL DEFAULT 0.0, "
				"Permanent_Locked INTEGER NOT NULL DEFAULT 0, "
				"Source_Type INTEGER NOT NULL DEFAULT 0, "
				"Source_Weight REAL NOT NULL DEFAULT 1.0, "
				"Source_NPC_ID TEXT NOT NULL DEFAULT '', "
				"Verb_Tag TEXT NOT NULL DEFAULT '', "
				"Location_Tag TEXT NOT NULL DEFAULT '', "
				"Appearance_Tags TEXT NOT NULL DEFAULT '', "
				"Created_Day INTEGER NOT NULL DEFAULT 0, "
				"Last_Reinforced_Day INTEGER NOT NULL DEFAULT 0, "
				"Hearsay_Hop_Count INTEGER NOT NULL DEFAULT 0, "
				"Rumor_Distortion_Tag TEXT NOT NULL DEFAULT '', "
				"PRIMARY KEY(NPC_ID, Slot_Index));"))
			&& Db.Execute(TEXT(
				"CREATE TABLE IF NOT EXISTS NPC_Pending_Inbox ("
				"Inbox_ID INTEGER PRIMARY KEY AUTOINCREMENT, "
				"Receiver_NPC_ID TEXT NOT NULL, "
				"Sender_NPC_ID TEXT NOT NULL DEFAULT '', "
				"Event_ID TEXT NOT NULL DEFAULT '', "
				"Subject_Key TEXT NOT NULL DEFAULT '', "
				"Rumor_Summary TEXT NOT NULL DEFAULT '', "
				"Perceived_Importance REAL NOT NULL DEFAULT 0.0, "
				"Source_Type INTEGER NOT NULL DEFAULT 0, "
				"Verb_Tag TEXT NOT NULL DEFAULT '', "
				"Location_Tag TEXT NOT NULL DEFAULT '', "
				"Appearance_Tags TEXT NOT NULL DEFAULT '', "
				"Conflicts_Existing INTEGER NOT NULL DEFAULT 0, "
				"Received_Day INTEGER NOT NULL DEFAULT 0);"))
			&& Db.Execute(TEXT(
				"CREATE INDEX IF NOT EXISTS idx_pending_inbox_receiver "
				"ON NPC_Pending_Inbox(Receiver_NPC_ID, Inbox_ID);"))
			&& Db.Execute(TEXT(
				"CREATE TABLE IF NOT EXISTS Region_Epithets ("
				"Region_Tag TEXT NOT NULL, "
				"Subject_Key TEXT NOT NULL, "
				"Epithet_Title TEXT NOT NULL DEFAULT '', "
				"Reputation_Score REAL NOT NULL DEFAULT 0.0, "
				"Appearance_Tags TEXT NOT NULL DEFAULT '', "
				"Updated_Day INTEGER NOT NULL DEFAULT 0, "
				"PRIMARY KEY(Region_Tag, Subject_Key));"))
			&& ExecuteV2LedgerTablesDdl(Db)
			&& Db.SetUserVersion(FEGA_SaveGameMemoryBlob::CurrentSchemaVersion);

		if (!bDdlOk || !Db.Execute(TEXT("COMMIT;")))
		{
			OutError = FString::Printf(TEXT("InitializeSchemaFailed: %s"), *Db.GetLastError());
			Db.Execute(TEXT("ROLLBACK;"));
			return false;
		}

		int32 VerifiedVersion = 0;
		if (!Db.GetUserVersion(VerifiedVersion) || VerifiedVersion != FEGA_SaveGameMemoryBlob::CurrentSchemaVersion)
		{
			OutError = TEXT("VerifySchemaVersionWritebackFailed");
			return false;
		}

		return true;
	}

	static bool CheckpointTruncateAndVerify(FSQLiteDatabase& Db, FString& OutError)
	{
		int32 CheckpointBusy = 0;
		const int64 CheckpointRows = Db.Execute(
			TEXT("PRAGMA wal_checkpoint(TRUNCATE);"),
			[&CheckpointBusy](const FSQLitePreparedStatement& Stmt)
			{
				Stmt.GetColumnValueByIndex(0, CheckpointBusy);
				return ESQLitePreparedStatementExecuteRowResult::Continue;
			});

		if (CheckpointRows == INDEX_NONE || CheckpointBusy != 0)
		{
			OutError = FString::Printf(TEXT("CheckpointTruncateFailedOrBusy: busy=%d err=%s"), CheckpointBusy, *Db.GetLastError());
			return false;
		}
		return true;
	}

	static FString NameToColumnString(FName Value)
	{
		if (Value.IsNone()) return FString();
		return Value.ToString();
	}

	static bool BindColumnText(FSQLitePreparedStatement& Stmt, int32 BindingIndex, const FString& Value)
	{
		return Stmt.SetBindingValueByIndex(BindingIndex, *Value);
	}

	static FName ColumnStringToName(const FString& Stored)
	{
		if (Stored.IsEmpty() || Stored.Equals(TEXT("None"), ESearchCase::IgnoreCase)) return NAME_None;
		return FName(*Stored);
	}

	static EEGA_EpistemicSourceType IntToEpistemicSource(int32 RawValue)
	{
		if (RawValue < 0 || RawValue > static_cast<int32>(EEGA_EpistemicSourceType::UnverifiedPlayerClaim)) return EEGA_EpistemicSourceType::SecondHandGossip;
		return static_cast<EEGA_EpistemicSourceType>(RawValue);
	}

	static EEGA_CommitmentKind IntToCommitmentKind(int32 RawValue)
	{
		if (RawValue < 0 || RawValue > static_cast<int32>(EEGA_CommitmentKind::Escort)) return EEGA_CommitmentKind::DeliverItem;
		return static_cast<EEGA_CommitmentKind>(RawValue);
	}

	static EEGA_CommitmentStatus IntToCommitmentStatus(int32 RawValue)
	{
		if (RawValue < 0 || RawValue > static_cast<int32>(EEGA_CommitmentStatus::Broken)) return EEGA_CommitmentStatus::Active;
		return static_cast<EEGA_CommitmentStatus>(RawValue);
	}

	static EEGA_DebtStatus IntToDebtStatus(int32 RawValue)
	{
		if (RawValue < 0 || RawValue > static_cast<int32>(EEGA_DebtStatus::Defaulted)) return EEGA_DebtStatus::Open;
		return static_cast<EEGA_DebtStatus>(RawValue);
	}

	static int64 GetLastStatementChangesCount(FSQLiteDatabase& Db)
	{
		int64 Changes = 0;
		const int64 Rows = Db.Execute(
			TEXT("SELECT changes();"),
			[&Changes](const FSQLitePreparedStatement& Stmt)
			{
				Stmt.GetColumnValueByIndex(0, Changes);
				return ESQLitePreparedStatementExecuteRowResult::Stop;
			});
		if (Rows == INDEX_NONE) return 0;
		return Changes;
	}

	static void ReadCommitmentRow(const FSQLitePreparedStatement& RowStmt, FEGA_CommitmentRow& OutRow)
	{
		FString PromisorStr;
		FString PromiseeStr;
		FString ItemStr;
		FString LocationTagStr;
		int32 KindInt = 0;
		int32 StatusInt = 0;

		RowStmt.GetColumnValueByIndex(0, OutRow.CommitmentId);
		RowStmt.GetColumnValueByIndex(1, PromisorStr);
		RowStmt.GetColumnValueByIndex(2, PromiseeStr);
		RowStmt.GetColumnValueByIndex(3, KindInt);
		RowStmt.GetColumnValueByIndex(4, ItemStr);
		RowStmt.GetColumnValueByIndex(5, OutRow.Quantity);
		RowStmt.GetColumnValueByIndex(6, OutRow.AgreedPrice);
		RowStmt.GetColumnValueByIndex(7, LocationTagStr);
		RowStmt.GetColumnValueByIndex(8, OutRow.DueDay);
		RowStmt.GetColumnValueByIndex(9, OutRow.DueHour);
		RowStmt.GetColumnValueByIndex(10, StatusInt);
		RowStmt.GetColumnValueByIndex(11, OutRow.Notes);
		RowStmt.GetColumnValueByIndex(12, OutRow.CreatedDay);

		OutRow.PromisorId = ColumnStringToName(PromisorStr);
		OutRow.PromiseeKey = ColumnStringToName(PromiseeStr);
		OutRow.Kind = IntToCommitmentKind(KindInt);
		OutRow.ItemId = ColumnStringToName(ItemStr);
		OutRow.LocationTag = FEGA_MemoryTagSerializer::DeserializeTag(LocationTagStr);
		OutRow.Status = IntToCommitmentStatus(StatusInt);
	}

	static void ReadDebtRow(const FSQLitePreparedStatement& RowStmt, FEGA_DebtLedgerRow& OutRow)
	{
		FString DebtorStr;
		FString CreditorStr;
		int32 StatusInt = 0;

		RowStmt.GetColumnValueByIndex(0, OutRow.DebtId);
		RowStmt.GetColumnValueByIndex(1, DebtorStr);
		RowStmt.GetColumnValueByIndex(2, CreditorStr);
		RowStmt.GetColumnValueByIndex(3, OutRow.AmountCoins);
		RowStmt.GetColumnValueByIndex(4, OutRow.ItemReason);
		RowStmt.GetColumnValueByIndex(5, OutRow.CreatedDay);
		RowStmt.GetColumnValueByIndex(6, OutRow.DueDay);
		RowStmt.GetColumnValueByIndex(7, StatusInt);

		OutRow.DebtorId = ColumnStringToName(DebtorStr);
		OutRow.CreditorId = ColumnStringToName(CreditorStr);
		OutRow.Status = IntToDebtStatus(StatusInt);
	}

	static bool HasSQLiteFileMagic(const TArray<uint8>& Bytes)
	{
		if (Bytes.Num() < MinValidSQLiteHeaderBytes) return false;
		return FMemory::Memcmp(Bytes.GetData(), SQLiteHeaderMagic, sizeof(SQLiteHeaderMagic)) == 0;
	}

	/** Copies a file using shared-read flags (`FILEREAD_AllowWrite`) so active SQLite WAL files and read-only templates copy cleanly without touching the source. */
	static bool CopyFileSharedRead(const FString& SourcePath, const FString& DestPath, FString& OutError)
	{
		TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*SourcePath, FILEREAD_AllowWrite));
		if (!Reader.IsValid())
		{
			OutError = FString::Printf(TEXT("OpenSourceForSharedReadFailed: %s"), *SourcePath);
			return false;
		}

		TUniquePtr<FArchive> Writer(IFileManager::Get().CreateFileWriter(*DestPath));
		if (!Writer.IsValid())
		{
			OutError = FString::Printf(TEXT("OpenDestForWriteFailed: %s"), *DestPath);
			return false;
		}

		TArray<uint8> Buffer;
		Buffer.SetNumUninitialized(65536);
		int64 Remaining = Reader->TotalSize();
		while (Remaining > 0)
		{
			const int64 ChunkSize = FMath::Min<int64>(Remaining, Buffer.Num());
			Reader->Serialize(Buffer.GetData(), ChunkSize);
			if (Reader->IsError())
			{
				OutError = FString::Printf(TEXT("ReadSourceChunkFailed: %s"), *SourcePath);
				return false;
			}
			Writer->Serialize(Buffer.GetData(), ChunkSize);
			if (Writer->IsError())
			{
				OutError = FString::Printf(TEXT("WriteDestChunkFailed: %s"), *DestPath);
				return false;
			}
			Remaining -= ChunkSize;
		}

		Writer->Flush();
		if (!Writer->Close() || Writer->IsError())
		{
			OutError = FString::Printf(TEXT("FlushCloseDestFailed: %s"), *DestPath);
			return false;
		}
		return true;
	}
}

FEGA_MemorySessionStore::FEGA_MemorySessionStore() = default;

FEGA_MemorySessionStore::~FEGA_MemorySessionStore()
{
	CloseDatabase();
}

bool FEGA_MemorySessionStore::OpenOrCreateSessionDatabase(const FString& SessionDbFilePath)
{
	if (SessionDbFilePath.IsEmpty()) return false;
	const FString ResolvedPath = FPaths::ConvertRelativePathToFull(SessionDbFilePath);

	FWriteScopeLock WriteLock(DatabaseLock);
	LastErrorMessage.Reset();
	if (IsOpenUnlocked() && ActiveSessionDbPath == ResolvedPath) return true;

	IFileManager& FileMgr = IFileManager::Get();
	const bool bTargetExists = FileMgr.FileExists(*ResolvedPath);
	const int64 ExistingSize = bTargetExists ? FileMgr.FileSize(*ResolvedPath) : 0;

	// If target already exists and is non-empty, validate read-only FIRST so incompatible or future-version DBs
	// are NEVER modified (no WAL pragma header mutation) and the active session remains untouched on rejection!
	if (bTargetExists && ExistingSize > 0)
	{
		FSQLiteDatabase ProbeDb;
		if (!ProbeDb.Open(*ResolvedPath, ESQLiteDatabaseOpenMode::ReadOnly))
		{
			LastErrorMessage = FString::Printf(TEXT("OpenReadOnlyFailed: %s"), *ResolvedPath);
			return false;
		}
		FString ValidationError;
		const bool bValid = EGA_SQLiteStoreInternal::ValidateExistingDatabaseReadOnly(ProbeDb, 0, ValidationError);
		ProbeDb.Close();
		if (!bValid)
		{
			LastErrorMessage = ValidationError;
			UE_LOG(LogEGA, Warning, TEXT("[EGA_MemorySessionStore] Rejected incompatible DB '%s': %s"), *ResolvedPath, *ValidationError);
			return false;
		}
	}

	const bool bHadOldOpen = IsOpenUnlocked();
	const FString OldPath = ActiveSessionDbPath;
	if (bHadOldOpen)
	{
		FString CheckpointErr;
		if (!EGA_SQLiteStoreInternal::CheckpointTruncateAndVerify(*Database, CheckpointErr) || !CloseDatabaseUnlocked())
		{
			LastErrorMessage = CheckpointErr.IsEmpty() ? TEXT("ClosePreviousSessionFailed") : CheckpointErr;
			return false;
		}
	}

	if (!OpenOrCreateSessionDatabaseUnlocked(ResolvedPath, 0, /*bAllowInitializeEmptyDb=*/true))
	{
		if (bHadOldOpen && !OldPath.IsEmpty())
		{
			OpenOrCreateSessionDatabaseUnlocked(OldPath, 0, /*bAllowInitializeEmptyDb=*/false);
		}
		return false;
	}

	return true;
}

void FEGA_MemorySessionStore::CloseDatabase()
{
	FWriteScopeLock WriteLock(DatabaseLock);
	CloseDatabaseUnlocked();
}

bool FEGA_MemorySessionStore::IsOpen() const
{
	FReadScopeLock ReadLock(DatabaseLock);
	return IsOpenUnlocked();
}

FString FEGA_MemorySessionStore::GetSessionDatabasePath() const
{
	FReadScopeLock ReadLock(DatabaseLock);
	return ActiveSessionDbPath;
}

FString FEGA_MemorySessionStore::GetLastError() const
{
	FReadScopeLock ReadLock(DatabaseLock);
	return LastErrorMessage;
}

#if WITH_DEV_AUTOMATION_TESTS
void FEGA_MemorySessionStore::SetFaultInjectionForTesting(EEGA_StoreFaultPoint InFaultPoint)
{
	FWriteScopeLock WriteLock(DatabaseLock);
	ActiveFaultPoint = InFaultPoint;
}
#endif

bool FEGA_MemorySessionStore::InitializeSessionFromTemplateFile(const FString& TemplateDbPath, const FString& TargetSessionDbPath)
{
	if (TargetSessionDbPath.IsEmpty()) return false;
	const FString ResolvedTarget = FPaths::ConvertRelativePathToFull(TargetSessionDbPath);
	const FString ResolvedTemplate = TemplateDbPath.IsEmpty() ? FString() : FPaths::ConvertRelativePathToFull(TemplateDbPath);
	if (!ResolvedTemplate.IsEmpty() && ResolvedTemplate == ResolvedTarget)
	{
		UE_LOG(LogEGA, Warning, TEXT("[EGA_MemorySessionStore] TemplateDbPath and TargetSessionDbPath must not be identical ('%s')."), *ResolvedTarget);
		FWriteScopeLock WriteLock(DatabaseLock);
		LastErrorMessage = TEXT("TemplateAndTargetPathsIdentical");
		return false;
	}

	FWriteScopeLock WriteLock(DatabaseLock);
	LastErrorMessage.Reset();

	IFileManager& FileMgr = IFileManager::Get();
	FileMgr.MakeDirectory(*FPaths::GetPath(ResolvedTarget), true);

	const FString CandidatePath = EGA_SQLiteStoreInternal::MakeUniqueSiblingTempPath(ResolvedTarget, TEXT("ega_tmpl_cand"));
	auto CleanupCandidate = [&FileMgr, &CandidatePath]()
	{
		FileMgr.Delete(*CandidatePath, false, true, true);
		DeleteSidecarFilesUnlocked(CandidatePath);
	};

	if (ResolvedTemplate.IsEmpty())
	{
		// Empty template explicitly requests a brand-new empty session DB; stage as candidate before swapping.
		FSQLiteDatabase NewEmptyDb;
		if (!NewEmptyDb.Open(*CandidatePath, ESQLiteDatabaseOpenMode::ReadWriteCreate))
		{
			LastErrorMessage = FString::Printf(TEXT("CreateEmptyCandidateFailed: %s"), *CandidatePath);
			CleanupCandidate();
			return false;
		}
		FString SchemaErr;
		const bool bInitOk = EGA_SQLiteStoreInternal::InitializeEmptyDatabaseSchemaInTransaction(NewEmptyDb, SchemaErr);
		const bool bClosedOk = NewEmptyDb.Close();
		if (!bInitOk || !bClosedOk)
		{
			LastErrorMessage = SchemaErr.IsEmpty() ? TEXT("CloseEmptyCandidateFailed") : SchemaErr;
			CleanupCandidate();
			return false;
		}
		DeleteSidecarFilesUnlocked(CandidatePath);
		return ReplaceTargetWithValidatedCandidateUnlocked(CandidatePath, ResolvedTarget, FEGA_SaveGameMemoryBlob::CurrentSchemaVersion);
	}

	// Explicit template MUST exist, be readable, pass schema/version validation, and copy via consistent snapshot
	// BEFORE touching the active session or existing target file!
	if (!FileMgr.FileExists(*ResolvedTemplate))
	{
		LastErrorMessage = FString::Printf(TEXT("TemplateFileNotFound: %s"), *ResolvedTemplate);
		UE_LOG(LogEGA, Warning, TEXT("[EGA_MemorySessionStore] Explicit template DB does not exist: '%s'."), *ResolvedTemplate);
		return false;
	}

	// Stage a private read-shared copy of the template (.db + optional -wal, intentionally omitting -shm)
	// so live WAL templates (held open under UE SQLiteCore's exclusive write VFS) and read-only templates
	// are both validated & snapshotted via `VACUUM INTO` WITHOUT ever locking or mutating the source template!
	const FString StagePath = EGA_SQLiteStoreInternal::MakeUniqueSiblingTempPath(ResolvedTarget, TEXT("ega_tmpl_stage"));
	auto CleanupStage = [&FileMgr, &StagePath]()
	{
		FileMgr.Delete(*StagePath, false, true, true);
		DeleteSidecarFilesUnlocked(StagePath);
	};

	FString StageCopyErr;
	if (!EGA_SQLiteStoreInternal::CopyFileSharedRead(ResolvedTemplate, StagePath, StageCopyErr))
	{
		LastErrorMessage = FString::Printf(TEXT("TemplateStageCopyFailed: %s"), *StageCopyErr);
		UE_LOG(LogEGA, Warning, TEXT("[EGA_MemorySessionStore] Failed staging template DB '%s': %s"), *ResolvedTemplate, *StageCopyErr);
		CleanupStage();
		return false;
	}

	const FString SourceWalPath = ResolvedTemplate + TEXT("-wal");
	if (FileMgr.FileExists(*SourceWalPath))
	{
		FString WalCopyErr;
		if (!EGA_SQLiteStoreInternal::CopyFileSharedRead(SourceWalPath, StagePath + TEXT("-wal"), WalCopyErr))
		{
			LastErrorMessage = FString::Printf(TEXT("TemplateWalStageCopyFailed: %s"), *WalCopyErr);
			UE_LOG(LogEGA, Warning, TEXT("[EGA_MemorySessionStore] Failed staging template WAL '%s': %s"), *SourceWalPath, *WalCopyErr);
			CleanupStage();
			return false;
		}
	}

	FSQLiteDatabase StageDb;
	if (!StageDb.Open(*StagePath, ESQLiteDatabaseOpenMode::ReadWrite))
	{
		LastErrorMessage = FString::Printf(TEXT("TemplateStageOpenFailed: %s"), *ResolvedTemplate);
		UE_LOG(LogEGA, Warning, TEXT("[EGA_MemorySessionStore] Failed opening staged template DB '%s'."), *ResolvedTemplate);
		CleanupStage();
		return false;
	}

	FString TemplateValError;
	int32 TemplateUserVersion = 0;
	if (!EGA_SQLiteStoreInternal::ValidateExistingDatabaseReadOnly(StageDb, 0, TemplateValError, &TemplateUserVersion))
	{
		StageDb.Close();
		CleanupStage();
		LastErrorMessage = FString::Printf(TEXT("TemplateValidationFailed: %s"), *TemplateValError);
		UE_LOG(LogEGA, Warning, TEXT("[EGA_MemorySessionStore] Explicit template DB failed validation '%s': %s"), *ResolvedTemplate, *TemplateValError);
		return false;
	}

#if WITH_DEV_AUTOMATION_TESTS
	if (ActiveFaultPoint == EEGA_StoreFaultPoint::TemplateCopyToCandidate)
	{
		ActiveFaultPoint = EEGA_StoreFaultPoint::None;
		StageDb.Close();
		CleanupStage();
		CleanupCandidate();
		LastErrorMessage = TEXT("InjectedFault_TemplateCopyToCandidate");
		return false;
	}
#endif

	// Consistent snapshot copy using SQLite VACUUM INTO (consolidates replayed WAL + main DB into a single clean candidate file!)
	bool bVacuumOk = false;
	{
		FSQLitePreparedStatement VacuumStmt = StageDb.PrepareStatement(TEXT("VACUUM INTO ?1;"));
		if (VacuumStmt.IsValid() && EGA_SQLiteStoreInternal::BindColumnText(VacuumStmt, 1, CandidatePath))
		{
			bVacuumOk = VacuumStmt.Execute();
		}
	}
	const FString TemplateLastErr = StageDb.GetLastError();
	StageDb.Close();
	CleanupStage();

	if (!bVacuumOk || !FileMgr.FileExists(*CandidatePath))
	{
		LastErrorMessage = FString::Printf(TEXT("TemplateSnapshotCopyFailed: %s"), *TemplateLastErr);
		UE_LOG(LogEGA, Error, TEXT("[EGA_MemorySessionStore] Failed snapshotting template DB '%s' into candidate '%s': %s"), *ResolvedTemplate, *CandidatePath, *TemplateLastErr);
		CleanupCandidate();
		return false;
	}

	DeleteSidecarFilesUnlocked(CandidatePath);
	return ReplaceTargetWithValidatedCandidateUnlocked(CandidatePath, ResolvedTarget, TemplateUserVersion);
}

bool FEGA_MemorySessionStore::ExportSnapshotToBlob(FEGA_SaveGameMemoryBlob& OutBlob)
{
	OutBlob = FEGA_SaveGameMemoryBlob();

	FWriteScopeLock WriteLock(DatabaseLock);
	LastErrorMessage.Reset();
	if (!IsOpenUnlocked() || ActiveSessionDbPath.IsEmpty()) return false;

	const FString SavedDbPath = ActiveSessionDbPath;

	FString CheckpointErr;
	if (!EGA_SQLiteStoreInternal::CheckpointTruncateAndVerify(*Database, CheckpointErr))
	{
		LastErrorMessage = CheckpointErr;
		UE_LOG(LogEGA, Warning, TEXT("[EGA_MemorySessionStore] %s on '%s'."), *CheckpointErr, *SavedDbPath);
		return false;
	}

	if (!CloseDatabaseUnlocked()) return false;

	const bool bLoadedBytes = FFileHelper::LoadFileToArray(OutBlob.DatabaseBytes, *SavedDbPath);
	const bool bReopened = OpenOrCreateSessionDatabaseUnlocked(SavedDbPath, 0, /*bAllowInitializeEmptyDb=*/false);
	if (!bLoadedBytes || OutBlob.DatabaseBytes.IsEmpty() || !bReopened)
	{
		OutBlob = FEGA_SaveGameMemoryBlob();
		return false;
	}

	OutBlob.SealSnapshot(FEGA_SaveGameMemoryBlob::CurrentSchemaVersion);
	return OutBlob.IsValidSnapshot();
}

bool FEGA_MemorySessionStore::RestoreSessionFromBlob(const FEGA_SaveGameMemoryBlob& InBlob, const FString& TargetSessionDbFilePath)
{
	if (!InBlob.IsValidSnapshot())
	{
		FWriteScopeLock WriteLock(DatabaseLock);
		LastErrorMessage = FString::Printf(TEXT("InvalidSnapshotBlob: SchemaVersion=%d Bytes=%d"), InBlob.SchemaVersion, InBlob.DatabaseBytes.Num());
		return false;
	}
	if (!EGA_SQLiteStoreInternal::HasSQLiteFileMagic(InBlob.DatabaseBytes))
	{
		UE_LOG(LogEGA, Warning, TEXT("[EGA_MemorySessionStore] Snapshot blob failed SQLite format 3 header verification."));
		FWriteScopeLock WriteLock(DatabaseLock);
		LastErrorMessage = TEXT("InvalidSQLiteHeaderMagic");
		return false;
	}

	FWriteScopeLock WriteLock(DatabaseLock);
	LastErrorMessage.Reset();

	const FString ResolvedTarget = TargetSessionDbFilePath.IsEmpty()
		? ActiveSessionDbPath
		: FPaths::ConvertRelativePathToFull(TargetSessionDbFilePath);
	if (ResolvedTarget.IsEmpty())
	{
		LastErrorMessage = TEXT("EmptyTargetSessionPath");
		return false;
	}

	IFileManager& FileMgr = IFileManager::Get();
	FileMgr.MakeDirectory(*FPaths::GetPath(ResolvedTarget), true);

	const FString CandidatePath = EGA_SQLiteStoreInternal::MakeUniqueSiblingTempPath(ResolvedTarget, TEXT("ega_restore_cand"));

#if WITH_DEV_AUTOMATION_TESTS
	if (ActiveFaultPoint == EEGA_StoreFaultPoint::RestoreCandidateWrite)
	{
		ActiveFaultPoint = EEGA_StoreFaultPoint::None;
		LastErrorMessage = TEXT("InjectedFault_RestoreCandidateWrite");
		return false;
	}
#endif

	if (!FFileHelper::SaveArrayToFile(InBlob.DatabaseBytes, *CandidatePath))
	{
		FileMgr.Delete(*CandidatePath, false, true, true);
		LastErrorMessage = FString::Printf(TEXT("CandidateWriteFailed: %s"), *CandidatePath);
		return false;
	}

	return ReplaceTargetWithValidatedCandidateUnlocked(CandidatePath, ResolvedTarget, InBlob.SchemaVersion);
}

bool FEGA_MemorySessionStore::ReplaceTargetWithValidatedCandidateUnlocked(
	const FString& CandidateDbPath,
	const FString& ResolvedTargetPath,
	int32 ExpectedOuterVersionOrZero)
{
	IFileManager& FileMgr = IFileManager::Get();
	auto CleanupCandidate = [&FileMgr, &CandidateDbPath]()
	{
		FileMgr.Delete(*CandidateDbPath, false, true, true);
		DeleteSidecarFilesUnlocked(CandidateDbPath);
	};

	// Step 1: Validate candidate DB completely (integrity, outer/inner schema version, required tables & columns)
	// and ensure all committed data sits cleanly inside the single main candidate file BEFORE touching the live DB!
	{
		FSQLiteDatabase CandidateDb;
		if (!CandidateDb.Open(*CandidateDbPath, ESQLiteDatabaseOpenMode::ReadWrite))
		{
			LastErrorMessage = FString::Printf(TEXT("CandidateOpenFailed: %s"), *CandidateDbPath);
			CleanupCandidate();
			return false;
		}

		FString CandidateErr;
		if (!EGA_SQLiteStoreInternal::ValidateExistingDatabaseReadOnly(CandidateDb, ExpectedOuterVersionOrZero, CandidateErr))
		{
			CandidateDb.Close();
			LastErrorMessage = CandidateErr;
			UE_LOG(LogEGA, Warning, TEXT("[EGA_MemorySessionStore] Candidate DB rejected ('%s'): %s"), *CandidateDbPath, *CandidateErr);
			CleanupCandidate();
			return false;
		}

		// Flush any WAL journal on the candidate back into the single main file so moving CandidateDbPath is self-contained.
		CandidateDb.Execute(TEXT("PRAGMA wal_checkpoint(TRUNCATE);"));
		CandidateDb.Execute(TEXT("PRAGMA journal_mode=DELETE;"));
		if (!CandidateDb.Close())
		{
			LastErrorMessage = TEXT("CandidateCloseFailed");
			CleanupCandidate();
			return false;
		}
		DeleteSidecarFilesUnlocked(CandidateDbPath);
	}

	// Step 2: Checkpoint & cleanly close active DB handle so exclusive target file swap can proceed safely.
	const bool bHadOpenOldDb = IsOpenUnlocked();
	const FString OldOpenPath = ActiveSessionDbPath;
	if (bHadOpenOldDb)
	{
		FString CheckpointErr;
		if (!EGA_SQLiteStoreInternal::CheckpointTruncateAndVerify(*Database, CheckpointErr))
		{
			LastErrorMessage = CheckpointErr;
			CleanupCandidate();
			return false;
		}
		if (!CloseDatabaseUnlocked())
		{
			LastErrorMessage = TEXT("ActiveSessionCloseFailed");
			CleanupCandidate();
			return false;
		}
	}

	// Step 3: Preserve existing target DB (and any sidecars) at a same-volume backup path before replacing!
	const FString BackupPath = EGA_SQLiteStoreInternal::MakeUniqueSiblingTempPath(ResolvedTargetPath, TEXT("ega_backup"));
	const bool bTargetExisted = FileMgr.FileExists(*ResolvedTargetPath);
	bool bBackedUpTarget = false;

	auto RollbackToPreviousState = [&]()
	{
		CloseDatabaseUnlocked();
		FileMgr.Delete(*ResolvedTargetPath, false, true, true);
		DeleteSidecarFilesUnlocked(ResolvedTargetPath);

		if (bBackedUpTarget)
		{
			FileMgr.Move(*ResolvedTargetPath, *BackupPath, true, true, false, false);
			EGA_SQLiteStoreInternal::MoveSidecarFilesIfPresent(BackupPath, ResolvedTargetPath);
		}
		CleanupCandidate();

		if (bHadOpenOldDb && !OldOpenPath.IsEmpty())
		{
			OpenOrCreateSessionDatabaseUnlocked(OldOpenPath, 0, /*bAllowInitializeEmptyDb=*/false);
		}
	};

	if (bTargetExisted)
	{
		if (!FileMgr.Move(*BackupPath, *ResolvedTargetPath, true, true, false, false))
		{
			LastErrorMessage = FString::Printf(TEXT("BackupExistingTargetFailed: %s"), *ResolvedTargetPath);
			RollbackToPreviousState();
			return false;
		}
		EGA_SQLiteStoreInternal::MoveSidecarFilesIfPresent(ResolvedTargetPath, BackupPath);
		bBackedUpTarget = true;
	}

	// Step 4: Same-volume atomic swap (NO unsafe fallback direct overwrite of target!)
	bool bMovedCandidate = false;
#if WITH_DEV_AUTOMATION_TESTS
	if (ActiveFaultPoint == EEGA_StoreFaultPoint::RestoreReplaceMove)
	{
		ActiveFaultPoint = EEGA_StoreFaultPoint::None;
		LastErrorMessage = TEXT("InjectedFault_RestoreReplaceMove");
		bMovedCandidate = false;
	}
	else
#endif
	{
		bMovedCandidate = FileMgr.Move(*ResolvedTargetPath, *CandidateDbPath, true, true, false, false);
		if (!bMovedCandidate)
		{
			LastErrorMessage = FString::Printf(TEXT("AtomicReplaceMoveFailed: %s -> %s"), *CandidateDbPath, *ResolvedTargetPath);
		}
	}

	if (!bMovedCandidate)
	{
		RollbackToPreviousState();
		return false;
	}

	DeleteSidecarFilesUnlocked(ResolvedTargetPath);

	// Step 5: Reopen & re-verify the newly installed target DB; rollback completely if reopen fails!
	bool bReopenedTarget = false;
#if WITH_DEV_AUTOMATION_TESTS
	if (ActiveFaultPoint == EEGA_StoreFaultPoint::RestoreReopenTarget)
	{
		ActiveFaultPoint = EEGA_StoreFaultPoint::None;
		LastErrorMessage = TEXT("InjectedFault_RestoreReopenTarget");
		bReopenedTarget = false;
	}
	else
#endif
	{
		bReopenedTarget = OpenOrCreateSessionDatabaseUnlocked(ResolvedTargetPath, ExpectedOuterVersionOrZero, /*bAllowInitializeEmptyDb=*/false);
	}

	if (!bReopenedTarget)
	{
		RollbackToPreviousState();
		return false;
	}

	// Step 6: Committed! Delete backup files cleanly.
	if (bBackedUpTarget)
	{
		FileMgr.Delete(*BackupPath, false, true, true);
		DeleteSidecarFilesUnlocked(BackupPath);
	}
	return true;
}

bool FEGA_MemorySessionStore::UpsertCognitiveProfile(const FEGA_NPCCognitiveProfileRow& InRow)
{
	FWriteScopeLock WriteLock(DatabaseLock);
	return UpsertCognitiveProfileUnlocked(InRow);
}

bool FEGA_MemorySessionStore::UpsertCognitiveProfileUnlocked(const FEGA_NPCCognitiveProfileRow& InRow)
{
	if (!InRow.IsValidRow() || !IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"INSERT INTO NPC_Cognitive_Profile (NPC_ID, Tomorrow_Goal_Tag, Needs_Consolidation, Last_Consolidated_Day) "
		"VALUES (?1, ?2, ?3, ?4) "
		"ON CONFLICT(NPC_ID) DO UPDATE SET "
		"Tomorrow_Goal_Tag = excluded.Tomorrow_Goal_Tag, "
		"Needs_Consolidation = excluded.Needs_Consolidation, "
		"Last_Consolidated_Day = excluded.Last_Consolidated_Day;"));
	if (!Stmt.IsValid()) return false;

	const FString NPCIdStr = EGA_SQLiteStoreInternal::NameToColumnString(InRow.NPCId);
	const FString GoalTagStr = FEGA_MemoryTagSerializer::SerializeTag(InRow.TomorrowAutonomousGoalTag);
	const int32 NeedsConsolidationInt = InRow.bNeedsConsolidation ? 1 : 0;

	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, NPCIdStr)) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 2, GoalTagStr)) return false;
	if (!Stmt.SetBindingValueByIndex(3, NeedsConsolidationInt)) return false;
	if (!Stmt.SetBindingValueByIndex(4, InRow.LastConsolidatedDay)) return false;
	return Stmt.Execute();
}

bool FEGA_MemorySessionStore::GetCognitiveProfile(FName NPCId, FEGA_NPCCognitiveProfileRow& OutRow) const
{
	FReadScopeLock ReadLock(DatabaseLock);
	bool bFound = false;
	return GetCognitiveProfileUnlocked(NPCId, OutRow, bFound) && bFound;
}

bool FEGA_MemorySessionStore::GetCognitiveProfileUnlocked(FName NPCId, FEGA_NPCCognitiveProfileRow& OutRow, bool& bOutFound) const
{
	OutRow = FEGA_NPCCognitiveProfileRow();
	bOutFound = false;
	if (NPCId.IsNone() || !IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"SELECT NPC_ID, Tomorrow_Goal_Tag, Needs_Consolidation, Last_Consolidated_Day "
		"FROM NPC_Cognitive_Profile WHERE NPC_ID = ?1;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId))) return false;

	const int64 RowCount = Stmt.Execute([&OutRow, &bOutFound](const FSQLitePreparedStatement& RowStmt)
	{
		FString NPCIdStr;
		FString GoalTagStr;
		int32 NeedsConsolidationInt = 0;
		int32 LastConsolidatedDay = 0;

		RowStmt.GetColumnValueByIndex(0, NPCIdStr);
		RowStmt.GetColumnValueByIndex(1, GoalTagStr);
		RowStmt.GetColumnValueByIndex(2, NeedsConsolidationInt);
		RowStmt.GetColumnValueByIndex(3, LastConsolidatedDay);

		OutRow.NPCId = EGA_SQLiteStoreInternal::ColumnStringToName(NPCIdStr);
		OutRow.TomorrowAutonomousGoalTag = FEGA_MemoryTagSerializer::DeserializeTag(GoalTagStr);
		OutRow.bNeedsConsolidation = (NeedsConsolidationInt != 0);
		OutRow.LastConsolidatedDay = LastConsolidatedDay;
		bOutFound = true;
		return ESQLitePreparedStatementExecuteRowResult::Stop;
	});

	return RowCount != INDEX_NONE;
}

bool FEGA_MemorySessionStore::SetNeedsConsolidation(FName NPCId, bool bNeedsConsolidation)
{
	if (NPCId.IsNone()) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"INSERT INTO NPC_Cognitive_Profile (NPC_ID, Tomorrow_Goal_Tag, Needs_Consolidation, Last_Consolidated_Day) "
		"VALUES (?1, '', ?2, 0) "
		"ON CONFLICT(NPC_ID) DO UPDATE SET Needs_Consolidation = excluded.Needs_Consolidation;"));
	if (!Stmt.IsValid()) return false;

	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId))) return false;
	if (!Stmt.SetBindingValueByIndex(2, bNeedsConsolidation ? 1 : 0)) return false;
	return Stmt.Execute();
}

bool FEGA_MemorySessionStore::DeleteCognitiveProfile(FName NPCId)
{
	if (NPCId.IsNone()) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT("DELETE FROM NPC_Cognitive_Profile WHERE NPC_ID = ?1;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId))) return false;
	return Stmt.Execute();
}

bool FEGA_MemorySessionStore::UpsertSubjectRelation(const FEGA_NPCSubjectRelationRow& InRow)
{
	FWriteScopeLock WriteLock(DatabaseLock);
	return UpsertSubjectRelationUnlocked(InRow);
}

bool FEGA_MemorySessionStore::UpsertSubjectRelationUnlocked(const FEGA_NPCSubjectRelationRow& InRow)
{
	if (InRow.NPCId.IsNone() || InRow.SubjectKey.IsNone() || !IsOpenUnlocked()) return false;

	FEGA_NPCSubjectRelationRow Sanitized = InRow;
	Sanitized.SanitizeInPlace();

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"INSERT INTO NPC_Subject_Relations "
		"(NPC_ID, Subject_Key, Impression_80, Fear, Respect, Disgust, Consecutive_Repeats, Ignore_Until_Sec) "
		"VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8) "
		"ON CONFLICT(NPC_ID, Subject_Key) DO UPDATE SET "
		"Impression_80 = excluded.Impression_80, "
		"Fear = excluded.Fear, "
		"Respect = excluded.Respect, "
		"Disgust = excluded.Disgust, "
		"Consecutive_Repeats = excluded.Consecutive_Repeats, "
		"Ignore_Until_Sec = excluded.Ignore_Until_Sec;"));
	if (!Stmt.IsValid()) return false;

	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(Sanitized.NPCId))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 2, EGA_SQLiteStoreInternal::NameToColumnString(Sanitized.SubjectKey))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 3, Sanitized.ImpressionSummary80)) return false;
	if (!Stmt.SetBindingValueByIndex(4, Sanitized.FearScore)) return false;
	if (!Stmt.SetBindingValueByIndex(5, Sanitized.RespectScore)) return false;
	if (!Stmt.SetBindingValueByIndex(6, Sanitized.DisgustScore)) return false;
	if (!Stmt.SetBindingValueByIndex(7, Sanitized.ConsecutiveRepeatCount)) return false;
	if (!Stmt.SetBindingValueByIndex(8, Sanitized.IgnoreUntilWorldSeconds)) return false;
	return Stmt.Execute();
}

bool FEGA_MemorySessionStore::GetSubjectRelation(FName NPCId, FName SubjectKey, FEGA_NPCSubjectRelationRow& OutRow) const
{
	FReadScopeLock ReadLock(DatabaseLock);
	bool bFound = false;
	return GetSubjectRelationUnlocked(NPCId, SubjectKey, OutRow, bFound) && bFound;
}

bool FEGA_MemorySessionStore::GetSubjectRelationUnlocked(FName NPCId, FName SubjectKey, FEGA_NPCSubjectRelationRow& OutRow, bool& bOutFound) const
{
	OutRow = FEGA_NPCSubjectRelationRow();
	bOutFound = false;
	if (NPCId.IsNone() || SubjectKey.IsNone() || !IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"SELECT NPC_ID, Subject_Key, Impression_80, Fear, Respect, Disgust, Consecutive_Repeats, Ignore_Until_Sec "
		"FROM NPC_Subject_Relations WHERE NPC_ID = ?1 AND Subject_Key = ?2;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 2, EGA_SQLiteStoreInternal::NameToColumnString(SubjectKey))) return false;

	const int64 RowCount = Stmt.Execute([&OutRow, &bOutFound](const FSQLitePreparedStatement& RowStmt)
	{
		FString NPCIdStr;
		FString SubjectKeyStr;
		RowStmt.GetColumnValueByIndex(0, NPCIdStr);
		RowStmt.GetColumnValueByIndex(1, SubjectKeyStr);
		RowStmt.GetColumnValueByIndex(2, OutRow.ImpressionSummary80);
		RowStmt.GetColumnValueByIndex(3, OutRow.FearScore);
		RowStmt.GetColumnValueByIndex(4, OutRow.RespectScore);
		RowStmt.GetColumnValueByIndex(5, OutRow.DisgustScore);
		RowStmt.GetColumnValueByIndex(6, OutRow.ConsecutiveRepeatCount);
		RowStmt.GetColumnValueByIndex(7, OutRow.IgnoreUntilWorldSeconds);

		OutRow.NPCId = EGA_SQLiteStoreInternal::ColumnStringToName(NPCIdStr);
		OutRow.SubjectKey = EGA_SQLiteStoreInternal::ColumnStringToName(SubjectKeyStr);
		OutRow.SanitizeInPlace();
		bOutFound = true;
		return ESQLitePreparedStatementExecuteRowResult::Stop;
	});

	return RowCount != INDEX_NONE;
}

bool FEGA_MemorySessionStore::GetAllSubjectRelationsForNPC(FName NPCId, TArray<FEGA_NPCSubjectRelationRow>& OutRows) const
{
	OutRows.Reset();
	if (NPCId.IsNone()) return false;

	FReadScopeLock ReadLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"SELECT NPC_ID, Subject_Key, Impression_80, Fear, Respect, Disgust, Consecutive_Repeats, Ignore_Until_Sec "
		"FROM NPC_Subject_Relations WHERE NPC_ID = ?1 ORDER BY Subject_Key ASC;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId))) return false;

	const int64 RowCount = Stmt.Execute([&OutRows](const FSQLitePreparedStatement& RowStmt)
	{
		FEGA_NPCSubjectRelationRow Row;
		FString NPCIdStr;
		FString SubjectKeyStr;
		RowStmt.GetColumnValueByIndex(0, NPCIdStr);
		RowStmt.GetColumnValueByIndex(1, SubjectKeyStr);
		RowStmt.GetColumnValueByIndex(2, Row.ImpressionSummary80);
		RowStmt.GetColumnValueByIndex(3, Row.FearScore);
		RowStmt.GetColumnValueByIndex(4, Row.RespectScore);
		RowStmt.GetColumnValueByIndex(5, Row.DisgustScore);
		RowStmt.GetColumnValueByIndex(6, Row.ConsecutiveRepeatCount);
		RowStmt.GetColumnValueByIndex(7, Row.IgnoreUntilWorldSeconds);

		Row.NPCId = EGA_SQLiteStoreInternal::ColumnStringToName(NPCIdStr);
		Row.SubjectKey = EGA_SQLiteStoreInternal::ColumnStringToName(SubjectKeyStr);
		Row.SanitizeInPlace();
		OutRows.Add(MoveTemp(Row));
		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});

	return RowCount != INDEX_NONE;
}

bool FEGA_MemorySessionStore::DeleteSubjectRelation(FName NPCId, FName SubjectKey)
{
	if (NPCId.IsNone() || SubjectKey.IsNone()) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"DELETE FROM NPC_Subject_Relations WHERE NPC_ID = ?1 AND Subject_Key = ?2;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 2, EGA_SQLiteStoreInternal::NameToColumnString(SubjectKey))) return false;
	return Stmt.Execute();
}

bool FEGA_MemorySessionStore::UpsertEpisodicMemorySlot(const FEGA_EpisodicMemorySlot& InSlot)
{
	FWriteScopeLock WriteLock(DatabaseLock);
	return UpsertEpisodicMemorySlotUnlocked(InSlot);
}

bool FEGA_MemorySessionStore::GetEpisodicMemorySlot(FName NPCId, int32 SlotIndex, FEGA_EpisodicMemorySlot& OutSlot) const
{
	OutSlot = FEGA_EpisodicMemorySlot();
	if (NPCId.IsNone() || SlotIndex < 0 || SlotIndex >= 8) return false;

	FReadScopeLock ReadLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"SELECT NPC_ID, Slot_Index, Event_ID, Subject_Key, Summary, Initial_Importance, Current_Retention, "
		"Permanent_Locked, Source_Type, Source_Weight, Source_NPC_ID, Verb_Tag, Location_Tag, Appearance_Tags, "
		"Created_Day, Last_Reinforced_Day, Hearsay_Hop_Count, Rumor_Distortion_Tag "
		"FROM NPC_Episodic_Memory WHERE NPC_ID = ?1 AND Slot_Index = ?2;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId))) return false;
	if (!Stmt.SetBindingValueByIndex(2, SlotIndex)) return false;

	bool bFound = false;
	const int64 RowCount = Stmt.Execute([&OutSlot, &bFound](const FSQLitePreparedStatement& RowStmt)
	{
		FString NPCIdStr;
		FString SubjectKeyStr;
		FString SourceNPCIdStr;
		FString VerbTagStr;
		FString LocationTagStr;
		FString AppearanceTagsStr;
		FString RumorDistortionTagStr;
		int32 PermanentLockedInt = 0;
		int32 SourceTypeInt = 0;
		int32 HearsayHopInt = 0;

		RowStmt.GetColumnValueByIndex(0, NPCIdStr);
		RowStmt.GetColumnValueByIndex(1, OutSlot.SlotIndex);
		RowStmt.GetColumnValueByIndex(2, OutSlot.EventId);
		RowStmt.GetColumnValueByIndex(3, SubjectKeyStr);
		RowStmt.GetColumnValueByIndex(4, OutSlot.SummaryText);
		RowStmt.GetColumnValueByIndex(5, OutSlot.InitialImportance);
		RowStmt.GetColumnValueByIndex(6, OutSlot.CurrentRetentionScore);
		RowStmt.GetColumnValueByIndex(7, PermanentLockedInt);
		RowStmt.GetColumnValueByIndex(8, SourceTypeInt);
		RowStmt.GetColumnValueByIndex(9, OutSlot.SourceCredibilityWeight);
		RowStmt.GetColumnValueByIndex(10, SourceNPCIdStr);
		RowStmt.GetColumnValueByIndex(11, VerbTagStr);
		RowStmt.GetColumnValueByIndex(12, LocationTagStr);
		RowStmt.GetColumnValueByIndex(13, AppearanceTagsStr);
		RowStmt.GetColumnValueByIndex(14, OutSlot.CreatedDay);
		RowStmt.GetColumnValueByIndex(15, OutSlot.LastReinforcedDay);
		RowStmt.GetColumnValueByIndex(16, HearsayHopInt);
		RowStmt.GetColumnValueByIndex(17, RumorDistortionTagStr);

		OutSlot.NPCId = EGA_SQLiteStoreInternal::ColumnStringToName(NPCIdStr);
		OutSlot.SubjectKey = EGA_SQLiteStoreInternal::ColumnStringToName(SubjectKeyStr);
		OutSlot.bPermanentLocked = (PermanentLockedInt != 0);
		OutSlot.SourceType = EGA_SQLiteStoreInternal::IntToEpistemicSource(SourceTypeInt);
		OutSlot.SourceNPCId = EGA_SQLiteStoreInternal::ColumnStringToName(SourceNPCIdStr);
		OutSlot.VerbTag = FEGA_MemoryTagSerializer::DeserializeTag(VerbTagStr);
		OutSlot.LocationTag = FEGA_MemoryTagSerializer::DeserializeTag(LocationTagStr);
		OutSlot.SubjectAppearanceTags = FEGA_MemoryTagSerializer::DeserializeTagContainer(AppearanceTagsStr);
		OutSlot.HearsayHopCount = FMath::Max(0, HearsayHopInt);
		OutSlot.RumorDistortionTag = EGA_SQLiteStoreInternal::ColumnStringToName(RumorDistortionTagStr);
		bFound = true;
		return ESQLitePreparedStatementExecuteRowResult::Stop;
	});

	return (RowCount != INDEX_NONE) && bFound;
}

bool FEGA_MemorySessionStore::GetEpisodicMemoriesForNPC(FName NPCId, TArray<FEGA_EpisodicMemorySlot>& OutSlots) const
{
	FReadScopeLock ReadLock(DatabaseLock);
	return GetEpisodicMemoriesForNPCUnlocked(NPCId, OutSlots);
}

bool FEGA_MemorySessionStore::GetEpisodicMemoriesForNPCUnlocked(FName NPCId, TArray<FEGA_EpisodicMemorySlot>& OutSlots) const
{
	OutSlots.Reset();
	if (NPCId.IsNone() || !IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"SELECT NPC_ID, Slot_Index, Event_ID, Subject_Key, Summary, Initial_Importance, Current_Retention, "
		"Permanent_Locked, Source_Type, Source_Weight, Source_NPC_ID, Verb_Tag, Location_Tag, Appearance_Tags, "
		"Created_Day, Last_Reinforced_Day, Hearsay_Hop_Count, Rumor_Distortion_Tag "
		"FROM NPC_Episodic_Memory WHERE NPC_ID = ?1 ORDER BY Slot_Index ASC;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId))) return false;

	const int64 RowCount = Stmt.Execute([&OutSlots](const FSQLitePreparedStatement& RowStmt)
	{
		FEGA_EpisodicMemorySlot Slot;
		FString NPCIdStr;
		FString SubjectKeyStr;
		FString SourceNPCIdStr;
		FString VerbTagStr;
		FString LocationTagStr;
		FString AppearanceTagsStr;
		FString RumorDistortionTagStr;
		int32 PermanentLockedInt = 0;
		int32 SourceTypeInt = 0;
		int32 HearsayHopInt = 0;

		RowStmt.GetColumnValueByIndex(0, NPCIdStr);
		RowStmt.GetColumnValueByIndex(1, Slot.SlotIndex);
		RowStmt.GetColumnValueByIndex(2, Slot.EventId);
		RowStmt.GetColumnValueByIndex(3, SubjectKeyStr);
		RowStmt.GetColumnValueByIndex(4, Slot.SummaryText);
		RowStmt.GetColumnValueByIndex(5, Slot.InitialImportance);
		RowStmt.GetColumnValueByIndex(6, Slot.CurrentRetentionScore);
		RowStmt.GetColumnValueByIndex(7, PermanentLockedInt);
		RowStmt.GetColumnValueByIndex(8, SourceTypeInt);
		RowStmt.GetColumnValueByIndex(9, Slot.SourceCredibilityWeight);
		RowStmt.GetColumnValueByIndex(10, SourceNPCIdStr);
		RowStmt.GetColumnValueByIndex(11, VerbTagStr);
		RowStmt.GetColumnValueByIndex(12, LocationTagStr);
		RowStmt.GetColumnValueByIndex(13, AppearanceTagsStr);
		RowStmt.GetColumnValueByIndex(14, Slot.CreatedDay);
		RowStmt.GetColumnValueByIndex(15, Slot.LastReinforcedDay);
		RowStmt.GetColumnValueByIndex(16, HearsayHopInt);
		RowStmt.GetColumnValueByIndex(17, RumorDistortionTagStr);

		Slot.NPCId = EGA_SQLiteStoreInternal::ColumnStringToName(NPCIdStr);
		Slot.SubjectKey = EGA_SQLiteStoreInternal::ColumnStringToName(SubjectKeyStr);
		Slot.bPermanentLocked = (PermanentLockedInt != 0);
		Slot.SourceType = EGA_SQLiteStoreInternal::IntToEpistemicSource(SourceTypeInt);
		Slot.SourceNPCId = EGA_SQLiteStoreInternal::ColumnStringToName(SourceNPCIdStr);
		Slot.VerbTag = FEGA_MemoryTagSerializer::DeserializeTag(VerbTagStr);
		Slot.LocationTag = FEGA_MemoryTagSerializer::DeserializeTag(LocationTagStr);
		Slot.SubjectAppearanceTags = FEGA_MemoryTagSerializer::DeserializeTagContainer(AppearanceTagsStr);
		Slot.HearsayHopCount = FMath::Max(0, HearsayHopInt);
		Slot.RumorDistortionTag = EGA_SQLiteStoreInternal::ColumnStringToName(RumorDistortionTagStr);

		OutSlots.Add(MoveTemp(Slot));
		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});

	return RowCount != INDEX_NONE;
}

bool FEGA_MemorySessionStore::GetDistinctEpisodicNPCIds(TArray<FName>& OutNPCIds) const
{
	OutNPCIds.Reset();

	FReadScopeLock ReadLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"SELECT DISTINCT NPC_ID FROM NPC_Episodic_Memory ORDER BY NPC_ID ASC;"));
	if (!Stmt.IsValid()) return false;

	const int64 RowCount = Stmt.Execute([&OutNPCIds](const FSQLitePreparedStatement& RowStmt)
	{
		FString NPCIdStr;
		RowStmt.GetColumnValueByIndex(0, NPCIdStr);
		const FName ParsedId = EGA_SQLiteStoreInternal::ColumnStringToName(NPCIdStr);
		if (!ParsedId.IsNone())
		{
			OutNPCIds.Add(ParsedId);
		}
		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});

	return RowCount != INDEX_NONE;
}

bool FEGA_MemorySessionStore::ReplaceAllEpisodicMemoriesForNPC(FName NPCId, const TArray<FEGA_EpisodicMemorySlot>& InSlots)
{
	if (NPCId.IsNone()) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	if (!Database->Execute(TEXT("BEGIN IMMEDIATE TRANSACTION;"))) return false;

	const bool bSuccess = ReplaceAllEpisodicMemoriesForNPCUnlocked(NPCId, InSlots);
	if (!bSuccess || !Database->Execute(TEXT("COMMIT;")))
	{
		Database->Execute(TEXT("ROLLBACK;"));
		return false;
	}

	return true;
}

bool FEGA_MemorySessionStore::ReplaceAllEpisodicMemoriesForNPCUnlocked(FName NPCId, const TArray<FEGA_EpisodicMemorySlot>& InSlots)
{
	if (NPCId.IsNone() || !IsOpenUnlocked()) return false;

	{
		FSQLitePreparedStatement DeleteStmt = Database->PrepareStatement(TEXT("DELETE FROM NPC_Episodic_Memory WHERE NPC_ID = ?1;"));
		if (!DeleteStmt.IsValid() || !EGA_SQLiteStoreInternal::BindColumnText(DeleteStmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId)) || !DeleteStmt.Execute())
		{
			return false;
		}
	}

	for (const FEGA_EpisodicMemorySlot& Slot : InSlots)
	{
		if (Slot.IsEmptySlot()) continue;
		FEGA_EpisodicMemorySlot ScopedSlot = Slot;
		ScopedSlot.NPCId = NPCId;
		if (!UpsertEpisodicMemorySlotUnlocked(ScopedSlot)) return false;
	}

	return true;
}

bool FEGA_MemorySessionStore::DeleteEpisodicMemorySlot(FName NPCId, int32 SlotIndex)
{
	if (NPCId.IsNone() || SlotIndex < 0 || SlotIndex >= 8) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"DELETE FROM NPC_Episodic_Memory WHERE NPC_ID = ?1 AND Slot_Index = ?2;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId))) return false;
	if (!Stmt.SetBindingValueByIndex(2, SlotIndex)) return false;
	return Stmt.Execute();
}

bool FEGA_MemorySessionStore::ClearEpisodicMemoriesForNPC(FName NPCId)
{
	if (NPCId.IsNone()) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT("DELETE FROM NPC_Episodic_Memory WHERE NPC_ID = ?1;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId))) return false;
	return Stmt.Execute();
}

bool FEGA_MemorySessionStore::InsertPendingInboxEntry(const FEGA_PendingInboxEntry& InEntry, int64* OutInsertedInboxRowId)
{
	if (OutInsertedInboxRowId) *OutInsertedInboxRowId = 0;
	if (InEntry.ReceiverNPCId.IsNone()) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"INSERT INTO NPC_Pending_Inbox "
		"(Receiver_NPC_ID, Sender_NPC_ID, Event_ID, Subject_Key, Rumor_Summary, Perceived_Importance, "
		"Source_Type, Verb_Tag, Location_Tag, Appearance_Tags, Conflicts_Existing, Received_Day) "
		"VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12);"));
	if (!Stmt.IsValid()) return false;

	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(InEntry.ReceiverNPCId))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 2, EGA_SQLiteStoreInternal::NameToColumnString(InEntry.SenderNPCId))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 3, InEntry.EventId)) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 4, EGA_SQLiteStoreInternal::NameToColumnString(InEntry.SubjectKey))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 5, InEntry.RumorSummary)) return false;
	if (!Stmt.SetBindingValueByIndex(6, InEntry.PerceivedImportance)) return false;
	if (!Stmt.SetBindingValueByIndex(7, static_cast<int32>(InEntry.SourceType))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 8, FEGA_MemoryTagSerializer::SerializeTag(InEntry.VerbTag))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 9, FEGA_MemoryTagSerializer::SerializeTag(InEntry.LocationTag))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 10, FEGA_MemoryTagSerializer::SerializeTagContainer(InEntry.SubjectAppearanceTags))) return false;
	if (!Stmt.SetBindingValueByIndex(11, InEntry.bConflictsWithExistingMemory ? 1 : 0)) return false;
	if (!Stmt.SetBindingValueByIndex(12, InEntry.ReceivedDay)) return false;

	if (!Stmt.Execute()) return false;
	if (OutInsertedInboxRowId) *OutInsertedInboxRowId = Database->GetLastInsertRowId();
	return true;
}

bool FEGA_MemorySessionStore::GetPendingInboxForNPC(FName NPCId, TArray<FEGA_PendingInboxEntry>& OutEntries) const
{
	FReadScopeLock ReadLock(DatabaseLock);
	return GetPendingInboxForNPCUnlocked(NPCId, OutEntries);
}

bool FEGA_MemorySessionStore::GetPendingInboxForNPCUnlocked(FName NPCId, TArray<FEGA_PendingInboxEntry>& OutEntries) const
{
	OutEntries.Reset();
	if (NPCId.IsNone() || !IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"SELECT Inbox_ID, Receiver_NPC_ID, Sender_NPC_ID, Event_ID, Subject_Key, Rumor_Summary, Perceived_Importance, "
		"Source_Type, Verb_Tag, Location_Tag, Appearance_Tags, Conflicts_Existing, Received_Day "
		"FROM NPC_Pending_Inbox WHERE Receiver_NPC_ID = ?1 ORDER BY Inbox_ID ASC;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId))) return false;

	const int64 RowCount = Stmt.Execute([&OutEntries](const FSQLitePreparedStatement& RowStmt)
	{
		FEGA_PendingInboxEntry Entry;
		FString ReceiverStr;
		FString SenderStr;
		FString SubjectKeyStr;
		FString VerbTagStr;
		FString LocationTagStr;
		FString AppearanceTagsStr;
		int32 SourceTypeInt = 0;
		int32 ConflictsInt = 0;

		RowStmt.GetColumnValueByIndex(0, Entry.InboxRowId);
		RowStmt.GetColumnValueByIndex(1, ReceiverStr);
		RowStmt.GetColumnValueByIndex(2, SenderStr);
		RowStmt.GetColumnValueByIndex(3, Entry.EventId);
		RowStmt.GetColumnValueByIndex(4, SubjectKeyStr);
		RowStmt.GetColumnValueByIndex(5, Entry.RumorSummary);
		RowStmt.GetColumnValueByIndex(6, Entry.PerceivedImportance);
		RowStmt.GetColumnValueByIndex(7, SourceTypeInt);
		RowStmt.GetColumnValueByIndex(8, VerbTagStr);
		RowStmt.GetColumnValueByIndex(9, LocationTagStr);
		RowStmt.GetColumnValueByIndex(10, AppearanceTagsStr);
		RowStmt.GetColumnValueByIndex(11, ConflictsInt);
		RowStmt.GetColumnValueByIndex(12, Entry.ReceivedDay);

		Entry.ReceiverNPCId = EGA_SQLiteStoreInternal::ColumnStringToName(ReceiverStr);
		Entry.SenderNPCId = EGA_SQLiteStoreInternal::ColumnStringToName(SenderStr);
		Entry.SubjectKey = EGA_SQLiteStoreInternal::ColumnStringToName(SubjectKeyStr);
		Entry.SourceType = EGA_SQLiteStoreInternal::IntToEpistemicSource(SourceTypeInt);
		Entry.VerbTag = FEGA_MemoryTagSerializer::DeserializeTag(VerbTagStr);
		Entry.LocationTag = FEGA_MemoryTagSerializer::DeserializeTag(LocationTagStr);
		Entry.SubjectAppearanceTags = FEGA_MemoryTagSerializer::DeserializeTagContainer(AppearanceTagsStr);
		Entry.bConflictsWithExistingMemory = (ConflictsInt != 0);

		OutEntries.Add(MoveTemp(Entry));
		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});

	return RowCount != INDEX_NONE;
}

int32 FEGA_MemorySessionStore::CountPendingInboxEntries(FName NPCId) const
{
	FReadScopeLock ReadLock(DatabaseLock);
	int32 Count = 0;
	return CountPendingInboxEntriesUnlocked(NPCId, Count) ? Count : 0;
}

bool FEGA_MemorySessionStore::CountPendingInboxEntriesUnlocked(FName NPCId, int32& OutCount) const
{
	OutCount = 0;
	if (NPCId.IsNone() || !IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"SELECT COUNT(*) FROM NPC_Pending_Inbox WHERE Receiver_NPC_ID = ?1;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId))) return false;

	int64 CountValue = 0;
	const int64 RowCount = Stmt.Execute([&CountValue](const FSQLitePreparedStatement& RowStmt)
	{
		RowStmt.GetColumnValueByIndex(0, CountValue);
		return ESQLitePreparedStatementExecuteRowResult::Stop;
	});

	if (RowCount == INDEX_NONE) return false;
	OutCount = (CountValue <= 0) ? 0 : static_cast<int32>(FMath::Min<int64>(CountValue, MAX_int32));
	return true;
}

bool FEGA_MemorySessionStore::DeletePendingInboxEntry(int64 InboxRowId)
{
	if (InboxRowId <= 0) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT("DELETE FROM NPC_Pending_Inbox WHERE Inbox_ID = ?1;"));
	if (!Stmt.IsValid()) return false;
	if (!Stmt.SetBindingValueByIndex(1, InboxRowId)) return false;
	return Stmt.Execute();
}

bool FEGA_MemorySessionStore::DeletePendingInboxEntriesUpToRowId(FName NPCId, int64 MaxConsumedInboxRowId)
{
	FWriteScopeLock WriteLock(DatabaseLock);
	return DeletePendingInboxEntriesUpToRowIdUnlocked(NPCId, MaxConsumedInboxRowId);
}

bool FEGA_MemorySessionStore::DeletePendingInboxEntriesUpToRowIdUnlocked(FName NPCId, int64 MaxConsumedInboxRowId)
{
	if (NPCId.IsNone() || !IsOpenUnlocked()) return false;
	if (MaxConsumedInboxRowId <= 0) return true;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"DELETE FROM NPC_Pending_Inbox WHERE Receiver_NPC_ID = ?1 AND Inbox_ID <= ?2;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId))) return false;
	if (!Stmt.SetBindingValueByIndex(2, MaxConsumedInboxRowId)) return false;
	return Stmt.Execute();
}

bool FEGA_MemorySessionStore::ExecuteAtomicConsolidationTransaction(
	FName NPCId,
	FName SubjectKey,
	int64 MaxConsumedInboxRowId,
	TFunctionRef<bool(
		TArray<FEGA_EpisodicMemorySlot>& InOutSlots,
		FEGA_NPCSubjectRelationRow& InOutRelation,
		FEGA_NPCCognitiveProfileRow& InOutProfile,
		const TArray<FEGA_PendingInboxEntry>& AllPendingInbox,
		bool& bOutWriteSlots,
		bool& bOutWriteRelation,
		bool& bOutDeleteConsumedInbox)> EvaluateDecision)
{
	if (NPCId.IsNone()) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	LastErrorMessage.Reset();
	if (!IsOpenUnlocked())
	{
		LastErrorMessage = TEXT("SessionDatabaseNotOpen");
		return false;
	}

	if (!Database->Execute(TEXT("BEGIN IMMEDIATE TRANSACTION;")))
	{
		LastErrorMessage = FString::Printf(TEXT("BeginConsolidationTxFailed: %s"), *Database->GetLastError());
		return false;
	}

	auto RollbackWithError = [this](const FString& Reason) -> bool
	{
		LastErrorMessage = Reason;
		Database->Execute(TEXT("ROLLBACK;"));
		return false;
	};

	TArray<FEGA_EpisodicMemorySlot> Slots;
	if (!GetEpisodicMemoriesForNPCUnlocked(NPCId, Slots))
	{
		return RollbackWithError(TEXT("ReadEpisodicMemoriesFailed"));
	}

	FEGA_NPCSubjectRelationRow Relation;
	if (!SubjectKey.IsNone())
	{
		bool bFoundRelation = false;
		if (!GetSubjectRelationUnlocked(NPCId, SubjectKey, Relation, bFoundRelation))
		{
			return RollbackWithError(TEXT("ReadSubjectRelationFailed"));
		}
		if (!bFoundRelation)
		{
			Relation.NPCId = NPCId;
			Relation.SubjectKey = SubjectKey;
		}
	}
	else
	{
		Relation.NPCId = NPCId;
		Relation.SubjectKey = NAME_None;
	}

	FEGA_NPCCognitiveProfileRow Profile;
	{
		bool bFoundProfile = false;
		if (!GetCognitiveProfileUnlocked(NPCId, Profile, bFoundProfile))
		{
			return RollbackWithError(TEXT("ReadCognitiveProfileFailed"));
		}
		if (!bFoundProfile)
		{
			Profile.NPCId = NPCId;
		}
	}

#if WITH_DEV_AUTOMATION_TESTS
	if (ActiveFaultPoint == EEGA_StoreFaultPoint::ConsolidationReadInbox)
	{
		ActiveFaultPoint = EEGA_StoreFaultPoint::None;
		return RollbackWithError(TEXT("InjectedFault_ConsolidationReadInbox"));
	}
#endif

	TArray<FEGA_PendingInboxEntry> AllPendingInbox;
	if (!GetPendingInboxForNPCUnlocked(NPCId, AllPendingInbox))
	{
		return RollbackWithError(TEXT("ReadPendingInboxFailed"));
	}

	bool bWriteSlots = false;
	bool bWriteRelation = false;
	bool bDeleteConsumedInbox = false;
	if (!EvaluateDecision(Slots, Relation, Profile, AllPendingInbox, bWriteSlots, bWriteRelation, bDeleteConsumedInbox))
	{
		return RollbackWithError(TEXT("ConsolidationDecisionRejected"));
	}

	if (bWriteSlots && !ReplaceAllEpisodicMemoriesForNPCUnlocked(NPCId, Slots))
	{
		return RollbackWithError(TEXT("WriteEpisodicMemoriesFailed"));
	}

	if (bWriteRelation && !Relation.SubjectKey.IsNone())
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (ActiveFaultPoint == EEGA_StoreFaultPoint::ConsolidationWriteRelation)
		{
			ActiveFaultPoint = EEGA_StoreFaultPoint::None;
			return RollbackWithError(TEXT("InjectedFault_ConsolidationWriteRelation"));
		}
#endif
		if (!UpsertSubjectRelationUnlocked(Relation))
		{
			return RollbackWithError(TEXT("WriteSubjectRelationFailed"));
		}
	}

	if (bDeleteConsumedInbox && MaxConsumedInboxRowId > 0)
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (ActiveFaultPoint == EEGA_StoreFaultPoint::ConsolidationDeleteInbox)
		{
			ActiveFaultPoint = EEGA_StoreFaultPoint::None;
			return RollbackWithError(TEXT("InjectedFault_ConsolidationDeleteInbox"));
		}
#endif
		if (!DeletePendingInboxEntriesUpToRowIdUnlocked(NPCId, MaxConsumedInboxRowId))
		{
			return RollbackWithError(TEXT("DeletePendingInboxFailed"));
		}
	}

	int32 RemainingInboxCount = 0;
	if (!CountPendingInboxEntriesUnlocked(NPCId, RemainingInboxCount))
	{
		return RollbackWithError(TEXT("CountRemainingInboxFailed"));
	}
	Profile.bNeedsConsolidation = (RemainingInboxCount > 0);

#if WITH_DEV_AUTOMATION_TESTS
	if (ActiveFaultPoint == EEGA_StoreFaultPoint::ConsolidationWriteProfile)
	{
		ActiveFaultPoint = EEGA_StoreFaultPoint::None;
		return RollbackWithError(TEXT("InjectedFault_ConsolidationWriteProfile"));
	}
#endif

	if (!UpsertCognitiveProfileUnlocked(Profile))
	{
		return RollbackWithError(TEXT("WriteCognitiveProfileFailed"));
	}

	if (!Database->Execute(TEXT("COMMIT;")))
	{
		return RollbackWithError(FString::Printf(TEXT("CommitConsolidationTxFailed: %s"), *Database->GetLastError()));
	}

	return true;
}

bool FEGA_MemorySessionStore::ClearPendingInboxForNPC(FName NPCId)
{
	if (NPCId.IsNone()) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT("DELETE FROM NPC_Pending_Inbox WHERE Receiver_NPC_ID = ?1;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(NPCId))) return false;
	return Stmt.Execute();
}

bool FEGA_MemorySessionStore::UpsertRegionEpithet(const FEGA_RegionEpithetRow& InRow)
{
	if (!InRow.RegionTag.IsValid() || InRow.SubjectKey.IsNone()) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"INSERT INTO Region_Epithets (Region_Tag, Subject_Key, Epithet_Title, Reputation_Score, Appearance_Tags, Updated_Day) "
		"VALUES (?1, ?2, ?3, ?4, ?5, ?6) "
		"ON CONFLICT(Region_Tag, Subject_Key) DO UPDATE SET "
		"Epithet_Title = excluded.Epithet_Title, "
		"Reputation_Score = excluded.Reputation_Score, "
		"Appearance_Tags = excluded.Appearance_Tags, "
		"Updated_Day = excluded.Updated_Day;"));
	if (!Stmt.IsValid()) return false;

	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, FEGA_MemoryTagSerializer::SerializeTag(InRow.RegionTag))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 2, EGA_SQLiteStoreInternal::NameToColumnString(InRow.SubjectKey))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 3, InRow.EpithetTitle)) return false;
	if (!Stmt.SetBindingValueByIndex(4, InRow.ReputationScore)) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 5, FEGA_MemoryTagSerializer::SerializeTagContainer(InRow.AssociatedAppearanceTags))) return false;
	if (!Stmt.SetBindingValueByIndex(6, InRow.UpdatedDay)) return false;
	return Stmt.Execute();
}

bool FEGA_MemorySessionStore::GetRegionEpithet(FGameplayTag RegionTag, FName SubjectKey, FEGA_RegionEpithetRow& OutRow) const
{
	OutRow = FEGA_RegionEpithetRow();
	if (!RegionTag.IsValid() || SubjectKey.IsNone()) return false;

	FReadScopeLock ReadLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"SELECT Region_Tag, Subject_Key, Epithet_Title, Reputation_Score, Appearance_Tags, Updated_Day "
		"FROM Region_Epithets WHERE Region_Tag = ?1 AND Subject_Key = ?2;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, FEGA_MemoryTagSerializer::SerializeTag(RegionTag))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 2, EGA_SQLiteStoreInternal::NameToColumnString(SubjectKey))) return false;

	bool bFound = false;
	const int64 RowCount = Stmt.Execute([&OutRow, &bFound](const FSQLitePreparedStatement& RowStmt)
	{
		FString RegionTagStr;
		FString SubjectKeyStr;
		FString AppearanceTagsStr;

		RowStmt.GetColumnValueByIndex(0, RegionTagStr);
		RowStmt.GetColumnValueByIndex(1, SubjectKeyStr);
		RowStmt.GetColumnValueByIndex(2, OutRow.EpithetTitle);
		RowStmt.GetColumnValueByIndex(3, OutRow.ReputationScore);
		RowStmt.GetColumnValueByIndex(4, AppearanceTagsStr);
		RowStmt.GetColumnValueByIndex(5, OutRow.UpdatedDay);

		OutRow.RegionTag = FEGA_MemoryTagSerializer::DeserializeTag(RegionTagStr);
		OutRow.SubjectKey = EGA_SQLiteStoreInternal::ColumnStringToName(SubjectKeyStr);
		OutRow.AssociatedAppearanceTags = FEGA_MemoryTagSerializer::DeserializeTagContainer(AppearanceTagsStr);
		bFound = true;
		return ESQLitePreparedStatementExecuteRowResult::Stop;
	});

	return (RowCount != INDEX_NONE) && bFound;
}

bool FEGA_MemorySessionStore::GetRegionEpithetsByRegion(FGameplayTag RegionTag, TArray<FEGA_RegionEpithetRow>& OutRows) const
{
	OutRows.Reset();
	if (!RegionTag.IsValid()) return false;

	FReadScopeLock ReadLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"SELECT Region_Tag, Subject_Key, Epithet_Title, Reputation_Score, Appearance_Tags, Updated_Day "
		"FROM Region_Epithets WHERE Region_Tag = ?1 ORDER BY Subject_Key ASC;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, FEGA_MemoryTagSerializer::SerializeTag(RegionTag))) return false;

	const int64 RowCount = Stmt.Execute([&OutRows](const FSQLitePreparedStatement& RowStmt)
	{
		FEGA_RegionEpithetRow Row;
		FString RegionTagStr;
		FString SubjectKeyStr;
		FString AppearanceTagsStr;

		RowStmt.GetColumnValueByIndex(0, RegionTagStr);
		RowStmt.GetColumnValueByIndex(1, SubjectKeyStr);
		RowStmt.GetColumnValueByIndex(2, Row.EpithetTitle);
		RowStmt.GetColumnValueByIndex(3, Row.ReputationScore);
		RowStmt.GetColumnValueByIndex(4, AppearanceTagsStr);
		RowStmt.GetColumnValueByIndex(5, Row.UpdatedDay);

		Row.RegionTag = FEGA_MemoryTagSerializer::DeserializeTag(RegionTagStr);
		Row.SubjectKey = EGA_SQLiteStoreInternal::ColumnStringToName(SubjectKeyStr);
		Row.AssociatedAppearanceTags = FEGA_MemoryTagSerializer::DeserializeTagContainer(AppearanceTagsStr);
		OutRows.Add(MoveTemp(Row));
		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});

	return RowCount != INDEX_NONE;
}

bool FEGA_MemorySessionStore::DeleteRegionEpithet(FGameplayTag RegionTag, FName SubjectKey)
{
	if (!RegionTag.IsValid() || SubjectKey.IsNone()) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"DELETE FROM Region_Epithets WHERE Region_Tag = ?1 AND Subject_Key = ?2;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, FEGA_MemoryTagSerializer::SerializeTag(RegionTag))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 2, EGA_SQLiteStoreInternal::NameToColumnString(SubjectKey))) return false;
	return Stmt.Execute();
}

bool FEGA_MemorySessionStore::UpsertCommitmentRow(const FEGA_CommitmentRow& Row)
{
	if (!Row.IsValidRow()) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"INSERT INTO NPC_Commitments "
		"(Commitment_ID, Promisor_ID, Promisee_Key, Kind, Item_ID, Quantity, Agreed_Price, "
		"Location_Tag, Due_Day, Due_Hour, Status, Notes, Created_Day) "
		"VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13) "
		"ON CONFLICT(Commitment_ID) DO UPDATE SET "
		"Promisor_ID = excluded.Promisor_ID, "
		"Promisee_Key = excluded.Promisee_Key, "
		"Kind = excluded.Kind, "
		"Item_ID = excluded.Item_ID, "
		"Quantity = excluded.Quantity, "
		"Agreed_Price = excluded.Agreed_Price, "
		"Location_Tag = excluded.Location_Tag, "
		"Due_Day = excluded.Due_Day, "
		"Due_Hour = excluded.Due_Hour, "
		"Status = excluded.Status, "
		"Notes = excluded.Notes, "
		"Created_Day = excluded.Created_Day;"));
	if (!Stmt.IsValid()) return false;

	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, Row.CommitmentId)) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 2, EGA_SQLiteStoreInternal::NameToColumnString(Row.PromisorId))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 3, EGA_SQLiteStoreInternal::NameToColumnString(Row.PromiseeKey))) return false;
	if (!Stmt.SetBindingValueByIndex(4, static_cast<int32>(Row.Kind))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 5, EGA_SQLiteStoreInternal::NameToColumnString(Row.ItemId))) return false;
	if (!Stmt.SetBindingValueByIndex(6, FMath::Max(1, Row.Quantity))) return false;
	if (!Stmt.SetBindingValueByIndex(7, FMath::Max(0, Row.AgreedPrice))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 8, FEGA_MemoryTagSerializer::SerializeTag(Row.LocationTag))) return false;
	if (!Stmt.SetBindingValueByIndex(9, Row.DueDay)) return false;
	if (!Stmt.SetBindingValueByIndex(10, Row.DueHour)) return false;
	if (!Stmt.SetBindingValueByIndex(11, static_cast<int32>(Row.Status))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 12, Row.Notes)) return false;
	if (!Stmt.SetBindingValueByIndex(13, Row.CreatedDay)) return false;
	return Stmt.Execute();
}

bool FEGA_MemorySessionStore::GetCommitmentById(const FString& CommitmentId, FEGA_CommitmentRow& OutRow) const
{
	OutRow = FEGA_CommitmentRow();
	if (CommitmentId.IsEmpty()) return false;

	FReadScopeLock ReadLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"SELECT Commitment_ID, Promisor_ID, Promisee_Key, Kind, Item_ID, Quantity, Agreed_Price, "
		"Location_Tag, Due_Day, Due_Hour, Status, Notes, Created_Day "
		"FROM NPC_Commitments WHERE Commitment_ID = ?1;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, CommitmentId)) return false;

	bool bFound = false;
	const int64 RowCount = Stmt.Execute([&OutRow, &bFound](const FSQLitePreparedStatement& RowStmt)
	{
		EGA_SQLiteStoreInternal::ReadCommitmentRow(RowStmt, OutRow);
		bFound = true;
		return ESQLitePreparedStatementExecuteRowResult::Stop;
	});

	return (RowCount != INDEX_NONE) && bFound;
}

bool FEGA_MemorySessionStore::LoadCommitmentsByPromisor(FName PromisorId, bool bOnlyOpen, TArray<FEGA_CommitmentRow>& OutRows) const
{
	OutRows.Reset();
	if (PromisorId.IsNone()) return false;

	FReadScopeLock ReadLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	const TCHAR* Sql = bOnlyOpen
		? TEXT(
			"SELECT Commitment_ID, Promisor_ID, Promisee_Key, Kind, Item_ID, Quantity, Agreed_Price, "
			"Location_Tag, Due_Day, Due_Hour, Status, Notes, Created_Day "
			"FROM NPC_Commitments WHERE Promisor_ID = ?1 AND Status IN (?2, ?3) "
			"ORDER BY Due_Day ASC, Due_Hour ASC, Commitment_ID ASC;")
		: TEXT(
			"SELECT Commitment_ID, Promisor_ID, Promisee_Key, Kind, Item_ID, Quantity, Agreed_Price, "
			"Location_Tag, Due_Day, Due_Hour, Status, Notes, Created_Day "
			"FROM NPC_Commitments WHERE Promisor_ID = ?1 "
			"ORDER BY Due_Day ASC, Due_Hour ASC, Commitment_ID ASC;");

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(Sql);
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(PromisorId))) return false;
	if (bOnlyOpen)
	{
		if (!Stmt.SetBindingValueByIndex(2, static_cast<int32>(EEGA_CommitmentStatus::Active))) return false;
		if (!Stmt.SetBindingValueByIndex(3, static_cast<int32>(EEGA_CommitmentStatus::ReadyToClaim))) return false;
	}

	const int64 RowCount = Stmt.Execute([&OutRows](const FSQLitePreparedStatement& RowStmt)
	{
		FEGA_CommitmentRow Row;
		EGA_SQLiteStoreInternal::ReadCommitmentRow(RowStmt, Row);
		OutRows.Add(MoveTemp(Row));
		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});

	return RowCount != INDEX_NONE;
}

bool FEGA_MemorySessionStore::LoadCommitmentsByPromisee(FName PromiseeKey, bool bOnlyOpen, TArray<FEGA_CommitmentRow>& OutRows) const
{
	OutRows.Reset();
	if (PromiseeKey.IsNone()) return false;

	FReadScopeLock ReadLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	const TCHAR* Sql = bOnlyOpen
		? TEXT(
			"SELECT Commitment_ID, Promisor_ID, Promisee_Key, Kind, Item_ID, Quantity, Agreed_Price, "
			"Location_Tag, Due_Day, Due_Hour, Status, Notes, Created_Day "
			"FROM NPC_Commitments WHERE Promisee_Key = ?1 AND Status IN (?2, ?3) "
			"ORDER BY Due_Day ASC, Due_Hour ASC, Commitment_ID ASC;")
		: TEXT(
			"SELECT Commitment_ID, Promisor_ID, Promisee_Key, Kind, Item_ID, Quantity, Agreed_Price, "
			"Location_Tag, Due_Day, Due_Hour, Status, Notes, Created_Day "
			"FROM NPC_Commitments WHERE Promisee_Key = ?1 "
			"ORDER BY Due_Day ASC, Due_Hour ASC, Commitment_ID ASC;");

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(Sql);
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(PromiseeKey))) return false;
	if (bOnlyOpen)
	{
		if (!Stmt.SetBindingValueByIndex(2, static_cast<int32>(EEGA_CommitmentStatus::Active))) return false;
		if (!Stmt.SetBindingValueByIndex(3, static_cast<int32>(EEGA_CommitmentStatus::ReadyToClaim))) return false;
	}

	const int64 RowCount = Stmt.Execute([&OutRows](const FSQLitePreparedStatement& RowStmt)
	{
		FEGA_CommitmentRow Row;
		EGA_SQLiteStoreInternal::ReadCommitmentRow(RowStmt, Row);
		OutRows.Add(MoveTemp(Row));
		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});

	return RowCount != INDEX_NONE;
}

bool FEGA_MemorySessionStore::LoadAllOpenCommitments(TArray<FEGA_CommitmentRow>& OutRows) const
{
	OutRows.Reset();

	FReadScopeLock ReadLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"SELECT Commitment_ID, Promisor_ID, Promisee_Key, Kind, Item_ID, Quantity, Agreed_Price, "
		"Location_Tag, Due_Day, Due_Hour, Status, Notes, Created_Day "
		"FROM NPC_Commitments WHERE Status IN (?1, ?2) "
		"ORDER BY Due_Day ASC, Due_Hour ASC, Commitment_ID ASC;"));
	if (!Stmt.IsValid()) return false;
	if (!Stmt.SetBindingValueByIndex(1, static_cast<int32>(EEGA_CommitmentStatus::Active))) return false;
	if (!Stmt.SetBindingValueByIndex(2, static_cast<int32>(EEGA_CommitmentStatus::ReadyToClaim))) return false;

	const int64 RowCount = Stmt.Execute([&OutRows](const FSQLitePreparedStatement& RowStmt)
	{
		FEGA_CommitmentRow Row;
		EGA_SQLiteStoreInternal::ReadCommitmentRow(RowStmt, Row);
		OutRows.Add(MoveTemp(Row));
		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});

	return RowCount != INDEX_NONE;
}

bool FEGA_MemorySessionStore::UpdateCommitmentStatus(const FString& CommitmentId, EEGA_CommitmentStatus NewStatus)
{
	if (CommitmentId.IsEmpty()) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"UPDATE NPC_Commitments SET Status = ?1 WHERE Commitment_ID = ?2;"));
	if (!Stmt.IsValid()) return false;
	if (!Stmt.SetBindingValueByIndex(1, static_cast<int32>(NewStatus))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 2, CommitmentId)) return false;
	if (!Stmt.Execute()) return false;

	return EGA_SQLiteStoreInternal::GetLastStatementChangesCount(*Database) > 0;
}

bool FEGA_MemorySessionStore::UpsertDebtRow(const FEGA_DebtLedgerRow& Row)
{
	if (!Row.IsValidRow()) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"INSERT INTO NPC_Debt_Ledger "
		"(Debt_ID, Debtor_ID, Creditor_ID, Amount_Coins, Item_Reason, Created_Day, Due_Day, Status) "
		"VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8) "
		"ON CONFLICT(Debt_ID) DO UPDATE SET "
		"Debtor_ID = excluded.Debtor_ID, "
		"Creditor_ID = excluded.Creditor_ID, "
		"Amount_Coins = excluded.Amount_Coins, "
		"Item_Reason = excluded.Item_Reason, "
		"Created_Day = excluded.Created_Day, "
		"Due_Day = excluded.Due_Day, "
		"Status = excluded.Status;"));
	if (!Stmt.IsValid()) return false;

	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, Row.DebtId)) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 2, EGA_SQLiteStoreInternal::NameToColumnString(Row.DebtorId))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 3, EGA_SQLiteStoreInternal::NameToColumnString(Row.CreditorId))) return false;
	if (!Stmt.SetBindingValueByIndex(4, Row.AmountCoins)) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 5, Row.ItemReason)) return false;
	if (!Stmt.SetBindingValueByIndex(6, Row.CreatedDay)) return false;
	if (!Stmt.SetBindingValueByIndex(7, Row.DueDay)) return false;
	if (!Stmt.SetBindingValueByIndex(8, static_cast<int32>(Row.Status))) return false;
	return Stmt.Execute();
}

bool FEGA_MemorySessionStore::GetDebtById(const FString& DebtId, FEGA_DebtLedgerRow& OutRow) const
{
	OutRow = FEGA_DebtLedgerRow();
	if (DebtId.IsEmpty()) return false;

	FReadScopeLock ReadLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"SELECT Debt_ID, Debtor_ID, Creditor_ID, Amount_Coins, Item_Reason, Created_Day, Due_Day, Status "
		"FROM NPC_Debt_Ledger WHERE Debt_ID = ?1;"));
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, DebtId)) return false;

	bool bFound = false;
	const int64 RowCount = Stmt.Execute([&OutRow, &bFound](const FSQLitePreparedStatement& RowStmt)
	{
		EGA_SQLiteStoreInternal::ReadDebtRow(RowStmt, OutRow);
		bFound = true;
		return ESQLitePreparedStatementExecuteRowResult::Stop;
	});

	return (RowCount != INDEX_NONE) && bFound;
}

bool FEGA_MemorySessionStore::LoadDebtsByDebtor(FName DebtorId, bool bOnlyUnpaid, TArray<FEGA_DebtLedgerRow>& OutRows) const
{
	OutRows.Reset();
	if (DebtorId.IsNone()) return false;

	FReadScopeLock ReadLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	const TCHAR* Sql = bOnlyUnpaid
		? TEXT(
			"SELECT Debt_ID, Debtor_ID, Creditor_ID, Amount_Coins, Item_Reason, Created_Day, Due_Day, Status "
			"FROM NPC_Debt_Ledger WHERE Debtor_ID = ?1 AND Status IN (?2, ?3) "
			"ORDER BY Due_Day ASC, Debt_ID ASC;")
		: TEXT(
			"SELECT Debt_ID, Debtor_ID, Creditor_ID, Amount_Coins, Item_Reason, Created_Day, Due_Day, Status "
			"FROM NPC_Debt_Ledger WHERE Debtor_ID = ?1 "
			"ORDER BY Due_Day ASC, Debt_ID ASC;");

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(Sql);
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(DebtorId))) return false;
	if (bOnlyUnpaid)
	{
		if (!Stmt.SetBindingValueByIndex(2, static_cast<int32>(EEGA_DebtStatus::Open))) return false;
		if (!Stmt.SetBindingValueByIndex(3, static_cast<int32>(EEGA_DebtStatus::Overdue))) return false;
	}

	const int64 RowCount = Stmt.Execute([&OutRows](const FSQLitePreparedStatement& RowStmt)
	{
		FEGA_DebtLedgerRow Row;
		EGA_SQLiteStoreInternal::ReadDebtRow(RowStmt, Row);
		OutRows.Add(MoveTemp(Row));
		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});

	return RowCount != INDEX_NONE;
}

bool FEGA_MemorySessionStore::LoadDebtsByCreditor(FName CreditorId, bool bOnlyUnpaid, TArray<FEGA_DebtLedgerRow>& OutRows) const
{
	OutRows.Reset();
	if (CreditorId.IsNone()) return false;

	FReadScopeLock ReadLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	const TCHAR* Sql = bOnlyUnpaid
		? TEXT(
			"SELECT Debt_ID, Debtor_ID, Creditor_ID, Amount_Coins, Item_Reason, Created_Day, Due_Day, Status "
			"FROM NPC_Debt_Ledger WHERE Creditor_ID = ?1 AND Status IN (?2, ?3) "
			"ORDER BY Due_Day ASC, Debt_ID ASC;")
		: TEXT(
			"SELECT Debt_ID, Debtor_ID, Creditor_ID, Amount_Coins, Item_Reason, Created_Day, Due_Day, Status "
			"FROM NPC_Debt_Ledger WHERE Creditor_ID = ?1 "
			"ORDER BY Due_Day ASC, Debt_ID ASC;");

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(Sql);
	if (!Stmt.IsValid()) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(CreditorId))) return false;
	if (bOnlyUnpaid)
	{
		if (!Stmt.SetBindingValueByIndex(2, static_cast<int32>(EEGA_DebtStatus::Open))) return false;
		if (!Stmt.SetBindingValueByIndex(3, static_cast<int32>(EEGA_DebtStatus::Overdue))) return false;
	}

	const int64 RowCount = Stmt.Execute([&OutRows](const FSQLitePreparedStatement& RowStmt)
	{
		FEGA_DebtLedgerRow Row;
		EGA_SQLiteStoreInternal::ReadDebtRow(RowStmt, Row);
		OutRows.Add(MoveTemp(Row));
		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});

	return RowCount != INDEX_NONE;
}

bool FEGA_MemorySessionStore::LoadAllUnpaidDebts(TArray<FEGA_DebtLedgerRow>& OutRows) const
{
	OutRows.Reset();

	FReadScopeLock ReadLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"SELECT Debt_ID, Debtor_ID, Creditor_ID, Amount_Coins, Item_Reason, Created_Day, Due_Day, Status "
		"FROM NPC_Debt_Ledger WHERE Status IN (?1, ?2) "
		"ORDER BY Due_Day ASC, Debt_ID ASC;"));
	if (!Stmt.IsValid()) return false;
	if (!Stmt.SetBindingValueByIndex(1, static_cast<int32>(EEGA_DebtStatus::Open))) return false;
	if (!Stmt.SetBindingValueByIndex(2, static_cast<int32>(EEGA_DebtStatus::Overdue))) return false;

	const int64 RowCount = Stmt.Execute([&OutRows](const FSQLitePreparedStatement& RowStmt)
	{
		FEGA_DebtLedgerRow Row;
		EGA_SQLiteStoreInternal::ReadDebtRow(RowStmt, Row);
		OutRows.Add(MoveTemp(Row));
		return ESQLitePreparedStatementExecuteRowResult::Continue;
	});

	return RowCount != INDEX_NONE;
}

bool FEGA_MemorySessionStore::UpdateDebtStatus(const FString& DebtId, EEGA_DebtStatus NewStatus)
{
	if (DebtId.IsEmpty()) return false;

	FWriteScopeLock WriteLock(DatabaseLock);
	if (!IsOpenUnlocked()) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"UPDATE NPC_Debt_Ledger SET Status = ?1 WHERE Debt_ID = ?2;"));
	if (!Stmt.IsValid()) return false;
	if (!Stmt.SetBindingValueByIndex(1, static_cast<int32>(NewStatus))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 2, DebtId)) return false;
	if (!Stmt.Execute()) return false;

	return EGA_SQLiteStoreInternal::GetLastStatementChangesCount(*Database) > 0;
}

bool FEGA_MemorySessionStore::OpenOrCreateSessionDatabaseUnlocked(
	const FString& ResolvedSessionDbPath,
	int32 ExpectedOuterVersionOrZero,
	bool bAllowInitializeEmptyDb)
{
	if (ResolvedSessionDbPath.IsEmpty()) return false;

	IFileManager& FileMgr = IFileManager::Get();
	FileMgr.MakeDirectory(*FPaths::GetPath(ResolvedSessionDbPath), true);

	const ESQLiteDatabaseOpenMode OpenMode = bAllowInitializeEmptyDb
		? ESQLiteDatabaseOpenMode::ReadWriteCreate
		: ESQLiteDatabaseOpenMode::ReadWrite;

	TUniquePtr<FSQLiteDatabase> NewDatabase = MakeUnique<FSQLiteDatabase>();
	if (!NewDatabase->Open(*ResolvedSessionDbPath, OpenMode))
	{
		LastErrorMessage = FString::Printf(TEXT("SQLiteOpenFailed: %s"), *ResolvedSessionDbPath);
		UE_LOG(LogEGA, Error, TEXT("[EGA_MemorySessionStore] Failed opening SQLite session DB at '%s'."), *ResolvedSessionDbPath);
		return false;
	}

	FString SchemaError;
	if (!ConfigurePragmasAndValidateSchemaUnlocked(*NewDatabase, ExpectedOuterVersionOrZero, bAllowInitializeEmptyDb, SchemaError))
	{
		LastErrorMessage = SchemaError;
		UE_LOG(LogEGA, Error, TEXT("[EGA_MemorySessionStore] Failed validating/configuring DB '%s': %s"), *ResolvedSessionDbPath, *SchemaError);
		NewDatabase->Close();
		return false;
	}

	Database = MoveTemp(NewDatabase);
	ActiveSessionDbPath = ResolvedSessionDbPath;
	return true;
}

bool FEGA_MemorySessionStore::CloseDatabaseUnlocked()
{
	if (!Database.IsValid())
	{
		ActiveSessionDbPath.Reset();
		return true;
	}

	if (Database->IsValid())
	{
		if (!Database->Close())
		{
			UE_LOG(LogEGA, Error, TEXT("[EGA_MemorySessionStore] sqlite3_close failed: %s"), *Database->GetLastError());
			return false;
		}
	}

	Database.Reset();
	ActiveSessionDbPath.Reset();
	return true;
}

bool FEGA_MemorySessionStore::IsOpenUnlocked() const
{
	return Database.IsValid() && Database->IsValid();
}

bool FEGA_MemorySessionStore::ConfigurePragmasAndValidateSchemaUnlocked(
	FSQLiteDatabase& TargetDb,
	int32 ExpectedOuterVersionOrZero,
	bool bAllowInitializeEmptyDb,
	FString& OutError) const
{
	if (!TargetDb.IsValid())
	{
		OutError = TEXT("InvalidDatabaseHandle");
		return false;
	}

	// Read schema version & table count BEFORE applying any write pragmas or DDL so future/unknown DBs are never mutated!
	int32 ExistingUserVersion = 0;
	if (!TargetDb.GetUserVersion(ExistingUserVersion))
	{
		OutError = TEXT("FailedReadingUserVersion");
		return false;
	}

	int64 ExistingUserTables = 0;
	const int64 TableCountRows = TargetDb.Execute(
		TEXT("SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%';"),
		[&ExistingUserTables](const FSQLitePreparedStatement& Stmt)
		{
			Stmt.GetColumnValueByIndex(0, ExistingUserTables);
			return ESQLitePreparedStatementExecuteRowResult::Stop;
		});
	if (TableCountRows == INDEX_NONE)
	{
		OutError = FString::Printf(TEXT("ReadSqliteMasterFailed: %s"), *TargetDb.GetLastError());
		return false;
	}

	const bool bIsBrandNewEmptyDb = (ExistingUserTables == 0 && ExistingUserVersion == 0);
	if (bIsBrandNewEmptyDb)
	{
		if (!bAllowInitializeEmptyDb)
		{
			OutError = TEXT("UnexpectedEmptyDatabase");
			return false;
		}
		if (!TargetDb.Execute(TEXT("PRAGMA journal_mode=WAL;"))
			|| !TargetDb.Execute(TEXT("PRAGMA synchronous=NORMAL;"))
			|| !TargetDb.Execute(TEXT("PRAGMA foreign_keys=ON;")))
		{
			OutError = FString::Printf(TEXT("ConfigurePragmasFailed: %s"), *TargetDb.GetLastError());
			return false;
		}
		return EGA_SQLiteStoreInternal::InitializeEmptyDatabaseSchemaInTransaction(TargetDb, OutError);
	}

	// Pre-existing DB: validate version, integrity, and required schema BEFORE setting WAL/pragmas!
	int32 DetectedUserVersion = 0;
	if (!EGA_SQLiteStoreInternal::ValidateExistingDatabaseReadOnly(TargetDb, ExpectedOuterVersionOrZero, OutError, &DetectedUserVersion))
	{
		return false;
	}

	if (!TargetDb.Execute(TEXT("PRAGMA journal_mode=WAL;"))
		|| !TargetDb.Execute(TEXT("PRAGMA synchronous=NORMAL;"))
		|| !TargetDb.Execute(TEXT("PRAGMA foreign_keys=ON;")))
	{
		OutError = FString::Printf(TEXT("ConfigurePragmasFailed: %s"), *TargetDb.GetLastError());
		return false;
	}

	if (DetectedUserVersion == 1)
	{
		if (!EGA_SQLiteStoreInternal::MigrateSchemaV1ToV2InTransaction(TargetDb, OutError))
		{
			return false;
		}
	}

	return true;
}

bool FEGA_MemorySessionStore::UpsertEpisodicMemorySlotUnlocked(const FEGA_EpisodicMemorySlot& InSlot)
{
	if (!IsOpenUnlocked()) return false;
	if (InSlot.NPCId.IsNone()) return false;
	if (InSlot.SlotIndex < 0 || InSlot.SlotIndex >= 8) return false;

	FSQLitePreparedStatement Stmt = Database->PrepareStatement(TEXT(
		"INSERT INTO NPC_Episodic_Memory "
		"(NPC_ID, Slot_Index, Event_ID, Subject_Key, Summary, Initial_Importance, Current_Retention, "
		"Permanent_Locked, Source_Type, Source_Weight, Source_NPC_ID, Verb_Tag, Location_Tag, Appearance_Tags, "
		"Created_Day, Last_Reinforced_Day, Hearsay_Hop_Count, Rumor_Distortion_Tag) "
		"VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15, ?16, ?17, ?18) "
		"ON CONFLICT(NPC_ID, Slot_Index) DO UPDATE SET "
		"Event_ID = excluded.Event_ID, "
		"Subject_Key = excluded.Subject_Key, "
		"Summary = excluded.Summary, "
		"Initial_Importance = excluded.Initial_Importance, "
		"Current_Retention = excluded.Current_Retention, "
		"Permanent_Locked = excluded.Permanent_Locked, "
		"Source_Type = excluded.Source_Type, "
		"Source_Weight = excluded.Source_Weight, "
		"Source_NPC_ID = excluded.Source_NPC_ID, "
		"Verb_Tag = excluded.Verb_Tag, "
		"Location_Tag = excluded.Location_Tag, "
		"Appearance_Tags = excluded.Appearance_Tags, "
		"Created_Day = excluded.Created_Day, "
		"Last_Reinforced_Day = excluded.Last_Reinforced_Day, "
		"Hearsay_Hop_Count = excluded.Hearsay_Hop_Count, "
		"Rumor_Distortion_Tag = excluded.Rumor_Distortion_Tag;"));
	if (!Stmt.IsValid()) return false;

	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 1, EGA_SQLiteStoreInternal::NameToColumnString(InSlot.NPCId))) return false;
	if (!Stmt.SetBindingValueByIndex(2, InSlot.SlotIndex)) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 3, InSlot.EventId)) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 4, EGA_SQLiteStoreInternal::NameToColumnString(InSlot.SubjectKey))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 5, InSlot.SummaryText)) return false;
	if (!Stmt.SetBindingValueByIndex(6, InSlot.InitialImportance)) return false;
	if (!Stmt.SetBindingValueByIndex(7, InSlot.CurrentRetentionScore)) return false;
	if (!Stmt.SetBindingValueByIndex(8, InSlot.bPermanentLocked ? 1 : 0)) return false;
	if (!Stmt.SetBindingValueByIndex(9, static_cast<int32>(InSlot.SourceType))) return false;
	if (!Stmt.SetBindingValueByIndex(10, InSlot.SourceCredibilityWeight)) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 11, EGA_SQLiteStoreInternal::NameToColumnString(InSlot.SourceNPCId))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 12, FEGA_MemoryTagSerializer::SerializeTag(InSlot.VerbTag))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 13, FEGA_MemoryTagSerializer::SerializeTag(InSlot.LocationTag))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 14, FEGA_MemoryTagSerializer::SerializeTagContainer(InSlot.SubjectAppearanceTags))) return false;
	if (!Stmt.SetBindingValueByIndex(15, InSlot.CreatedDay)) return false;
	if (!Stmt.SetBindingValueByIndex(16, InSlot.LastReinforcedDay)) return false;
	if (!Stmt.SetBindingValueByIndex(17, FMath::Max(0, InSlot.HearsayHopCount))) return false;
	if (!EGA_SQLiteStoreInternal::BindColumnText(Stmt, 18, EGA_SQLiteStoreInternal::NameToColumnString(InSlot.RumorDistortionTag))) return false;
	return Stmt.Execute();
}

void FEGA_MemorySessionStore::DeleteSidecarFilesUnlocked(const FString& DbFilePath)
{
	if (DbFilePath.IsEmpty()) return;
	IFileManager& FileMgr = IFileManager::Get();
	FileMgr.Delete(*(DbFilePath + TEXT("-wal")), false, true, true);
	FileMgr.Delete(*(DbFilePath + TEXT("-shm")), false, true, true);
	FileMgr.Delete(*(DbFilePath + TEXT("-journal")), false, true, true);
}
