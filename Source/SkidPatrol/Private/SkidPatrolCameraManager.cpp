// Skid Patrol 2219

#include "SkidPatrolCameraManager.h"
#include "SkidPatrolSettings.h"
#include "SkidPawn.h"
#include "SkidHoverMovementComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "UnrealClient.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY(LogSkidCamera);

namespace
{
	/** The floor the top-of-screen distance is measured on. */
	constexpr float GroundZCm = 0.f;
	/** The reference speed for warn_s in the log: the seconds a 36 m/s skid needs to cover the top-of-screen distance. */
	constexpr float ReferenceWarnSpeedCm = 3600.f;

	TAutoConsoleVariable<int32> CVarLookAhead(TEXT("skid.Camera.LookAhead"), 0, TEXT("Camera look-ahead. 0 = fixed on the skid, 1 = leads it by its velocity."), ECVF_Default);
	TAutoConsoleVariable<float> CVarLookAheadSeconds(TEXT("skid.Camera.LookAheadSeconds"), 0.25f, TEXT("Look-ahead lead time: the camera target leads the skid by velocity times this many seconds."), ECVF_Default);
	TAutoConsoleVariable<float> CVarLookAheadMaxCm(TEXT("skid.Camera.LookAheadMaxCm"), 600.f, TEXT("Look-ahead cap in cm."), ECVF_Default);
	TAutoConsoleVariable<float> CVarLookAheadSmoothSeconds(TEXT("skid.Camera.LookAheadSmoothSeconds"), 0.3f, TEXT("Time constant of the look-ahead smoothing in seconds."), ECVF_Default);

	FAutoConsoleCommand CmdLogTopDistance(
		TEXT("skid.Camera.LogTopDistance"),
		TEXT("Logs the camera's top-of-screen ground distance, look-ahead arm, speed and warning time."),
		FConsoleCommandDelegate::CreateStatic(&ASkidPatrolCameraManager::LogTopDistanceNow));
}

FMinimalViewInfo ASkidPatrolCameraManager::ComputeView(const FVector& TargetLocation, float TiltDegrees, float InHeight, float InFOV)
{
	const float Tilt = FMath::Clamp(TiltDegrees, 10.f, 15.f);
	const float Rad = FMath::DegreesToRadians(Tilt);
	FMinimalViewInfo View;
	// Sit behind the target (screen-down is -X) so the tilt shows the fronts of buildings.
	View.Location = TargetLocation + FVector(-InHeight * FMath::Tan(Rad), 0.f, InHeight);
	View.Rotation = FRotator(-(90.f - Tilt), 0.f, 0.f);
	View.FOV = InFOV;
	return View;
}

FVector2D ASkidPatrolCameraManager::ComputeLookAheadOffset(const FVector2D& Velocity, float LeadSeconds, float MaxCm)
{
	FVector2D Offset = Velocity * FMath::Max(0.f, LeadSeconds);
	const float Length = Offset.Size();
	if (MaxCm >= 0.f && Length > MaxCm)
	{
		Offset *= MaxCm / Length;
	}
	return Offset;
}

FVector2D ASkidPatrolCameraManager::SmoothOffset(const FVector2D& Current, const FVector2D& Target, float SmoothSeconds, float Dt)
{
	if (Dt <= 0.f)
	{
		return Current;
	}
	// Frame-rate independent: the same blend per second whatever the frame time.
	const float Alpha = SmoothSeconds > 0.f ? 1.f - FMath::Exp(-Dt / SmoothSeconds) : 1.f;
	return FMath::Lerp(Current, Target, FMath::Clamp(Alpha, 0.f, 1.f));
}

float ASkidPatrolCameraManager::TopOfScreenGroundDistance(const FMinimalViewInfo& View, float Aspect, const FVector& Target, float GroundZ)
{
	if (Aspect <= 0.f || View.FOV <= 0.f)
	{
		return -1.f;
	}

	// The top edge of the view: forward plus screen-up scaled by the vertical half-extent. The horizontal FOV sets
	// the horizontal half-extent; the vertical one is that divided by the aspect ratio.
	const FVector Forward = View.Rotation.Vector();
	const FVector Up = FRotationMatrix(View.Rotation).GetUnitAxis(EAxis::Z);
	const float TanHalfH = FMath::Tan(FMath::DegreesToRadians(View.FOV * 0.5f));
	const float TanHalfV = TanHalfH / Aspect;
	const FVector Dir = Forward + Up * TanHalfV;

	if (Dir.Z >= -KINDA_SMALL_NUMBER)
	{
		return -1.f;
	}
	const float T = (GroundZ - View.Location.Z) / Dir.Z;
	if (T <= 0.f)
	{
		return -1.f;
	}
	const FVector Hit = View.Location + Dir * T;
	return FVector2D(Hit.X - Target.X, Hit.Y - Target.Y).Size();
}

