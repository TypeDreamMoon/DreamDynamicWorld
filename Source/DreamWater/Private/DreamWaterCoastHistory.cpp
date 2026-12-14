// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterCoastRuntime.h"
#include "DreamWaterBody.h"
#include "DreamWaterSurface.h"
#include "DreamWorldTypes.h"
#include "Misc/Base64.h"
#include "Misc/Compression.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace DreamWater::Coast
{
	static FName HistoryKey(const AActor& Owner)
	{
		return FName(*FString::Printf(TEXT("DreamWater.Coast.1.%s"), *Owner.GetFName().ToString()));
	}

	// Fixed-size records. The receiver derives the only valid allocation size from the local
	// asset and its bounded grid, independent of any counts that came from the saved game.
	static int32 HistorySize(const FDreamWaterCoastRuntime& R)
	{
		return sizeof(uint32) + sizeof(float) * (1 + R.Count * 12 + R.Pools.Num() * 2);
	}
}

void UDreamWaterCoastComponent::CaptureHistory(FDreamWorldSnapshot& Snapshot) const
{
	using namespace DreamWater::Coast;
	if (!Runtime || !GetOwner() || (!bLakeIce && !Runtime->bGrid && Shore.IsEmpty() && Pools.IsEmpty())) { return; }
	const FDreamWaterCoastRuntime& R = *Runtime;
	TArray<uint8> Bytes;
	Bytes.Reserve(HistorySize(R));
	FMemoryWriter Writer(Bytes);
	auto Put = [&Writer](float Value) { Writer << Value; };
	uint32 Hash = R.ConfigHash;
	Writer << Hash;
	Put(R.PendingHours);
	for (const FPool& P : R.Pools)
	{
		Put(P.Level);
		Put(P.Connection);
	}
	for (const FCell& C : R.Cells)
	{
		Put(C.Temperature);
		Put(C.Ice);
		Put(C.Snow);
		Put(C.Wet);
		Put(C.Foam);
		Put(C.Puddle);
		Put(C.Sand);
		Put(C.Sediment);
		Put(C.High);
		Put(C.Previous);
		Put(C.Return);
		Put(C.PreviousBreaker);
	}
	if (Writer.IsError() || Bytes.Num() != HistorySize(R)) { return; }
	int64 Bound = 0;
	if (!FCompression::CompressMemoryBound(NAME_Zlib, Bound, int64(Bytes.Num())) || Bound > MAX_int32) { return; }
	TArray<uint8> Packed;
	Packed.SetNumUninitialized(int32(Bound));
	if (FCompression::CompressMemory(NAME_Zlib, Packed.GetData(), Bound, Bytes.GetData(), int64(Bytes.Num())))
	{
		Snapshot.Extensions.Add(HistoryKey(*GetOwner()), FBase64::Encode(Packed.GetData(), uint32(Bound)));
	}
}

void UDreamWaterCoastComponent::RestoreHistory(const FDreamWorldSnapshot& Snapshot)
{
	using namespace DreamWater::Coast;
	if (!Runtime || !GetOwner()) { return; }
	FDreamWaterCoastRuntime& R = *Runtime;
	// Restoring the clock is not a day of heating. A snapshot without coast data may
	// come from an older map or a different set of enabled effects.
	R.LastClock = Snapshot.WorldSeconds;
	const FString* Text = Snapshot.Extensions.Find(HistoryKey(*GetOwner()));
	if (!Text || Text->Len() > HistorySize(R) * 2 + 1024) { return; }
	TArray<uint8> Packed, Bytes;
	if (!FBase64::Decode(*Text, Packed) || Packed.IsEmpty()) { return; }
	Bytes.SetNumUninitialized(HistorySize(R));
	if (!FCompression::UncompressMemory(NAME_Zlib, Bytes.GetData(), int64(Bytes.Num()), Packed.GetData(), int64(Packed.Num()))) { return; }
	FMemoryReader Reader(Bytes);
	uint32 Hash = 0;
	Reader << Hash;
	if (Hash != R.ConfigHash && Hash != R.LegacyConfigHash) { return; }
	auto Get = [&Reader](float Min, float Max)
	{
		float Value = 0.f;
		Reader << Value;
		return Safe(Value, Min, Max);
	};
	R.PendingHours = Get(0.f, .01f);
	for (FPool& P : R.Pools)
	{
		P.Level = Get(-3000.f, 3000.f);
		P.Connection = Get(0.f, 1.f);
		P.Spill = FVector2f::ZeroVector;
		P.Lift = 0.f;
	}
	for (int32 I = 0; I < R.Cells.Num(); ++I)
	{
		FCell& C = R.Cells[I];
		C.Temperature = Get(-100.f, 100.f);
		C.Ice = Get(0.f, 100.f);
		C.Snow = Get(0.f, 1.f);
		C.Wet = Get(0.f, 1.f);
		C.Foam = Get(0.f, 1.f);
		C.Puddle = Get(0.f, 1.f);
		C.Sand = Get(-12.f, 12.f);
		C.Sediment = Get(0.f, 24.f);
		C.High = Get(-3000.f, 3000.f);
		C.Previous = Get(-3000.f, 3000.f);
		C.Return = Get(-500.f, 500.f);
		C.PreviousBreaker = Get(0.f, 1.f);
		C.Afterglow = 0.f;
		// An isolated contact can make a flat shallow cell active without a bank.
		if (!C.bShoreCell && C.bValid && (C.Foam > .0001f || C.Sediment > .0001f || FMath::Abs(C.Sand) > .0001f))
		{
			C.bShoreCell = true;
			R.Foreshore.Add(I);
		}
	}
	R.Impacts.Reset();
	R.Flashes.Reset();
	R.Remainder = 0.;
	if (const auto* Surface = Cast<ADreamWaterSurface>(GetOwner()); Surface && Surface->WaterBody)
	{
		R.SetSea(*this, *Surface);
	}
	R.UpdateBay(*this, 0.f);
	R.Pack(*this);
	Publish();
}
