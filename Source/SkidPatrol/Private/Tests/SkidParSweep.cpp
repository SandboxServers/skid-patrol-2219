// Skid Patrol 2219

#include "SkidParSweep.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Set.h"
#include "SkidCourierRoute.h"
#include "SkidFixedStepClock.h"

namespace
{
	/** The intent band: a clean clear lands in 45 to 55 s. */
	constexpr double BandLowSeconds = 45.0;
	constexpr double BandHighSeconds = 55.0;
	/** The clean service-lane clear is under this. */
	constexpr double CleanUnderSeconds = 54.0;
	/** A 90 s clear is the case #100 says must miss S. */
	constexpr double SlowClearSeconds = 90.0;
	/** Stored par is within this many seconds of measured par. */
	constexpr double ParToleranceSeconds = 2.0;
	/** Reference frame rate for the single-cell findings. Falls back to the first configured rate. */
	constexpr int32 ReferenceFrameRate = 60;

	const ESkidReferencePilot SweepPilots[3] = {ESkidReferencePilot::MainChannel, ESkidReferencePilot::ServiceLaneClean, ESkidReferencePilot::ServiceLaneBotched};

	double NearestRankPercentile(const TArray<double>& Sorted, double Fraction)
	{
		if (Sorted.IsEmpty())
		{
			return 0.0;
		}
		const int32 Index = FMath::Clamp(FMath::CeilToInt(Fraction * Sorted.Num()) - 1, 0, Sorted.Num() - 1);
		return Sorted[Index];
	}

	double MedianOfSorted(const TArray<double>& Sorted)
	{
		if (Sorted.IsEmpty())
		{
			return 0.0;
		}
		const int32 Mid = Sorted.Num() / 2;
		return Sorted.Num() % 2 == 1 ? Sorted[Mid] : 0.5 * (Sorted[Mid - 1] + Sorted[Mid]);
	}

	/** The grade a clear of Seconds earns at full hull, against Par. */
	ESkidMissionGrade GradeAtFullHull(double Seconds, float ParSeconds)
	{
		FSkidMissionResult Result;
		Result.ObjectivesTotal = 1;
		Result.ObjectivesComplete = 1;
		Result.bPrimaryComplete = true;
		Result.Seconds = static_cast<float>(Seconds);
		Result.ParSeconds = ParSeconds;
		Result.HullLost = 0.f;
		Result.CiviliansLost = 0;
		return FSkidMissionScore::Grade(Result);
	}

	FSkidParSweepCell Summarise(ESkidReferencePilot Pilot, double LateStart, int32 FrameRate, bool bControlError, const TArray<FSkidInterceptSimResult>& Runs, float StoredPar)
	{
		FSkidParSweepCell Cell;
		Cell.Pilot = Pilot;
		Cell.LateStartSeconds = LateStart;
		Cell.FrameRate = FrameRate;
		Cell.bControlError = bControlError;
		Cell.Runs = Runs.Num();

		TArray<double> Times;
		for (const FSkidInterceptSimResult& Run : Runs)
		{
			if (Run.bWon)
			{
				++Cell.Wins;
				Times.Add(Run.TerminalSeconds);
				if (Run.TerminalSeconds >= BandLowSeconds && Run.TerminalSeconds <= BandHighSeconds)
				{
					++Cell.WinsInBand;
				}
			}
			else if (Run.bGateCrossed)
			{
				++Cell.LostEscaped;
			}
			else
			{
				++Cell.LostNotEnded;
			}
		}

		Times.Sort();
		if (!Times.IsEmpty())
		{
			Cell.MinSeconds = Times[0];
			Cell.MaxSeconds = Times.Last();
			Cell.MedianSeconds = MedianOfSorted(Times);
			Cell.P95Seconds = NearestRankPercentile(Times, 0.95);
			Cell.MedianGrade = GradeAtFullHull(Cell.MedianSeconds, StoredPar);
		}
		return Cell;
	}

	const FSkidParSweepCell* FindCell(const TArray<FSkidParSweepCell>& Cells, ESkidReferencePilot Pilot, double LateStart, int32 FrameRate, bool bControlError)
	{
		for (const FSkidParSweepCell& Cell : Cells)
		{
			if (Cell.Pilot == Pilot && FMath::IsNearlyEqual(Cell.LateStartSeconds, LateStart) && Cell.FrameRate == FrameRate && Cell.bControlError == bControlError)
			{
				return &Cell;
			}
		}
		return nullptr;
	}

