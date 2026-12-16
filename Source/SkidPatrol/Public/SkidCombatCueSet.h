// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SkidCombatFeedback.h"
#include "SkidCombatCueSet.generated.h"

class USoundBase;

/**
 * One short original cue per feedback event. Data, not code: the sounds are authored and held in Lore.
 * Each cue is under 0.4 s. Unset cues are silent.
 */
UCLASS(BlueprintType)
class SKIDPATROL_API USkidCombatCueSet : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** The sound for one event, loaded on demand. Null when unset. */
	USoundBase* GetSound(ESkidCombatFeedback Event) const;

	UPROPERTY(EditAnywhere, Category = "Cues")
	TSoftObjectPtr<USoundBase> ShotCue;
	UPROPERTY(EditAnywhere, Category = "Cues")
	TSoftObjectPtr<USoundBase> ShieldHitCue;
	UPROPERTY(EditAnywhere, Category = "Cues")
	TSoftObjectPtr<USoundBase> ArmourHitCue;
	UPROPERTY(EditAnywhere, Category = "Cues")
	TSoftObjectPtr<USoundBase> OverheatCue;
	UPROPERTY(EditAnywhere, Category = "Cues")
	TSoftObjectPtr<USoundBase> ReadyCue;
	UPROPERTY(EditAnywhere, Category = "Cues")
	TSoftObjectPtr<USoundBase> DestroyedCue;
	/** Silent by default. The icon and blink rhythm carry this event with sound off. */
	UPROPERTY(EditAnywhere, Category = "Cues")
	TSoftObjectPtr<USoundBase> ShotBlockedCue;
};
