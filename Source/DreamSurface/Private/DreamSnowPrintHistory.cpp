// Copyright DreamMoon. All Rights Reserved.

#include "DreamSnowPrintHistory.h"
#include "DreamSurfaceSettings.h"
#include "DreamSurfaceSubsystem.h"

namespace DreamSurface::SnowPrints
{
	// Cells only address records. Distinct contacts in the same cell can be on different sides of a roof.
	constexpr double CellSize = 320.0;
	constexpr float MinPress = 1.0f / 512.0f;
	constexpr int32 NumLevels = 6; // 1, 2, 4, 8, 16, 32 bins per side

	/** Equal graphics inputs have exactly the same support. Only the deepest of these is needed for max(). */
	struct FShape
	{
		FVector2f Offset;
		FVector2f Sole;
		float Radius;

		bool operator==(const FShape& Other) const
		{
			return Offset == Other.Offset && Sole == Other.Sole && Radius == Other.Radius;
		}

		friend uint32 GetTypeHash(const FShape& Shape)
		{
			return HashCombine(HashCombine(GetTypeHash(Shape.Offset), GetTypeHash(Shape.Sole)), GetTypeHash(Shape.Radius));
		}
	};

	FInt64Point Cell(double X, double Y)
	{
		// A custom radius can exceed the entire world. Saturate the lookup range before integer conversion.
		constexpr double Bound = 1.0e16;
		return FInt64Point(FMath::FloorToInt64(FMath::Clamp(X, -Bound, Bound) / CellSize),
			FMath::FloorToInt64(FMath::Clamp(Y, -Bound, Bound) / CellSize));
	}

	// The ground starts its rolling integral with no snow. After a full window of steps that
	// cannot put snow on bare ground, the old print has lost its support even in dry cold.
	// Count completed steps as they go by, before a later snowfall can cover the site again.
	bool DepositsSnow(const FDreamSurfaceDrive& Drive, const FDreamSurfaceRates& Rates, double Step)
	{
		return Drive.Snow > 0.0f
			&& UDreamSurfaceSubsystem::Step(FDreamSurfaceState(), Drive, Rates, float(Step / 3600.0)).Snow > 0.0f;
	}

	// Count the dry part of a new contact's history while the corresponding weather is still known.
	// Do not infer weather before the clock's epoch or across a date gap.
	int32 DryStepsBefore(int64 StepIndex, int64 FirstKnownStep, double Step, const FDreamSurfaceRates& Rates,
		TFunctionRef<FDreamSurfaceDrive(int64)> GetDrive)
	{
		int32 Count = 0;
		for (int64 Earlier = StepIndex - 1; Earlier >= FirstKnownStep && Earlier >= 0; --Earlier)
		{
			if (DepositsSnow(GetDrive(Earlier), Rates, Step))
			{
				break;
			}
			++Count;
		}
		return Count;
	}

	bool HasSnowInWindow(int32& DrySteps, bool bDeposits, int32 Memory)
	{
		DrySteps = bDeposits ? 0 : FMath::Max(0, DrySteps) + 1;
		return DrySteps < Memory;
	}

	double Reach(float Radius, const FVector2f& Sole)
	{
		return double(Radius) * (Sole.IsZero() ? 1.0 : 2.0);
	}
}

void FDreamSnowPrintHistory::Clear()
{
	ResetWeather();
	Prints.Empty();
	Cells.Empty();
	Oldest = Newest = INDEX_NONE;
	MaxReach = 0.0;
}

void FDreamSnowPrintHistory::ShiftSnowPrints(const FVector& Delta)
{
	using namespace DreamSurface::SnowPrints;
	if (Delta.ContainsNaN() || Delta.IsZero())
	{
		return;
	}
	for (FObservation& O : Observed)
	{
		ShiftWater(O.Water, Delta);
	}
	Cells.Reset();
	MaxReach = 0.0;
	for (int32 Index = Oldest; Index != INDEX_NONE; Index = Prints[Index].Newer)
	{
		FPrint& P = Prints[Index];
		P.Location += Delta;
		P.CellIndex = Cells.FindOrAdd(Cell(P.Location.X, P.Location.Y)).Add(Index);
		MaxReach = FMath::Max(MaxReach, Reach(P.Radius, P.Sole));
	}
}