	FString YesNo(bool bValue)
	{
		return bValue ? TEXT("yes") : TEXT("no");
	}

	FString Lane(ESkidReferencePilot Pilot)
	{
		return SkidParSweep::PilotName(Pilot);
	}
}

const TCHAR* SkidParSweep::GradeName(ESkidMissionGrade Grade)
{
	switch (Grade)
	{
		case ESkidMissionGrade::S:
			return TEXT("S");
		case ESkidMissionGrade::A:
			return TEXT("A");
		case ESkidMissionGrade::B:
			return TEXT("B");
		case ESkidMissionGrade::C:
			return TEXT("C");
		case ESkidMissionGrade::D:
			return TEXT("D");
		default:
			return TEXT("Failed");
	}
}

const TCHAR* SkidParSweep::PilotName(ESkidReferencePilot Pilot)
{
	switch (Pilot)
	{
		case ESkidReferencePilot::MainChannel:
			return TEXT("Main channel");
		case ESkidReferencePilot::ServiceLaneClean:
			return TEXT("Service lane (clean)");
		case ESkidReferencePilot::ServiceLaneBotched:
			return TEXT("Service lane (botched, context)");
		default:
			return TEXT("Idle");
	}
}

FSkidParSweepRoute SkidParSweep::RunSweep(const USkidCourierRoute* Route, const FString& Label, const FSkidParSweepConfig& Config, bool bWithControlError)
{
	FSkidParSweepRoute Out;
	Out.Label = Label;
	Out.bPresent = Route != nullptr;
	if (!Route)
	{
		Out.Findings.Add(TEXT("The route is not in this workspace. No runs were made, and no other route was substituted."));
		return Out;
	}

	Out.StoredParSeconds = Route->ParSeconds;
	Out.MeasuredParSeconds = FSkidInterceptSim::MeasurePar(Route);

	const int32 NumRates = Config.FrameRates.Num();
	const double StepSeconds = FSkidFixedStepClock::StepSeconds;
	int32 AgreementChecks = 0;
	int32 AgreementFailures = 0;
	int32 ReplayChecks = 0;
	int32 ReplayMismatches = 0;
	int32 DistinctErrorTraces = 0;
	// Range entry and first shot of each lane at no late start, at the first configured rate: the diagnosis for the stop time.
	double CleanInRange = 0.0, CleanFirstShot = 0.0, MainInRange = 0.0, MainFirstShot = 0.0;

	for (ESkidReferencePilot Pilot : SweepPilots)
	{
		for (double LateStart : Config.LateStartSeconds)
		{
			// Results per frame rate, then per run. Every frame rate gets the same seeds.
			TArray<TArray<FSkidInterceptSimResult>> NoError;
			TArray<TArray<FSkidInterceptSimResult>> WithError;
			NoError.SetNum(NumRates);
			WithError.SetNum(NumRates);
			for (int32 Rate = 0; Rate < NumRates; ++Rate)
			{
				const double FrameSeconds = 1.0 / static_cast<double>(Config.FrameRates[Rate]);
				FSkidInterceptSimVariant Variant;
				Variant.LateStartSeconds = LateStart;
				NoError[Rate].Add(FSkidInterceptSim::Run(Route, Pilot, FrameSeconds, Variant));
				if (bWithControlError)
				{
					Variant.ControlErrorMagnitude = Config.ControlErrorMagnitude;
					for (int32 Run = 0; Run < Config.ErrorRunsPerCell; ++Run)
					{
						Variant.Seed = Config.BaseSeed + static_cast<uint64>(Run);
						WithError[Rate].Add(FSkidInterceptSim::Run(Route, Pilot, FrameSeconds, Variant));
					}
				}
			}

			if (LateStart == 0.0 && NumRates > 0)
			{
				const FSkidInterceptSimResult& Probe = NoError[0][0];
				if (Pilot == ESkidReferencePilot::ServiceLaneClean)
				{
					CleanInRange = Probe.FirstInRangeSeconds;
					CleanFirstShot = Probe.FirstShotSeconds;
				}
				else if (Pilot == ESkidReferencePilot::MainChannel)
				{
					MainInRange = Probe.FirstInRangeSeconds;
					MainFirstShot = Probe.FirstShotSeconds;
				}
			}

			for (int32 Rate = 0; Rate < NumRates; ++Rate)
			{
				Out.Cells.Add(Summarise(Pilot, LateStart, Config.FrameRates[Rate], false, NoError[Rate], Out.StoredParSeconds));
			}
			if (bWithControlError)
			{
				for (int32 Rate = 0; Rate < NumRates; ++Rate)
				{
					Out.Cells.Add(Summarise(Pilot, LateStart, Config.FrameRates[Rate], true, WithError[Rate], Out.StoredParSeconds));
				}
			}

			// Frame-rate agreement without error: the stop must agree with the reference rate within one fixed step.
			for (int32 Rate = 1; Rate < NumRates && NumRates > 0; ++Rate)
			{
				const FSkidInterceptSimResult& Ref = NoError[0][0];
				const FSkidInterceptSimResult& Other = NoError[Rate][0];
				++AgreementChecks;
				const bool bAgree = Ref.bWon == Other.bWon && (!Ref.bWon || FMath::Abs(Ref.TerminalSeconds - Other.TerminalSeconds) <= StepSeconds + 1e-9);
				if (!bAgree)
				{
					++AgreementFailures;
					Out.Findings.Add(FString::Printf(TEXT("DISAGREEMENT: %s, late start %.0f s: %d fps stops at %.3f s, %d fps at %.3f s. Not within one fixed step."),
						*Lane(Pilot), LateStart, Config.FrameRates[0], Ref.TerminalSeconds, Config.FrameRates[Rate], Other.TerminalSeconds));
				}
			}

			// Control error is drawn per fixed step, so a seed must replay identically at every frame rate.
			if (bWithControlError && NumRates > 0)
			{
				TSet<uint64> Traces;
				for (int32 Run = 0; Run < WithError[0].Num(); ++Run)
				{
					Traces.Add(WithError[0][Run].PilotTraceHash);
				}
				DistinctErrorTraces = FMath::Max(DistinctErrorTraces, Traces.Num());
				for (int32 Rate = 1; Rate < NumRates; ++Rate)
				{
					for (int32 Run = 0; Run < WithError[Rate].Num() && Run < WithError[0].Num(); ++Run)
					{
						++ReplayChecks;
						if (WithError[Rate][Run].PilotTraceHash != WithError[0][Run].PilotTraceHash)
						{
							++ReplayMismatches;
						}
					}
				}
			}
		}
	}

	// Findings, in the order the report prints them.
	const int32 RefRate = Config.FrameRates.Contains(ReferenceFrameRate) ? ReferenceFrameRate : (NumRates > 0 ? Config.FrameRates[0] : ReferenceFrameRate);
	const FSkidParSweepCell* Clean = FindCell(Out.Cells, ESkidReferencePilot::ServiceLaneClean, 0.0, RefRate, false);
	const FSkidParSweepCell* Main = FindCell(Out.Cells, ESkidReferencePilot::MainChannel, 0.0, RefRate, false);
	if (Clean && Clean->Wins == 1)
	{
		const double T = Clean->MedianSeconds;
		Out.Findings.Add(FString::Printf(TEXT("Clean service lane, no late start, %d fps, no error: stops at %.3f s. Inside 45 to 55 s: %s. Under 54 s: %s."),
			RefRate, T, *YesNo(T >= BandLowSeconds && T <= BandHighSeconds), *YesNo(T < CleanUnderSeconds)));
	}
	else
	{
		Out.Findings.Add(TEXT("Clean service lane does not win at the reference settings. The intent cannot be checked."));
	}
	Out.Findings.Add(FString::Printf(TEXT("Range entry and first shot, no late start and no error: service lane in range at %.2f s, first shot at %.2f s; main channel in range at %.2f s, first shot at %.2f s."),
		CleanInRange, CleanFirstShot, MainInRange, MainFirstShot));
	Out.Findings.Add(FString::Printf(TEXT("Stored ParSeconds %.0f s against measured par %.0f s: within 2 s: %s."),
		Out.StoredParSeconds, Out.MeasuredParSeconds, *YesNo(FMath::Abs(Out.StoredParSeconds - Out.MeasuredParSeconds) <= ParToleranceSeconds)));
	Out.Findings.Add(FString::Printf(TEXT("A 90 s clear at full hull, against the stored par, grades %s. Misses S: %s."),
		SkidParSweep::GradeName(GradeAtFullHull(SlowClearSeconds, Out.StoredParSeconds)),
		*YesNo(GradeAtFullHull(SlowClearSeconds, Out.StoredParSeconds) != ESkidMissionGrade::S)));
	if (Clean && Main && Clean->Wins == 1 && Main->Wins == 1)
	{
		const bool bMainLater = Main->MedianSeconds > Clean->MedianSeconds;
		Out.Findings.Add(FString::Printf(TEXT("Main channel (%.3f s) clears later than the service lane (%.3f s): %s."), Main->MedianSeconds, Clean->MedianSeconds, *YesNo(bMainLater)));
		if (!bMainLater)
		{
			Out.Findings.Add(TEXT("RECORD: the main channel clears earlier than or equal to the service lane on this route. This answers the open question #100 left."));
		}
	}
	if (AgreementChecks > 0)
	{
		Out.Findings.Add(FString::Printf(TEXT("Frame-rate agreement without error: %d of %d checks agree within one fixed step (%.4f s)."),
			AgreementChecks - AgreementFailures, AgreementChecks, StepSeconds));
	}
	if (bWithControlError)
	{
		Out.Findings.Add(FString::Printf(TEXT("Control error replay: %d of %d per-run comparisons across frame rates match the trace of the reference rate. Distinct error traces per cell: up to %d of %d seeds."),
			ReplayChecks - ReplayMismatches, ReplayChecks, DistinctErrorTraces, Config.ErrorRunsPerCell));
	}

	int32 Outside = 0;
	int32 CellsNoError = 0;
	for (const FSkidParSweepCell& Cell : Out.Cells)
	{
		if (!Cell.bControlError && Cell.Wins > 0)
		{
			++CellsNoError;
			if (!Cell.IsMedianInBand())
			{
				++Outside;
			}
		}
	}
	Out.Findings.Add(FString::Printf(TEXT("Cells with a median outside 45 to 55 s (no error, winning cells): %d of %d."), Outside, CellsNoError));

	return Out;
}

