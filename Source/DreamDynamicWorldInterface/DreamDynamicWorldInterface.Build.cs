// Copyright DreamMoon. All Rights Reserved.

using UnrealBuildTool;

/*
 * The public interface of DreamDynamicWorld for other plugins and projects: the time, the season, the weather, the
 * ground and the wind to read; events; and what to register (shelters, rooms, moving bodies, footsteps, the sky's
 * glow). Its public headers depend on the engine alone, so a module that uses it adds this one module and nothing
 * else of the plugin; everything behind it may change, this may only grow (DREAMDYNAMICWORLD_INTERFACE_VERSION).
 */
public class DreamDynamicWorldInterface : ModuleRules
{
	public DreamDynamicWorldInterface(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// The engine only: whoever depends on this module gets nothing else of the plugin.
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
		});

		// Not the modules that load in the Default phase (water, weather effects, sound, Niagara): this one loads before them.
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"DreamDynamicWorld",
			"DreamWeather",
			"DreamWind",
			"DreamSurface",
			"DreamSky",
			"GameplayTags",
		});
	}
}
