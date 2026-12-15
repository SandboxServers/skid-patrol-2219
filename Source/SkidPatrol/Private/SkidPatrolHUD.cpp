// Skid Patrol 2219

#include "SkidPatrolHUD.h"
#include "SkidPatrolGameMode.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPawn.h"
#include "SkidHoverMovementComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "CanvasItem.h"
#include "GameFramework/PlayerController.h"

namespace
{
	constexpr float BaseMargin = 24.f;
	constexpr float BaseScreenHeight = 1080.f;

	void DrawShadowed(UCanvas* Canvas, const FString& Text, FVector2D Position, const FLinearColor& Color, UFont* Font, float Scale)
	{
		FCanvasTextItem Item(Position, FText::FromString(Text), Font, Color);
		Item.Scale = FVector2D(Scale, Scale);
		Item.EnableShadow(FLinearColor::Black);
		Canvas->DrawItem(Item);
	}

	/** The game mode in this world, or its class default when there is no world (the HUD default object, tests). */
	const ASkidPatrolGameMode* EffectiveGameMode(const UObject* Context)
	{
		const UWorld* World = Context ? Context->GetWorld() : nullptr;
		const ASkidPatrolGameMode* Mode = World ? World->GetAuthGameMode<ASkidPatrolGameMode>() : nullptr;
		return Mode ? Mode : GetDefault<ASkidPatrolGameMode>();
	}
}

void ASkidPatrolHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas)
	{
		return;
	}

	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	const float Scale = FMath::Max(1.f, Canvas->ClipY / BaseScreenHeight);
	const float Margin = BaseMargin * Scale;

	float SpeedCm = 0.f;
	ASkidPatrolPlayerController* PC = Cast<ASkidPatrolPlayerController>(GetOwningPlayerController());
	if (PC)
	{
		if (const ASkidPawn* Skid = Cast<ASkidPawn>(PC->GetPawn()))
		{
			SpeedCm = Skid->GetSkidMovement()->GetSpeed();
		}
	}
	DrawShadowed(Canvas, FormatSpeed(SpeedCm), FVector2D(Margin, Margin), FLinearColor::White, Font, Scale);

	const FString Label = GetSchemeLabelText();
	float LabelW = 0.f;
	float LabelH = 0.f;
	Canvas->TextSize(Font, Label, LabelW, LabelH, Scale, Scale);
	DrawShadowed(Canvas, Label, FVector2D(Canvas->ClipX - Margin - LabelW, Margin), FLinearColor(0.8f, 0.8f, 0.8f), Font, Scale);

	const FString Hint = ControlsHintFor(ActiveScheme());
	float HintW = 0.f;
	float HintH = 0.f;
	Canvas->TextSize(Font, Hint, HintW, HintH, Scale, Scale);
	DrawShadowed(Canvas, Hint, FVector2D((Canvas->ClipX - HintW) * 0.5f, Canvas->ClipY - Margin - HintH), FLinearColor::White, Font, Scale);

	DrawAimReticle(PC, Scale);
}

void ASkidPatrolHUD::DrawAimReticle(ASkidPatrolPlayerController* PC, float Scale)
{
	// Modern only, and only with a valid aim. Classic has no reticle.
	if (!PC || PC->GetActiveScheme() != ESkidControlScheme::Modern || !PC->HasAim())
	{
		return;
	}
	const ASkidPawn* Skid = Cast<ASkidPawn>(PC->GetPawn());
	if (!Skid)
	{
		return;
	}

	FVector2D AimScreen = FVector2D::ZeroVector;
	FVector2D SkidScreen = FVector2D::ZeroVector;
	const FVector2D AimXY = PC->GetAimPoint();
	const float HoverZ = Skid->GetSkidMovement()->GetHoverZ();
	const bool bAimOnScreen = PC->ProjectWorldLocationToScreen(FVector(AimXY.X, AimXY.Y, HoverZ), AimScreen, false);
	const bool bSkidOnScreen = PC->ProjectWorldLocationToScreen(Skid->GetPresentationLocation(), SkidScreen, false);
	if (!bAimOnScreen || !bSkidOnScreen)
	{
		return;
	}

	const float Radius = ReticleRadiusPx * Scale;
	const FLinearColor Color = FLinearColor::White;
	TArray<FVector2D> Ring;
	ReticleRingPoints(AimScreen, Radius, ReticleSegments, Ring);
	for (int32 i = 0; i < Ring.Num(); ++i)
	{
		const FVector2D& A = Ring[i];
		const FVector2D& B = Ring[(i + 1) % Ring.Num()];
		DrawLine(A.X, A.Y, B.X, B.Y, Color, 1.f);
	}

	// A thin tether from the skid to the nearest point on the ring.
	const FVector2D ToSkid = SkidScreen - AimScreen;
	if (ToSkid.SizeSquared() > KINDA_SMALL_NUMBER)
	{
		const FVector2D Edge = AimScreen + ToSkid.GetSafeNormal() * Radius;
		DrawLine(SkidScreen.X, SkidScreen.Y, Edge.X, Edge.Y, Color, 1.f);
	}
}

void ASkidPatrolHUD::ReticleRingPoints(FVector2D Center, float Radius, int32 Segments, TArray<FVector2D>& Out)
{
	Out.Reset();
	if (Segments <= 0)
	{
		return;
	}
	Out.Reserve(Segments);
	for (int32 i = 0; i < Segments; ++i)
	{
		const float Angle = 2.f * PI * static_cast<float>(i) / static_cast<float>(Segments);
		Out.Add(Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
	}
}

FString ASkidPatrolHUD::FormatSpeed(float CmPerSec)
{
	return FString::Printf(TEXT("SPEED %d m/s"), FMath::RoundToInt(CmPerSec / 100.f));
}

FString ASkidPatrolHUD::SchemeLabel(ESkidControlScheme Scheme, bool bOverride)
{
	const TCHAR* Name = Scheme == ESkidControlScheme::Classic ? TEXT("Classic") : TEXT("Modern");
	return FString::Printf(TEXT("Controls: %s%s"), Name, bOverride ? TEXT(" (course override)") : TEXT(""));
}

FString ASkidPatrolHUD::ControlsHintFor(ESkidControlScheme Scheme)
{
	if (Scheme == ESkidControlScheme::Classic)
	{
		return TEXT("W/S thrust·reverse   A/D turn   Shift boost-drift   Tab scheme   R reset   Esc quit");
	}
	return TEXT("WASD move   Mouse/RS aim   Shift boost-drift   Tab scheme   R reset   Esc quit");
}

const ASkidPatrolPlayerController* ASkidPatrolHUD::OwnerController() const
{
	return Cast<ASkidPatrolPlayerController>(GetOwningPlayerController());
}

ESkidControlScheme ASkidPatrolHUD::ActiveScheme() const
{
	if (const ASkidPatrolPlayerController* PC = OwnerController())
	{
		return PC->GetActiveScheme();
	}
	return EffectiveGameMode(this)->GetEffectiveControlScheme();
}

FString ASkidPatrolHUD::GetSchemeLabelText() const
{
	if (const ASkidPatrolPlayerController* PC = OwnerController())
	{
		return SchemeLabel(PC->GetActiveScheme(), PC->IsCourseOverrideActive());
	}
	const ASkidPatrolGameMode* Mode = EffectiveGameMode(this);
	return SchemeLabel(Mode->GetEffectiveControlScheme(), Mode->bOverrideControlScheme);
}
