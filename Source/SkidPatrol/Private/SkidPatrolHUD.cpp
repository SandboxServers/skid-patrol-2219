// Skid Patrol 2219

#include "SkidPatrolHUD.h"
#include "SkidPatrolGameMode.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPawn.h"
#include "SkidHoverMovementComponent.h"
#include "SkidCombatComponent.h"
#include "SkidPracticeDrone.h"
#include "SkidCombatFeedbackPresenter.h"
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
	DrawWeaponHeat(PC, Scale, Font);
	DrawDroneBars(PC, Scale, Font);
}

void ASkidPatrolHUD::DrawWeaponHeat(ASkidPatrolPlayerController* PC, float Scale, UFont* Font)
{
	const USkidCombatComponent* Combat = PC ? PC->GetCombat() : nullptr;
	if (!Combat)
	{
		return;
	}
	const FSkidWeaponSpec& Spec = Combat->GetSpec();
	const FSkidWeaponHeat& Heat = Combat->GetHeat();

	const float Width = 280.f * Scale;
	const float Height = 14.f * Scale;
	const float X = BaseMargin * Scale;
	const float Y = Canvas->ClipY - BaseMargin * Scale - Height;

	const FLinearColor Track(0.1f, 0.1f, 0.12f, 0.8f);
	const FLinearColor FillColor = Heat.bOverheated ? FLinearColor(1.f, 0.35f, 0.1f) : FLinearColor(0.2f, 0.9f, 1.f);
	const FLinearColor FrameColor = Heat.bOverheated ? FLinearColor(1.f, 0.6f, 0.2f) : FLinearColor(0.5f, 0.5f, 0.5f);
	DrawRect(Track, X, Y, Width, Height);
	DrawRect(FillColor, X, Y, Width * HeatFill(Heat, Spec), Height);

	// Presentation pulses from the feedback presenter: a flash on overheat, a tick when the lock clears.
	const USkidCombatFeedbackPresenter* Presenter = PC->GetPawn() ? PC->GetPawn()->FindComponentByClass<USkidCombatFeedbackPresenter>() : nullptr;
	if (Presenter && Presenter->GetOverheatFlashSeconds() > 0.f)
	{
		DrawRect(FLinearColor(1.f, 0.9f, 0.6f, 0.6f), X, Y, Width, Height);
	}

	// The lock clears when the bar drops to this notch.
	const float NotchX = X + Width * RestartNotch(Spec);
	DrawLine(NotchX, Y, NotchX, Y + Height, FLinearColor::White, 1.f);

	if (Presenter && Presenter->GetReadyTickSeconds() > 0.f)
	{
		const float TickX = X + Width + 2.f * Scale;
		DrawLine(TickX, Y - 3.f * Scale, TickX, Y + Height + 3.f * Scale, FLinearColor::White, 2.f * Scale);
	}

	// A locked weapon gets a second frame outside the first.
	auto Frame = [this](float FX, float FY, float FW, float FH, const FLinearColor& Color)
	{
		DrawLine(FX, FY, FX + FW, FY, Color, 1.f);
		DrawLine(FX, FY + FH, FX + FW, FY + FH, Color, 1.f);
		DrawLine(FX, FY, FX, FY + FH, Color, 1.f);
		DrawLine(FX + FW, FY, FX + FW, FY + FH, Color, 1.f);
	};
	Frame(X, Y, Width, Height, FrameColor);
	if (Heat.bOverheated)
	{
		const float Pad = 3.f * Scale;
		Frame(X - Pad, Y - Pad, Width + 2.f * Pad, Height + 2.f * Pad, FrameColor);
	}

	const FString Text = FormatOverheat(Heat.bOverheated, Heat.GetReadyInSeconds(Spec));
	if (!Text.IsEmpty())
	{
		DrawShadowed(Canvas, Text, FVector2D(X, Y - 26.f * Scale), FrameColor, Font, Scale);
	}
}

