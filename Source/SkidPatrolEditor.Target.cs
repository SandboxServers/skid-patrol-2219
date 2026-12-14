// Skid Patrol 2219

using UnrealBuildTool;

public class SkidPatrolEditorTarget : TargetRules
{
	public SkidPatrolEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new string[] { "SkidPatrol", "SkidPatrolCore", "SkidPatrolSkid", "SkidPatrolWeapons", "SkidPatrolAI", "SkidPatrolMissions", "SkidPatrolStory" });
	}
}
