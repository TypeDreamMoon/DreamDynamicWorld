// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterRipples.h"
#include "DreamWaterStats.h"
#include "DreamWaterLanding.h"
#include "DreamWaterWaveDomain.h"

FDreamWaterLongImpulse FDreamWaterLongImpulse::Split(float ImpactRadius)
{
	// At least 2.2 coarse cells across the radius of the long pressure lobe. Small drops send
	// almost all of their displacement into capillary ripples. A large hull primarily excites swell.
	const float R = FMath::Clamp(ImpactRadius, 11.25f, 192.f);
	const float LongRadius = FMath::Sqrt(R * R + 66.f * 66.f);
	return { LongRadius, .86f * FMath::Square(R / LongRadius) };
}

float FDreamWaterCrest::EjectionSpeed() const
{
	// The sheet rises out of the pressure ridge. Its apex and time aloft
	// are both bounded, even for unusually high relative speeds.
	const float LaunchFraction = bStroke ? .86f : (.398f - .061f * Stern);
	return FMath::Min3(Speed * LaunchFraction * (.88f + .22f * Seed),
		FMath::Sqrt(2.f * Gravity * Size * 0.90f), Gravity * 0.26f);
}

FVector2f FDreamWaterCrest::Centre() const
{
	// A bow wave carries entrained air outward. Water displaced by the
	// quarter first spills around the transom, then closes behind the hull.
	// Use the contact frame at emission, including when the vessel turns.
	const float Drift = 1.f - FMath::Exp(-1.74f * Age);
	const float Throw = FMath::Min(Speed * 0.27f, Size * 5.2f);
	const float Bow = Throw * Drift * (0.91f + 0.18f * Seed);
	const float Curl = FMath::SmoothStep(0.09f, 0.86f + 0.37f * Seed, Age);
	const float Eddy = FMath::Sin(5.9f * Age + 6.28f * Seed);
	const float Aft = FMath::Min(Speed * 0.056f, Size) * (0.7f * Drift - (1.42f + 0.59f * Seed) * Curl + 0.44f * Drift * Eddy);
	const float Along = (0.24f - 0.46f * Stern) * Drift * Throw;
	return Origin + Out * FMath::Lerp(Bow, Aft, Stern) + Forward * Along;
}

void FDreamWaterRipples::Shed(FVector2D Position, float Strength, const FDreamWaterContact& Contact)
{
	// A local Froude number is an artistic breaking criterion, not a
	// prediction of the vessel's hull speed. Use the immersed element size.
	if (!FMath::IsFinite(Contact.Gravity) || !FMath::IsFinite(Contact.Speed)
		|| Contact.Forward.ContainsNaN() || Contact.Foot.ContainsNaN()) { return; }
	const float G = FMath::Clamp(Contact.Gravity, 100.f, 5000.f);
	const float R = FMath::Clamp(Contact.Radius, Cell, 75.f);
	const float Fr = Contact.Speed / FMath::Sqrt(2.f * G * R);
	const float Break = Contact.bStroke ? FMath::SmoothStep(.27f, .86f, Fr) : FMath::SmoothStep(.32f, 1.24f, Fr);
	const float Gain = FMath::Min(1.f, FMath::Abs(Strength) / (Contact.bStroke ? 1.95f : 3.6f)) * Break * FMath::Abs(Contact.Side);
	if (Gain < 0.008f) { return; }
	const FVector2f F = Contact.Forward;
	const FVector2f N = FVector2f(-F.Y, F.X) * (Contact.Side < 0 ? -1.f : 1.f);
	const FVector2f Base = FVector2f(Position - Origin) + Contact.Foot;
	const FVector2f Anchor = Base + N * ((0.06f + 0.18f * Contact.Stern) * R);
	if (FMath::Max(FMath::Abs(Anchor.X), FMath::Abs(Anchor.Y)) >= Span * 0.47f) { return; }
	if (Crests.Num() == MaxCrests) { Crests.RemoveAt(0, 1, EAllowShrinking::No); }
	FDreamWaterCrest& Lobe = Crests.AddDefaulted_GetRef();
	Lobe.Origin = Anchor;
	Lobe.Forward = F;
	Lobe.Out = N;
	Lobe.Size = R;
	Lobe.Speed = Contact.Speed;
	Lobe.Stern = Contact.Stern;
	Lobe.Gravity = G;
	Lobe.bReturnSpray = Contact.bReturnSpray;
	Lobe.bStroke = Contact.bStroke;
	Lobe.Weight = Gain * FMath::Clamp(Contact.Spacing / (0.8f * R), 0.22f, 1.1f);
	// Advance only on emission. The same fan is drawn in both split views.
	Lobe.Seed = float((++Sequence * 2654435769u) >> 16) * (1.f / 65536.f);
	if (Contact.bStroke)
	{
		// The volume hidden by the entering limb is not a source of visible
		// froth. Start either fan on its rim, sharing one optical budget.
		Lobe.Origin = Base + N * (.62f * R);
		const float Share = .43f + .14f * Lobe.Seed;
		FDreamWaterCrest Other = Lobe;
		Lobe.Weight *= Share;
		Other.Origin = Base - N * (.62f * R);
		Other.Out = -N;
		Other.Weight *= 1.f - Share;
		Other.Seed = float((++Sequence * 2654435769u) >> 16) * (1.f / 65536.f);
		if (Crests.Num() == MaxCrests) { Crests.RemoveAt(0, 1, EAllowShrinking::No); }
		Crests.Add(Other);
	}
}