void FDreamSnowPrintHistory::AdvanceTo(double WorldSeconds, int32 Budget)
{
	Limit = FMath::Clamp(Budget, 0, 1048576);
	if (WorldSeconds < Now || (Limit == 0 && Num() != 0))
	{
		// A clock rewind invalidates the old timeline just as it invalidates the previous GPU map.
		Clear();
	}
	Now = WorldSeconds;
	while (Num() > Limit)
	{
		Remove(Oldest);
	}
}

void FDreamSnowPrintHistory::Remove(int32 Index)
{
	using namespace DreamSurface::SnowPrints;
	const FPrint& P = Prints[Index];
	if (NextToSettle == Index)
	{
		NextToSettle = P.Newer;
	}
	if (P.Older != INDEX_NONE)
	{
		Prints[P.Older].Newer = P.Newer;
	}
	else
	{
		Oldest = P.Newer;
	}
	if (P.Newer != INDEX_NONE)
	{
		Prints[P.Newer].Older = P.Older;
	}
	else
	{
		Newest = P.Older;
	}
	const FInt64Point Key = Cell(P.Location.X, P.Location.Y);
	TArray<int32>& InCell = Cells.FindChecked(Key);
	InCell.RemoveAtSwap(P.CellIndex, EAllowShrinking::No);
	if (InCell.IsValidIndex(P.CellIndex))
	{
		Prints[InCell[P.CellIndex]].CellIndex = P.CellIndex;
	}
	if (InCell.IsEmpty())
	{
		Cells.Remove(Key);
	}
	Prints.RemoveAt(Index);
}

bool FDreamSnowPrintHistory::Remember(const FVector& Location, float Radius, float Strength, const FVector2f& Sole, float Snow)
{
	using namespace DreamSurface::SnowPrints;
	if (!Limit || Location.ContainsNaN() || Sole.ContainsNaN() || !FMath::IsFinite(Radius) || !FMath::IsFinite(Strength)
		|| !FMath::IsFinite(Snow) || Strength < MinPress || Snow <= 0.0f)
	{
		return false;
	}
	if (Num() == Limit)
	{
		Remove(Oldest);
	}
	Radius = FMath::Max(1.0f, Radius);
	TArray<int32>& InCell = Cells.FindOrAdd(Cell(Location.X, Location.Y));
	const float Pressure = FMath::Min(1.0f, Strength);
	const int32 Index = Prints.Add(FPrint{ Location, Now, InCell.Num(), Sole, Radius, Pressure,
		FMath::Min(1.0f, Snow), Newest, INDEX_NONE, INDEX_NONE, Pressure, Now });
	if (Newest != INDEX_NONE)
	{
		Prints[Newest].Newer = Index;
	}
	else
	{
		Oldest = Index;
	}
	Newest = Index;
	InCell.Add(Index);
	MaxReach = FMath::Max(MaxReach, Reach(Radius, Sole));
	return true;
}

void FDreamSnowPrintHistory::ResetWeather()
{
	Observed.Empty();
	NextToSettle = INDEX_NONE;
	ObservedStep = 0.0;
}

void FDreamSnowPrintHistory::ShiftWater(TArray<FVector4f>& Water, const FVector& Delta)
{
	// Each body stores its centre in A.xy, its surface height in B.z. Orientation and extents do not move.
	for (int32 I = 0; I + 1 < Water.Num(); I += 2)
	{
		Water[I].X = float(double(Water[I].X) + Delta.X);
		Water[I].Y = float(double(Water[I].Y) + Delta.Y);
		Water[I + 1].Z = float(double(Water[I + 1].Z) + Delta.Z);
	}
}

