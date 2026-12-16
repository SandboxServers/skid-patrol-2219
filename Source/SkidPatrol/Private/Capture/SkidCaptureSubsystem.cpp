// Skid Patrol 2219

#include "Capture/SkidCaptureSubsystem.h"
#include "Capture/SkidCaptureProbe.h"
#include "Capture/SkidCaptureImage.h"
#include "Capture/SkidCaptureInput.h"
#include "Capture/SkidCaptureRenderSettings.h"
#include "Capture/SkidSimStateHasher.h"
#include "Capture/SkidCaptureConstants.h"
#include "SkidPatrolPlayerController.h"
#include "SkidHoverMovementComponent.h"
#include "SkidPawn.h"
#include "SkidCombatComponent.h"
#include "SkidPracticeDrone.h"
#include "SkidDamageModel.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformMisc.h"
#include "Math/UnrealMathUtility.h"
#include "Engine/Engine.h"
#include "ShaderCompiler.h"
#include "ShaderPipelineCache.h"
#include "UObject/UObjectGlobals.h"
#include "UnrealClient.h"


DEFINE_LOG_CATEGORY_STATIC(LogSkidCapture, Log, All);

namespace
{
	/** A run that has not finished in this long is stopped. Keeps a stuck CI box from hanging for hours. */
	constexpr double WatchdogSeconds = 240.0;
	/** Warm-up that never opens the gate is a failure, not a wait. 30 s at 60 fps. */
	constexpr int32 MaxWarmupFrames = 1800;

	ASkidPawn* FindSkid(const UWorld* World)
	{
		return World ? Cast<ASkidPawn>(UGameplayStatics::GetPlayerPawn(World, 0)) : nullptr;
	}

	void SampleWarmupSignals(const UWorld* World, bool bHasSkid, FSkidCaptureWarmupGate::FSignals& Signals)
	{
		Signals.bLevelLoaded = World && World->HasBegunPlay() && bHasSkid;
		Signals.bStreamingIdle = !IsAsyncLoading() && World && !World->IsVisibilityRequestPending();
		Signals.bNoPendingShaderCompiles = !GShaderCompilingManager || GShaderCompilingManager->GetNumRemainingJobs() == 0;
		Signals.bNoPendingPsoCompiles = FShaderPipelineCache::NumPrecompilesRemaining() == 0;
		Signals.WallMs = FApp::GetDeltaTime() * 1000.0;
	}

	/** Hash of the simulation at the end of a frame: the skid, the steps since the gate opened, and the drones by name. */
	bool HashSimState(const UWorld* World, const ASkidPawn* Skid, int64 StepsSinceOpen, FString& OutHash, FString& OutError)
	{
		FSkidSimStateHasher Hasher;
		const USkidHoverMovementComponent* Movement = Skid->GetSkidMovement();
		const USkidCombatComponent* Combat = Skid->FindComponentByClass<USkidCombatComponent>();

		const FVector2D Velocity = Movement->GetSkidVelocity();
		Hasher.AddSkid(Movement->GetSimLocation(), FVector(Velocity.X, Velocity.Y, 0.f), Movement->GetHeadingDeg(),
			Movement->IsBoosting() ? 1.f : 0.f, Combat ? Combat->GetHeat().Heat : 0.f);
		Hasher.AddSteps(StepsSinceOpen);

		TArray<ASkidPracticeDrone*> Drones;
		for (TActorIterator<ASkidPracticeDrone> It(World); It; ++It)
		{
			Drones.Add(*It);
		}
		// Insertion sort by name: a handful of drones, and it keeps the hash independent of iteration order.
		for (int32 I = 1; I < Drones.Num(); ++I)
		{
			for (int32 J = I; J > 0 && FCString::Strcmp(*Drones[J - 1]->GetName(), *Drones[J]->GetName()) > 0; --J)
			{
				Swap(Drones[J - 1], Drones[J]);
			}
		}

		for (const ASkidPracticeDrone* Drone : Drones)
		{
			const FSkidDamageState& Damage = Drone->GetDamageState();
			Hasher.AddActor(Drone->GetFName(), Drone->GetActorLocation(), Damage.Shield + Damage.Armour, Damage.bDestroyed ? 1 : 0);
		}

		if (Hasher.HasError())
		{
			OutError = Hasher.GetError();
			return false;
		}
		OutHash = Hasher.HexDigest();
		return true;
	}