void FDreamWaterRipples::WriteCrests(TArray<FFloat16Color>& Out) const
{
	// Short films ride the shoulders. Their swept ellipses widen and tear
	// apart. They contribute only to A, never to height or the physics query.
	for (const FDreamWaterCrest& Lobe : Crests)
	{
		const float A = Lobe.Age;
		const float End = Lobe.Lifetime();
		const float Weight = Lobe.Weight * (0.79f - 0.13f * Lobe.Stern)
			* (1.f - FMath::SmoothStep(0.11f, End, A)) / (1.f + 0.46f * A);
		if (Weight < 0.001f) { continue; }
		const FVector2f P = Lobe.Centre() * (1.f / Cell) + FVector2f((Side - 1) * 0.5f);
		const float Long = FMath::Max(1.5f, Lobe.Size * (0.84f + 0.45f * A) / Cell);
		const float Short = FMath::Max(0.98f, Lobe.Size * (0.47f + 0.39f * A + 0.18f * Lobe.Stern) / Cell);
		const float Reach = Long * 2.f;
		const int32 X0 = FMath::Max(1, FMath::CeilToInt(P.X - Reach));
		const int32 X1 = FMath::Min(Side - 2, FMath::FloorToInt(P.X + Reach));
		const int32 Y0 = FMath::Max(1, FMath::CeilToInt(P.Y - Reach));
		const int32 Y1 = FMath::Min(Side - 2, FMath::FloorToInt(P.Y + Reach));
		const float Open = (0.52f - 0.76f * Lobe.Stern) * FMath::Min(1.f, A * 6.f);
		const FVector2f Axis = (Lobe.Forward - Open * Lobe.Out).GetSafeNormal();
		const FVector2f Along = Axis / Long;
		const FVector2f Across = FVector2f(-Axis.Y, Axis.X) / Short;
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				const FVector2f Delta = FVector2f(float(X), float(Y)) - P;
				const float D = FMath::Square(Delta | Along) + FMath::Square(Delta | Across);
				if (D >= 4.f) { continue; }
				const float Film = Weight * FMath::Exp(-1.19f * D) * (1.f - FMath::SmoothStep(2.25f, 4.f, D));
				FFloat16& Alpha = Out[Y * Side + X].A;
				const float Old = Alpha.GetFloat();
				Alpha = FFloat16(Old + (1.f - Old) * Film * BorderWeight(X, Y));
			}
		}
	}
}

