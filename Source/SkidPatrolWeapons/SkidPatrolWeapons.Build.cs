// Skid Patrol 2219

using UnrealBuildTool;

public class SkidPatrolWeapons : ModuleRules
{
	public SkidPatrolWeapons(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "SkidPatrolCore" });
		PrivateDependencyModuleNames.AddRange(new string[] {  });
	}
}
