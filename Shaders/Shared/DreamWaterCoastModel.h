// Copyright DreamMoon. All Rights Reserved.
#ifndef DREAM_WATER_COAST_MODEL_H
#define DREAM_WATER_COAST_MODEL_H

// Included after DreamWaterWaves.h in both C++ (DreamWind::Hlsl) and HLSL.
// Positions, wavelengths, levels and heights are cm. The phasor repeats with the surface clock.
#ifndef DWW_COAST_FN
#define DWW_COAST_FN
#endif

struct FDWW_Coast
{
	float3 Swell;
	float Level;
	float WaveFactor;
	float Detail;
	float2 Breeze;
	float Beach;
	float Breaker;
	float Foam;
	float Ice;
	float Snow;
	float Glow;
	float Bubbles;
	float2 Drift;
	float SuspendedSand;
	float WaterDepth;
	float Wash;
	float Film;
	float Flash;
	float ShoreLight;
	float OpenSea;
};

DWW_COAST_FN float3 DWW_SeaTrain(float2 P, float2 K, float Gain, float Seconds, float Phase)
{
	float Radians = sqrt(980.0f * length(K));
	float Cycles = floor(Radians * (DWW_Period() / 6.283185307f) + 0.5f);
	return DWW_Train(P, K, Gain, Seconds * (6.283185307f / DWW_Period()) * Cycles + Phase);
}

// Two oblique, close frequencies form travelling groups. A shorter cross sea interrupts the
// troughs. The gradients returned by DWW_Train include the full angular wave number.
DWW_COAST_FN float3 DWW_SeaPacket(float2 P, float Seconds, float2 Axis, float WaveNumber)
{
	float2 Along = Axis * WaveNumber;
	float2 CrossAxis = float2(-Along.y, Along.x);
	float3 Train = DWW_SeaTrain(P, Along, 0.56f, Seconds, 0.28f);
	Train += DWW_SeaTrain(P, Along * 1.19f - CrossAxis * 0.17f, 0.24f, Seconds, 1.96f);
	Train += DWW_SeaTrain(P, Along * 0.69f + CrossAxis * 0.21f, 0.18f, Seconds, 4.21f);
	Train += DWW_SeaTrain(P, Along * 1.71f + CrossAxis * 1.23f, 0.10f, Seconds, 3.41f);
	return Train;
}

// Beyond the surf, divide the narrow incoming lobe between directional
// groups. Each crossing train has its own gravity frequency. The sum of
// absolute gains stays under 1.50 (1.80 with the offshore crest harmonic).
DWW_COAST_FN float3 DWW_CrossSea(float2 P, float Seconds, float2 Axis, float K)
{
	float2 A = Axis * K;
	float2 B = float2(-A.y, A.x);
	float3 V = DWW_SeaTrain(P, A * .917f - B * .431f, .267f, Seconds, 4.17f);
	V += DWW_SeaTrain(P, A * 1.077f + B * .548f, .235f, Seconds, 1.56f);
	V += DWW_SeaTrain(P, A * .625f + B * .357f, .193f, Seconds, .29f);
	V += DWW_SeaTrain(P, A * 1.386f - B * .949f, .114f, Seconds, 2.94f);
	V += DWW_SeaTrain(P, A * 2.373f + B * .381f, .084f, Seconds, 5.52f);
	V += DWW_SeaTrain(P, A * 2.747f - B * 1.755f, .053f, Seconds, .76f);
	V += DWW_SeaTrain(P, A * 3.415f + B * 2.225f, .036f, Seconds, 3.72f);
	return V;
}

// A scalar phase displacement carries its own horizontal derivatives. Fade its
// amplitude and its gradient together so shading follows displaced hull samples.
DWW_COAST_FN float3 DWW_OffshoreShift(float3 Shift, float3 Fade)
{
	return Shift * Fade.x + float3(0.f, Fade.y, Fade.z) * Shift.x;
}

