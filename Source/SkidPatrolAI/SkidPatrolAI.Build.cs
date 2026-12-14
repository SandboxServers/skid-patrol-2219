// Skid Patrol 2219

using UnrealBuildTool;

public class SkidPatrolAI : ModuleRules
{
	public SkidPatrolAI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "SkidPatrolCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "StateTreeModule", "GameplayStateTreeModule" });
	}
}
