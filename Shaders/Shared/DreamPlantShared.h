// Copyright DreamMoon. All Rights Reserved.
//
// The reference step and the compute pass use the same spring, pressure and contact maths.
// Angles are two horizontal components in radians. Height and distance are in cm.

#ifndef DREAM_PLANT_SHARED
#define DREAM_PLANT_SHARED

#ifndef DPL_FN
#define DPL_FN
#endif

DPL_FN float2 DPL_Direction(float2 V, float2 Fallback)
{
	float Len = length(V);
	return Len > 0.00001f ? V / max(Len, 0.00001f) : Fallback;
}

DPL_FN float2 DPL_Limit(float2 V, float Radius)
{
	return V * min(1.0f, Radius / max(length(V), 0.00001f));
}

// One capsule projected separately onto the low and tall canopy. A segment can be vertical
// (the standing body) or nearly horizontal (a shin or a branch brushing plants in passing).
// A = start + radius, B = end + pressure. Coordinates relative to the centre of the field.
DPL_FN float3 DPL_Hit(float3 Point, float4 A, float4 B, float2 Travel, float Expansion, float Low)
{
	float3 From = float3(A.x, A.y, A.z);
	float3 Axis = float3(B.x, B.y, B.z) - From;
	float Along = saturate(dot(Point - From, Axis) / max(dot(Axis, Axis), 0.001f));
	float3 D = Point - (From + Along * Axis);
	float Strength = B.w * (1.0f - smoothstep(0.26f, 1.0f, length(D) / max(A.w + Expansion, 1.0f)));
	float2 Forward = DPL_Direction(Travel, float2(0.0f, 0.0f));
	float2 Radial = DPL_Direction(float2(D.x, D.y) + Forward * lerp(5.0f, 18.0f, Low), float2(0.0f, 1.0f));
	float2 Desired = DPL_Direction(Radial + Forward * (0.82f * Low), Radial);
	return float3(Desired.x, Desired.y, Strength);
}

// The memory is kept in 32-bit floats. A light touch cannot replace a deep print,
// nor can walking straight back pull a flattened blade instantly past vertical.
DPL_FN float2 DPL_Press(float2 Last, float3 Hit, float Keep)
{
	float2 Lay = Last * Keep;
	if (Hit.z <= 0.0f)
	{
		return dot(Lay, Lay) < 0.00000001f ? float2(0.0f, 0.0f) : Lay;
	}
	float2 Desired = float2(Hit.x, Hit.y);
	float2 Old = DPL_Direction(Lay, Desired);
	float Amount = length(Lay);
	float Lock = smoothstep(0.36f, 0.82f, Amount) * saturate(-dot(Old, Desired));
	float2 Aim = DPL_Direction(lerp(Desired, Old, Lock) + Old * 0.18f, Old);
	float Weight = saturate(Hit.z / max(Amount, 0.001f));
	return DPL_Direction(lerp(Old, Aim, Weight), Old) * max(Amount, Hit.z);
}

// Exact solution of the damped oscillator for a constant target over this frame.
// The four matrix coefficients are evaluated once per class on the game thread.
DPL_FN float4 DPL_Step(float4 State, float2 Target, float4 Coeff)
{
	float2 Delta = float2(State.x, State.y) - Target;
	float2 Speed = float2(State.z, State.w);
	float2 Pose = Target + Delta * Coeff.x + Speed * Coeff.y;
	float2 Rate = Delta * Coeff.z + Speed * Coeff.w;
	// At the stop, shed just the outward component. Clamping the angle alone stores
	// energy for an extra bounce when a long press ends.
	if (dot(Pose, Pose) > 1.52f * 1.52f)
	{
		float2 Axis = DPL_Direction(Pose, float2(0.0f, 1.0f));
		Rate = Rate - Axis * max(dot(Rate, Axis), 0.0f);
		Pose = Axis * 1.52f;
	}
	return float4(Pose.x, Pose.y, Rate.x, Rate.y);
}

DPL_FN float2 DPL_Target(float2 Wind, float2 Push, float Low)
{
	float Shelter = 1.0f - lerp(0.88f, 0.94f, Low) * saturate(length(Push));
	return DPL_Limit(Wind * (Shelter * lerp(0.81f, 1.0f, Low)) + Push * lerp(1.11f, 1.38f, Low), 1.52f);
}

#endif
