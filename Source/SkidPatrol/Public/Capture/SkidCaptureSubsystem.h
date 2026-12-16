// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Capture/SkidCaptureLaunchArgs.h"
#include "Capture/SkidCaptureRequest.h"
#include "Capture/SkidCaptureSchedule.h"
#include "Capture/SkidCaptureInputState.h"
#include "Capture/SkidCaptureWarmupGate.h"
#include "Capture/SkidFrameStepAudit.h"
#include "Capture/SkidCaptureManifest.h"
#include "Capture/SkidGifWriter.h"
#include "SkidPatrolPlayerController.h"
#include "SkidCaptureSubsystem.generated.h"

class ASkidPatrolPlayerController;
class ASkidPatrolGameMode;

/**
 * The capture hook. Exists only when -SkidCapture or -SkidCaptureProbe is on the command line; otherwise the game runs
 * unchanged. A capture run steps the simulation at 60 fps on a fixed seed, warms up until the level has settled, feeds
 * the scripted inputs frame by frame through the player controller, and writes each shot and clip with a manifest.
 */
UCLASS()
class SKIDPATROL_API USkidCaptureSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** The capture subsystem of the context's game instance, or null when no capture or probe switch is set. */
	static USkidCaptureSubsystem* Get(const UObject* Context);

	/** True from a valid -SkidCapture request until the run writes its manifest or fails. */
	bool IsCapturing() const;

	/** The scheme the request asks for. False when no capture is running. */
	bool GetRequestedScheme(ESkidCaptureScheme& OutScheme) const;

	/** Gameplay frame being run, 0-based from the first frame after warm-up. -1 during warm-up or when not capturing. */
	int32 GetGameplayFrame() const;
	int32 GetWarmupFrames() const { return Gate.GetWarmupFrames(); }

	/** Sets the scripted input source on every player controller that has none. Called each frame while capturing. */
	void AttachScriptedInput(UWorld* World);

	/** Game events a shot may wait for. Unknown names are ignored. Called by the mission runtime (none emit yet, #57). */
	void NotifyCaptureEventName(FName EventName);

private:
	enum class EPhase : uint8
	{
		Idle,
		WarmingUp,
		Capturing,
		Finished,
	};

	void HandleBeginFrame();
	void HandleEndFrame();
	void HandleScreenshot(int32 Width, int32 Height, const TArray<FColor>& Colors);

	void RunGameplayBegin(UWorld* World);
	void RunGameplayEnd(UWorld* World);
	void RequestReadback();
	void FinishClip(const FString& ClipName);
	bool WriteFile(const FString& FileName, TConstArrayView<uint8> Bytes, FString& OutError) const;
	void EndRun();
	/** Logs and prints "REASON: ..." then requests exit with Code. Ends the capture at once. */
	void Fail(const FString& Reason, int32 Code);

	const FSkidCaptureShot* FindShot(const FString& Name) const;
	const FSkidCaptureClip* FindClip(const FString& Name) const;

	FSkidCaptureLaunchArgs Args;
	FSkidCaptureRequest Request;
	TUniquePtr<FSkidCaptureSchedule> Schedule;
	FSkidCaptureInputState InputState;
	FSkidCaptureWarmupGate Gate;
	FSkidFrameStepAudit StepAudit;
	FSkidCaptureManifest Manifest;

	struct FClipState
	{
		FSkidGifWriter Writer;
		bool bBegun = false;
		bool bFailed = false;
		bool bDone = false;
		int32 Width = 0;
		int32 Height = 0;
	};
	TMap<FString, FClipState> Clips;

	EPhase Phase = EPhase::Idle;
	TWeakObjectPtr<UWorld> BoundWorld;
	bool bTravelRequested = false;
	int32 GameplayFrame = -1;
	int32 LastFrame = 0;
	int64 StepsAtOpen = 0;
	double StartSeconds = 0.0;
	/** Wall clock (FPlatformTime) at the begin callback of the current engine frame. */
	double FrameBeginSeconds = 0.0;
	/** Measured wall time of the last finished engine frame, in ms. Under the fixed step FApp::GetDeltaTime() is 1/60 s, so it is not used. */
	double LastFrameWallMs = 0.0;
	FString OutDirFull;
	FString EngineVersion;
	TMap<FString, FString> RenderSettingsReport;

	/** The frame's scripted input, read by the controller's scripted source on PlayerTick. */
	FSkidFrameInput PendingInput;
	bool bHavePendingInput = false;
	/** The schedule's work for the current gameplay frame. */
	FSkidCaptureFrameWork CurrentWork;

	bool bReadbackRequested = false;
	bool bHavePixels = false;
	TArray<FColor> PixelBuffer;
	FIntPoint PixelSize = FIntPoint::ZeroValue;

	FDelegateHandle BeginFrameHandle;
	FDelegateHandle EndFrameHandle;
	FDelegateHandle ScreenshotHandle;
};
