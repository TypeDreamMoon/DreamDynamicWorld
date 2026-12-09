// Copyright DreamMoon. All Rights Reserved.

#include "DreamWorldSunSplit.h"
#include "DreamWorldCelestial.h"

double DreamWorld::Celestial::AzimuthOf(const FVector& Direction, double NorthYawDeg)
{
	const double Yaw = FMath::DegreesToRadians(NorthYawDeg);
	const FVector North(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.0);
	const FVector East(-FMath::Sin(Yaw), FMath::Cos(Yaw), 0.0);
	const double Deg = FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Direction, East), FVector::DotProduct(Direction, North))), 360.0);
	return Deg < 0.0 ? Deg + 360.0 : Deg;
}

FVector DreamWorld::Celestial::SplitWay(const FVector& Main, TConstArrayView<FDreamSunSplit::FStep> Steps, double NorthYawDeg)
{
	if (Steps.IsEmpty())
	{
		return Main;
	}
	const FVector From = Main.GetSafeNormal();
	const double MainElevation = ElevationOf(From);
	const double MainAzimuth = AzimuthOf(From, NorthYawDeg);
	FVector Direction = From;
	for (const FDreamSunSplit::FStep& Step : Steps)
	{
		const float Weight = FMath::Clamp(Step.Weight, 0.0f, 1.0f);
		if (Weight <= 0.0f)
		{
			continue;
		}
		const double Elevation = Step.bOffset ? MainElevation + double(Step.Elevation) : double(Step.Elevation);
		const double Azimuth = Step.bOffset ? MainAzimuth + double(Step.Azimuth) : double(Step.Azimuth);
		const FVector There = DirectionFromAngles(FMath::Clamp(Elevation, -90.0, 90.0), Azimuth, NorthYawDeg);
		// (Along the great circle between them, as a held sun goes; straight there once fully in.)
		Direction = Weight >= 1.0f ? There : FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(Direction, There), Weight).RotateVector(Direction).GetSafeNormal();
	}
	return Direction;
}

void DreamWorld::Celestial::SplitSun(FDreamCelestialState& State, const FDreamSunSplit& Split, double NorthYawDeg)
{
	using EWay = FDreamSunSplit::EWay;
	State.SunMainDirection = State.SunDirection;
	State.SunDiskDirection = State.SunDirection;
	State.SunDiskElevation = State.SunElevation;
	State.AirSunDirection = State.SunDirection;
	State.AirSunElevation = State.SunElevation;
	if (!Split.IsSet())
	{
		return;
	}
	const FVector Main = State.SunDirection;
	if (Split.Of(EWay::Picture).Num() > 0)
	{
		State.SunDiskDirection = SplitWay(Main, Split.Of(EWay::Picture), NorthYawDeg);
		State.SunDiskElevation = float(ElevationOf(State.SunDiskDirection));
	}
	if (Split.Of(EWay::Air).Num() > 0)
	{
		State.AirSunDirection = SplitWay(Main, Split.Of(EWay::Air), NorthYawDeg);
		State.AirSunElevation = float(ElevationOf(State.AirSunDirection));
	}
	if (Split.Of(EWay::SceneLight).Num() > 0)
	{
		State.SunDirection = SplitWay(Main, Split.Of(EWay::SceneLight), NorthYawDeg);
		State.SunElevation = float(ElevationOf(State.SunDirection));
		State.SunAzimuth = float(AzimuthOf(State.SunDirection, NorthYawDeg));
	}
}