	bool WriteText(const FString& Path, const FString& Text, FString& OutError)
	{
		if (!FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			OutError = FString::Printf(TEXT("could not write %s"), *Path);
			return false;
		}
		return true;
	}
}

bool USkidCaptureSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const FSkidCaptureLaunchArgs Launch = FSkidCaptureLaunchArgs::Parse(FCommandLine::Get());
	return Launch.IsCapture() || Launch.IsProbe();
}

void USkidCaptureSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Args = FSkidCaptureLaunchArgs::Parse(FCommandLine::Get());
	EngineVersion = FEngineVersion::Current().ToString();

	if (Args.IsProbe())
	{
		// The probe proves the hook is in this build. It writes its file and exits before any level loads.
		FString Error;
		if (!SkidCapture::WriteProbe(Args.ProbePath, Error))
		{
			Fail(Error, 2);
			return;
		}
		Phase = EPhase::Finished;
		FPlatformMisc::RequestExitWithStatus(false, 0);
		return;
	}

	if (!Args.IsCapture())
	{
		return;
	}

	OutDirFull = FPaths::ConvertRelativePathToFull(Args.OutDir);
	IFileManager::Get().MakeDirectory(*OutDirFull, true);

	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Args.RequestPath))
	{
		Fail(FString::Printf(TEXT("request file not readable: %s"), *Args.RequestPath), 1);
		return;
	}

	TArray<FString> Errors;
	TOptional<FSkidCaptureRequest> Parsed = FSkidCaptureRequest::Parse(Json, Errors);
	if (!Parsed.IsSet() || Errors.Num() > 0)
	{
		Fail(FString::Printf(TEXT("request invalid: %s"), Errors.Num() > 0 ? *Errors[0] : TEXT("unknown error")), 1);
		return;
	}
	Request = Parsed.GetValue();
	Schedule = MakeUnique<FSkidCaptureSchedule>(Request);
	LastFrame = Schedule->GetLastFrame();

	// Fixed 60 fps: each world tick advances exactly 1/60 s, which the skid turns into two 1/120 s steps.
	FApp::SetUseFixedTimeStep(true);
	FApp::SetFixedDeltaTime(1.0 / static_cast<double>(SkidCapture::FixedFps));
	FMath::RandInit(Request.Seed);
	FMath::SRandInit(Request.Seed);

	const TArray<FString> Rejected = SkidCapture::ApplyRenderCvars();
	for (const SkidCapture::FRenderCvar& Cvar : SkidCapture::RenderCvarTable())
	{
		RenderSettingsReport.Add(Cvar.Name, Cvar.Value);
	}
	for (const FString& Name : Rejected)
	{
		RenderSettingsReport.Add(Name, TEXT("rejected"));
	}

	BeginFrameHandle = FCoreDelegates::OnBeginFrame.AddUObject(this, &USkidCaptureSubsystem::HandleBeginFrame);
	EndFrameHandle = FCoreDelegates::OnEndFrame.AddUObject(this, &USkidCaptureSubsystem::HandleEndFrame);
	ScreenshotHandle = UGameViewportClient::OnScreenshotCaptured().AddUObject(this, &USkidCaptureSubsystem::HandleScreenshot);

	StartSeconds = FPlatformTime::Seconds();
	Phase = EPhase::WarmingUp;
	UE_LOG(LogSkidCapture, Log, TEXT("Capture started: %s seed %d, %d frames"), *Request.Map, Request.Seed, LastFrame + 1);
}

void USkidCaptureSubsystem::Deinitialize()
{
	FCoreDelegates::OnBeginFrame.Remove(BeginFrameHandle);
	FCoreDelegates::OnEndFrame.Remove(EndFrameHandle);
	UGameViewportClient::OnScreenshotCaptured().Remove(ScreenshotHandle);
	Super::Deinitialize();
}

USkidCaptureSubsystem* USkidCaptureSubsystem::Get(const UObject* Context)
{
	const UWorld* World = Context ? Context->GetWorld() : nullptr;
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<USkidCaptureSubsystem>() : nullptr;
}

bool USkidCaptureSubsystem::IsCapturing() const
{
	return Phase == EPhase::WarmingUp || Phase == EPhase::Capturing;
}

bool USkidCaptureSubsystem::GetRequestedScheme(ESkidCaptureScheme& OutScheme) const
{
	if (!IsCapturing())
	{
		return false;
	}
	OutScheme = Request.Scheme;
	return true;
}

int32 USkidCaptureSubsystem::GetGameplayFrame() const
{
	return Phase == EPhase::Capturing ? GameplayFrame : -1;
}