bool FDreamSnowPrintHistory::Settle(FPrint& P, const FObservation& O, int32 Memory, TFunctionRef<FDreamSurfaceDrive()> Sample) const
{
	if (P.SettledAt >= O.End || O.End <= O.Begin)
	{
		return true;
	}
	const UDreamSurfaceSettings* S = UDreamSurfaceSettings::Get();
	// A newly queued foot can precede the first draw of this same step. Its first partial
	// replay already covered the time since contact. Only skip unobserved time before the step.
	const double Begin = P.SettledAt >= O.Time ? P.SettledAt : O.Begin;
	const double Hours = (O.End - Begin) / 3600.0;
	// Even on a date jump settling follows the clock, but weather overrides are only valid while observed.
	const double Fade = (O.End - P.SettledAt) / (3600.0 * FMath::Max(0.01f, S->PrintFadeHours));
	if (!S->bKeepSnowPrintsUntilThaw && (Now - P.SettledAt) / (3600.0 * FMath::Max(0.01f, S->PrintFadeHours))
		> FMath::Loge(double(P.Strength) / DreamSurface::SnowPrints::MinPress))
	{
		P.Strength = 0.0f;
		return false;
	}
	const FDreamSurfaceDrive Drive = Sample();
	if (P.SettledAt < O.Time)
	{
		// A gap between observations says nothing about precipitation during the gap.
		P.DrySteps = 0;
	}
	if (O.bComplete && !DreamSurface::SnowPrints::HasSnowInWindow(P.DrySteps,
		DreamSurface::SnowPrints::DepositsSnow(Drive, S->Rates, ObservedStep), Memory))
	{
		P.Snow = 0.0f;
		return false;
	}
	FDreamSurfaceState Cover;
	Cover.Snow = P.Snow;
	P.Snow = UDreamSurfaceSubsystem::Step(Cover, Drive, S->Rates, float(Hours)).Snow;
	if (!S->bKeepSnowPrintsUntilThaw)
	{
		const double Loss = Fade + Hours * (Drive.Snow / FMath::Max(0.01f, S->PrintFillHours)
			+ Drive.Wind / FMath::Max(0.01f, S->PrintWindHours));
		P.Strength *= float(FMath::Exp(-Loss));
	}
	P.SettledAt = O.End;
	return P.Snow > 0.0f && P.Strength >= DreamSurface::SnowPrints::MinPress;
}