void FDreamWaterRipples::Centre(FVector2D Position, bool bTravelling)
{
	const FVector2D Offset = Position - Origin;
	const bool bLive = Active();
	const double Distance = Offset.GetAbsMax();
	if (bLive && Distance < (bLongWave ? Span : Span * .30))
	{
		return;
	}
	if (!bLive || Distance >= PatchSpan() - Pitch())
	{
		Domain.Reset();
		Height.SetNumUninitialized(Side * Side);
		Previous.SetNumUninitialized(Side * Side);
		Crests.Reset();
		Sequence = 0;
		Aeration.Reset();
		Aeration.AddZeroed(Side * Side);
		FMemory::Memzero(Height.GetData(), Height.Num() * sizeof(float));
		FMemory::Memzero(Previous.GetData(), Previous.Num() * sizeof(float));
		Origin = Position;
		Remainder = 0.0;
		return;
	}
	// Shift by integral texels so that walking through the patch never resamples an old wave.
	FIntPoint Shift(FMath::RoundToInt(Offset.X / Pitch()), FMath::RoundToInt(Offset.Y / Pitch()));
	if (bLongWave)
	{
		// A fifth site can still share the older patch's interior. Move the least
		// number of whole cells that keeps both sources at least 12 m from its rim.
		constexpr int32 Inside = Side / 4;
		Shift.X -= FMath::Clamp(Shift.X, -Inside, Inside);
		Shift.Y -= FMath::Clamp(Shift.Y, -Inside, Inside);
		if (Shift == FIntPoint::ZeroValue) { return; }
	}
	else if (bTravelling)
	{
		// A bow crossing the follow threshold used to evict 3.6 m of live
		// stern wake in one frame. Keep the boat inside the safe part of the
		// patch, sliding only the excess on each axis. Isolated hits can
		// still centre their expanding rings around the new point.
		constexpr int32 Inside = Side * 3 / 10 - 1;
		Shift.X -= FMath::Clamp(Shift.X, -Inside, Inside);
		Shift.Y -= FMath::Clamp(Shift.Y, -Inside, Inside);
	}
	TArray<float> New;
	auto Move = [Shift, &New](TArray<float>& Data)
	{
		New.SetNumUninitialized(Side * Side);
		FMemory::Memzero(New.GetData(), Side * Side * sizeof(float));
		const int32 X0 = FMath::Max(1, 1 - Shift.X);
		const int32 X1 = FMath::Min(Side - 1, Side - 1 - Shift.X);
		if (X1 > X0)
		{
			for (int32 Y = FMath::Max(1, 1 - Shift.Y); Y < FMath::Min(Side - 1, Side - 1 - Shift.Y); ++Y)
			{
				FMemory::Memcpy(&New[Y * Side + X0], &Data[(Y + Shift.Y) * Side + X0 + Shift.X], (X1 - X0) * sizeof(float));
			}
		}
		Swap(New, Data);
	};
	Move(Height);
	Move(Previous);
	Move(Aeration);
	for (FDreamWaterCrest& Lobe : Crests)
	{
		Lobe.Origin -= FVector2f(Shift.X * Pitch(), Shift.Y * Pitch());
	}
	Origin += FVector2D(Shift.X * Pitch(), Shift.Y * Pitch());
}

