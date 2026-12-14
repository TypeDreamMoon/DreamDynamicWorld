// Copyright DreamMoon. All Rights Reserved.

using UnrealBuildTool;

// Weather-driven water, moving surfaces and spline rivers. No engine Water plugin dependency.
public class DreamWater : ModuleRules
{
	public DreamWater(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"DreamDynamicWorld",
			"DreamWeather",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Json",
			"JsonUtilities",
			"DreamSky",
			"DreamWind",
			"MeshDescription",
			"StaticMeshDescription",
			"RenderCore",
			"Renderer",
			"RHI",
		});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "Landscape", "Foliage", "UnrealEd" });
		}
	}
}
