// Skid Patrol 2219

using UnrealBuildTool;

public class SkidPatrolCore : ModuleRules
{
	public SkidPatrolCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "DeveloperSettings" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Json" });
	}
}