void FDreamSnowPrintHistory::UpdateWeather(const UDreamSurfaceSubsystem& Surface)
{
	if (!Num())
	{
		if (!Observed.IsEmpty())
		{
			ResetWeather();
		}
		return;
	}
	const double Step = UDreamSurfaceSubsystem::StepSeconds();
	const int64 Current = FMath::FloorToInt64(Now / Step);
	const int32 Memory = UDreamSurfaceSubsystem::MemorySteps();
	const double Time = double(Current) * Step;
	const double WindowStart = double(Current - Memory) * Step;
	if (Step != ObservedStep)
	{
		if (ObservedStep > 0.0)
		{
			for (FPrint& P : Prints)
			{
				P.DrySteps = 0;
			}
		}
		ResetWeather();
		ObservedStep = Step;
	}

	// Store the same first global sample and water heights as the rolling surface integral. Do not
	// stretch a spell of forced warm weather over an unobserved interval when the calendar jumps.
	if (Observed.IsEmpty() || Observed.Last().Time < Time)
	{
		const bool bAdjacent = !Observed.IsEmpty() && Observed.Last().Time == double(Current - 1) * Step;
		if (bAdjacent)
		{
			FObservation& Completed = Observed.Last();
			Completed.End = Time;
			Completed.bComplete = true;

			// A foot can land halfway through a dry spell and leave the map immediately. Settle its
			// first step while the preceding window is still available. Only the unprocessed end of
			// the insertion list is new. Later sweeps and strip replays skip this settled interval.
			struct FFirstStep
			{
				FDreamSurfaceDrive Drive;
				int32 DryBefore = INDEX_NONE;
			};
			TMap<FVector, FFirstStep> Sites;
			for (int32 Index = Newest; Index != INDEX_NONE; )
			{
				FPrint& P = Prints[Index];
				if (P.DrySteps != INDEX_NONE || P.SettledAt < Completed.Time)
				{
					break;
				}
				const int32 Older = P.Older;
				if (P.SettledAt < Time)
				{
					FFirstStep Scratch;
					FFirstStep* Site = Sites.Find(P.Location);
					if (!Site)
					{
						Site = Sites.Num() < 2048 ? &Sites.FindOrAdd(P.Location) : &Scratch;
						Site->Drive = Surface.DriveFrom(P.Location, Completed.Time, Completed.Global, Completed.Water, false, false);
					}
					bool bAlive = Settle(P, Completed, Memory, [Site]() { return Site->Drive; });
					if (bAlive && P.DrySteps > 0)
					{
						if (Site->DryBefore == INDEX_NONE)
						{
							Site->DryBefore = DreamSurface::SnowPrints::DryStepsBefore(Current - 1, Current - Memory, Step,
								UDreamSurfaceSettings::Get()->Rates, [&](int64 I) { return Surface.DriveAt(P.Location, double(I) * Step); });
						}
						P.DrySteps += Site->DryBefore;
						bAlive = P.DrySteps < Memory;
					}
					if (!bAlive)
					{
						Remove(Index);
					}
				}
				Index = Older;
			}
			if (!Num())
			{
				ResetWeather();
				return;
			}
		}
		Observed.Add(FObservation{Time, bAdjacent ? Time : Now, Now, Surface.GlobalAtStep(Current), Surface.WaterAtStep(Current), false});
	}
	else
	{
		Observed.Last().End = Now;
	}

	// Share one observation across the whole world. Work through the old end in small batches, even
	// while the map is stationary. A returning strip catches up synchronously in AppendReplay.
	// The extra queue holds at most 1024 steps beyond the map. If an accelerated clock outruns that
	// allowance, finish the oldest step before dropping its weather rather than losing a known thaw.
	// At 30 Hz and a twelve-minute day each quarter hour lasts 225 frames. Aim to finish
	// even a full default history in 180, with headroom to drain a backlog after a date jump.
	const int32 Frames = FMath::Clamp(180 / FMath::Max(1, Observed.Num() - Memory - 1), 16, 180);
	int32 Work = FMath::Clamp(FMath::DivideAndRoundUp(Num(), Frames), 64, 2048);
	while (!Observed.IsEmpty() && Observed[0].End <= WindowStart)
	{
		const bool bAtLimit = Observed.Num() > Memory + 1 + 1024;
		if (NextToSettle == INDEX_NONE)
		{
			NextToSettle = Oldest;
		}
		const FObservation& O = Observed[0];
		TMap<FVector, FDreamSurfaceDrive> Samples;
		while (NextToSettle != INDEX_NONE)
		{
			if (Work <= 0 && !bAtLimit)
			{
				return;
			}
			--Work;
			const int32 Index = NextToSettle;
			FPrint& P = Prints[Index];
			NextToSettle = P.Newer;
			auto Sample = [&]()
			{
				if (const FDreamSurfaceDrive* Found = Samples.Find(P.Location))
				{
					return *Found;
				}
				const FDreamSurfaceDrive Drive = Surface.DriveFrom(P.Location, O.Time, O.Global, O.Water, false, false);
				if (Samples.Num() < 2048)
				{
					Samples.Add(P.Location, Drive);
				}
				return Drive;
			};
			if (!Settle(P, O, Memory, Sample))
			{
				Remove(Index);
			}
		}
		if (!Num())
		{
			ResetWeather();
			return;
		}
		Observed.RemoveAt(0, 1, EAllowShrinking::No);
	}
}

