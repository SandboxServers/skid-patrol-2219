// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "SkidStoryRows.generated.h"

// Row types for Content/Data/Story/*.csv. The CSV's first column (Name) is the row name.
// Keep these in step with the CSV headers; factory/lib story validation checks the same columns.

USTRUCT(BlueprintType)
struct SKIDPATROLSTORY_API FSkidFactionRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FText DisplayName;
	/** "#RRGGBB". */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FString Color;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FText Description;

	FLinearColor GetColor() const { return FLinearColor(FColor::FromHex(Color)); }
};

USTRUCT(BlueprintType)
struct SKIDPATROLSTORY_API FSkidCharacterRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FName Faction;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FText Role;
	/** Texture asset name under Content/Story/Portraits. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FName Portrait;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FText Bio;
};

USTRUCT(BlueprintType)
struct SKIDPATROLSTORY_API FSkidMissionRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	int32 Episode = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	int32 Index = 0;
	/** One of the mission types in factory/lib/config.mjs (Intercept, Escort, Defend, ...). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FName Type;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FText Title;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FName District;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FText Objective;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FText Twist;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FName PreScene;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FName PostScene;
};

USTRUCT(BlueprintType)
struct SKIDPATROLSTORY_API FSkidDialogueRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FName Scene;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	int32 Seq = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FName Speaker;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FText Line;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FName Mood;
	/** Shown only when USkidPatrolSettings::bMatureContent is on. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	bool Mature = false;
};
