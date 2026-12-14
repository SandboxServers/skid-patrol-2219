// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidMissionId.generated.h"

/** Three episodes of fifteen missions. Ids look like E1M01 .. E3M15. */
USTRUCT(BlueprintType)
struct SKIDPATROLCORE_API FSkidMissionId
{
	GENERATED_BODY()

	static constexpr int32 NumEpisodes = 3;
	static constexpr int32 MissionsPerEpisode = 15;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mission")
	int32 Episode = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mission")
	int32 Index = 0;

	bool IsValid() const { return Episode >= 1 && Episode <= NumEpisodes && Index >= 1 && Index <= MissionsPerEpisode; }

	/** 0..44 across the campaign, or INDEX_NONE. */
	int32 CampaignOrdinal() const { return IsValid() ? (Episode - 1) * MissionsPerEpisode + (Index - 1) : INDEX_NONE; }

	FString ToString() const { return FString::Printf(TEXT("E%dM%02d"), Episode, Index); }

	/** Parses "E1M01". Returns false (and leaves Out invalid) for anything else. */
	static bool Parse(const FString& Text, FSkidMissionId& Out);
};
