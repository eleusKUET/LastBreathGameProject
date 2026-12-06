using UnrealBuildTool;

public class LastBreathTarget : TargetRules
{
	public LastBreathTarget(TargetInfo target) : base(target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		ExtraModuleNames.Add("LastBreath");
	}
}
