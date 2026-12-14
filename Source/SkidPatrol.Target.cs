// Skid Patrol 2219

using UnrealBuildTool;

public class SkidPatrolTarget : TargetRules
{
	public SkidPatrolTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new string[] { "SkidPatrol", "SkidPatrolCore", "SkidPatrolSkid", "SkidPatrolWeapons", "SkidPatrolAI", "SkidPatrolMissions", "SkidPatrolStory" });
	}
}
