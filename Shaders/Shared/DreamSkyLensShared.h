// Copyright DreamMoon. All Rights Reserved.
//
// DreamSkyLensShared.h - where the lens passes read the picture, compiled BOTH as HLSL and as C++ (DreamSkyLensShim.h ->
// DreamWind::Hlsl::DSL_*). The rules of DreamWindShared.h apply.
//
// The picture the lens passes read is only written inside the view's rect, and its texture is often larger than that:
// the render resolution's rect is rounded up to the texture's (1400 x 788 in a 1400 x 792 texture at a 1080p window's
// default resolution), grown for a larger view before it, or shared with other views. A bilinear read reaches half a
// texel round the point it is given: kept half a texel inside the rect, it reads nothing outside it.

#ifndef DREAMSKY_LENS_SHARED_H
#define DREAMSKY_LENS_SHARED_H

#ifndef DSL_FN
#define DSL_FN
#endif

// Pixel (in the texture's pixels, centres at .5) moved inside the rect [RectMin, RectMax), so a bilinear read there takes
// only texels inside it.
DSL_FN float2 DSL_InsideRect(float2 Pixel, float2 RectMin, float2 RectMax)
{
	return min(max(Pixel, RectMin + 0.5f), RectMax - 0.5f);
}

// Where the colours parted by the leaking light read the picture for the pixel at Pixel (FringePS): red from further in
// (Pixel - Shift), green where it stands, blue from further out (Pixel + Shift) -- each inside the rect.
struct FDSL_FringeReads
{
	float2 Red;
	float2 Green;
	float2 Blue;
};

DSL_FN FDSL_FringeReads DSL_FringeReads(float2 Pixel, float2 Shift, float2 RectMin, float2 RectMax)
{
	FDSL_FringeReads R;
	R.Red = DSL_InsideRect(Pixel - Shift, RectMin, RectMax);
	R.Green = DSL_InsideRect(Pixel, RectMin, RectMax);
	R.Blue = DSL_InsideRect(Pixel + Shift, RectMin, RectMax);
	return R;
}

#endif // DREAMSKY_LENS_SHARED_H
