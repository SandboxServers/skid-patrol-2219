// Skid Patrol 2219

#include "Capture/SkidCaptureRenderSettings.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogSkidCaptureRender, Log, All);

namespace SkidCapture
{
	TArray<FRenderCvar> RenderCvarTable()
	{
		return {
			{ TEXT("r.SetRes"), TEXT("1280x720w") },
			{ TEXT("r.VSync"), TEXT("0") },
			{ TEXT("sg.ResolutionQuality"), TEXT("100") },
			{ TEXT("sg.ViewDistanceQuality"), TEXT("2") },
			{ TEXT("r.DefaultFeature.AutoExposure"), TEXT("0") },
			{ TEXT("r.EyeAdaptationQuality"), TEXT("0") },
			{ TEXT("r.DefaultFeature.MotionBlur"), TEXT("0") },
			{ TEXT("r.MotionBlurQuality"), TEXT("0") },
			// FXAA. Temporal AA jitters the frame by history, so two runs would differ at the pixel level.
			{ TEXT("r.AntiAliasingMethod"), TEXT("1") },
			{ TEXT("r.ScreenshotDelegate"), TEXT("1") },
		};
	}

	TArray<FString> SuppressedEffects()
	{
		return {
			TEXT("auto-exposure"),
			TEXT("eye-adaptation"),
			TEXT("motion-blur"),
			TEXT("temporal-aa (FXAA used instead)"),
		};
	}

	TArray<FString> ApplyRenderCvars()
	{
		TArray<FString> Rejected;
		for (const FRenderCvar& Cvar : RenderCvarTable())
		{
			const FString Line = FString::Printf(TEXT("%s %s"), Cvar.Name, Cvar.Value);
			// Exec returns false when the console does not know the command; the cvar is then left at its default.
			if (!GEngine || !GEngine->Exec(nullptr, *Line))
			{
				Rejected.Add(Cvar.Name);
				UE_LOG(LogSkidCaptureRender, Warning, TEXT("Capture render setting not applied: %s"), *Line);
			}
		}
		return Rejected;
	}
}
