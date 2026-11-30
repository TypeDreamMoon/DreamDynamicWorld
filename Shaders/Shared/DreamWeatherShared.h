// Copyright DreamMoon. All Rights Reserved.
//
// DreamWeatherShared.h - how a weather zone weighs a point, compiled BOTH as HLSL and as C++.
//
//   HLSL:  #include "/Plugin/DreamDynamicWorld/Shared/DreamWeatherShared.h"   (the weather and surface map passes)
//   C++:   #include "DreamWeatherHlslShim.h"  ->  DreamWind::Hlsl::DWX_*      (point queries, tests)
//
// The weather map the sky reads, the surface map the ground reads and a gameplay query at a point use the same
// footprint and falloff, so a storm zone that darkens the sky over a valley is exactly where SampleWeather reports the
// storm and where the ground gets wet.
//
// The rules of DreamWindShared.h apply (no swizzles, no out parameters, f suffixes, only the shim's intrinsics).

#ifndef DREAMWEATHER_SHARED_H
#define DREAMWEATHER_SHARED_H

// DWX_FN prefixes every function: empty in HLSL, `inline` in C++ (DreamWeatherHlslShim.h defines it).
#ifndef DWX_FN
#define DWX_FN
#endif

#define DWX_SHAPE_BOX     0
#define DWX_SHAPE_CIRCLE  1
#define DWX_SHAPE_POLYGON 2

// The most points a polygon footprint has (a longer outline is thinned to this many).
#define DWX_MAX_POLYGON_POINTS 64

// Where a polygon's points are read from: the zones' own buffer in HLSL (the points follow the records), a pointer to
// FVector4f in C++ (DreamWeatherHlslShim.h defines it).
#ifndef DWX_POINTS
#define DWX_POINTS StructuredBuffer<float4>
#endif

// A zone on the GPU is three float4s:
//   Z0 = (centre x, centre y, cos yaw, sin yaw)
//   Z1 = (half extent x, half extent y (a circle uses x as its radius), blend distance, shape)
//        a polygon: (index of its first point, number of points, blend distance, shape)
//   Z2 = (cloud coverage, cloud darkness, precipitation, weight) - a channel below -0.5 is one the zone leaves alone
// A polygon's points are float4s (x, y in the zone's frame, cm; the first point's z is the distance of the farthest
// point from the centre), in order around the outline (either way round), the last joined back to the first.
#define DWX_ZONE_FLOAT4S 3

// Signed distance from a point in the zone's frame to a polygon outline: negative inside, cm. Each edge counts the
// crossings of a ray from the point (the sign) and the nearest point on it (the distance).
DWX_FN float DWX_PolygonSignedDistance(float lx, float ly, DWX_POINTS Points, int First, int Count)
{
	float4 Last = Points[First + Count - 1];
	float jx = Last.x;
	float jy = Last.y;
	float d = 1.0e30f;
	float s = 1.0f;
	for (int k = 0; k < Count; ++k)
	{
		float4 V = Points[First + k];
		float ex = jx - V.x;
		float ey = jy - V.y;
		float wx = lx - V.x;
		float wy = ly - V.y;
		float t = clamp((wx * ex + wy * ey) / max(ex * ex + ey * ey, 1.0e-6f), 0.0f, 1.0f);
		float bx = wx - ex * t;
		float by = wy - ey * t;
		d = min(d, bx * bx + by * by);
		bool c0 = ly >= V.y;
		bool c1 = ly < jy;
		bool c2 = ex * wy > ey * wx;
		if ((c0 && c1 && c2) || (!c0 && !c1 && !c2))
		{
			s = -s;
		}
		jx = V.x;
		jy = V.y;
	}
	return s * sqrt(d);
}