void USkidCaptureSubsystem::AttachScriptedInput(UWorld* World)
{
	if (!IsCapturing() || !World)
	{
		return;
	}

	// The source reads the subsystem through a weak pointer: a controller that outlives the subsystem reads nothing.
	TWeakObjectPtr<USkidCaptureSubsystem> WeakThis(this);
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		ASkidPatrolPlayerController* Controller = Cast<ASkidPatrolPlayerController>(It->Get());
		if (Controller && !Controller->IsScriptedInput())
		{
			Controller->SetScriptedInputSource([WeakThis](FSkidFrameInput& Out)
				{
				const USkidCaptureSubsystem* Self = WeakThis.Get();
				if (!Self || !Self->bHavePendingInput)
				{
					return false;
				}
				Out = Self->PendingInput;
				return true; });
		}
	}
}

void USkidCaptureSubsystem::NotifyCaptureEventName(FName EventName)
{
	if (Phase != EPhase::Capturing)
	{
		return;
	}
	const TOptional<ESkidCaptureEvent> Event = SkidCaptureEvents::FromName(EventName.ToString());
	if (!Event.IsSet())
	{
		return;
	}

	Schedule->ResolveEvent(Event.GetValue(), GameplayFrame);
	// A shot that resolves on this frame needs its readback now. A readback already taken this frame is not retaken.
	const FSkidCaptureFrameWork Now = Schedule->ForFrame(GameplayFrame);
	if (Now.ShotsAtEnd.Num() > CurrentWork.ShotsAtEnd.Num())
	{
		CurrentWork.ShotsAtEnd = Now.ShotsAtEnd;
		RequestReadback();
	}
}

void USkidCaptureSubsystem::HandleBeginFrame()
{
	if (Phase == EPhase::Idle || Phase == EPhase::Finished)
	{
		return;
	}
	if (FPlatformTime::Seconds() - StartSeconds > WatchdogSeconds)
	{
		Fail(TEXT("watchdog: capture did not finish within 240 s"), 2);
		return;
	}

	UGameInstance* GameInstance = GetGameInstance();
	UWorld* World = GameInstance ? GameInstance->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}

	// The run starts on its own map. A different map (the editor's default) is travelled to once, then the run waits.
	const FString MapName = World->GetOutermost()->GetName();
	if (MapName != Request.Map)
	{
		if (!bTravelRequested)
		{
			bTravelRequested = true;
			UGameplayStatics::OpenLevel(World, FName(*Request.Map));
		}
		return;
	}

	if (World != BoundWorld.Get())
	{
		if (Phase == EPhase::Capturing)
		{
			Fail(TEXT("the level changed during the capture"), 2);
			return;
		}
		BoundWorld = World;
		Gate = FSkidCaptureWarmupGate();
	}

	bReadbackRequested = false;
	bHavePixels = false;
	bHavePendingInput = false;
	AttachScriptedInput(World);

	if (Phase == EPhase::WarmingUp)
	{
		ASkidPawn* Skid = FindSkid(World);
		FSkidCaptureWarmupGate::FSignals Signals;
		SampleWarmupSignals(World, Skid != nullptr, Signals);
		if (!Gate.Tick(Signals))
		{
			if (Gate.GetWarmupFrames() > MaxWarmupFrames)
			{
				Fail(TEXT("warm-up did not settle within 1800 frames"), 2);
			}
			return;
		}
		if (!Skid)
		{
			Fail(TEXT("no skid pawn when the gate opened"), 2);
			return;
		}

		// The gate opens on this frame: gameplay frame 0 starts here. Steps before it are subtracted, not reset,
		// because the movement clock's indices are shared with the gun.
		StepsAtOpen = Skid->GetSkidMovement()->GetClock().GetTotalSteps();
		GameplayFrame = 0;
		Phase = EPhase::Capturing;
		UE_LOG(LogSkidCapture, Log, TEXT("Capture gate open after %d warm-up frames"), Gate.GetWarmupFrames());
	}

	if (Phase == EPhase::Capturing)
	{
		RunGameplayBegin(World);
	}
}

void USkidCaptureSubsystem::RunGameplayBegin(UWorld* World)
{
	if (!FindSkid(World))
	{
		Fail(TEXT("skid pawn missing during the capture"), 2);
		return;
	}

	CurrentWork = Schedule->ForFrame(GameplayFrame);
	for (const FSkidCaptureInput& Input : CurrentWork.Inputs)
	{
		InputState.Apply(Input);
	}
	PendingInput = SkidCapture::ToFrameInput(InputState.Snapshot());
	bHavePendingInput = true;

	if (CurrentWork.ShotsAtEnd.Num() > 0 || CurrentWork.bClipSample)
	{
		RequestReadback();
	}
}

