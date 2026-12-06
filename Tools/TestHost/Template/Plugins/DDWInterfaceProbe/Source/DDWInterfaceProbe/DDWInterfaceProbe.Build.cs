// Copyright DreamMoon. All Rights Reserved.

using UnrealBuildTool;

/*
 * Uses DreamDynamicWorld as an outsider: the interface module and nothing else of the plugin. No shared PCH and no
 * unity files, so every file has to stand on its own includes and a header the interface forgot shows up here.
 */
public class DDWInterfaceProbe : ModuleRules
{
	public DDWInterfaceProbe(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.NoPCHs;
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.Add("DreamDynamicWorldInterface");
	}
}