// The atlas is seven separate planes. Bed = tidal depth, signed offshore distance, seaward normal.
// Response = incoming fraction, wind/ice wave gain, pool excess, hardness. Skin = cm ice, snow,
// surviving foam, suspended sand. Wind = short chop XY in 10 m/s, return velocity XY in cm/s.
// Bands = square roots of the wind sea variance travelling along +X, -X, +Y and -Y.
// Ocean = long wave height, wavelength, current tide, local wind enabled.
DWW_COAST_FN FDWW_Coast DWW_CoastModel(float2 P, float Time, float2 Heading, float4 Ocean,
	float4 Bed, float4 Response, float4 Skin, float4 Wind, float4 Bands)
{
	FDWW_Coast C;
	C.Swell = float3(0.f, 0.f, 0.f);
	C.Level = Ocean.z + Response.z;
	C.WaveFactor = Response.y;
	C.Detail = Response.y;
	C.Breeze = float2(0.f, 0.f);
	C.Beach = 0.f;
	C.Breaker = 0.f;
	C.Foam = Skin.z;
	C.Ice = Skin.x;
	C.Snow = Skin.y;
	C.Glow = 0.f;
	C.Bubbles = 0.f;
	C.Drift = float2(Wind.z, Wind.w);
	C.SuspendedSand = Skin.w;
	C.WaterDepth = Bed.x;
	C.Wash = 0.f;
	C.Film = saturate(Skin.z);
	C.Flash = 0.f;
	C.ShoreLight = 0.f;
	C.OpenSea = 0.f;
	float Convergence = 0.f;
	float2 Outward = float2(Bed.z, Bed.w);
	float Boundary = saturate(dot(Outward, Outward));
	float2 N = Outward * rsqrt(max(0.0001f, Boundary));
	float Hard = saturate(Response.w);
	float Zone = max(38.f, Ocean.x * 3.8f);
	C.Beach = Boundary * (1.f - smoothstep(Zone, 2.1f * Zone, abs(Bed.x)));

	// Let the open sea turn in broad groups. Leave the last 18 m of a
	// mapped shore to the resolved wave front and its reflected phase.
	float Rim = saturate(Boundary * 1.05f);
	float Ramp = saturate((Bed.y - 1800.f) / 3400.f);
	float2 FadeGrad = N * (Rim * Ramp * (1.f - Ramp) * (6.f / 3400.f));
	float3 Offshore = float3(1.f - Rim * (1.f - Ramp * Ramp * (3.f - 2.f * Ramp)), FadeGrad.x, FadeGrad.y);
	float Clock = Time * (6.283185307f / DWW_Period());

	if (Ocean.x > 0.001f && Response.x > 0.001f)
	{
		float K = 6.283185307f / max(450.f, Ocean.y);
		float Incident = saturate(-dot(Heading, N));
		float Shoal = Boundary * (1.f - smoothstep(0.f, Zone * 1.7f, Bed.x));
		// At the foreshore the front slows and turns toward the bank. The same phase
		// shift is used at the reflected sample, pinning the reflection to the rock.
		float Push = Shoal * (0.034f * Ocean.y) * Incident;
		float3 Bend = float3(0.f, 0.f, 0.f);
		if (Offshore.x > 0.f)
		{
			float2 Across = float2(-Heading.y, Heading.x);
			float Scale = min(4800.f, Ocean.y);
			Bend = DWW_Train(P, (Heading * 0.29f + Across * 0.56f) * K, 0.056f * Scale, Clock * 43.f + 0.17f);
			Bend += DWW_Train(P, (Heading * 0.21f - Across * 0.83f) * K, 0.024f * Scale, Clock * 31.f + 3.26f);
			Bend = DWW_OffshoreShift(Bend, Offshore);
		}
		float2 Q = P + Heading * (Push + Bend.x);
		float3 Waves = DWW_SeaPacket(Q, Time, Heading, K);
		float Amplify = Shoal * Incident;
		float2 Slope = float2(Waves.y, Waves.z);
		Slope += float2(Bend.y, Bend.z) * dot(Heading, Slope);
		if (Offshore.x > 0.f)
		{
			// The incoming front follows Q. Independent crossing waves travel
			// in P. Differentiate the fade after undoing the phase warp.
			float3 IncidentWave = float3(Waves.x, Slope.x, Slope.y);
			float3 Spread = DWW_CrossSea(P, Time, Heading, K);
			float3 Change = DWW_OffshoreShift(Spread - IncidentWave * .54f, Offshore);
			Waves.x += Change.x;
			Slope += float2(Change.y, Change.z);
			C.OpenSea = Offshore.x * saturate(Response.x) * smoothstep(.5f, 14.f, Ocean.x);
		}
		float ShiftSlope = smoothstep(-0.8f * Zone, 0.f, Bed.x) * Amplify;
		Slope = Slope - N * (dot(Slope, Heading) * ShiftSlope * 0.54f);
		float Reflect = Hard * Amplify * (1.f - smoothstep(0.f, 0.44f * Ocean.y, abs(Bed.y)));
		if (Reflect > 0.001f)
		{
			float3 Echo = DWW_SeaTrain(Q - N * (2.f * Bed.y), Heading * K, 0.39f * Reflect, Time, 0.28f);
			float2 EchoSlope = float2(Echo.y, Echo.z);
			Slope += EchoSlope - N * (2.f * dot(EchoSlope, N));
			Slope += float2(Bend.y, Bend.z) * dot(EchoSlope, Heading);
			Waves.x += Echo.x;
		}
		float Low = max(0.f, -Bed.x);
		float Run = 1.f - smoothstep(0.f, max(7.f, Ocean.x * (2.3f - 1.14f * Hard)), Low) * Boundary;
		float Gain = Ocean.x * Response.x * Run * (1.f + (0.42f - 0.19f * Hard) * Amplify);
		float Skew = 0.14f + Amplify * 0.27f;
		float Front = Waves.x + Skew * (Waves.x * Waves.x - 0.16f);
		Slope *= Gain * (1.f + Skew * 2.f * Waves.x);
		C.Swell = float3(Gain * Front, Slope.x, Slope.y);
		// A shallow train steepens into a short bore. Blend distance to the
		// beach with a *fixed* incident phase. Multiplying the absolute position
		// by a turning bank normal would tear the phase around a headland.
		float Bore = 0.f;
		float Roller = 0.f;
		if (Amplify * Run > 0.001f)
		{
			float2 Cross = float2(-Heading.y, Heading.x);
			float Kb = 6.283185307f / min(1260.f, max(610.f, Ocean.y * 0.212f));
			float2 SideA = Heading * 0.31f + Cross * 0.148f;
			float2 SideB = Heading * 0.44f - Cross * 0.233f;
			float Frequency = floor(208.f * Kb * (DWW_Period() / 6.283185307f) + 0.5f);
			float A = (dot(P, SideA) - 0.69f * Bed.y) * Kb - Clock * Frequency;
			float B = (dot(P, SideB) - 0.56f * Bed.y) * (Kb * 1.43f) - Clock * floor(Frequency * 1.37f + 0.5f);
			float FaceA = 0.73f * cos(A);
			float FaceB = 0.27f * cos(B);
			float H = 0.73f * sin(A) + 0.27f * sin(B);
			float2 Grad = ((SideA - N * 0.69f) * FaceA + (SideB - N * 0.56f) * (1.43f * FaceB)) * Kb;
			float Force = min(31.f, 0.456f * Ocean.x) * Amplify * Run * Response.x;
			float Raise = Force * (H + 0.43f * (H * H - 0.30f));
			Grad *= Force * (1.f + 0.86f * H);
			C.Swell += float3(Raise, Grad.x, Grad.y);
			// Only the climbing face rolls over. The falling face leaves a
			// diminishing film rather than constantly generating new foam.
			// The oblique second train reaches neighbouring stretches of the lip
			// in succession. Its compression gives the light a travelling maximum.
			Convergence = smoothstep(-0.56f, 0.84f, -3.16f * FaceB + 0.38f * sin(B) + 0.13f * sin(A));
			Bore = smoothstep(0.11f, 0.66f, H) * smoothstep(-0.09f, 0.51f, -FaceA - FaceB);
			Roller = smoothstep(0.19f, 0.85f, Front) * smoothstep(-0.01f, 0.033f, -dot(Slope, Heading));
		}
		float Crest = smoothstep(0.77f, 1.18f, Front);
		float Breaking = smoothstep(0.072f, 0.26f, length(Slope));
		float Contact = smoothstep(-1.5f, 5.f, Bed.x + C.Swell.x);
		float Collapse = 1.f - smoothstep(0.53f * Ocean.x, 2.15f * Ocean.x, Bed.x);
		float Lip = saturate(1.43f * Bore + 0.97f * Roller);
		float Inshore = saturate(Amplify * Run * Lip * Contact * Collapse * 1.32f);
		float Strength = smoothstep(0.5f, 13.f, Ocean.x);
		C.Breaker = saturate(max(Inshore, Crest * Breaking * 0.62f) * Response.x * Strength);
		C.Wash = Strength * Response.x * Amplify * Run;
		// Emission is driven by the impact itself, never by old foam, windy
		// open water or the full area covered by a positive swell displacement.
		C.Flash = C.Wash * (1.f - smoothstep(267.f, 359.f, Bed.y));
	}

	if (Ocean.w > 0.f)
	{
		float2 Breeze = float2(Wind.x, Wind.y);
		// Four immutable phase frames keep crests still when the local wind veers.
		// Only the spectral weights turn. Broad ocean groups retain their heading.
		float Chop = min(1.95f, length(Breeze));
		float2 D = Breeze / max(0.001f, Chop);
		// A single constant wind used to light up kilometre-long straight
		// crests. Three slower, oblique displacements turn the four phase
		// frames locally without scrolling the surface when the wind veers.
		float3 East = float3(0.f, 0.f, 0.f);
		float3 North = float3(0.f, 0.f, 0.f);
		if (Offshore.x > 0.f)
		{
			float3 Diagonal = DWW_Train(P, float2(0.00203f, 0.00207f), 88.f, Clock * 61.f + 1.2f);
			East = DWW_OffshoreShift(DWW_Train(P, float2(0.00167f, -0.00372f), 79.f, Clock * 97.f + 0.7f) + Diagonal, Offshore);
			North = DWW_OffshoreShift(DWW_Train(P, float2(0.00423f, 0.00111f), 76.f, 2.4f - Clock * 79.f) - Diagonal, Offshore);
		}
		float2 WindPoint = P + float2(East.x, North.x);
		float3 V = DWW_SeaTrain(WindPoint, float2(0.0219f, 0.0057f), saturate(D.x), Time, 0.45f);
		V += DWW_SeaTrain(WindPoint, float2(-0.0192f, -0.0071f), saturate(-D.x), Time, 2.1f);
		V += DWW_SeaTrain(WindPoint, float2(-0.0082f, 0.0238f), saturate(D.y), Time, 1.1f);
		V += DWW_SeaTrain(WindPoint, float2(0.0055f, -0.0188f), saturate(-D.y), Time, 3.4f);
		float2 Turn = float2(East.y, East.z) * V.y + float2(North.y, North.z) * V.z;
		V += float3(0.f, Turn.x, Turn.y);
		float WindPower = Chop * Ocean.w * C.WaveFactor;
		C.Swell += V * (WindPower * 1.38f);
		// The fine ripples answer first. Longer gravity waves carry their old
		// phase and slope through gusts, counter-wind and the subsequent lull.
		// Two oblique components per band break up straight, repeating ridges.
		float3 Sea = DWW_SeaTrain(WindPoint, float2(.00673f, -.00119f), Bands.x * 5.65f, Time, 4.33f);
		Sea += DWW_SeaTrain(WindPoint, float2(.00893f, .00377f), Bands.x * 2.74f, Time, 1.68f);
		Sea += DWW_SeaTrain(WindPoint, float2(-.00581f, .00183f), Bands.y * 5.85f, Time, 2.06f);
		Sea += DWW_SeaTrain(WindPoint, float2(-.00943f, -.00331f), Bands.y * 2.53f, Time, .42f);
		Sea += DWW_SeaTrain(WindPoint, float2(.00158f, .00627f), Bands.z * 5.77f, Time, 5.56f);
		Sea += DWW_SeaTrain(WindPoint, float2(-.00391f, .00865f), Bands.z * 2.64f, Time, 3.43f);
		Sea += DWW_SeaTrain(WindPoint, float2(-.00137f, -.00597f), Bands.w * 5.91f, Time, .89f);
		Sea += DWW_SeaTrain(WindPoint, float2(.00354f, -.00907f), Bands.w * 2.41f, Time, 2.71f);
		float2 Bend = float2(East.y, East.z) * Sea.y + float2(North.y, North.z) * Sea.z;
		Sea += float3(0.f, Bend.x, Bend.y);
		float Column = smoothstep(3.f, 105.f, Bed.x);
		C.Swell += Sea * (Ocean.w * C.WaveFactor * Column);
		C.Breeze = Breeze * (Ocean.w * C.WaveFactor);
		float Action = saturate(dot(Bands, Bands) * .45f);
		C.Detail *= lerp(1.f, .40f + .24f * Action + 1.32f * smoothstep(.10f, 1.49f, Chop), Ocean.w);
		float Cap = smoothstep(0.81f, 1.52f, WindPower) * smoothstep(0.71f, 1.08f, V.x);
		// No new torn whitecaps on the residual swell once the wind subsides.
		float Lip = smoothstep(3.1f, 10.6f, Sea.x) * smoothstep(.18f, 1.12f, V.x + .42f);
		float White = smoothstep(.84f, 1.75f, WindPower) * Lip * Column;
		C.Breaker = max(C.Breaker, max(.34f * Cap, .64f * White));
	}
	C.WaterDepth = Bed.x + C.Swell.x;
	if (C.Flash > 0.f)
	{
		float Contact = smoothstep(-1.f, 1.5f, C.WaterDepth);
		float Front = 1.f - smoothstep(1.22f, 5.52f, abs(C.WaterDepth - 4.45f));
		float Tip = 1.f - smoothstep(1.6f, 7.6f, abs(C.WaterDepth - 9.6f));
		float Impact = smoothstep(0.06f, 0.65f, C.Breaker);
		float Flow = dot(C.Drift, N);
		float Inrush = smoothstep(3.f, 36.f, -Flow);
		float Recede = smoothstep(9.f, 68.f, Flow);
		float Stress = max(Impact, max(Inrush, 0.67f * Recede));
		float Pulse = 0.24f + 0.76f * Convergence;
		float Thin = Front * (0.11f + Pulse * (0.29f + 0.86f * Stress));
		C.Flash *= Contact * saturate(max(Thin, Tip * Impact * Pulse));
	}
	C.Foam = saturate(C.Film + (1.f - C.Film) * C.Breaker);
	return C;
}