// Signed horizontal distance from a point to a box or circle footprint (Z1.w 0 box, 1 circle): negative inside, cm.
// For shapes that never carry an outline (the surface's mask brushes), with no polygon points to pass.
DWX_FN float DWX_ShapeSignedDistance(float2 P, float4 Z0, float4 Z1)
{
	float dx = P.x - Z0.x;
	float dy = P.y - Z0.y;
	// into the zone's frame: rotate by -yaw
	float lx = dx * Z0.z + dy * Z0.w;
	float ly = -dx * Z0.w + dy * Z0.z;
	if (Z1.w > 0.5f)
	{
		return sqrt(lx * lx + ly * ly) - Z1.x;
	}
	float qx = abs(lx) - Z1.x;
	float qy = abs(ly) - Z1.y;
	float ox = max(qx, 0.0f);
	float oy = max(qy, 0.0f);
	return sqrt(ox * ox + oy * oy) + min(max(qx, qy), 0.0f);
}

// Signed horizontal distance from a point to the zone's footprint: negative inside, cm. Points: where a polygon's
// points are (box and circle do not read it). Farther than Within from a polygon's farthest point it gives that bound
// instead (a weight fading over Within is nothing there either way).
DWX_FN float DWX_ZoneSignedDistanceWithin(float2 P, float4 Z0, float4 Z1, DWX_POINTS Points, float Within)
{
	if (Z1.w <= 1.5f)
	{
		return DWX_ShapeSignedDistance(P, Z0, Z1);
	}
	float dx = P.x - Z0.x;
	float dy = P.y - Z0.y;
	// into the zone's frame: rotate by -yaw
	float lx = dx * Z0.z + dy * Z0.w;
	float ly = -dx * Z0.w + dy * Z0.z;
	float r = sqrt(lx * lx + ly * ly);
	int First = (int)Z1.x;
	int Count = min((int)Z1.y, DWX_MAX_POLYGON_POINTS);
	if (Count < 3)
	{
		return 1.0e30f;
	}
	float Bound = r - Points[First].z;
	if (Bound >= max(Within, 1.0f))
	{
		return Bound;
	}
	return DWX_PolygonSignedDistance(lx, ly, Points, First, Count);
}

// ...within the zone's own blend distance.
DWX_FN float DWX_ZoneSignedDistance(float2 P, float4 Z0, float4 Z1, DWX_POINTS Points)
{
	return DWX_ZoneSignedDistanceWithin(P, Z0, Z1, Points, Z1.z);
}

// How much the zone has its way at a point: Weight inside, fading to nothing Blend outside.
DWX_FN float DWX_ZoneWeightOver(float2 P, float4 Z0, float4 Z1, float Weight, DWX_POINTS Points, float Blend)
{
	float d = DWX_ZoneSignedDistanceWithin(P, Z0, Z1, Points, Blend);
	return Weight * (1.0f - smoothstep(0.0f, max(Blend, 1.0f), d));
}

// ...fading over the zone's BlendDistance.
DWX_FN float DWX_ZoneWeight(float2 P, float4 Z0, float4 Z1, float Weight, DWX_POINTS Points)
{
	return DWX_ZoneWeightOver(P, Z0, Z1, Weight, Points, Z1.z);
}

// The least distance a zone's clouds fade over (cm): the clouds form in cells some 3 km across, and a cover that turns
// from clear to overcast within one cut its cells into crescents, which the erosion thinned into hooks. A zone's cover
// and darkness fade over at least this -- or over its own size, if it is smaller: a patch of ground weather (a snowfield
// some metres across, its cover closed only so that its snow falls) keeps its clouds to itself --; its precipitation (the
// wet ground under it) over its own BlendDistance.
#define DWX_CLOUD_BLEND_MIN 200000.0f

// How far a zone's clouds fade (cm): its BlendDistance, at least DWX_CLOUD_BLEND_MIN or its size (a circle's radius, a box's
// shorter half extent, a polygon's farthest point from its centre), whichever is less.
DWX_FN float DWX_ZoneCloudBlend(float4 Z1, DWX_POINTS Points)
{
	float Size = Z1.w > 1.5f ? (Z1.y >= 3.0f ? Points[(int)Z1.x].z : 0.0f) : (Z1.w > 0.5f ? Z1.x : min(Z1.x, Z1.y));
	return max(Z1.z, min(DWX_CLOUD_BLEND_MIN, Size));
}

