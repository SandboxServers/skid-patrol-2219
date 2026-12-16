// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SkidCourierRoute.h"
#include "SkidWayfindingCues.h"
#include "SkidFalseSign.generated.h"

class UStaticMesh;
class UStaticMeshComponent;

/**
 * The false sign at the fork. Until the skid's approach reaches the route's flip share it points the decoy way, the
 * branch the courier is not on. It flips once to the true branch, swapping its shape and flashing. It is cosmetic: no
 * collision, no gameplay state, and it never changes the run's objective or result.
 *
 * The run feeds it progress from its fixed step. Tick runs only while the flash plays.
 */
UCLASS(Blueprintable)
class SKIDPATROL_API ASkidFalseSign : public AActor
{
	GENERATED_BODY()

public:
	ASkidFalseSign();

	/**
	 * Rebuilds the sign: places it, shows the decoy branch for the true branch given, and clears the flip. Call on
	 * every new run and every restart.
	 */
	void Configure(ESkidCourseBranch TrueBranch, const FTransform& At, float InFlipShare);

	/**
	 * Feeds the approach progress in [0,1]. Flips once, the first time progress reaches the flip share. Later calls
	 * never flip it again, and a non-finite value does nothing.
	 */
	void SetProgress(float Progress);

	UFUNCTION(BlueprintPure, Category = "FalseSign")
	bool IsFlipped() const { return bFlipped; }

	/** How many times the sign has flipped in this life. Never above one. */
	int32 GetFlipCount() const { return FlipCount; }

	/** The branch the sign points to: the decoy before the flip, the true branch after it. */
	ESkidCourseBranch GetShownBranch() const;

	ESkidWayfindingShape GetShownShape() const { return CurrentStyle.Shape; }

	/** True while the flip's flash plays. */
	bool IsFlashing() const;

	float GetFlipShare() const { return FlipShare; }

	virtual void Tick(float DeltaSeconds) override;

private:
	void ApplyPresentation();
	UStaticMesh* MeshFor(ESkidWayfindingShape Shape) const;
	static FVector ScaleFor(ESkidWayfindingShape Shape);

	UPROPERTY(VisibleAnywhere, Category = "FalseSign")
	TObjectPtr<UStaticMeshComponent> ShapeMesh;

	UPROPERTY()
	TObjectPtr<UStaticMesh> RingMesh;

	UPROPERTY()
	TObjectPtr<UStaticMesh> ChevronMesh;

	UPROPERTY()
	TObjectPtr<UStaticMesh> ArrowMesh;

	ESkidCourseBranch TrueBranch = ESkidCourseBranch::MainChannel;
	FSkidCueStyle CurrentStyle;
	float FlipShare = 0.55f;
	bool bFlipped = false;
	int32 FlipCount = 0;
	float FlashAgeSeconds = 0.f;
};