void FDreamWaterRipples::Impulse(FVector2D Position, float Radius, float Strength, const FDreamWaterContact& Contact,
	const FDreamWaterLongImpulse& Low, const ADreamWaterSurface* Surface)
{
	if (Position.ContainsNaN() || !FMath::IsFinite(Radius) || !FMath::IsFinite(Strength) || Radius <= 0.0f || Strength == 0.0f)
	{
		return;
	}
	Centre(Position, Contact.Radius > 0.f || !Crests.IsEmpty());
	Idle = 0.0f;
	if (Surface)
	{
		if (!Domain) { Domain = MakeShared<FDreamWaterWaveDomain>(); }
		Domain->Update(*Surface, Origin, Pitch(), 0.f);
	}
	const FVector2D P = (Position - Origin) / Pitch() + FVector2D(0.5 * (Side - 1));
	const float R = FMath::Clamp(Radius, 1.5f * Pitch(), 0.16f * PatchSpan()) / Pitch();
	const float Broad = Low.Radius / Pitch();
	const float Amount = FMath::Clamp(Strength, -16.0f, 16.0f);
	// The first impact falls between four texels. Round the ends of the
	// footprint, never its centre. Taper the slower air tail to zero radially.
	const double Reach = FMath::Max(R, Broad) * 2.25;
	const bool bHull = Contact.Radius > 0.f;
	if (bHull) { Shed(Position, Amount, Contact); }
	// The four pontoon impulses on a moving hull overlap repeatedly.
	// Most of their energy belongs to displacement, not entrained air.
	const float AirShare = Contact.bStroke ? .68f : bHull ? (0.027f + 0.077f * Contact.Stern) * FMath::SmoothStep(40.f, 225.f, Contact.Speed)
		* FMath::Clamp(Contact.Spacing / R / Cell, 0.22f, 1.f) : 1.f;
	const int32 X0 = FMath::Max(1, FMath::CeilToInt32(P.X - Reach));
	const int32 Y0 = FMath::Max(1, FMath::CeilToInt32(P.Y - Reach));
	const int32 X1 = FMath::Min(Side - 2, FMath::FloorToInt32(P.X + Reach));
	const int32 Y1 = FMath::Min(Side - 2, FMath::FloorToInt32(P.Y + Reach));
	const bool bTrace = Domain && Domain->HasBarrier(X0, Y0, X1, Y1);
	for (int32 Y = Y0; Y <= Y1; ++Y)
	{
		for (int32 X = X0; X <= X1; ++X)
		{
			const float D2 = 3.0f * float(FVector2D::DistSquared(P, FVector2D(X, Y)));
			const float S = D2 / (R * R);
			const float Coarse = Broad > 0.f ? D2 / (Broad * Broad) : 15.f;
			if ((S >= 15.f && Coarse >= 15.f) || (bTrace && !Domain->Connected(P, X, Y))) { continue; }
			const float Window = 1.f - FMath::SmoothStep(9.f, 15.f, S);
			float Lift = Amount * (S - 1.0f) * FMath::Exp(-S) * Window;
			if (Coarse < 15.f)
			{
				Lift -= Amount * Low.Share * (Coarse - 1.f) * FMath::Exp(-Coarse)
					* (1.f - FMath::SmoothStep(9.f, 15.f, Coarse));
			}
			const int32 I = Y * Side + X;
			Height[I] = FMath::Clamp(Height[I] + Lift, -25.f, 25.f);
			Previous[I] = FMath::Clamp(Previous[I] + .78f * Lift, -25.f, 25.f);
			if (bLongWave) { continue; }
			// Tiny bubbles trail the disturbance and decay much more slowly than the wave slope.
			const float Burst = FMath::Min(0.93f, 0.24f * FMath::Abs(Amount)) * FMath::Exp((bHull ? -0.85f : -0.42f) * S) * Window * AirShare;
			Aeration[I] += (1.f - Aeration[I]) * Burst;
		}
	}
}

int32 FDreamWaterRipples::ConsumeSteps(float DeltaSeconds, double& InOutRemainder)
{
	if (!FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.f || DeltaSeconds > .5f) { return 0; }
	// A float 1/50 frame just misses every 45th tick. Recover the exact period
	// only if it round-trips bit-for-bit. Keep measured frame times otherwise.
	const double Period = 1. / FMath::RoundToDouble(1. / double(DeltaSeconds));
	InOutRemainder += float(Period) == DeltaSeconds ? Period : double(DeltaSeconds);
	// Allow one microsecond for mixed float deltas. Carry any advance as
	// negative debt so it cannot add a microsecond on each frame.
	const int32 Count = FMath::Max(0, FMath::FloorToInt32((InOutRemainder + 1.e-6) / ClockStep));
	InOutRemainder -= Count * ClockStep;
	return Count;
}

