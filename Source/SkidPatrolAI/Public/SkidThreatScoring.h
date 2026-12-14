// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidThreatScoring.generated.h"

/** What a Choir unit knows about one possible target. State Tree tasks feed these in. */
USTRUCT(BlueprintType)
struct SKIDPATROLAI_API FSkidTargetCandidate
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI")
	float Distance = 0.f;
	/** 0..1: how much damage the target is doing to the Choir right now. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI")
	float Threat = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI")
	bool bIsPlayer = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI")
	bool bVisible = true;
};

USTRUCT(BlueprintType)
struct SKIDPATROLAI_API FSkidThreatWeights
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI")
	float MaxRange = 6000.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI")
	float ProximityWeight = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI")
	float ThreatWeight = 1.5f;
	/** The Choir hates the HTA's lead pilot: a flat bonus for the player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI")
	float PlayerBonus = 0.5f;
};

struct SKIDPATROLAI_API FSkidThreatScoring
{
	/** Higher is more attractive; negative means "ignore" (out of range or unseen). */
	static float Score(const FSkidTargetCandidate& Candidate, const FSkidThreatWeights& Weights);

	/** Index of the best candidate, or INDEX_NONE. */
	static int32 PickTarget(TConstArrayView<FSkidTargetCandidate> Candidates, const FSkidThreatWeights& Weights);
};