void ASkidPatrolCameraManager::UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime)
{
	if (const AActor* Target = OutVT.Target)
	{
		const float FOV = OutVT.POV.FOV > 0.f ? OutVT.POV.FOV : DefaultFOV;

		// The camera follows the presentation pose, not the sim pose, so it moves smoothly between sim steps.
		FVector TargetLocation = Target->GetActorLocation();
		FVector2D Velocity = FVector2D::ZeroVector;
		float Speed = 0.f;
		if (const ASkidPawn* Skid = Cast<ASkidPawn>(Target))
		{
			TargetLocation = Skid->GetPresentationLocation();
			const USkidHoverMovementComponent* Move = Skid->GetSkidMovement();
			Velocity = Move->GetSkidVelocity();
			Speed = Move->GetSpeed();
		}

		const bool bLookAhead = CVarLookAhead.GetValueOnGameThread() != 0;
		const FVector2D LeadTarget = bLookAhead
										 ? ComputeLookAheadOffset(Velocity, CVarLookAheadSeconds.GetValueOnGameThread(), CVarLookAheadMaxCm.GetValueOnGameThread())
										 : FVector2D::ZeroVector;
		LookAheadOffset = SmoothOffset(LookAheadOffset, LeadTarget, CVarLookAheadSmoothSeconds.GetValueOnGameThread(), DeltaTime);
		// The top-of-screen distance is measured from the skid, so the lead shows up as extra reach.
		const FVector SkidLocation = TargetLocation;
		TargetLocation.X += LookAheadOffset.X;
		TargetLocation.Y += LookAheadOffset.Y;

		OutVT.POV = ComputeView(TargetLocation, USkidPatrolSettings::Get().CameraTiltDegrees, Height, FOV);

		const float Aspect = ViewportAspect();
		if (!FMath::IsNearlyEqual(Aspect, LastAspect, 1e-3f))
		{
			LastAspect = Aspect;
			UE_LOG(LogSkidCamera, Log, TEXT("viewport aspect %.3f"), Aspect);
		}
		LastTopGroundCm = TopOfScreenGroundDistance(OutVT.POV, Aspect, SkidLocation, GroundZCm);
		LastSpeedCm = Speed;
		bLastLookAheadOn = bLookAhead;
		return;
	}
	Super::UpdateViewTarget(OutVT, DeltaTime);
}

float ASkidPatrolCameraManager::ViewportAspect() const
{
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		const FIntPoint Size = GEngine->GameViewport->Viewport->GetSizeXY();
		if (Size.X > 0 && Size.Y > 0)
		{
			return static_cast<float>(Size.X) / static_cast<float>(Size.Y);
		}
	}
	return 16.f / 9.f;
}

void ASkidPatrolCameraManager::LogTopDistance() const
{
	const float Warn = LastTopGroundCm >= 0.f ? LastTopGroundCm / ReferenceWarnSpeedCm : -1.f;
	UE_LOG(LogSkidCamera, Log, TEXT("aspect=%.3f arm=%s speed=%.0f top_ground_cm=%.0f warn_s=%.2f"),
		LastAspect,
		bLastLookAheadOn ? TEXT("look-ahead") : TEXT("fixed"),
		LastSpeedCm,
		LastTopGroundCm,
		Warn);
}

void ASkidPatrolCameraManager::LogTopDistanceNow()
{
	if (!GEngine)
	{
		return;
	}
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		const UWorld* World = Context.World();
		if (!World || (Context.WorldType != EWorldType::Game && Context.WorldType != EWorldType::PIE))
		{
			continue;
		}
		for (TActorIterator<ASkidPatrolCameraManager> It(World); It; ++It)
		{
			It->LogTopDistance();
			return;
		}
	}
	UE_LOG(LogSkidCamera, Warning, TEXT("skid.Camera.LogTopDistance: no skid camera in a running world"));
}