bool FDreamWaterRipples::Advance(float DeltaSeconds, FVector2D Current, const ADreamWaterSurface* Surface)
{
	CSV_SCOPED_TIMING_STAT(DreamWater, RippleSolve);
	if (!Active() || !FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.0f)
	{
		return false;
	}
	Idle += DeltaSeconds;
	if (!Active() || DeltaSeconds > 0.5f)
	{
		Idle = Lifetime;
		return true;
	}
	if (Surface)
	{
		if (!Domain) { Domain = MakeShared<FDreamWaterWaveDomain>(); }
		Domain->Update(*Surface, Origin, Pitch(), DeltaSeconds);
	}
	else if (!Current.ContainsNaN())
	{
		Domain.Reset();
		Origin += Current * DeltaSeconds;
	}
	// Ballistic spray is evaluated each render frame. Quantising its age
	// to the height solver's 45 Hz makes fast beads freeze and then jump.
	for (FDreamWaterCrest& Lobe : Crests) { Lobe.Age += DeltaSeconds; }
	Crests.RemoveAll([](const FDreamWaterCrest& Lobe) { return Lobe.Age >= Lobe.Lifetime(); });
	const float OldRemaining = FMath::Min(1.5f, Lifetime - Idle + DeltaSeconds + float(Remainder));
	const int32 Steps = ConsumeSteps(DeltaSeconds, Remainder);
	constexpr float C = Step * Speed / Cell;
	static_assert(C * C <= 0.5f);
	constexpr int32 Rim = 13;
	bool bChanged = false;
	for (int32 Tick = 0; Tick < Steps; ++Tick)
	{
		if (Domain)
		{
			Domain->Advance(Height, Previous, Aeration, bLongWave);
			bChanged = true;
			continue;
		}
		// Spread entrained air independently of the wave height and velocity.
		// Save the old north row and west neighbour to make the stencil symmetric
		// without a second grid or any allocation in the stepping loop.
		float Above[Side] = {};
		for (int32 Y = 1; Y < Side - 1; ++Y)
		{
			float Left = 0.f;
			const int32 AY = FMath::Min(Y, Side - 1 - Y);
			for (int32 X = 1; X < Side - 1; ++X)
			{
				const int32 I = Y * Side + X;
				const float H = Height[I];
				const float Laplace = Height[I - 1] + Height[I + 1] + Height[I - Side] + Height[I + Side] - 4.f * H;
				const float Edge = FMath::Max(0.f, 1.f - float(FMath::Min3(AY, X, Side - 1 - X)) / Rim);
				const float Brake = Edge * Edge;
				const float Air = Aeration[I];
				const float Surround = Left + Aeration[I + 1] + Above[X] + Aeration[I + Side];
				Left = Above[X] = Air;
				// Cell = 7.5 cm, 45 steps/s. A diffusion coefficient of ~0.005 m2/s
				// broadens each trail by roughly 10 cm RMS per axis in its first second.
				const float Mixed = Air * 0.92f + Surround * 0.02f;
				Aeration[I] = Mixed * (0.988f - Brake * 0.37f);
				const float Velocity = (H - Previous[I]) * (0.976f - 0.34f * Brake);
				Previous[I] = FMath::Clamp((H + Velocity + C * C * Laplace) * (0.9996f - 0.072f * Brake), -25.f, 25.f);
			}
		}
		Swap(Height, Previous);
		bChanged = true;
	}
	if (Domain && bChanged && Idle > Lifetime - 1.5f)
	{
		// Attenuate the actual state, not just the uploaded pixels. Resuming a
		// nearly expired wake must not bring the old displacement back to full size.
		const float Remaining = FMath::Max(0.f, Lifetime - Idle + float(Remainder));
		if (Remaining < OldRemaining)
		{
			const float Scale = FMath::Square(Remaining / OldRemaining);
			for (int32 I = 0; I < Height.Num(); ++I)
			{
				Height[I] *= Scale;
				Previous[I] *= Scale;
				Aeration[I] *= Scale;
			}
		}
	}
	DreamWater::Landing::Deposit(*this, DeltaSeconds);
	return bChanged;
}

FVector3f FDreamWaterRipples::Read(int32 X, int32 Y) const
{
	if (X < 1 || X >= Side - 1 || Y < 1 || Y >= Side - 1)
	{
		return FVector3f::ZeroVector;
	}
	const int32 I = Y * Side + X;
	if (Domain) { return Domain->Read(Height, I, Pitch()); }
	return FVector3f(Height[I], (Height[I + 1] - Height[I - 1]) / (2.f * Pitch()), (Height[I + Side] - Height[I - Side]) / (2.f * Pitch()));
}

FVector3f FDreamWaterRipples::Sample(FVector2D Position) const
{
	if (!Active() || Position.ContainsNaN())
	{
		return FVector3f::ZeroVector;
	}
	const FVector2D P = (Position - Origin) / Pitch() + FVector2D(0.5 * (Side - 1));
	if (P.X < 0 || P.X >= Side - 1 || P.Y < 0 || P.Y >= Side - 1)
	{
		return FVector3f::ZeroVector;
	}
	const int32 X = int32(P.X);
	const int32 Y = int32(P.Y);
	FVector2f F(float(P.X - X), float(P.Y - Y));
	if (Domain) { F = Domain->Filter(Y * Side + X, F); }
	return FMath::Lerp(FMath::Lerp(Read(X, Y), Read(X + 1, Y), F.X),
		FMath::Lerp(Read(X, Y + 1), Read(X + 1, Y + 1), F.X), F.Y);
}

