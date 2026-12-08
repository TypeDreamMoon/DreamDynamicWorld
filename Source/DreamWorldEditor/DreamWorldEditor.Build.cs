// Copyright DreamMoon. All Rights Reserved.

using UnrealBuildTool;

/*
 * Editor side of the world clock and the sky: the time-of-day slider in the level editor toolbar, the Dream World
 * Panel, and the DreamDynamicWorldSetup commandlet that creates the plugin's shared assets and its sky and cloud volume
 * test levels.
 */
public class DreamWorldEditor : ModuleRules
{
	public DreamWorldEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"DreamDynamicWorld",
			"DreamSky",
			"DreamAtmosphere",
			"RHI",
			"DreamWeather",
			"GameplayTags",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"UnrealEd",
			"AssetTools",
			"ContentBrowser",
			"PropertyEditor",
			"ImageWrapper",
			"UMG",
			"RenderCore",
			"InputCore",
			"Json",
			"DeveloperSettings",
			"DirectoryWatcher",
			"Projects",
			"Slate",
			"SlateCore",
			"ToolMenus",
			"AssetRegistry",
			"DreamWind",
			"DreamWindEditor",
			"DreamCloud",
			"DreamSurface",
			"DreamWeatherFX",
			"DreamWater",
			"MeshDescription",
			"StaticMeshDescription",
			"LevelSequence",
			"MovieScene",
			"MovieSceneTracks",
			"DreamWorldSequencer",
		});
	}
}