// Instantaneous analytic callers without a coast history still get the short waves.
DWW_COAST_FN FDWW_Coast DWW_CoastModel(float2 P, float Time, float2 Heading, float4 Ocean,
	float4 Bed, float4 Response, float4 Skin, float4 Wind)
{
	return DWW_CoastModel(P, Time, Heading, Ocean, Bed, Response, Skin, Wind, float4(0.f, 0.f, 0.f, 0.f));
}

DWW_COAST_FN float DWW_BayMask(float2 UV)
{
	return 1.f - smoothstep(0.34f, 0.49f, length(UV - float2(0.5f, 0.5f)));
}

// The previous front fades on the wet side only. Keep the same offshore
// cutoff after filtering the short-lived history, including at low resolution.
DWW_COAST_FN float DWW_LipMemory(float Flash, float Memory, float Depth, float Distance)
{
	float Wet = smoothstep(0.f, 2.f, Depth) * (1.f - smoothstep(9.f, 21.f, Depth));
	float Limit = 1.f - smoothstep(267.f, 359.f, Distance);
	return max(Flash, Memory * Wet * Limit * 0.63f);
}

DWW_COAST_FN float DWW_Activation(float Density, float Memory, float Breaking)
{
	return saturate(Density) * (1.f - (1.f - saturate(Memory)) * (1.f - saturate(Breaking)));
}

#endif
