// Copyright DreamMoon. All Rights Reserved.
#ifndef DREAM_WATER_WAVES_H
#define DREAM_WATER_WAVES_H

// Surface, underwater vision and gameplay use the same band-limited height field.
// Positions are in cm relative to the water origin. The three outputs are height, dh/dx and dh/dy.
#ifndef DWW_FN
#define DWW_FN
#endif

DWW_FN float3 DWW_Train(float2 P, float2 K, float A, float Phase)
{
	float Angle = dot(P, K) - Phase;
	float C = cos(Angle) * A;
	return float3(sin(Angle) * A, K.x * C, K.y * C);
}

// Use a bounded GPU clock even after many days of play. Quantisation of each angular frequency is
// at most pi/2048 rad/s. Unrelated noise fields are cross-faded only in the last two seconds.
DWW_FN float DWW_Period() { return 2048.0f; }

// Filter slopes in the projected footprint of each individual train. The
// fourth channel carries the mean square slope lost to the pixel footprint.
// Displacement, gameplay and the caustic receiver use a point sample.
DWW_FN float4 DWW_ViewedTrain(float2 P, float2 K, float A, float Phase, float2 Dx, float2 Dy, float Blend)
{
	float3 Train = DWW_Train(P, K, A, Phase);
	float F = 1.f;
	if (Blend > 0.f)
	{
		float X = dot(K, Dx), Y = dot(K, Dy);
		float Span = X * X + Y * Y;
		float Resolved = exp2(-.072f * Span) * (1.f - smoothstep(4.f, 14.f, Span));
		F -= Blend * (1.f - Resolved);
	}
	float Variance = .5f * A * A * dot(K, K) * (1.f - F * F);
	return float4(Train.x, Train.y * F, Train.z * F, Variance);
}

// Wave = amplitude (cm), wavelength multiplier, seconds, wind response.
// Each train uses the deep-water gravity dispersion relation. A second family
// crosses the primary swell, keeping the reflected sky from scrolling as one sheet.
DWW_FN float4 DWW_ViewedSwell(float2 XY, float4 Wave, float2 Axis, float2 Dx, float2 Dy, float Blend)
{
	float Scale = max(0.05f, Wave.y);
	// Whole cycles over the material time window keep position and velocity continuous at the seam.
	float T = Wave.z * (6.283185307f / DWW_Period());
	float Cycles = DWW_Period() / (6.283185307f * sqrt(Scale));
	float2 Perp = float2(-Axis.y, Axis.x);
	float2 P = float2(dot(XY, Axis), dot(XY, Perp)) / Scale;
	Dx = float2(dot(Dx, Axis), dot(Dx, Perp)) / Scale;
	Dy = float2(dot(Dy, Axis), dot(Dy, Perp)) / Scale;
	float4 S = DWW_ViewedTrain(P, float2(0.01083f, 0.00218f), 0.42f, T * floor(Cycles * 3.292f + 0.5f), Dx, Dy, Blend);
	S = S + DWW_ViewedTrain(P, float2(0.01504f, -0.00762f), 0.23f, T * floor(Cycles * 4.067f + 0.5f) + 2.36f, Dx, Dy, Blend);
	S = S + DWW_ViewedTrain(P, float2(0.00638f, 0.02127f), 0.15f, T * floor(Cycles * 4.667f + 0.5f) + 0.76f, Dx, Dy, Blend);
	S = S + DWW_ViewedTrain(P, float2(-0.02414f, 0.01522f), 0.11f, T * floor(Cycles * 5.290f + 0.5f) + 3.72f, Dx, Dy, Blend);
	S = S + DWW_ViewedTrain(P, float2(0.03241f, 0.01083f), 0.09f, T * floor(Cycles * 5.790f + 0.5f) + 5.01f, Dx, Dy, Blend);

	// A bound second harmonic biases crests up without displacing the shoreline in XY.
	float Sharp = 0.17f + 0.14f * Wave.w;
	float Lift = 1.0f + 2.0f * Sharp * S.x;
	float H = S.x + Sharp * (S.x * S.x - 0.15f);
	float2 Slope = (Axis * S.y + Perp * S.z) * (Lift / Scale);
	float Gain = (Wave.x * Lift) / Scale;
	return float4(H * Wave.x, Slope.x * Wave.x, Slope.y * Wave.x, S.w * Gain * Gain);
}

DWW_FN float3 DWW_Swell(float2 XY, float4 Wave, float2 Axis)
{
	float4 S = DWW_ViewedSwell(XY, Wave, Axis, float2(0.f, 0.f), float2(0.f, 0.f), 0.f);
	return float3(S.x, S.y, S.z);
}

#endif