void FDreamWaterRipples::Encode(TArray<FFloat16Color>& Out) const
{
	CSV_SCOPED_TIMING_STAT(DreamWater, RippleEncode);
	if (!Active()) { Out.Reset(); return; }
	Out.SetNumUninitialized(Side * Side);
	for (int32 Y = 0; Y < Side; ++Y)
	{
		for (int32 X = 0; X < Side; ++X)
		{
			const FVector3f V = Read(X, Y);
			// The slope already lives in G/B. A steep, smooth wave is still clear water.
			// The outer strip absorbs outgoing waves. Ease the two air
			// contributions there too, before they run out of texels.
			Out[Y * Side + X] = FFloat16Color(FLinearColor(V.X, V.Y, V.Z, Aeration[Y * Side + X] * BorderWeight(X, Y)));
		}
	}
	WriteCrests(Out);
}

bool FDreamWaterAtlas::Active() const
{
	for (const FDreamWaterRipples& Tile : Tiles)
	{
		if (Tile.Active()) { return true; }
	}
	return false;
}

void FDreamWaterAtlas::Impulse(FVector2D Position, float Radius, float Strength, const FDreamWaterContact& Contact,
	const FDreamWaterLongImpulse& Low, const ADreamWaterSurface* Surface)
{
	// Reuse a nearby field, then an empty one. When busy retire the least recently excited patch.
	// Keep the camera out of this decision so that split screens and scene captures agree.
	int32 Best = INDEX_NONE, Oldest = 0, Empty = INDEX_NONE;
	double Distance = (bLongWave ? 1.0 : .43) * FDreamWaterRipples::Span;
	for (int32 I = 0; I < Count; ++I)
	{
		const FDreamWaterRipples& Tile = Tiles[I];
		if (Tile.Active())
		{
			const FVector2D D = Position - Tile.Origin;
			const double Range = FMath::Max(FMath::Abs(D.X), FMath::Abs(D.Y));
			if (Range < Distance) { Distance = Range; Best = I; }
			if (Tile.Idle > Tiles[Oldest].Idle) { Oldest = I; }
		}
		else if (Empty == INDEX_NONE) { Empty = I; }
	}
	if (Best == INDEX_NONE)
	{
		Best = Empty != INDEX_NONE ? Empty : Oldest;
		// Keep the overlap only when the old and new centres can both fit in
		// the coarse interior. A fully disjoint impact still retires one slot.
		if (!bLongWave || !Surface || (Position - Tiles[Best].Origin).GetAbsMax() >= 2. * FDreamWaterRipples::Span)
		{
			Tiles[Best].Idle = FDreamWaterRipples::Lifetime;
		}
	}
	Tiles[Best].bLongWave = bLongWave;
	Tiles[Best].Impulse(Position, Radius, Strength, Contact, Low, Surface);
	DirtyMask |= 1 << Best;
}

void FDreamWaterAtlas::VisitSpray(int32 Limit, TFunctionRef<bool(const FDreamWaterRipples&, const FDreamWaterCrest&)> Emit) const
{
	// All eyes share this order. Under load every occupied tile gets a
	// turn before the next pass. A single boat can use the full budget.
	int32 Cursor[Count] = {};
	for (int32 I = 0; I < Count; ++I)
	{
		if (Tiles[I].Active()) { Cursor[I] = Tiles[I].GetCrests().Num(); }
	}
	while (Limit > 0)
	{
		const int32 Before = Limit;
		for (int32 I = 0; I < Count && Limit > 0; ++I)
		{
			const FDreamWaterRipples& Tile = Tiles[I];
			while (Cursor[I] > 0)
			{
				const FDreamWaterCrest& Crest = Tile.GetCrests()[--Cursor[I]];
				const float Launch = Crest.EjectionSpeed();
				// The last drop is released 46 ms late at up to 1.54 times the sheet speed.
				const bool bEntrained = Crest.bReturnSpray && Crest.Weight > .025f && Crest.Age < 1.05f;
				if (!bEntrained && (Launch < 36.f || Crest.Age * Crest.Gravity > 3.1f * Launch + 0.046f * Crest.Gravity)) { continue; }
				if (Emit(Tile, Crest))
				{
					--Limit;
					break;
				}
			}
		}
		if (Before == Limit) { break; }
	}
}

FVector3f FDreamWaterAtlas::Sample(FVector2D Position) const
{
	FVector3f H = FVector3f::ZeroVector;
	for (const FDreamWaterRipples& Tile : Tiles)
	{
		H += Tile.Sample(Position);
	}
	const float Limit = bLongWave ? 18.f : 25.f;
	H.X = FMath::Clamp(H.X, -Limit, Limit);
	return H;
}