FString SkidParSweep::ToMarkdown(const TArray<FSkidParSweepRoute>& Routes, const FSkidParSweepConfig& Config, bool bWithControlError, const FString& Commit)
{
	FString Out;
	auto Add = [&Out](const FString& Line)
	{
		Out += Line + TEXT("\n");
	};

	Add(TEXT("# M1 par sweep: reference pilots across late start, control error and frame rate"));
	Add(TEXT(""));
	Add(TEXT("Issue #106 (follow-up to #98 and #100). Credit: this is measurement of the intercept built for Skid Patrol 2219. Generated by `SkidPatrol.Game.InterceptSim.ParSweepFull`. Machine-readable copy: `M1-par-sweep.csv`."));
	Add(TEXT(""));
	Add(TEXT("## Provenance"));
	Add(TEXT(""));
	Add(FString::Printf(TEXT("- Sim commit: `%s`"), Commit.IsEmpty() ? TEXT("not recorded (run with -SweepCommit=<sha>)") : *Commit));
	Add(TEXT("- Sim: `FSkidInterceptSim`, fixed step 1/120 s. Frame rate only groups whole steps."));
	Add(TEXT("- Late starts (provisional): 0, 1, 2, 4 s. The pilot holds still until the late start has passed; the run clock starts on the first fixed step."));
	Add(FString::Printf(TEXT("- Control error (provisional): steering up to %.2f rad and thrust up to %.0f %% per fixed step, uniform, drawn on every step."), Config.ControlErrorMagnitude, Config.ControlErrorMagnitude * 100.0));
	Add(FString::Printf(TEXT("- Seeds: %d runs per error cell, seeds %llu to %llu. Each seed is used at every frame rate."), Config.ErrorRunsPerCell, Config.BaseSeed, Config.BaseSeed + static_cast<uint64>(FMath::Max(0, Config.ErrorRunsPerCell - 1))));
	Add(TEXT("- Frame rates: 30, 60, 120, 144 fps."));
	Add(TEXT("- Intent: a clean service-lane clear is inside 45 to 55 s and under 54 s. Medians outside 45 to 55 s are marked."));
	Add(TEXT("- Losses: \"escaped\" means the courier went through the gate. The sim has no enemy fire, so no run can lose by the player being destroyed; that column is 0 by construction."));
	Add(TEXT("- Grade: `FSkidMissionScore` at full hull (no hull lost, no civilians lost), with the route's stored ParSeconds."));
	Add(TEXT(""));
	Add(TEXT("## Routes"));
	Add(TEXT(""));
	Add(TEXT("| Route | Stored ParSeconds | Measured par (ceil of clean clear) | Present |"));
	Add(TEXT("|---|---|---|---|"));
	for (const FSkidParSweepRoute& Route : Routes)
	{
		Add(FString::Printf(TEXT("| %s | %.0f | %.0f | %s |"), *Route.Label, Route.StoredParSeconds, Route.MeasuredParSeconds, Route.bPresent ? TEXT("yes") : TEXT("no")));
	}
	Add(TEXT(""));

	for (const FSkidParSweepRoute& Route : Routes)
	{
		Add(FString::Printf(TEXT("## Route: %s"), *Route.Label));
		Add(TEXT(""));
		if (!Route.bPresent)
		{
			Add(TEXT("The authored asset is not in this workspace, so no authored-route numbers exist. Nothing was substituted from the synthetic route."));
			Add(TEXT(""));
			continue;
		}
		Add(TEXT("### Findings"));
		Add(TEXT(""));
		for (const FString& Finding : Route.Findings)
		{
			Add(TEXT("- ") + Finding);
		}
		Add(TEXT(""));

		for (int32 Table = 0; Table < (bWithControlError ? 2 : 1); ++Table)
		{
			const bool bError = Table == 1;
			Add(bError ? TEXT("### Table B: with control error") : TEXT("### Table A: no control error"));
			Add(TEXT(""));
			Add(TEXT("| Lane | Late start (s) | FPS | Wins | Win % | Min (s) | Median (s) | P95 (s) | Max (s) | Lost: escaped | Lost: not ended | Median in 45-55 s | Median grade |"));
			Add(TEXT("|---|---|---|---|---|---|---|---|---|---|---|---|---|"));
			for (const FSkidParSweepCell& Cell : Route.Cells)
			{
				if (Cell.bControlError != bError)
				{
					continue;
				}
				const double WinPct = Cell.Runs > 0 ? 100.0 * Cell.Wins / Cell.Runs : 0.0;
				const bool bHasWins = Cell.Wins > 0;
				Add(FString::Printf(TEXT("| %s | %.0f | %d | %d/%d | %.1f | %s | %s | %s | %s | %d | %d | %s | %s |"),
					*Lane(Cell.Pilot), Cell.LateStartSeconds, Cell.FrameRate, Cell.Wins, Cell.Runs, WinPct,
					bHasWins ? *FString::Printf(TEXT("%.3f"), Cell.MinSeconds) : TEXT("-"),
					bHasWins ? *FString::Printf(TEXT("%.3f"), Cell.MedianSeconds) : TEXT("-"),
					bHasWins ? *FString::Printf(TEXT("%.3f"), Cell.P95Seconds) : TEXT("-"),
					bHasWins ? *FString::Printf(TEXT("%.3f"), Cell.MaxSeconds) : TEXT("-"),
					Cell.LostEscaped, Cell.LostNotEnded,
					bHasWins ? (Cell.IsMedianInBand() ? TEXT("inside") : TEXT("OUTSIDE")) : TEXT("-"),
					GradeName(Cell.MedianGrade)));
			}
			Add(TEXT(""));
		}
	}

	return Out;
}

