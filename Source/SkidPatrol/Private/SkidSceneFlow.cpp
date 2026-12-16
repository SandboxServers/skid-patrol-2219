// Skid Patrol 2219

#include "SkidSceneFlow.h"

void USkidSceneFlow::SetScenes(FName InPreScene, FName InPostScene)
{
	PreScene = InPreScene;
	PostScene = InPostScene;
}

FName USkidSceneFlow::GetSceneName(ESkidScenePhase InPhase) const
{
	switch (InPhase)
	{
		case ESkidScenePhase::Pre:
			return PreScene;
		case ESkidScenePhase::Post:
			return PostScene;
		default:
			return NAME_None;
	}
}

bool USkidSceneFlow::BeginScene(ESkidScenePhase InPhase, int32 InLineCount)
{
	if (InPhase == ESkidScenePhase::None || IsActive())
	{
		return false;
	}
	if (InPhase == ESkidScenePhase::Pre)
	{
		if (bPreSeenThisSession)
		{
			return false;
		}
		bPreSeenThisSession = true;
	}

	Phase = InPhase;
	LineIndex = 0;
	LineCount = FMath::Max(0, InLineCount);
	if (LineCount == 0)
	{
		EndScene();
	}
	return true;
}

bool USkidSceneFlow::Advance()
{
	if (!IsActive())
	{
		return false;
	}
	++LineIndex;
	if (LineIndex >= LineCount)
	{
		EndScene();
	}
	return true;
}

bool USkidSceneFlow::Skip()
{
	if (!IsActive())
	{
		return false;
	}
	EndScene();
	return true;
}

bool USkidSceneFlow::Cancel()
{
	return Skip();
}

void USkidSceneFlow::EndScene()
{
	// The flow goes inactive before the broadcast, so a listener that begins the next scene sees a clean flow.
	const ESkidScenePhase Ended = Phase;
	Phase = ESkidScenePhase::None;
	LineIndex = 0;
	LineCount = 0;
	OnSceneEnded.Broadcast(Ended);
}
