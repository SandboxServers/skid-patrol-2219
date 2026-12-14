// Skid Patrol 2219

#include "SkidMissionId.h"

bool FSkidMissionId::Parse(const FString& Text, FSkidMissionId& Out)
{
	Out = FSkidMissionId();
	if (Text.Len() != 5 || Text[0] != TEXT('E') || Text[2] != TEXT('M') || !FChar::IsDigit(Text[1]) || !FChar::IsDigit(Text[3]) || !FChar::IsDigit(Text[4]))
	{
		return false;
	}
	FSkidMissionId Id;
	Id.Episode = Text[1] - TEXT('0');
	Id.Index = (Text[3] - TEXT('0')) * 10 + (Text[4] - TEXT('0'));
	if (!Id.IsValid())
	{
		return false;
	}
	Out = Id;
	return true;
}
