// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "SkidCourierRoute.h"
#include "SkidFixedStepClock.h"
#include "SkidInterceptSim.h"
#include "SkidInterceptTestSupport.h"
#include "SkidParSweep.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidParSweepTestSupport
{
	/** Frame rates the agreement checks run at. */
	const int32 Rates[4] = {30, 60, 120, 144};
	const ESkidReferencePilot LanePilots[2] = {ESkidReferencePilot::ServiceLaneClean, ESkidReferencePilot::MainChannel};
	constexpr double ErrorMagnitude = 0.1;
	constexpr const TCHAR* SyntheticLabel = TEXT("synthetic (MakeSyntheticRoute)");
	constexpr const TCHAR* AuthoredLabel = TEXT("DA_E1M01_CourierRoute (authored)");
	constexpr double Step = FSkidFixedStepClock::StepSeconds;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimVariantDefaults, "SkidPatrol.Game.InterceptSim.VariantDefaultsUnchanged", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimVariantDefaults::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();
	const ESkidReferencePilot Pilots[4] = {ESkidReferencePilot::Idle, ESkidReferencePilot::ServiceLaneClean, ESkidReferencePilot::MainChannel, ESkidReferencePilot::ServiceLaneBotched};

	for (ESkidReferencePilot Pilot : Pilots)
	{
		const FSkidInterceptSimResult Plain = FSkidInterceptSim::Run(Route, Pilot, SkidParSweepTestSupport::Step);
		// A seed with no error and no late start must change nothing.
		FSkidInterceptSimVariant Off;
		Off.Seed = 99;
		const FSkidInterceptSimResult WithDefaults = FSkidInterceptSim::Run(Route, Pilot, SkidParSweepTestSupport::Step, Off);

		TestEqual(TEXT("a default variant wins the same way"), WithDefaults.bWon, Plain.bWon);
		TestEqual(TEXT("a default variant stops at the same step"), WithDefaults.TerminalSeconds, Plain.TerminalSeconds);
		TestEqual(TEXT("a default variant fires the same shots"), WithDefaults.ShotsFired, Plain.ShotsFired);
		TestEqual(TEXT("a default variant hits the same"), WithDefaults.HitsLanded, Plain.HitsLanded);
		TestEqual(TEXT("a default variant has the same pilot trace"), WithDefaults.PilotTraceHash, Plain.PilotTraceHash);
	}

	const FSkidInterceptSimResult Idle = FSkidInterceptSim::Run(Route, ESkidReferencePilot::Idle, SkidParSweepTestSupport::Step);
	TestEqual(TEXT("an idle run has no pilot trace"), Idle.PilotTraceHash, static_cast<uint64>(0));

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimSeedReplays, "SkidPatrol.Game.InterceptSim.SeedReplays", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimSeedReplays::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();

	FSkidInterceptSimVariant Seven;
	Seven.ControlErrorMagnitude = SkidParSweepTestSupport::ErrorMagnitude;
	Seven.Seed = 7;
	const FSkidInterceptSimResult First = FSkidInterceptSim::Run(Route, ESkidReferencePilot::ServiceLaneClean, SkidParSweepTestSupport::Step, Seven);
	const FSkidInterceptSimResult Again = FSkidInterceptSim::Run(Route, ESkidReferencePilot::ServiceLaneClean, SkidParSweepTestSupport::Step, Seven);
	TestTrue(TEXT("the same seed replays the same pilot trace"), First.PilotTraceHash == Again.PilotTraceHash && First.PilotTraceHash != 0);
	TestEqual(TEXT("the same seed replays the same stop"), First.TerminalSeconds, Again.TerminalSeconds);
	TestEqual(TEXT("the same seed replays the same shots"), First.ShotsFired, Again.ShotsFired);

	for (uint64 Seed = 1; Seed <= 4; ++Seed)
	{
		FSkidInterceptSimVariant Other = Seven;
		Other.Seed = Seed;
		const FSkidInterceptSimResult Result = FSkidInterceptSim::Run(Route, ESkidReferencePilot::ServiceLaneClean, SkidParSweepTestSupport::Step, Other);
		TestTrue(FString::Printf(TEXT("seed %llu gives a different trace from seed 7 for a nonzero error"), Seed), Result.PilotTraceHash != First.PilotTraceHash);
	}

	// With no error the seed is ignored entirely.
	FSkidInterceptSimVariant NoErrorA;
	NoErrorA.Seed = 1;
	FSkidInterceptSimVariant NoErrorB;
	NoErrorB.Seed = 2;
	const FSkidInterceptSimResult QuietA = FSkidInterceptSim::Run(Route, ESkidReferencePilot::ServiceLaneClean, SkidParSweepTestSupport::Step, NoErrorA);
	const FSkidInterceptSimResult QuietB = FSkidInterceptSim::Run(Route, ESkidReferencePilot::ServiceLaneClean, SkidParSweepTestSupport::Step, NoErrorB);
	TestEqual(TEXT("with no error, seeds 1 and 2 give the same trace"), QuietA.PilotTraceHash, QuietB.PilotTraceHash);

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimVariantFrameRateAgreement, "SkidPatrol.Game.InterceptSim.FrameRateAgreement", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimVariantFrameRateAgreement::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();
	const double StepSeconds = FSkidFixedStepClock::StepSeconds;

	for (ESkidReferencePilot Pilot : SkidParSweepTestSupport::LanePilots)
	{
		for (double LateStart : {0.0, 2.0})
		{
			for (bool bError : {false, true})
			{
				FSkidInterceptSimVariant Variant;
				Variant.LateStartSeconds = LateStart;
				Variant.ControlErrorMagnitude = bError ? SkidParSweepTestSupport::ErrorMagnitude : 0.0;
				Variant.Seed = 3;

				const FSkidInterceptSimResult Reference = FSkidInterceptSim::Run(Route, Pilot, 1.0 / SkidParSweepTestSupport::Rates[0], Variant);
				for (int32 Rate : SkidParSweepTestSupport::Rates)
				{
					const FSkidInterceptSimResult Result = FSkidInterceptSim::Run(Route, Pilot, 1.0 / Rate, Variant);
					const FString Case = FString::Printf(TEXT("pilot %d, late %.0f s, error %d, %d fps"), (int32)Pilot, LateStart, bError ? 1 : 0, Rate);
					TestEqual(*FString::Printf(TEXT("%s: the win agrees"), *Case), Result.bWon, Reference.bWon);
					TestTrue(*FString::Printf(TEXT("%s: the stop agrees within one fixed step"), *Case),
						FMath::Abs(Result.TerminalSeconds - Reference.TerminalSeconds) <= StepSeconds + 1e-9);
					// Error is drawn per fixed step, so the whole pilot trace must match at every frame rate.
					TestEqual(*FString::Printf(TEXT("%s: the pilot trace agrees"), *Case), Result.PilotTraceHash, Reference.PilotTraceHash);
				}
			}
		}
	}

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimParSweepSlice, "SkidPatrol.Game.InterceptSim.ParSweepSlice", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimParSweepSlice::RunTest(const FString& Parameters)
{
	// A small slice that runs by default. The full grid is ParSweepFull, behind a flag.
	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();

	FSkidParSweepConfig Config;
	Config.LateStartSeconds = {0.0, 2.0};
	Config.FrameRates = {60, 144};
	Config.ErrorRunsPerCell = 3;
	Config.ControlErrorMagnitude = SkidParSweepTestSupport::ErrorMagnitude;

	const FSkidParSweepRoute Sweep = SkidParSweep::RunSweep(Route, SkidParSweepTestSupport::SyntheticLabel, Config, true);
	// 3 pilots x 2 late starts x 2 frame rates x (no error, error).
	TestEqual(TEXT("the slice has every cell"), Sweep.Cells.Num(), 24);

	const FSkidParSweepCell* Clean = nullptr;
	for (const FSkidParSweepCell& Cell : Sweep.Cells)
	{
		if (Cell.Pilot == ESkidReferencePilot::ServiceLaneClean && Cell.LateStartSeconds == 0.0 && Cell.FrameRate == 60 && !Cell.bControlError)
		{
			Clean = &Cell;
		}
	}
	TestNotNull(TEXT("the clean no-error cell exists"), Clean);
	if (Clean)
	{
		TestEqual(TEXT("the clean pilot wins the no-error cell"), Clean->Wins, 1);
		TestTrue(TEXT("the clean cell stops inside the 45 to 55 s band"), Clean->IsMedianInBand());
	}

	for (const FString& Finding : Sweep.Findings)
	{
		TestFalse(TEXT("no frame-rate disagreement in the slice"), Finding.StartsWith(TEXT("DISAGREEMENT")));
	}
	AddInfo(FString::Printf(TEXT("slice: %d findings"), Sweep.Findings.Num()));

	const FString Markdown = SkidParSweep::ToMarkdown({Sweep}, Config, true, TEXT("test"));
	TestTrue(TEXT("the markdown names the route"), Markdown.Contains(TEXT("## Route: synthetic")));
	TestTrue(TEXT("the markdown has the error table"), Markdown.Contains(TEXT("Table B: with control error")));
	const FString Csv = SkidParSweep::ToCsv({Sweep});
	TArray<FString> CsvLines;
	Csv.ParseIntoArrayLines(CsvLines, true);
	TestEqual(TEXT("the CSV has a header and one row per cell"), CsvLines.Num(), 25);

	// An authored route that is not in the workspace is reported as absent, never substituted.
	const FSkidParSweepRoute Absent = SkidParSweep::RunSweep(nullptr, SkidParSweepTestSupport::AuthoredLabel, Config, false);
	TestFalse(TEXT("a missing route is reported absent"), Absent.bPresent);
	TestEqual(TEXT("a missing route runs no cells"), Absent.Cells.Num(), 0);
	TestTrue(TEXT("the markdown says the authored asset is absent"), SkidParSweep::ToMarkdown({Absent}, Config, false, TEXT("test")).Contains(TEXT("not in this workspace")));

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimParSweepFull, "SkidPatrol.Game.InterceptSim.ParSweepFull", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimParSweepFull::RunTest(const FString& Parameters)
{
	// The full grid is minutes of sim. It runs only on request: -SkidParSweepFull. It writes the report and its CSV.
	if (!FParse::Param(FCommandLine::Get(), TEXT("SkidParSweepFull")))
	{
		AddInfo(TEXT("ParSweepFull skipped: pass -SkidParSweepFull to run the full grid and write docs/milestones/M1-par-sweep.md"));
		return true;
	}

	FString Commit;
	FParse::Value(FCommandLine::Get(), TEXT("SweepCommit="), Commit);

	FSkidParSweepConfig Config;

	TArray<FSkidParSweepRoute> Routes;
	USkidCourierRoute* Synthetic = SkidInterceptSimTestSupport::MakeSyntheticRoute();
	Routes.Add(SkidParSweep::RunSweep(Synthetic, SkidParSweepTestSupport::SyntheticLabel, Config, true));
	Synthetic->RemoveFromRoot();

	// The authored route counts once it is in the workspace. Until then the report says so.
	if (FPackageName::DoesPackageExist(SkidInterceptSimTestSupport::E1M01RoutePackagePath))
	{
		USkidCourierRoute* Authored = LoadObject<USkidCourierRoute>(nullptr, SkidInterceptSimTestSupport::E1M01RouteObjectPath);
		Routes.Add(SkidParSweep::RunSweep(Authored, SkidParSweepTestSupport::AuthoredLabel, Config, true));
	}
	else
	{
		FSkidParSweepRoute Absent = SkidParSweep::RunSweep(nullptr, SkidParSweepTestSupport::AuthoredLabel, Config, true);
		Routes.Add(Absent);
	}

	const FString Markdown = SkidParSweep::ToMarkdown(Routes, Config, true, Commit);
	const FString Csv = SkidParSweep::ToCsv(Routes);
	const FString ReportPath = FPaths::Combine(FPaths::ProjectDir(), TEXT("docs/milestones/M1-par-sweep.md"));
	const FString CsvPath = FPaths::Combine(FPaths::ProjectDir(), TEXT("docs/milestones/M1-par-sweep.csv"));
	TestTrue(TEXT("the report is written"), FFileHelper::SaveStringToFile(Markdown, *ReportPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
	TestTrue(TEXT("the CSV is written"), FFileHelper::SaveStringToFile(Csv, *CsvPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
	AddInfo(FString::Printf(TEXT("sweep written to %s and %s"), *ReportPath, *CsvPath));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimLateStartAndPar, "SkidPatrol.Game.InterceptSim.LateStartAndPar", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimLateStartAndPar::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();
	const double Frame = SkidParSweepTestSupport::Step;

	const FSkidInterceptSimResult Clean = FSkidInterceptSim::Run(Route, ESkidReferencePilot::ServiceLaneClean, Frame);
	TestTrue(TEXT("the clean service lane wins"), Clean.bWon);
	TestTrue(TEXT("the clean service lane is inside 45 to 55 s"), Clean.TerminalSeconds >= 45.0 && Clean.TerminalSeconds <= 55.0);
	TestTrue(TEXT("the clean service lane is under 54 s"), Clean.TerminalSeconds < 54.0);
	TestTrue(TEXT("measured par is within 2 s of the clean stop"), FMath::Abs(FSkidInterceptSim::MeasurePar(Route) - Clean.TerminalSeconds) <= 2.0);

	// A late start must never make a run finish earlier, and must delay the main channel.
	FSkidInterceptSimVariant Late;
	Late.LateStartSeconds = 1.0;
	const FSkidInterceptSimResult MainOnTime = FSkidInterceptSim::Run(Route, ESkidReferencePilot::MainChannel, Frame);
	const FSkidInterceptSimResult MainLate = FSkidInterceptSim::Run(Route, ESkidReferencePilot::MainChannel, Frame, Late);
	TestTrue(TEXT("the main channel wins on time"), MainOnTime.bWon);
	TestTrue(TEXT("a 1 s late start does not finish earlier"), !MainLate.bWon || MainLate.TerminalSeconds >= MainOnTime.TerminalSeconds);
	TestTrue(TEXT("the late-start pilot has a different trace from the on-time one"), MainLate.PilotTraceHash != MainOnTime.PilotTraceHash);

	// The main channel clears later than the service lane.
	TestTrue(TEXT("the main channel clears later than the service lane"), MainOnTime.TerminalSeconds > Clean.TerminalSeconds);

	// A 4 s late start costs the main channel the win: the courier escapes through the gate.
	Late.LateStartSeconds = 4.0;
	const FSkidInterceptSimResult MainVeryLate = FSkidInterceptSim::Run(Route, ESkidReferencePilot::MainChannel, Frame, Late);
	TestFalse(TEXT("the main channel loses at a 4 s late start"), MainVeryLate.bWon);

	Route->RemoveFromRoot();
	return true;
}

#endif