FString SkidParSweep::ToCsv(const TArray<FSkidParSweepRoute>& Routes)
{
	FString Out = TEXT("route,pilot,late_start_s,fps,control_error,runs,wins,win_pct,min_s,median_s,p95_s,max_s,wins_in_band,lost_escaped,lost_not_ended,median_in_band,median_grade\n");
	for (const FSkidParSweepRoute& Route : Routes)
	{
		for (const FSkidParSweepCell& Cell : Route.Cells)
		{
			const double WinPct = Cell.Runs > 0 ? 100.0 * Cell.Wins / Cell.Runs : 0.0;
			Out += FString::Printf(TEXT("\"%s\",\"%s\",%.0f,%d,%s,%d,%d,%.1f,%.3f,%.3f,%.3f,%.3f,%d,%d,%d,%s,%s\n"),
				*Route.Label, PilotName(Cell.Pilot), Cell.LateStartSeconds, Cell.FrameRate, Cell.bControlError ? TEXT("yes") : TEXT("no"),
				Cell.Runs, Cell.Wins, WinPct, Cell.MinSeconds, Cell.MedianSeconds, Cell.P95Seconds, Cell.MaxSeconds,
				Cell.WinsInBand, Cell.LostEscaped, Cell.LostNotEnded, Cell.IsMedianInBand() ? TEXT("yes") : TEXT("no"), GradeName(Cell.MedianGrade));
		}
	}
	return Out;
}

#endif