void USkidCaptureSubsystem::RequestReadback()
{
	if (bReadbackRequested)
	{
		return;
	}
	bReadbackRequested = true;
	// An empty name with no UI: the frame is delivered to the screenshot delegate and nothing is written to disk.
	FScreenshotRequest::RequestScreenshot(FString(), false, false);
}

void USkidCaptureSubsystem::HandleScreenshot(int32 Width, int32 Height, const TArray<FColor>& Colors)
{
	if (Phase != EPhase::Capturing || !bReadbackRequested || Colors.Num() != Width * Height)
	{
		return;
	}
	PixelBuffer = Colors;
	PixelSize = FIntPoint(Width, Height);
	bHavePixels = true;
}

void USkidCaptureSubsystem::HandleEndFrame()
{
	if (Phase != EPhase::Capturing)
	{
		return;
	}
	UGameInstance* GameInstance = GetGameInstance();
	UWorld* World = GameInstance ? GameInstance->GetWorld() : nullptr;
	if (!World || World != BoundWorld.Get())
	{
		return;
	}
	RunGameplayEnd(World);
}

void USkidCaptureSubsystem::RunGameplayEnd(UWorld* World)
{
	ASkidPawn* Skid = FindSkid(World);
	if (!Skid)
	{
		Fail(TEXT("skid pawn missing at the end of a frame"), 2);
		return;
	}
	USkidHoverMovementComponent* Movement = Skid->GetSkidMovement();
	bHavePendingInput = false;
	Gate.NoteGameplayWall(FApp::GetDeltaTime() * 1000.0);

	if (!StepAudit.Check(GameplayFrame, Movement->GetLastFrameStepCount(), Movement->GetClock()))
	{
		Fail(FString::Printf(TEXT("frame step audit: %s"), *StepAudit.GetError()), 2);
		return;
	}

	const int64 StepsSinceOpen = Movement->GetClock().GetTotalSteps() - StepsAtOpen;

	for (const FString& ShotName : CurrentWork.ShotsAtEnd)
	{
		const FSkidCaptureShot* Shot = FindShot(ShotName);
		if (!Shot)
		{
			Fail(FString::Printf(TEXT("shot %s is not in the request"), *ShotName), 2);
			return;
		}
		if (!bHavePixels)
		{
			Manifest.AddMissing(ShotName, TEXT("readback not delivered this frame"));
			continue;
		}

		FString Hash;
		FString Error;
		if (!HashSimState(World, Skid, StepsSinceOpen, Hash, Error))
		{
			Fail(FString::Printf(TEXT("shot %s: sim hash: %s"), *ShotName, *Error), 2);
			return;
		}
		TArray<uint8> Png;
		if (!SkidCapture::EncodePng(PixelBuffer, PixelSize, Png, Error) || !WriteFile(ShotName + TEXT(".png"), Png, Error))
		{
			Fail(FString::Printf(TEXT("shot %s: %s"), *ShotName, *Error), 2);
			return;
		}
		Manifest.AddShot(ShotName, Shot->Criterion, GameplayFrame, PixelSize.X, PixelSize.Y, Png, Hash);
	}

	for (const FString& ClipName : CurrentWork.ClipNames)
	{
		FClipState& State = Clips.FindOrAdd(ClipName);
		if (State.bFailed || State.bDone || !bHavePixels)
		{
			continue;
		}

		// Every fifth frame, box-filtered to the GIF size. The GIF is begun at the size the filter gives.
		TArray<FColor> Small;
		FIntPoint SmallSize;
		FString Error;
		if (!SkidCapture::BoxDownscale(PixelBuffer, PixelSize, SkidCapture::GifMaxWidth, Small, SmallSize))
		{
			Fail(FString::Printf(TEXT("clip %s: could not downscale the frame"), *ClipName), 2);
			return;
		}
		if (!State.bBegun)
		{
			if (!State.Writer.Begin(SmallSize.X, SmallSize.Y, SkidCapture::GifDelayCs, Error))
			{
				State.bFailed = true;
				Manifest.AddMissing(ClipName, Error);
				continue;
			}
			State.bBegun = true;
			State.Width = SmallSize.X;
			State.Height = SmallSize.Y;
		}
		if (!State.Writer.AddFrame(Small, Error))
		{
			State.bFailed = true;
			Manifest.AddMissing(ClipName, Error);
		}
	}

	for (const FSkidCaptureClip& Clip : Request.Clips)
	{
		if (Clip.ToFrame == GameplayFrame)
		{
			FinishClip(Clip.Name);
			if (Phase == EPhase::Finished)
			{
				return;
			}
		}
	}

	if (GameplayFrame >= LastFrame)
	{
		EndRun();
		return;
	}
	++GameplayFrame;
}

