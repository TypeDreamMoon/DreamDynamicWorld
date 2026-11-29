// Copyright DreamMoon. All Rights Reserved.

// Dispersion (Shaders/Shared/DreamSurfaceShared.h, DSF_DispersionIors .. DSF_ThroughEmissive): the optics the ice, glass
// and frost material functions draw, checked on the CPU.

#include "DreamSurfaceHlslShim.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamSurface::DispersionTests
{
	using namespace DreamWind::Hlsl;

	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	float AngleBetween(float3 A, float3 B)
	{
		return std::acos(clamp(dot(normalize(A), normalize(B)), -1.0f, 1.0f));
	}

	float3 Reflect(float3 I, float3 N)
	{
		return I - N * (2.0f * dot(I, N));
	}

	bool Near(float3 A, float3 B, float Tolerance)
	{
		return FMath::Abs(A.x - B.x) <= Tolerance && FMath::Abs(A.y - B.y) <= Tolerance && FMath::Abs(A.z - B.z) <= Tolerance;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceDispersionOpticsTest, "DreamSurface.Dispersion.Optics", DreamSurface::DispersionTests::Flags)
bool FDreamSurfaceDispersionOpticsTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::DispersionTests;

	// Three indices, red's lowest; a spread of 0 bends all three alike.
	const float3 Ice = DSF_DispersionIors(1.31f, 0.012f);
	TestTrue(TEXT("red bends least, blue most, green's index the one given"), Ice.x < Ice.y && Ice.y < Ice.z && FMath::IsNearlyEqual(Ice.y, 1.31f));
	TestTrue(TEXT("the spread is blue's index over red's"), FMath::IsNearlyEqual(Ice.z - Ice.x, 0.012f, 1.0e-6f));
	const float3 None = DSF_DispersionIors(1.31f, 0.0f);
	TestTrue(TEXT("no spread: one index"), None.x == None.y && None.y == None.z);
	TestTrue(TEXT("a spread below 0 is none"), DSF_DispersionIors(1.31f, -0.5f).x == 1.31f);

	// Snell's law: sin of the angles in the indices' ratio; straight through at normal incidence; total reflection
	// leaving a dense medium past its critical angle.
	const float3 N(0.0f, 0.0f, 1.0f);
	const float In = FMath::DegreesToRadians(50.0f);
	const float3 I(std::sin(In), 0.0f, -std::cos(In));
	const float3 T = DSF_Refract(I, N, 1.0f / 1.5f);
	TestTrue(TEXT("Snell: n1 sin(i) = n2 sin(t)"), FMath::IsNearlyEqual(std::sin(In), 1.5f * std::sin(AngleBetween(T, -N)), 1.0e-4f));
	TestTrue(TEXT("the ray stays a unit vector"), FMath::IsNearlyEqual(length(T), 1.0f, 1.0e-4f));
	TestTrue(TEXT("straight in, straight through"), Near(DSF_Refract(-N, N, 1.0f / 1.5f), -N, 1.0e-5f));
	const float3 Out(std::sin(FMath::DegreesToRadians(60.0f)), 0.0f, std::cos(FMath::DegreesToRadians(60.0f)));
	TestTrue(TEXT("from glass into air at 60 degrees: all of it reflected"), dot(DSF_Refract(Out, -N, 1.5f), DSF_Refract(Out, -N, 1.5f)) == 0.0f);

	// A thin piece: each channel bends by its n - 1 against green's.
	const float3 Scale = DSF_PrismScale(Ice);
	TestTrue(TEXT("a thin prism: red less than green, blue more"), Scale.x < 1.0f && Scale.y == 1.0f && Scale.z > 1.0f);
	TestTrue(TEXT("by n - 1"), FMath::IsNearlyEqual(Scale.z, (Ice.z - 1.0f) / (Ice.y - 1.0f), 1.0e-5f));
	TestTrue(TEXT("no spread: no difference"), Near(DSF_PrismScale(None), float3(1.0f, 1.0f, 1.0f), 1.0e-6f));

	// Seen into ice: looking straight at it nothing moves; at a slant what lies behind shows displaced toward the
	// normal, blue further than red, all three along the one line.
	const float3 Head = DSF_ThroughOffset(-N, N, Ice.z, 100.0f);
	TestTrue(TEXT("looking straight in: no bend"), Near(Head, float3(0.0f, 0.0f, 0.0f), 1.0e-4f));
	const float3 View = normalize(float3(1.0f, 0.0f, -1.0f));
	const float3 Red = DSF_ThroughOffset(View, N, Ice.x, 100.0f);
	const float3 Green = DSF_ThroughOffset(View, N, Ice.y, 100.0f);
	const float3 Blue = DSF_ThroughOffset(View, N, Ice.z, 100.0f);
	AddInfo(FString::Printf(TEXT("45 degrees into ice, 100 cm behind: red %.2f cm, green %.2f cm, blue %.2f cm"), length(Red), length(Green), length(Blue)));
	TestTrue(TEXT("at a slant what lies behind is displaced"), length(Green) > 10.0f);
	TestTrue(TEXT("blue further than green, green further than red"), length(Blue) > length(Green) && length(Green) > length(Red));
	TestTrue(TEXT("the split some half a centimetre at the default spread"), length(Blue) - length(Red) > 0.2f && length(Blue) - length(Red) < 2.0f);
	TestTrue(TEXT("in the plane of incidence"), FMath::Abs(Red.y) < 1.0e-4f && FMath::Abs(Blue.y) < 1.0e-4f);
	const float3 Twice = DSF_ThroughOffset(View, N, Ice.y, 200.0f);
	TestTrue(TEXT("twice as far behind, twice the offset"), FMath::IsNearlyEqual(length(Twice), 2.0f * length(Green), 1.0e-3f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceDispersionFireTest, "DreamSurface.Dispersion.CrystalFire", DreamSurface::DispersionTests::Flags)
bool FDreamSurfaceDispersionFireTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::DispersionTests;

	const float3 Base(0.0f, 0.0f, 1.0f);
	const float3 Sun = normalize(float3(0.85f, 0.1f, 0.5f));   // some 30 degrees up
	const float3 Ice = DSF_DispersionIors(1.31f, 0.012f);
	constexpr float Sharp = 600.0f;

	// Facets lying flat on the face make a slab: the light leaves as a reflection off the face, every colour alike. So do
	// two facets that are mirror images of each other across the face (the path is its own mirror image).
	const float3 Mirror = Reflect(-Sun, Base);
	const float3 Flat = DSF_CrystalFire(Sun, Mirror, Base, Base, Base, Ice, Sharp);
	TestTrue(TEXT("a flat crystal: a white glint toward the mirror direction"), Near(Flat, float3(1.0f, 1.0f, 1.0f), 1.0e-3f));
	TestTrue(TEXT("its tint shows nothing"), DSF_FireTint(Flat).w < 1.0e-3f);
	const float3 Facet = normalize(float3(0.35f, 0.15f, 1.0f));
	const float3 FacetMirror = Base * (2.0f * dot(Facet, Base)) - Facet;
	TestTrue(TEXT("mirror-image facets: the face's own reflection"), Near(DSF_CrystalExit(-Sun, Facet, FacetMirror, Base, Ice.z), Mirror, 1.0e-4f));

	// Two facets of their own make a prism: each colour leaves its own way, blue turned furthest from the mirror direction.
	const float3 Exit = normalize(float3(-0.2f, 0.3f, 1.0f));
	const float3 ExitRed = DSF_CrystalExit(-Sun, Facet, Exit, Base, Ice.x);
	const float3 ExitGreen = DSF_CrystalExit(-Sun, Facet, Exit, Base, Ice.y);
	const float3 ExitBlue = DSF_CrystalExit(-Sun, Facet, Exit, Base, Ice.z);
	const float Split = AngleBetween(ExitRed, ExitBlue);
	AddInfo(FString::Printf(TEXT("facets %.0f degrees apart: green leaves %.1f degrees off the mirror direction, red and blue %.2f degrees apart"),
		FMath::RadiansToDegrees(AngleBetween(Facet, Exit)), FMath::RadiansToDegrees(AngleBetween(ExitGreen, Mirror)), FMath::RadiansToDegrees(Split)));
	TestTrue(TEXT("the light leaves the crystal"), dot(ExitGreen, ExitGreen) > 0.5f && ExitGreen.z > 0.0f);
	TestTrue(TEXT("a prism turns it off the mirror direction"), AngleBetween(ExitGreen, Mirror) > FMath::DegreesToRadians(2.0f));
	TestTrue(TEXT("and splits it"), Split > FMath::DegreesToRadians(0.2f) && Split < FMath::DegreesToRadians(5.0f));
	TestTrue(TEXT("blue turned furthest"), AngleBetween(ExitBlue, Mirror) > AngleBetween(ExitGreen, Mirror) && AngleBetween(ExitGreen, Mirror) > AngleBetween(ExitRed, Mirror));

	// Where green leaves, green is the brightest; toward red's way red; toward blue's blue. The eye moving across the
	// crystal sees its colour change.
	const float3 AtGreen = DSF_CrystalFire(Sun, ExitGreen, Facet, Exit, Base, Ice, Sharp);
	const float3 TowardRed = normalize(ExitGreen + (ExitRed - ExitBlue) * 2.0f);
	const float3 TowardBlue = normalize(ExitGreen + (ExitBlue - ExitRed) * 2.0f);
	const float3 AtRed = DSF_CrystalFire(Sun, TowardRed, Facet, Exit, Base, Ice, Sharp);
	const float3 AtBlue = DSF_CrystalFire(Sun, TowardBlue, Facet, Exit, Base, Ice, Sharp);
	AddInfo(FString::Printf(TEXT("weights: at green's (%.2f %.2f %.2f), toward red's (%.2f %.2f %.2f), toward blue's (%.2f %.2f %.2f)"),
		AtGreen.x, AtGreen.y, AtGreen.z, AtRed.x, AtRed.y, AtRed.z, AtBlue.x, AtBlue.y, AtBlue.z));
	TestTrue(TEXT("where green leaves, green is brightest"), AtGreen.y > 0.99f && AtGreen.y >= AtGreen.x && AtGreen.y >= AtGreen.z);
	TestTrue(TEXT("toward red's way, red"), AtRed.x > AtRed.y && AtRed.y > AtRed.z);
	TestTrue(TEXT("toward blue's way, blue"), AtBlue.z > AtBlue.y && AtBlue.y > AtBlue.x);
	const float4 RedTint = DSF_FireTint(AtRed);
	TestTrue(TEXT("its tint: red full, blue weaker, and it shows"), RedTint.x == 1.0f && RedTint.z < RedTint.y && RedTint.w > 0.05f);

	// No spread: the same crystal sends all three alike.
	const float3 Grey = DSF_CrystalFire(Sun, TowardRed, Facet, Exit, Base, DSF_DispersionIors(1.31f, 0.0f), Sharp);
	TestTrue(TEXT("no spread: no colour"), FMath::IsNearlyEqual(Grey.x, Grey.y, 1.0e-5f) && FMath::IsNearlyEqual(Grey.y, Grey.z, 1.0e-5f));
	TestTrue(TEXT("a wider spread: more colour"), DSF_FireTint(DSF_CrystalFire(Sun, TowardRed, Facet, Exit, Base, DSF_DispersionIors(1.31f, 0.04f), Sharp)).w > RedTint.w);
	// Away from where the light leaves, nothing; a facet turned from the sun, nothing.
	TestTrue(TEXT("far from its beam the crystal is dark"), DSF_FireTint(DSF_CrystalFire(Sun, normalize(float3(-0.5f, 0.6f, 0.6f)), Facet, Exit, Base, Ice, Sharp)).w == 0.0f);
	TestTrue(TEXT("a facet facing away from the sun sends nothing"), Near(DSF_CrystalFire(Sun, ExitGreen, normalize(float3(-1.0f, 0.0f, -0.2f)), Exit, Base, Ice, Sharp), float3(0.0f, 0.0f, 0.0f), 0.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceDispersionCompositeTest, "DreamSurface.Dispersion.Composite", DreamSurface::DispersionTests::Flags)
bool FDreamSurfaceDispersionCompositeTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::DispersionTests;

	// The spectrum's samples: three are red, green and blue, each read whole into its own channel, at DSF_DispersionIors'
	// indices; five or seven run from red to blue, and every channel's weights sum to 1, so what lies behind shows as it
	// is wherever nothing bends it.
	const float3 Iors = DSF_DispersionIors(1.31f, 0.012f);
	TestTrue(TEXT("three samples: red's, green's and blue's indices"), FMath::IsNearlyEqual(DSF_SpectralIor(DSF_SpectralT(0, 3), 1.31f, 0.012f), Iors.x, 1.0e-6f)
		&& FMath::IsNearlyEqual(DSF_SpectralIor(DSF_SpectralT(1, 3), 1.31f, 0.012f), Iors.y, 1.0e-6f) && FMath::IsNearlyEqual(DSF_SpectralIor(DSF_SpectralT(2, 3), 1.31f, 0.012f), Iors.z, 1.0e-6f));
	TestTrue(TEXT("three samples: each its own channel"), Near(DSF_SpectralWeight(0, 3), float3(1.0f, 0.0f, 0.0f), 1.0e-6f)
		&& Near(DSF_SpectralWeight(1, 3), float3(0.0f, 1.0f, 0.0f), 1.0e-6f) && Near(DSF_SpectralWeight(2, 3), float3(0.0f, 0.0f, 1.0f), 1.0e-6f));
	for (const int32 Count : { 3, 5, 7 })
	{
		float3 Sum(0.0f, 0.0f, 0.0f);
		for (int32 I = 0; I < Count; ++I)
		{
			Sum = Sum + DSF_SpectralWeight(I, Count);
		}
		TestTrue(*FString::Printf(TEXT("%d samples: every channel's weights sum to 1"), Count), Near(Sum, float3(1.0f, 1.0f, 1.0f), 1.0e-5f));
	}
	// Seven: a rainbow, each sample shared between the channels it lies between, red falling and blue rising along it.
	TestTrue(TEXT("seven: the middle sample mostly green"), DSF_SpectralWeight(3, 7).y > DSF_SpectralWeight(3, 7).x && DSF_SpectralWeight(3, 7).y > DSF_SpectralWeight(3, 7).z);
	TestTrue(TEXT("seven: one between red and green feeds both"), DSF_SpectralWeight(1, 7).x > 0.05f && DSF_SpectralWeight(1, 7).y > 0.05f);
	bool bOrdered = true;
	for (int32 I = 1; I < 7; ++I)
	{
		bOrdered &= DSF_SpectralWeight(I, 7).x <= DSF_SpectralWeight(I - 1, 7).x && DSF_SpectralWeight(I, 7).z >= DSF_SpectralWeight(I - 1, 7).z;
	}
	TestTrue(TEXT("seven: red's weight falls toward the blue end, blue's rises"), bOrdered);

	// The toon look: the fringe (what the split adds to green's whole read) in hard steps.
	const float3 Green(0.5f, 0.6f, 0.3f), Lit(0.05f, 0.06f, 0.07f), Glow(0.01f, 0.0f, 0.02f);
	const float3 Split(0.513f, 0.6f, 0.37f);
	TestTrue(TEXT("Bands 0: the split as it is"), Near(DSF_ThroughView(Split, Green, 0.0f, 0.04f), Split, 1.0e-6f));
	TestTrue(TEXT("Bands 2: its fringe in steps"), Near(DSF_ThroughView(Split, Green, 2.0f, 0.04f), float3(0.5f, 0.6f, 0.38f), 1.0e-6f));
	const float3 View = Split;

	// A translucent surface at Opacity over that view shows Opacity x (lit + emissive) + (1 - Opacity) x view. Drawn whole
	// instead (opacity 1), its colour and specular scaled by Opacity (the lit part with them) and the emissive
	// DSF_ThroughEmissive gives, it shows the same, and no channel of the emissive goes below 0.
	for (const float Opacity : { 0.05f, 0.2f, 0.5f, 0.9f, 1.0f })
	{
		const float3 Emissive = DSF_ThroughEmissive(Glow, View, Opacity);
		const float3 Shown = Lit * Opacity + Emissive;
		const float3 Wanted = (Lit + Glow) * Opacity + View * (1.0f - Opacity);
		TestTrue(*FString::Printf(TEXT("at %.2f it shows the surface over the bent, split view"), Opacity), Near(Shown, Wanted, 1.0e-5f));
		TestTrue(TEXT("with no negative emissive"), Emissive.x >= 0.0f && Emissive.y >= 0.0f && Emissive.z >= 0.0f);
	}

	// The toon look sets the fringe (the other channels against green's) in hard steps, up to Bands a side.
	TestTrue(TEXT("Bands 0: as it is"), Near(DSF_ToonFringe(float3(0.013f, -0.21f, 0.07f), 0.0f, 0.04f), float3(0.013f, -0.21f, 0.07f), 0.0f));
	const float3 Hard = DSF_ToonFringe(float3(0.013f, -0.21f, 0.07f), 2.0f, 0.04f);
	TestTrue(TEXT("a small fringe drops to none"), Hard.x == 0.0f);
	TestTrue(TEXT("a large one stops at Bands steps"), FMath::IsNearlyEqual(Hard.y, -0.08f, 1.0e-6f));
	TestTrue(TEXT("a middling one to the nearest step"), FMath::IsNearlyEqual(Hard.z, 0.08f, 1.0e-6f));
	TArray<float> Levels;
	for (float F = -0.3f; F <= 0.3f; F += 0.001f)
	{
		Levels.AddUnique(DSF_ToonStep(F, 2.0f, 0.04f));
	}
	TestEqual(TEXT("the hard fringe takes 2 x Bands + 1 values"), Levels.Num(), 5);

	// A toon tint: Bands + 1 levels a channel.
	TArray<float> TintLevels;
	for (float F = 0.0f; F <= 1.0f; F += 0.001f)
	{
		TintLevels.AddUnique(DSF_ToonTint(float3(F, 1.0f, 0.0f), 2.0f).x);
	}
	TestEqual(TEXT("a toon tint takes Bands + 1 levels"), TintLevels.Num(), 3);
	TestTrue(TEXT("Bands 0: the tint as it is"), Near(DSF_ToonTint(float3(0.37f, 1.0f, 0.12f), 0.0f), float3(0.37f, 1.0f, 0.12f), 0.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamSurfaceDispersionCausticsTest, "DreamSurface.Dispersion.Caustics", DreamSurface::DispersionTests::Flags)
bool FDreamSurfaceDispersionCausticsTest::RunTest(const FString& Parameters)
{
	using namespace DreamSurface::DispersionTests;

	// A low sun from +x: red's light lands further along the light (toward -x) than green's, blue's short of it.
	const float3 Low = normalize(float3(1.0f, 0.0f, 0.6f));
	const float4 Split = DSF_CausticSplit(Low, 100.0f, 1.33f, 0.03f);
	AddInfo(FString::Printf(TEXT("a sun some 30 degrees up, 1 m deep, spread 0.03: red %.2f cm, blue %.2f cm along the light"), -Split.x, -Split.z));
	TestTrue(TEXT("red lands further along the light"), Split.x < 0.0f && FMath::Abs(Split.y) < 1.0e-4f);
	TestTrue(TEXT("blue short of green"), Split.z > 0.0f && FMath::Abs(Split.w) < 1.0e-4f);
	TestTrue(TEXT("a few centimetres apart at a metre: a fringe on lines tens of cm apart"), Split.z - Split.x > 1.0f && Split.z - Split.x < 8.0f);
	const float4 Deeper = DSF_CausticSplit(Low, 200.0f, 1.33f, 0.03f);
	TestTrue(TEXT("twice as deep, twice as far apart"), FMath::IsNearlyEqual(Deeper.z - Deeper.x, 2.0f * (Split.z - Split.x), 1.0e-3f));
	TestTrue(TEXT("no spread: no colour"), Near(float3(DSF_CausticSplit(Low, 100.0f, 1.33f, 0.0f).x, DSF_CausticSplit(Low, 100.0f, 1.33f, 0.0f).z, 0.0f), float3(0.0f, 0.0f, 0.0f), 1.0e-5f));
	TestTrue(TEXT("on the surface: none"), Near(float3(DSF_CausticSplit(Low, 0.0f, 1.33f, 0.03f).x, DSF_CausticSplit(Low, 0.0f, 1.33f, 0.03f).z, 0.0f), float3(0.0f, 0.0f, 0.0f), 1.0e-5f));
	// The sun overhead bends nothing sideways; the colours still focus apart (the floor), red and blue opposite.
	const float4 Overhead = DSF_CausticSplit(float3(0.0f, 0.0f, 1.0f), 100.0f, 1.33f, 0.03f);
	TestTrue(TEXT("overhead: red and blue apart, opposite"), FMath::Abs(Overhead.x) > 0.5f && FMath::IsNearlyEqual(Overhead.x, -Overhead.z, 1.0e-5f));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
