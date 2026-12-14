// Skid Patrol 2219

#include "SkidScenePlayer.h"

TArray<const FSkidDialogueRow*> FSkidScenePlayer::LinesForScene(const UDataTable& Dialogue, FName Scene, bool bMatureContent)
{
	TArray<const FSkidDialogueRow*> Lines;
	Dialogue.ForeachRow<FSkidDialogueRow>(TEXT("LinesForScene"), [&](const FName&, const FSkidDialogueRow& Row)
		{
		if (Row.Scene == Scene && (bMatureContent || !Row.Mature))
		{
			Lines.Add(&Row);
		} });
	Lines.StableSort([](const FSkidDialogueRow& A, const FSkidDialogueRow& B)
		{ return A.Seq < B.Seq; });
	return Lines;
}
