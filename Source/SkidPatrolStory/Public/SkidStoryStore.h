// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidStoryRows.h"
#include "UObject/Object.h"
#include "SkidStoryStore.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogSkidStory, Log, All);

/**
 * Loads the four story CSVs (Factions, Characters, Missions, Dialogue) into transient DataTables.
 * Packaged builds stage Data/Story as non-UFS (Config/DefaultGame.ini), so the default directory is the same
 * on every platform. The store is all or nothing: a load that fails for any CSV leaves it unavailable with no tables.
 */
UCLASS()
class SKIDPATROLSTORY_API USkidStoryStore : public UObject
{
	GENERATED_BODY()

public:
	/** Content/Data/Story under the project's content directory. */
	static FString GetDefaultStoryDirectory();

	/** Reads all four CSVs from Directory and replaces any tables already loaded. Returns IsAvailable(). */
	bool LoadFromDirectory(const FString& Directory);

	/** LoadFromDirectory(GetDefaultStoryDirectory()). */
	bool LoadDefault();

	/** True once every table loaded from the last LoadFromDirectory call. */
	bool IsAvailable() const { return bAvailable; }

	/** Why the last load failed, empty after a successful load. */
	const FString& GetLastError() const { return LastError; }

	/** The directory the tables were last loaded from; empty when unavailable. */
	const FString& GetLoadedDirectory() const { return LoadedDirectory; }

	UDataTable* GetFactions() const { return Factions; }
	UDataTable* GetCharacters() const { return Characters; }
	UDataTable* GetMissions() const { return Missions; }
	UDataTable* GetDialogue() const { return Dialogue; }

	/** Forwards to FSkidScenePlayer. Empty when the store is unavailable. Pointers stay valid until the next load. */
	TArray<const FSkidDialogueRow*> LinesForScene(FName Scene, bool bMatureContent) const;

private:
	UPROPERTY(Transient)
	TObjectPtr<UDataTable> Factions;

	UPROPERTY(Transient)
	TObjectPtr<UDataTable> Characters;

	UPROPERTY(Transient)
	TObjectPtr<UDataTable> Missions;

	UPROPERTY(Transient)
	TObjectPtr<UDataTable> Dialogue;

	bool bAvailable = false;
	FString LastError;
	FString LoadedDirectory;
};
