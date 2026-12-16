// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidInterceptSim.h"
#include "SkidMissionScore.h"

class USkidCourierRoute;

/**
 * Par sweep: runs the reference pilots across late starts, seeded control error and frame rates on one route.
 * Test tooling only (lives under Private/Tests). It reports; it never changes a route, par, grade or budget.
 */
struct FSkidParSweepConfig
{
	/** Late starts in sim seconds. Provisional: 0, 1, 2 and 4 s. */
	TArray<double> LateStartSeconds = {0.0, 1.0, 2.0, 4.0};
	/** Frame rates. The first is the reference for frame-rate agreement. */
	TArray<int32> FrameRates = {30, 60, 120, 144};
	/** Seeded control-error runs per cell. Provisional: 200. */
	int32 ErrorRunsPerCell = 200;
	/** Steering up to this many radians and thrust up to this fraction, per fixed step. Provisional: 0.1. */
	double ControlErrorMagnitude = 0.1;
	/** Seed of the first error run; run i uses BaseSeed + i, the same seeds at every frame rate. */
	uint64 BaseSeed = 1;
};

/** One row of the report: a pilot, a late start, a frame rate and whether control error is on. */
struct FSkidParSweepCell
{
	ESkidReferencePilot Pilot = ESkidReferencePilot::ServiceLaneClean;
	double LateStartSeconds = 0.0;
	int32 FrameRate = 60;
	bool bControlError = false;
	int32 Runs = 0;
	int32 Wins = 0;
	/** Losses by cause. The sim has no enemy fire, so no run can lose by the player being destroyed. */
	int32 LostEscaped = 0;
	int32 LostNotEnded = 0;
	/** Terminal times over the winning runs. Zero when nothing won. */
	double MinSeconds = 0.0;
	double MedianSeconds = 0.0;
	double P95Seconds = 0.0;
	double MaxSeconds = 0.0;
	/** Winning runs whose terminal time is within 45 to 55 s. */
	int32 WinsInBand = 0;
	/** Grade of the median time at full hull, against the route's stored par. */
	ESkidMissionGrade MedianGrade = ESkidMissionGrade::Failed;

	/** The cell's median is inside 45 to 55 s. */
	bool IsMedianInBand() const { return Wins > 0 && MedianSeconds >= 45.0 && MedianSeconds <= 55.0; }
};

/** One route's sweep: its cells and the findings the report states. */
struct FSkidParSweepRoute
{
	FString Label;
	/** False when the authored asset is missing from the workspace. The report says so; nothing is substituted. */
	bool bPresent = true;
	float StoredParSeconds = 0.f;
	float MeasuredParSeconds = 0.f;
	TArray<FSkidParSweepCell> Cells;
	/** Plain-text findings, in the order the report prints them. */
	TArray<FString> Findings;
};

namespace SkidParSweep
{
	/** Sweeps the three pilots on Route. Error cells run only when bWithControlError is set. */
	FSkidParSweepRoute RunSweep(const USkidCourierRoute* Route, const FString& Label, const FSkidParSweepConfig& Config, bool bWithControlError);

	/** The grade name as the report prints it. */
	const TCHAR* GradeName(ESkidMissionGrade Grade);

	/** The pilot's name as the report prints it. */
	const TCHAR* PilotName(ESkidReferencePilot Pilot);

	/** The markdown report: provenance, then one set of tables and findings per route. */
	FString ToMarkdown(const TArray<FSkidParSweepRoute>& Routes, const FSkidParSweepConfig& Config, bool bWithControlError, const FString& Commit);

	/** The same cells as CSV, one row per cell, for diffing a later run. */
	FString ToCsv(const TArray<FSkidParSweepRoute>& Routes);
}
