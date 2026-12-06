using UnrealBuildTool;

public class LastBreathEditorTarget : TargetRules
{
	public LastBreathEditorTarget(TargetInfo target) : base(target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		ExtraModuleNames.Add("LastBreath");
	}
}