// How much the zone has its way on the clouds at a point.
DWX_FN float DWX_ZoneCloudWeight(float2 P, float4 Z0, float4 Z1, float Weight, DWX_POINTS Points)
{
	return DWX_ZoneWeightOver(P, Z0, Z1, Weight, Points, DWX_ZoneCloudBlend(Z1, Points));
}

// A zone pulls a channel toward its own value by its weight; a value below -0.5 means "not set here".
DWX_FN float DWX_ApplyChannel(float Current, float ZoneValue, float W)
{
	return ZoneValue < -0.5f ? Current : Current + (ZoneValue - Current) * W;
}

// The three channels the weather map carries (coverage, darkness, precipitation) after a zone that has weight W here.
DWX_FN float3 DWX_ApplyZoneWeight(float3 V, float4 Z2, float W)
{
	return float3(DWX_ApplyChannel(V.x, Z2.x, W), DWX_ApplyChannel(V.y, Z2.y, W), DWX_ApplyChannel(V.z, Z2.z, W));
}

// ...after one zone: the cover and the darkness by its weight on the clouds, the precipitation by its own.
DWX_FN float3 DWX_ApplyZone(float3 V, float2 P, float4 Z0, float4 Z1, float4 Z2, DWX_POINTS Points)
{
	float Clouds = DWX_ZoneCloudWeight(P, Z0, Z1, Z2.w, Points);
	float Own = DWX_ZoneWeight(P, Z0, Z1, Z2.w, Points);
	return float3(DWX_ApplyChannel(V.x, Z2.x, Clouds), DWX_ApplyChannel(V.y, Z2.y, Clouds), DWX_ApplyChannel(V.z, Z2.z, Own));
}

// The cloud painting read smoothed over the clouds' cells (some 2.5 km round a point; a painted detail smaller than that
// is evened out -- the clouds could draw nothing finer, and a patch painted sharper than a cell curled at its edge):
// DWX_PAINT_TAPS taps, the point, a ring of 6 at 1.25 km and one of 12 at 2.5 km, weighed as a Gaussian of 1.25 km.
// The weather map and UDreamCloudPaintComponent read the same taps, so what is painted is what a query reports.
#define DWX_PAINT_TAPS 19
#define DWX_PAINT_SIGMA 125000.0f

// Tap Index's offset from the point (cm) and weight (x, y, weight).
DWX_FN float3 DWX_PaintTap(int Index)
{
	if (Index == 0)
	{
		return float3(0.0f, 0.0f, 1.0f);
	}
	bool bInner = Index <= 6;
	float Count = bInner ? 6.0f : 12.0f;
	float k = bInner ? float(Index - 1) : float(Index - 7) + 0.5f;
	float Radius = bInner ? DWX_PAINT_SIGMA : 2.0f * DWX_PAINT_SIGMA;
	float A = 6.2831853f * k / Count;
	// (exp(-r^2 / 2 sigma^2): 0.607 at one sigma, 0.135 at two)
	return float3(cos(A) * Radius, sin(A) * Radius, bInner ? 0.60653066f : 0.13533528f);
}

// The taps' sums -- Sum += weight * (cover * amount, amount, convective * amount) for each (amount 0 off the painting),
// Total += weight -- as the painting's (cover, amount, convective): the cover and kind of what is painted round the
// point, and how much of it is painted.
DWX_FN float3 DWX_PaintResolve(float3 Sum, float Total)
{
	float Amount = Sum.y / max(Total, 1.0e-6f);
	float Cover = Sum.y > 1.0e-6f ? Sum.x / Sum.y : 0.0f;
	float Convective = Sum.y > 1.0e-6f ? Sum.z / Sum.y : 0.0f;
	return float3(Cover, Amount, Convective);
}