void ASkidPatrolHUD::DrawDroneBars(ASkidPatrolPlayerController* PC, float Scale, UFont* Font)
{
	const ASkidPatrolGameMode* Mode = EffectiveGameMode(this);
	const ASkidPracticeDrone* Drone = Mode ? Mode->GetPracticeDrone() : nullptr;
	if (!PC || !Drone)
	{
		return;
	}

	const FString Status = DroneStatusText(Drone->GetWreckSecondsRemaining());
	if (!Status.IsEmpty())
	{
		float TextW = 0.f;
		float TextH = 0.f;
		Canvas->TextSize(Font, Status, TextW, TextH, Scale, Scale);
		DrawShadowed(Canvas, Status, FVector2D((Canvas->ClipX - TextW) * 0.5f, BaseMargin * Scale * 3.f), FLinearColor(1.f, 0.6f, 0.2f), Font, Scale);
	}

	// Bars float above the drone while it is alive.
	if (Drone->IsDestroyed())
	{
		return;
	}
	FVector2D Anchor = FVector2D::ZeroVector;
	if (!PC->ProjectWorldLocationToScreen(Drone->GetActorLocation() + FVector(0.f, 0.f, 150.f), Anchor, false))
	{
		return;
	}

	const FSkidDamageState& State = Drone->GetDamageState();
	const FSkidDamageSpec& Spec = Drone->GetDamageSpec();
	const float W = 160.f * Scale;
	const float H = 6.f * Scale;
	const float X = Anchor.X - W * 0.5f;
	const float ShieldY = Anchor.Y;
	const float ArmourY = Anchor.Y + H + 3.f * Scale;
	const FLinearColor Track(0.1f, 0.1f, 0.12f, 0.8f);

	DrawRect(Track, X, ShieldY, W, H);
	DrawRect(FLinearColor(0.4f, 0.9f, 1.f), X, ShieldY, W * FillFraction(State.Shield, Spec.MaxShield), H);
	DrawRect(Track, X, ArmourY, W, H);
	const float ArmourFill = FillFraction(State.Armour, Spec.MaxArmour);
	DrawRect(FLinearColor(0.95f, 0.6f, 0.2f), X, ArmourY, W * ArmourFill, H);

	// A break mark on the armour bar once it has taken damage.
	if (State.Armour < Spec.MaxArmour)
	{
		const float BreakX = X + W * ArmourFill;
		DrawLine(BreakX - 3.f * Scale, ArmourY + H + 2.f * Scale, BreakX + 3.f * Scale, ArmourY - 2.f * Scale, FLinearColor(1.f, 0.6f, 0.2f), 1.f);
	}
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
		return TEXT("W/S thrust·reverse   A/D turn   Shift boost-drift   Space fire   Tab scheme   R reset   Esc quit");
	}
	return TEXT("WASD move   Mouse/RS aim   Shift boost-drift   Space fire   Tab scheme   R reset   Esc quit");
}

float ASkidPatrolHUD::FillFraction(float Value, float Max)
{
	if (Max <= 0.f)
	{
		return 0.f;
	}
	return FMath::Clamp(Value / Max, 0.f, 1.f);
}

float ASkidPatrolHUD::HeatFill(const FSkidWeaponHeat& Heat, const FSkidWeaponSpec& Spec)
{
	return FillFraction(Heat.Heat, Spec.Sanitized().MaxHeat);
}

float ASkidPatrolHUD::RestartNotch(const FSkidWeaponSpec& Spec)
{
	return Spec.Sanitized().RestartFraction;
}

FString ASkidPatrolHUD::FormatOverheat(bool bOverheated, float ReadyInSeconds)
{
	if (!bOverheated || ReadyInSeconds <= 0.f)
	{
		return FString();
	}
	// Round up to the tenth. The small guard stops an exact tenth such as 1.2 s from reading as 1.3 s.
	const int32 Tenths = FMath::Max(1, FMath::CeilToInt(ReadyInSeconds * 10.f - 0.001f));
	return FString::Printf(TEXT("OVERHEAT  READY IN %d.%d s"), Tenths / 10, Tenths % 10);
}

FString ASkidPatrolHUD::DroneStatusText(float WreckSecondsRemaining)
{
	return WreckSecondsRemaining > 0.f ? TEXT("DRONE DOWN") : FString();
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