void USkidCaptureSubsystem::FinishClip(const FString& ClipName)
{
	const FSkidCaptureClip* Clip = FindClip(ClipName);
	if (!Clip)
	{
		return;
	}
	FClipState& State = Clips.FindOrAdd(ClipName);
	if (State.bDone)
	{
		return;
	}
	State.bDone = true;

	if (State.bFailed)
	{
		return;
	}
	if (!State.bBegun)
	{
		Manifest.AddMissing(ClipName, TEXT("no frames were sampled"));
		return;
	}

	const TArray<uint8> Gif = State.Writer.Finish();
	FString Error;
	if (!WriteFile(ClipName + TEXT(".gif"), Gif, Error))
	{
		Fail(FString::Printf(TEXT("clip %s: %s"), *ClipName, *Error), 2);
		return;
	}
	Manifest.AddClip(ClipName, Clip->Criterion, Clip->FromFrame, State.Width, State.Height, Gif);
}

bool USkidCaptureSubsystem::WriteFile(const FString& FileName, TConstArrayView<uint8> Bytes, FString& OutError) const
{
	const FString Path = FPaths::Combine(OutDirFull, FileName);
	if (!FFileHelper::SaveArrayToFile(Bytes, *Path))
	{
		OutError = FString::Printf(TEXT("could not write %s"), *Path);
		return false;
	}
	return true;
}

void USkidCaptureSubsystem::EndRun()
{
	for (const FString& Name : Schedule->GetUnresolvedEventShots())
	{
		Manifest.AddMissing(Name, TEXT("event never fired"));
	}
	for (const FSkidCaptureClip& Clip : Request.Clips)
	{
		FinishClip(Clip.Name);
	}

	Manifest.SetRun(Request.Map, Request.Seed, Request.Scheme, EngineVersion, RenderSettingsReport);
	Manifest.SetFrames(Gate.GetWarmupFrames(), LastFrame + 1);
	Manifest.SetHitch(Gate.HadHitch());
	for (const FString& Text : SkidCapture::SuppressedEffects())
	{
		Manifest.AddSuppressed(Text);
	}
	if (!Manifest.GetErrors().IsEmpty())
	{
		Fail(FString::Printf(TEXT("manifest: %s"), *Manifest.GetErrors()[0]), 2);
		return;
	}

	FString Error;
	if (!WriteText(FPaths::Combine(OutDirFull, TEXT("manifest.json")), Manifest.ToJson(), Error))
	{
		Fail(Error, 2);
		return;
	}

	Phase = EPhase::Finished;
	const FString Line = FString::Printf(TEXT("CAPTURE OK %s"), *OutDirFull);
	UE_LOG(LogSkidCapture, Log, TEXT("%s"), *Line);
	FPlatformMisc::LocalPrint(*(Line + TEXT("\n")));
	FPlatformMisc::RequestExitWithStatus(false, 0);
}

void USkidCaptureSubsystem::Fail(const FString& Reason, int32 Code)
{
	if (Phase == EPhase::Finished)
	{
		return;
	}
	Phase = EPhase::Finished;
	const FString Line = FString::Printf(TEXT("REASON: %s"), *Reason);
	UE_LOG(LogSkidCapture, Error, TEXT("%s"), *Line);
	FPlatformMisc::LocalPrint(*(Line + TEXT("\n")));
	FPlatformMisc::RequestExitWithStatus(false, static_cast<uint8>(Code));
}

const FSkidCaptureShot* USkidCaptureSubsystem::FindShot(const FString& Name) const
{
	for (const FSkidCaptureShot& Shot : Request.Shots)
	{
		if (Shot.Name == Name)
		{
			return &Shot;
		}
	}
	return nullptr;
}

const FSkidCaptureClip* USkidCaptureSubsystem::FindClip(const FString& Name) const
{
	for (const FSkidCaptureClip& Clip : Request.Clips)
	{
		if (Clip.Name == Name)
		{
			return &Clip;
		}
	}
	return nullptr;
}