// How much of a channel the clouds let through: nothing below Lo, all of it from Hi (Hi <= Lo: no limit). Rain needs
// a closed cloud cover and lightning a dark one, whatever the channels say on their own: a change of weather that
// blends every channel at once would otherwise rain from a sky already breaking up, or flash from a clearing one.
// The cover over the region round a point: its own and that of a ring of DWX_REGIONAL_POINTS some 8 km off, averaged
// (the weather map's fourth channel; UDreamWeatherSubsystem::SampleRegionalCover). A shower drifting through a clear
// sky stands out of it; an overcast over the whole region does not.
#define DWX_REGIONAL_RADIUS 800000.0f
#define DWX_REGIONAL_POINTS 8

// Where the ring's point Index (0 .. DWX_REGIONAL_POINTS - 1) lies from the point (cm).
DWX_FN float2 DWX_RegionalOffset(int Index)
{
	float A = 6.2831853f * (float(Index) + 0.5f) / float(DWX_REGIONAL_POINTS);
	return float2(cos(A) * DWX_REGIONAL_RADIUS, sin(A) * DWX_REGIONAL_RADIUS);
}

// The cover the clouds close into a deck by: no more than the region's (a little over it, so an overcast's edge closes
// as it did), so a patch of high cover in a clear sky -- a shower -- stands as towering cumulus, not a slab with flat
// walls; an overcast closes as before.
DWX_FN float DWX_DeckCover(float Local, float Regional)
{
	return min(Local, Regional + 0.1f);
}

DWX_FN float DWX_CloudAllows(float Cloud, float Lo, float Hi)
{
	return Hi > Lo ? smoothstep(Lo, Hi, Cloud) : 1.0f;
}

// The map's three channels with the precipitation held to what the cover there allows (Gate = cover lo, hi).
DWX_FN float3 DWX_GatePrecipitation(float3 V, float2 Gate)
{
	return float3(V.x, V.y, V.z * DWX_CloudAllows(V.x, Gate.x, Gate.y));
}

// What falls, split into its kinds: (rain, snow, hail, sleet). The hail takes its share first (at any temperature), the
// sleet its share of what is left, the rest is rain and snow by the snow ratio -- the caller's, as the surfaces work it
// out from each texel's own temperature. The freezing rain's share is of the rain this returns.
DWX_FN float4 DWX_SplitPrecipitation(float Precipitation, float SnowRatio, float Hail, float Sleet)
{
	float HailShare = saturate(Hail);
	float SleetShare = saturate(Sleet) * (1.0f - HailShare);
	float Left = Precipitation * (1.0f - HailShare - SleetShare);
	float Snow = saturate(SnowRatio);
	return float4(Left * (1.0f - Snow), Left * Snow, Precipitation * HailShare, Precipitation * SleetShare);
}

// How much of the sun's (or the moon's) light a falling drop or flake sends toward the eye, against an even scatter
// (1): drops and flakes send most of it on forward, so rain and snow seen against the light glow and with the light
// behind the eye go dim. CosAngle = the cosine between the way the eye looks at the drop and the way to the light (1
// looking into the light); G = how forward it goes (Henyey-Greenstein's asymmetry: 0 even, 0.6 rain, 0.35 snow);
// Cap = the most it may reach (the lobe's peak is (1 + G) / (1 - G)^2). Over every direction it averages 1, uncapped.
DWX_FN float DWX_ForwardScatter(float CosAngle, float G, float Cap)
{
	float G2 = G * G;
	float Base = max(1.0f + G2 - 2.0f * G * CosAngle, 1.0e-4f);
	return min((1.0f - G2) / (Base * sqrt(Base)), max(Cap, 0.0f));
}

#endif // DREAMWEATHER_SHARED_H
