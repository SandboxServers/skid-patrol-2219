// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidMissionScore.generated.h"

UENUM(BlueprintType)
enum class ESkidMissionGrade : uint8
{
	S,
	A,
	B,
	C,
	D,
	Failed
};

/** What happened in one mission run. */
USTRUCT(BlueprintType)
struct SKIDPATROLMISSIONS_API FSkidMissionResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mission")
	int32 ObjectivesTotal = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mission")
	int32 ObjectivesComplete = 0;
	/** The primary objective; failing it fails the mission whatever else happened. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mission")
	bool bPrimaryComplete = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mission")
	float Seconds = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mission")
	float ParSeconds = 300.f;
	/** 0..1 of the skid's hull lost. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mission")
	float HullLost = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mission")
	int32 CiviliansLost = 0;
};

struct SKIDPATROLMISSIONS_API FSkidMissionScore
{
	/** 0..1000. */
	static int32 Points(const FSkidMissionResult& Result);
	static ESkidMissionGrade Grade(const FSkidMissionResult& Result);
};
