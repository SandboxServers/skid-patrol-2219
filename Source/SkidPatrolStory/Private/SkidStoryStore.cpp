// Skid Patrol 2219

#include "SkidStoryStore.h"

#include "Engine/DataTable.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SkidScenePlayer.h"

DEFINE_LOG_CATEGORY(LogSkidStory);

namespace
{
	// Reads one CSV into a transient table owned by Outer. Returns false with OutError set when the file is missing or
	// the CSV does not import cleanly against the row struct.
	bool ReadStoryTable(UObject* Outer, const FString& Directory, const TCHAR* File, UScriptStruct* RowStruct, UDataTable*& OutTable, FString& OutError)
	{
		const FString Path = FPaths::Combine(Directory, File);
		FString Csv;
		if (!FFileHelper::LoadFileToString(Csv, *Path))
		{
			OutError = FString::Printf(TEXT("%s could not be read from %s"), File, *Directory);
			return false;
		}

		UDataTable* Table = NewObject<UDataTable>(Outer, NAME_None, RF_Transient);
		Table->RowStruct = RowStruct;
		const TArray<FString> Problems = Table->CreateTableFromCSVString(Csv);
		if (Problems.Num() > 0)
		{
			OutError = FString::Printf(TEXT("%s is malformed (%d problems): %s"), File, Problems.Num(), *Problems[0]);
			return false;
		}

		OutTable = Table;
		return true;
	}
}

FString USkidStoryStore::GetDefaultStoryDirectory()
{
	return FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Story"));
}

bool USkidStoryStore::LoadDefault()
{
	return LoadFromDirectory(GetDefaultStoryDirectory());
}

bool USkidStoryStore::LoadFromDirectory(const FString& Directory)
{
	// Build every table before touching the store, so a failed reload leaves nothing half-replaced.
	UDataTable* NewFactions = nullptr;
	UDataTable* NewCharacters = nullptr;
	UDataTable* NewMissions = nullptr;
	UDataTable* NewDialogue = nullptr;
	FString Error;
	const bool bOk =
		ReadStoryTable(this, Directory, TEXT("Factions.csv"), FSkidFactionRow::StaticStruct(), NewFactions, Error) &&
		ReadStoryTable(this, Directory, TEXT("Characters.csv"), FSkidCharacterRow::StaticStruct(), NewCharacters, Error) &&
		ReadStoryTable(this, Directory, TEXT("Missions.csv"), FSkidMissionRow::StaticStruct(), NewMissions, Error) &&
		ReadStoryTable(this, Directory, TEXT("Dialogue.csv"), FSkidDialogueRow::StaticStruct(), NewDialogue, Error);

	if (!bOk)
	{
		Factions = nullptr;
		Characters = nullptr;
		Missions = nullptr;
		Dialogue = nullptr;
		bAvailable = false;
		LastError = Error;
		LoadedDirectory.Reset();
		UE_LOG(LogSkidStory, Error, TEXT("Story data unavailable: %s"), *Error);
		return false;
	}

	Factions = NewFactions;
	Characters = NewCharacters;
	Missions = NewMissions;
	Dialogue = NewDialogue;
	bAvailable = true;
	LastError.Reset();
	LoadedDirectory = Directory;
	UE_LOG(LogSkidStory, Log, TEXT("Loaded story tables from %s"), *Directory);
	return true;
}

TArray<const FSkidDialogueRow*> USkidStoryStore::LinesForScene(FName Scene, bool bMatureContent) const
{
	if (!bAvailable || !Dialogue)
	{
		return {};
	}
	return FSkidScenePlayer::LinesForScene(*Dialogue, Scene, bMatureContent);
}