uint32 FDreamSnowPrintHistory::AppendReplay(const FVector2D& Center, float Extent, const FVector2D* Previous,
	TFunctionRef<FDreamSurfaceDrive(const FVector&, double)> SampleDrive, TArray<FVector4f>& Stamps, const UDreamSurfaceSubsystem* Surface)
{
	using namespace DreamSurface::SnowPrints;
	if (!Num() || Extent <= 0.0f || (Previous && Center == *Previous))
	{
		return 0;
	}

	const UDreamSurfaceSettings* Settings = UDreamSurfaceSettings::Get();
	const double Step = UDreamSurfaceSubsystem::StepSeconds();
	// Match SampleSurfaceAt's complete steps and the partial step in progress, including on a mid-step return.
	const int64 CurrentStep = FMath::FloorToInt64(Now / Step);
	const int32 Memory = UDreamSurfaceSubsystem::MemorySteps();
	const int64 FirstKnownStep = CurrentStep - Memory;
	const double WindowStart = double(FirstKnownStep) * Step;
	const bool bKeep = Settings->bKeepSnowPrintsUntilThaw;
	const double Fade = 1.0 / FMath::Max(0.01f, Settings->PrintFadeHours);
	const double Fill = 1.0 / FMath::Max(0.01f, Settings->PrintFillHours);
	const double Wind = 1.0 / FMath::Max(0.01f, Settings->PrintWindHours);
	const double Half = 0.5 * Extent;
	TMap<FShape, int32> Visible;
	TArray<int32> Expired;
	auto Include = [&](int32 Index)
	{
		const FPrint& P = Prints[Index];
		const FShape Shape{ FVector2f(FVector2D(P.Location) - Center), P.Sole, P.Radius };
		int32& Best = Visible.FindOrAdd(Shape, Index);
		if (Prints[Best].VisibleStrength < P.VisibleStrength)
		{
			Best = Index;
		}
	};
	auto Visit = [&](const TArray<int32>& List)
	{
		// Test the entering strip first. Paused time needs no weather work. Only exactly coincident contacts
		// (including height) may share a sample, even when a drizzle and a sheltered floor are centimetres apart.
		TMap<FVector, TArray<int32, TInlineAllocator<1>>> Sites;
		for (int32 Index : List)
		{
			const FPrint& P = Prints[Index];
			const double R = Reach(P.Radius, P.Sole);
			const FVector2D XY(P.Location);
			if ((XY - Center).GetAbsMax() > Half + R || (Previous && (XY - *Previous).GetAbsMax() + R <= Half))
			{
				continue;
			}
			if (P.VisibleAt >= Now)
			{
				Include(Index);
			}
			else
			{
				Sites.FindOrAdd(P.Location).Add(Index);
			}
		}

		for (const auto& Site : Sites)
		{
			TMap<int64, FDreamSurfaceDrive> Weather;
			auto GetDrive = [&](int64 StepIndex)
			{
				if (const FDreamSurfaceDrive* Cached = Weather.Find(StepIndex))
				{
					return *Cached;
				}
				const FDreamSurfaceDrive Drive = SampleDrive(Site.Key, double(StepIndex) * Step);
				if (Site.Value.Num() > 1)
				{
					Weather.Add(StepIndex, Drive);
				}
				return Drive;
			};

			for (int32 Index : Site.Value)
			{
				FPrint& P = Prints[Index];
				if (Surface && P.SettledAt < WindowStart)
				{
					// A previously observed thaw or flood predating the current surface window is irreversible.
					// Never replay an exposure twice, including a partially settled background batch.
					for (const FObservation& O : Observed)
					{
						if (O.End > WindowStart)
						{
							break;
						}
						auto Sample = [&]()
						{
							const int64 Key = FMath::RoundToInt64(O.Time / Step);
							if (const FDreamSurfaceDrive* Found = Weather.Find(Key))
							{
								return *Found;
							}
							const FDreamSurfaceDrive Drive = Surface->DriveFrom(Site.Key, O.Time, O.Global, O.Water, false, false);
							if (Site.Value.Num() > 1)
							{
								Weather.Add(Key, Drive);
							}
							return Drive;
						};
						if (!Settle(P, O, Memory, Sample))
						{
							break;
						}
					}
					if (P.Snow <= 0.0f || P.Strength < MinPress)
					{
						Expired.Add(Index);
						continue;
					}
				}
				const double MaxLoss = bKeep ? 0.0 : FMath::Loge(double(P.Strength) / MinPress);
				if (!bKeep && (Now - P.SettledAt) * Fade / 3600.0 > MaxLoss)
				{
					// Ordinary settling alone already erased this contact. No weather samples needed.
					Expired.Add(Index);
					continue;
				}

				// Follow the old snow through each known step. If an unobserved interval precedes the weather
				// window, also rebuild the snow now visible from that window, as the surface map does. A dry
				// first step in it is not evidence of a thaw, and later snow cannot undo a known complete thaw.
				const bool bRebuild = P.SettledAt < WindowStart;
				if (bRebuild)
				{
					P.DrySteps = 0;
				}
				float Pressure = P.Strength;
				double Cursor = FMath::Max(P.SettledAt, WindowStart);
				FDreamSurfaceState Cover, Recent;
				Cover.Snow = P.Snow;
				// Advance by step index. A distant date divided back by a fractional step can round down
				// to the previous index at an exact boundary.
				const int64 FirstStep = bRebuild ? FirstKnownStep : FMath::FloorToInt64(Cursor / Step);
				for (int64 StepIndex = FirstStep; Cursor < Now && StepIndex <= CurrentStep; ++StepIndex)
				{
					const double Boundary = double(StepIndex + 1) * Step;
					const double End = FMath::Min(Now, Boundary);
					if (End <= Cursor)
					{
						continue;
					}
					const FDreamSurfaceDrive Drive = GetDrive(StepIndex);
					const double Hours = (End - Cursor) / 3600.0;
					if (!bKeep)
					{
						const double Loss = (End - P.SettledAt) * Fade / 3600.0 + Hours * (Drive.Snow * Fill + Drive.Wind * Wind);
						Pressure *= float(FMath::Exp(-Loss));
						if (Pressure < MinPress)
						{
							break;
						}
					}
					// Keeping a print changes its pressure only. Melting and floodwater still remove the snow.
					Cover = UDreamSurfaceSubsystem::Step(Cover, Drive, Settings->Rates, float(Hours));
					if (Cover.Snow <= 0.0f)
					{
						break;
					}
					if (bRebuild)
					{
						Recent = UDreamSurfaceSubsystem::Step(Recent, Drive, Settings->Rates, float(Hours));
					}
					// Flooding scales snow once per step, regardless of duration. Evaluate each
					// partial from the last boundary. A complete thaw or washout still expires it above.
					if (End == Boundary)
					{
						const bool bDeposits = DepositsSnow(Drive, Settings->Rates, Step);
						if (P.DrySteps == INDEX_NONE && !bDeposits)
						{
							P.DrySteps = DryStepsBefore(StepIndex, FirstKnownStep, Step, Settings->Rates, GetDrive);
						}
						if (!HasSnowInWindow(P.DrySteps, bDeposits, Memory))
						{
							break;
						}
						P.SettledAt = End;
						P.Strength = Pressure;
						P.Snow = bRebuild ? Recent.Snow : Cover.Snow;
					}
					Cursor = End;
				}
				if (Cursor < Now || (bRebuild && (P.Snow <= 0.0f || Recent.Snow <= 0.0f)))
				{
					Expired.Add(Index);
					continue;
				}
				P.VisibleAt = Now;
				P.VisibleStrength = Pressure;
				Include(Index);
			}
		}
	};

	// Normal movement looks up only cells close to this window. A gigantic stamp or custom extent must
	// never turn an otherwise sparse world into a loop over billions of empty cells.
	const double Range = Half + MaxReach;
	const FInt64Point Min = Cell(Center.X - Range, Center.Y - Range);
	const FInt64Point Max = Cell(Center.X + Range, Center.Y + Range);
	if ((1.0 + Max.X - Min.X) * (1.0 + Max.Y - Min.Y) > Cells.Num())
	{
		for (const auto& Pair : Cells)
		{
			if (Pair.Key.X >= Min.X && Pair.Key.Y >= Min.Y && Pair.Key.X <= Max.X && Pair.Key.Y <= Max.Y)
			{
				Visit(Pair.Value);
			}
		}
	}
	else
	{
		for (int64 Y = Min.Y; Y <= Max.Y; ++Y)
		{
			for (int64 X = Min.X; X <= Max.X; ++X)
			{
				if (const TArray<int32>* List = Cells.Find(FInt64Point(X, Y)))
				{
					Visit(*List);
				}
			}
		}
	}
	for (int32 Index : Expired)
	{
		Remove(Index);
	}
	if (Visible.IsEmpty())
	{
		return 0;
	}

	// Use the finest grid that can fit the print's diameter in one bin width. A print then reaches at most
	// four bins. Even a very large disc reaches just the single root. No crowded bin discards other footprints.
	TArray<TArray<int32>> Levels[NumLevels];
	uint32 ActiveGrids = 0;
	int32 TableSize = 0;
	for (const auto& Pair : Visible)
	{
		const FShape& Shape = Pair.Key;
		const double R = Reach(Shape.Radius, Shape.Sole);
		int32 L = NumLevels - 1;
		while (L > 0 && 2.0 * R * (1 << L) > Extent)
		{
			--L;
		}
		const int32 Grid = 1 << L;
		TArray<TArray<int32>>& Bins = Levels[L];
		if (Bins.IsEmpty())
		{
			Bins.SetNum(Grid * Grid);
			TableSize += Bins.Num();
			ActiveGrids |= uint32(Grid);
		}
		auto Bin = [Extent, Grid](double Local)
		{
			return FMath::FloorToInt32(FMath::Clamp((Local / Extent + 0.5) * Grid, 0.0, double(Grid - 1)));
		};
		const int32 X1 = Bin(Shape.Offset.X + R), Y1 = Bin(Shape.Offset.Y + R);
		for (int32 Y = Bin(Shape.Offset.Y - R); Y <= Y1; ++Y)
		{
			for (int32 X = Bin(Shape.Offset.X - R); X <= X1; ++X)
			{
				Bins[Y * Grid + X].Add(Pair.Value);
			}
		}
	}

	// Same SRV as the live stamps. Tables are contiguous, smallest grid first. Each bin stores its first
	// float4 and pair count. Even 2^20 prints in four bins each keep these indices exact in a float.
	int32 Table = Stamps.AddZeroed(TableSize);
	for (const TArray<TArray<int32>>& Bins : Levels)
	{
		for (const TArray<int32>& List : Bins)
		{
			Stamps[Table++] = FVector4f(float(Stamps.Num()), float(List.Num()), 0.0f, 0.0f);
			for (int32 Index : List)
			{
				const FPrint& P = Prints[Index];
				const FVector2D Local = FVector2D(P.Location) - Center;
				Stamps.Add(FVector4f(float(Local.X), float(Local.Y), P.Radius, P.VisibleStrength));
				Stamps.Add(FVector4f(1.0f, 0.0f, P.Sole.X, P.Sole.Y));
			}
		}
	}
	return ActiveGrids;
}
