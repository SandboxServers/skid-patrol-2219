// Skid Patrol 2219

#include "SkidPatrolHUD.h"
#include "SkidPatrolGameMode.h"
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
	if (const APlayerController* PC = GetOwningPlayerController())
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

	const FString Hint(ControlsHint);
	float HintW = 0.f;
	float HintH = 0.f;
	Canvas->TextSize(Font, Hint, HintW, HintH, Scale, Scale);
	DrawShadowed(Canvas, Hint, FVector2D((Canvas->ClipX - HintW) * 0.5f, Canvas->ClipY - Margin - HintH), FLinearColor::White, Font, Scale);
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

FString ASkidPatrolHUD::GetSchemeLabelText() const
{
	const ASkidPatrolGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ASkidPatrolGameMode>() : nullptr;
	if (!Mode)
	{
		Mode = GetDefault<ASkidPatrolGameMode>();
	}
	return SchemeLabel(Mode->GetEffectiveControlScheme(), Mode->bOverrideControlScheme);
}
