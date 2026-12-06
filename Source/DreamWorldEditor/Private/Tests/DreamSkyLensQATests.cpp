// Copyright DreamMoon. All Rights Reserved.
//
// The lens's pictures to the bit (DreamQA.Lens.Same.*): the sun's lens flare, the light leaking in from outside the view,
// the dirt it lights and the glare, in floating point captures of the sky test map that repeat to the bit, so that a change
// that should leave them alone can be shown to. They need a renderer (not -nullrhi) and a folder for what they write:
//   -DreamQALensSameOut=<folder>
// DreamQA.Lens.Same.Trial tries three cameras for each of five places of the sun (in the view, near its edge, in the
// leak's handover, about 5 and about 20 degrees out of it) and keeps for each the first whose pictures show what the place
// is for (setup.txt). DreamQA.Lens.Same.Record takes every picture from the cameras kept (-DreamQALensSameSetup=<setup.txt>)
// and writes each one's SHA-1 (pictures.txt); with -DreamQALensSameRaw every picture as it was read, and with
// -DreamQALensSameAgainst=<an earlier pictures.txt> it says which differ from those and keeps them; given that run's raw
// pictures too (-DreamQALensSameAgainstRaw=<folder>), it holds those that differ to within FarOutTolerance of them.
// (DreamQA.Lens.Same.Settings, in DreamSky's own tests, writes what the game thread decides for the flare and where the
// lens sees the sun for the cameras kept: those are private to DreamSky.)

#include "CoreMinimal.h"
#include "DreamQATestShared.h"
#include "DreamSky.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamWorldSubsystem.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GlobalShader.h"
#include "HAL/FileManager.h"
#include "Hash/ShaderHash.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "RenderingThread.h"
#include "Shader.h"
#include "ShaderCompiler.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"
#include "TextureResource.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamQA::LensSame
{
	constexpr int32 NumPlaces = 5;
	const TCHAR* const PlaceNames[NumPlaces] = { TEXT("P1"), TEXT("P2"), TEXT("P3"), TEXT("P4"), TEXT("P5") };
	constexpr int32 NumCandidates = 3;
	/** Half SpawnSkyCapture's field of view across (degrees). */
	constexpr double HalfWidthDeg = 30.0;
	const FIntPoint Sizes[2] = { FIntPoint(960, 540), FIntPoint(639, 359) };
	const FIntPoint Large(1920, 1080);
	const TCHAR* const PresetNames[4] = { TEXT("None"), TEXT("Natural"), TEXT("Anamorphic"), TEXT("Stylized") };
	const TCHAR* const ParamNames[4] = { TEXT("Default"), TEXT("Dispersion0"), TEXT("Dispersion16"), TEXT("Others") };
	/** The day's pictures, and the night's (the lamp's glare and the light pillars). */
	constexpr float DayHours = 15.0f;
	constexpr float NightHours = 0.0f;
	/** A pixel changed: by more than this in a channel. */
	constexpr float Changed = 1.0e-4f;
	/**
	 * How far two pictures of the sun 20 degrees out (P5) may differ in a channel and count as the same: the sky test map's
	 * pictures that way do not repeat to the bit (up to about 0.0013 along a line below the horizon), and the flare is far
	 * brighter than this wherever it draws. It is also how far any picture may differ from the same picture taken in an
	 * earlier launch (-DreamQALensSameAgainstRaw): across launches a few pixels anywhere can move by a half-float step.
	 */
	constexpr float FarOutTolerance = 0.002f;

	/** The lens as the style sets it (degrees; what EvaluateLeak is given, as MakeSettings works it out). */
	struct FLens
	{
		double DiskDeg = 0.0;
		double HandoverDeg = 0.0;
		double FieldDeg = 0.0;
		double DirtFieldDeg = 0.0;
		double DirtAhead = 0.0;
	};

	double HalfHeightDeg(FIntPoint Size)
	{
		return FMath::RadiansToDegrees(FMath::Atan(FMath::Tan(FMath::DegreesToRadians(HalfWidthDeg)) * Size.Y / Size.X));
	}

	/** Where EvaluateLeak's handover begins and ends, off the view's edge (degrees, below 0 inside it). */
	void HandoverSpan(const FLens& L, double& OutFrom, double& OutTo)
	{
		OutFrom = -FMath::Max(L.HandoverDeg, L.DiskDeg + FMath::RadiansToDegrees(0.002));
		OutTo = -L.DiskDeg;
	}

	/** Where a candidate puts the sun in the view: degrees right of its middle (X) and up (Y). */
	FVector2D Candidate(int32 Place, int32 Index, FIntPoint Size, const FLens& L)
	{
		const double W = HalfWidthDeg;
		const double H = HalfHeightDeg(Size);
		// (Off the right edge, the left, the top: never the bottom, where the ground is.)
		auto Edge = [W, H, Index](double Out)
		{
			return Index == 0 ? FVector2D(W + Out, 0.0) : Index == 1 ? FVector2D(-(W + Out), 0.0) : FVector2D(0.0, H + Out);
		};
		switch (Place)
		{
		case 0:
		{
			const FVector2D InView[NumCandidates] = { FVector2D(12.0, 5.0), FVector2D(-15.0, 6.0), FVector2D(10.0, -8.0) };
			return InView[Index];
		}
		case 1:
			return Edge(-4.0);
		case 2:
		{
			double From = 0.0;
			double To = 0.0;
			HandoverSpan(L, From, To);
			return Edge(0.5 * (From + To));
		}
		case 3:
			return Edge(5.0);
		default:
			return Edge(20.0);
		}
	}

	/** The camera that sees the sun (toward it) at Place in its view. */
	FRotator CameraFor(const FVector& Sun, const FVector2D& Place)
	{
		const FQuat ToSun = Sun.Rotation().Quaternion();
		const FQuat Offset = FRotator(Place.Y, Place.X, 0.0).Quaternion();
		return (ToSun * Offset.Inverse()).Rotator();
	}

	/** Where the sun is for a camera. */
	struct FWhere
	{
		/** Toward the sun in the camera's frame: x ahead, y right, z up. */
		FVector View = FVector::ZeroVector;
		double FromMiddleDeg = 0.0;
		/** As EvaluateLeak works it out: off the view's edge along the line toward the sun (below 0 inside). */
		double OutsideDeg = 0.0;
		double Handover = 0.0;
		/** The sun's middle in the picture (pixels; far off it when the sun is behind). */
		FVector2D Pixel = FVector2D::ZeroVector;
		double ProjX = 0.0;
		double ProjY = 0.0;
		double Aspect = 1.0;
	};

	FWhere Locate(const FVector& Sun, const FRotator& Camera, FIntPoint Size, const FLens& L)
	{
		FWhere W;
		W.View = Camera.Quaternion().UnrotateVector(Sun.GetSafeNormal());
		W.Aspect = double(Size.X) / Size.Y;
		W.ProjX = 1.0 / FMath::Tan(FMath::DegreesToRadians(HalfWidthDeg));
		W.ProjY = W.ProjX * W.Aspect;
		// (EvaluateLeak's, in DreamSkyLensFlare.cpp: the angle off the middle less the edge's, along the line to the sun.)
		const FVector2D Raw(W.ProjX * W.Aspect * W.View.Y, -W.ProjY * W.View.Z);
		const double Length = Raw.Size();
		const FVector2D Direction = Length > 1.0e-6 ? Raw / Length : FVector2D(1.0, 0.0);
		const double T = FMath::Min(W.Aspect / FMath::Max(FMath::Abs(Direction.X), 1.0e-6), 1.0 / FMath::Max(FMath::Abs(Direction.Y), 1.0e-6));
		const FVector2D Edge = Direction * T;
		const double EdgeAngle = FMath::Atan(FVector2D(Edge.X / (W.ProjX * W.Aspect), Edge.Y / W.ProjY).Size());
		W.FromMiddleDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(W.View.X, -1.0, 1.0)));
		W.OutsideDeg = W.FromMiddleDeg - FMath::RadiansToDegrees(EdgeAngle);
		double From = 0.0;
		double To = 0.0;
		HandoverSpan(L, From, To);
		const double S = FMath::Clamp((W.OutsideDeg - From) / (To - From), 0.0, 1.0);
		W.Handover = S * S * (3.0 - 2.0 * S);
		if (W.View.X > 1.0e-4)
		{
			const double X = W.View.Y / W.View.X * W.ProjX;
			const double Y = W.View.Z / W.View.X * W.ProjY;
			W.Pixel = FVector2D((0.5 + 0.5 * X) * Size.X, (0.5 - 0.5 * Y) * Size.Y);
		}
		else
		{
			W.Pixel = FVector2D(1.0e7, 1.0e7);
		}
		return W;
	}

	/** Whether the sun stands where the place says (the trial's ranges, written down before it ran). */
	bool IsInPlace(int32 Place, const FWhere& W, const FLens& L, FString& OutWhy)
	{
		double From = 0.0;
		double To = 0.0;
		HandoverSpan(L, From, To);
		OutWhy = FString::Printf(TEXT("off the edge %.4f deg, off the middle %.4f deg, handover %.4f (it runs %.4f..%.4f deg)"), W.OutsideDeg, W.FromMiddleDeg, W.Handover, From, To);
		switch (Place)
		{
		case 0:
			return W.OutsideDeg <= -8.0 && W.FromMiddleDeg >= 5.0;
		case 1:
			return W.OutsideDeg >= -6.0 && W.OutsideDeg <= -3.0 && W.OutsideDeg <= From - 0.5;
		case 2:
			return W.Handover >= 0.1 && W.Handover <= 0.9;
		case 3:
			return W.OutsideDeg >= 4.0 && W.OutsideDeg <= 6.0;
		default:
			return W.OutsideDeg >= 18.0 && W.OutsideDeg <= 22.0;
		}
	}

	FString SizeName(FIntPoint Size)
	{
		return FString::Printf(TEXT("%dx%d"), Size.X, Size.Y);
	}

	/** Pixels with a channel that is no number (alpha too). */
	int32 NotFinite(const FHdrPicture& P)
	{
		return int32(Algo::CountIf(P.Pixels, [](const FLinearColor& C)
		{
			return !FMath::IsFinite(C.R) || !FMath::IsFinite(C.G) || !FMath::IsFinite(C.B) || !FMath::IsFinite(C.A);
		}));
	}

	/** Pixels that differ in a bit of any channel (-1: not of one size, or not read). */
	int32 CountDiffering(const FHdrPicture& A, const FHdrPicture& B)
	{
		if (!A.IsValid() || !B.IsValid() || A.Size != B.Size)
		{
			return -1;
		}
		int32 Count = 0;
		for (int32 i = 0; i < A.Pixels.Num(); ++i)
		{
			Count += FMemory::Memcmp(&A.Pixels[i], &B.Pixels[i], sizeof(FLinearColor)) != 0 ? 1 : 0;
		}
		return Count;
	}

	/** A picture's file in a run's raw folder. */
	FString RawName(const FString& ShotName)
	{
		return ShotName.Replace(TEXT("/"), TEXT("_")).Replace(TEXT(":"), TEXT("_")) + TEXT(".bin");
	}

	/** Two pictures of one size compared channel by channel: pixels that differ to the bit, those by more than Tolerance, and the largest difference. */
	struct FDifference
	{
		int32 Bits = -1;
		int32 Over = -1;
		float Most = 0.0f;

		bool Within() const { return Over == 0; }
		FString Describe(float Tolerance) const
		{
			return FString::Printf(TEXT("%d pixels differ to the bit, %d by more than %g (none wanted), at most %g"), Bits, Over, Tolerance, Most);
		}
	};

	FDifference CompareWithin(const FHdrPicture& A, const FHdrPicture& B, float Tolerance)
	{
		FDifference D;
		if (!A.IsValid() || !B.IsValid() || A.Size != B.Size)
		{
			return D;
		}
		D.Bits = 0;
		D.Over = 0;
		for (int32 i = 0; i < A.Pixels.Num(); ++i)
		{
			const FLinearColor& P = A.Pixels[i];
			const FLinearColor& Q = B.Pixels[i];
			const float Diff = FMath::Max(FMath::Max(FMath::Abs(P.R - Q.R), FMath::Abs(P.G - Q.G)), FMath::Max(FMath::Abs(P.B - Q.B), FMath::Abs(P.A - Q.A)));
			D.Bits += FMemory::Memcmp(&P, &Q, sizeof(FLinearColor)) != 0 ? 1 : 0;
			D.Over += Diff > Tolerance ? 1 : 0;
			D.Most = FMath::Max(D.Most, Diff);
		}
		return D;
	}

	/** Pixels where a channel changed by more than Changed, of those Where takes (-1: not of one size, or not read). */
	int32 CountChanged(const FHdrPicture& A, const FHdrPicture& B, TFunctionRef<bool(int32, int32)> Where)
	{
		if (!A.IsValid() || !B.IsValid() || A.Size != B.Size)
		{
			return -1;
		}
		int32 Count = 0;
		for (int32 Y = 0; Y < A.Size.Y; ++Y)
		{
			for (int32 X = 0; X < A.Size.X; ++X)
			{
				const FLinearColor& P = A.Pixels[X + Y * A.Size.X];
				const FLinearColor& Q = B.Pixels[X + Y * A.Size.X];
				if (Where(X, Y) && (FMath::Abs(P.R - Q.R) > Changed || FMath::Abs(P.G - Q.G) > Changed || FMath::Abs(P.B - Q.B) > Changed
					|| FMath::Abs(P.A - Q.A) > Changed))
				{
					++Count;
				}
			}
		}
		return Count;
	}

	/** A dirt pattern of the test's own (the plugin has no dirt texture). */
	UTexture2D* MakeDirtTexture()
	{
		constexpr int32 N = 64;
		TArray64<uint8> Data;
		Data.SetNumZeroed(N * N * 4);
		for (int32 Y = 0; Y < N; ++Y)
		{
			for (int32 X = 0; X < N; ++X)
			{
				// (Rings round three spots, and a little of everything.)
				const float A = FMath::Fmod(FVector2f(X - 17.0f, Y - 21.0f).Size(), 9.0f) < 2.0f ? 1.0f : 0.0f;
				const float B = FVector2f(X - 44.0f, Y - 40.0f).Size() < 10.0f ? 1.0f : 0.0f;
				const float C = ((X * 7 + Y * 13) % 11) / 10.0f;
				const uint8 V = uint8(FMath::Clamp(40.0f + 150.0f * FMath::Max(A, B) + 30.0f * C, 0.0f, 255.0f));
				uint8* Pixel = &Data[(X + Y * N) * 4];
				Pixel[0] = V;
				Pixel[1] = V;
				Pixel[2] = V;
				Pixel[3] = 255;
			}
		}
		UTexture2D* Texture = UTexture2D::CreateTransient(N, N, PF_B8G8R8A8, NAME_None, Data);
		Texture->SRGB = false;
		Texture->UpdateResource();
		return Texture;
	}

	/** One picture: from where, of what size, with which settings over the neutral ones. */
	struct FShot
	{
		FString Name;
		FIntPoint Size = FIntPoint::ZeroValue;
		FRotator Camera = FRotator::ZeroRotator;
		TFunction<void(UDreamSkyStyle&)> Edit;
		TArray<TPair<const TCHAR*, int32>> Variables;
		/** ProfileGPU over the frames it is captured in (its passes, in the log between two lines that name it). */
		bool bProfile = false;
	};

	/** The console variables the pictures set, and what each is at unless a picture says otherwise. */
	const TPair<const TCHAR*, int32> NeutralVariables[] = {
		{ TEXT("DreamSky.LensFlare"), 1 },
		{ TEXT("DreamSky.LensFlare.Preset"), -1 },
		{ TEXT("DreamSky.LensFlare.Debug"), 0 },
		{ TEXT("DreamSky.LensLeak"), -1 },
		{ TEXT("DreamSky.LensLeak.Fringe"), -1 },
		{ TEXT("DreamSky.LensDirt"), -1 },
		{ TEXT("DreamSky.LensGlare"), -1 },
		{ TEXT("DreamSky.LightPillars"), -1 },
		{ TEXT("DreamSky.LightPillars.Ice"), -1 },
	};

	/** The style's lens as it was, which each picture starts from. */
	struct FBase
	{
		FDreamSkyLensFlare Flare;
		FDreamSkyLensLeak Leak;
		FDreamSkyLensDirt Dirt;
		FDreamSkyLensGlare Glare;
		FDreamSkyLightPillars Pillars;
		float OpticsSaturation = 0.0f;
	};

	/**
	 * The editor world's time, the same at every capture and in every run: materials' Time reads it (it runs on whatever the
	 * clock does), so two pictures of one look would differ by the frames between them, and two runs by when each began.
	 * Put back where it would have got to when the run is over, or when it goes unfinished.
	 */
	struct FWorldTimeHold
	{
		/** The time every capture sees. */
		static constexpr double Held = 1.0;

		TWeakObjectPtr<UWorld> World;
		bool bOn = false;
		/** As it was found. */
		double Start = 0.0;
		/** How far the world's time is behind where it would be. */
		double Lost = 0.0;

		void Begin(UWorld* W)
		{
			World = W;
			bOn = W != nullptr;
			Start = W ? W->TimeSeconds : 0.0;
			Lost = 0.0;
		}

		/** Right before a capture. */
		void Pin()
		{
			if (UWorld* W = bOn ? World.Get() : nullptr)
			{
				Lost += W->TimeSeconds - Held;
				W->TimeSeconds = Held;
			}
		}

		/** The time as the world would have it, put back; false when it does not read back so. */
		bool End(FString& Said)
		{
			if (!bOn)
			{
				return true;
			}
			bOn = false;
			UWorld* W = World.Get();
			if (!W)
			{
				Said = TEXT("the world went");
				return true;
			}
			Lost += W->TimeSeconds - Held;
			const double Back = Held + Lost;
			W->TimeSeconds = Back;
			Said = FString::Printf(TEXT("held at %.6f (found at %.6f), put back to %.6f (%.6f passed), reads %.6f"), Held, Start, Back, Back - Start, W->TimeSeconds);
			return W->TimeSeconds == Back;
		}

		~FWorldTimeHold()
		{
			FString Said;
			End(Said);
		}
	};

	/** What a test run holds from step to step. */
	struct FRun
	{
		FAutomationTestBase* Test = nullptr;
		FVariableOverrides Variables;
		FWorldTimeHold Time;
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ADreamSky> Sky;
		TWeakObjectPtr<UDreamSkyStyle> WasStyle;
		bool bWasDirty = false;
		TStrongObjectPtr<UDreamSkyStyle> Style;
		TStrongObjectPtr<UTexture2D> DirtTexture;
		TWeakObjectPtr<AActor> Lamp;
		FBase Base;
		FLens Lens;
		/** Toward the sun, by day. */
		FVector Sun = FVector::UpVector;
		double Elevation = 0.0;
		double NightElevation = 0.0;
		FString Format;
		FString Out;
		bool bRaw = false;
		TMap<FString, FString> Against;
		/** The earlier run's pictures as read (its raw folder): a picture that differs from it is compared within FarOutTolerance. */
		FString AgainstRaw;
		TMap<FString, FHdrPicture> Pictures;
		int32 Taken = 0;

		TArray<TFunction<bool()>> Tasks;
		int32 Next = 0;

		// The picture being taken.
		int32 Frame = 0;
		TWeakObjectPtr<ASceneCapture2D> Capture;
		TStrongObjectPtr<UTextureRenderTarget2D> Target;

		/** Runs the steps in turn, a step until it says it is done (once a frame). */
		bool Drain()
		{
			while (Next < Tasks.Num())
			{
				if (!Tasks[Next]())
				{
					return false;
				}
				++Next;
			}
			return true;
		}

		void Write(const TCHAR* File, const FString& Line) const
		{
			FFileHelper::SaveStringToFile(Line + TEXT("\n"), *FPaths::Combine(Out, File), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
				&IFileManager::Get(), FILEWRITE_Append);
		}

		/** A check: written down, and an error when it does not hold and bError. */
		bool Check(const FString& What, bool bHolds, bool bError)
		{
			Write(TEXT("checks.txt"), FString::Printf(TEXT("%s %s"), bHolds ? TEXT("ok ") : TEXT("NO "), *What));
			if (!bHolds && bError)
			{
				Test->AddError(What);
			}
			return bHolds;
		}

		const FHdrPicture* Find(const FString& Name) const
		{
			return Pictures.Find(Name);
		}

		/** Each picture starts from the style's lens with every effect off, and the console's neutral. */
		void Neutral()
		{
			UDreamSkyStyle& S = *Style;
			S.LensFlare = Base.Flare;
			S.LensFlare.Preset = EDreamSkyLensFlarePreset::None;
			S.LensLeak = Base.Leak;
			S.LensLeak.bEnabled = false;
			S.LensDirt = Base.Dirt;
			S.LensDirt.bEnabled = false;
			S.LensGlare = Base.Glare;
			S.LensGlare.bEnabled = false;
			S.LightPillars = Base.Pillars;
			S.LightPillars.bEnabled = false;
			S.OpticsSaturation = Base.OpticsSaturation;
		}

		/** Takes one picture over a few frames; true once it is read and put away. */
		bool Take(const FShot& Shot)
		{
			UWorld* W = World.Get();
			if (!W || !Sky.IsValid())
			{
				Test->AddError(FString::Printf(TEXT("%s: the map or its sky went"), *Shot.Name));
				return true;
			}
			if (Frame == 0)
			{
				for (const TPair<const TCHAR*, int32>& V : NeutralVariables)
				{
					const int32* Own = nullptr;
					for (const TPair<const TCHAR*, int32>& Mine : Shot.Variables)
					{
						Own = FCString::Strcmp(Mine.Key, V.Key) == 0 ? &Mine.Value : Own;
					}
					if (!Variables.Set(V.Key, Own ? *Own : V.Value))
					{
						Test->AddError(FString::Printf(TEXT("%s: %s not set"), *Shot.Name, V.Key));
					}
				}
				Neutral();
				if (Shot.Edit)
				{
					Shot.Edit(*Style);
				}
				Sky->RefreshOverrides();
				GShaderCompilingManager->FinishAllCompilation();
				Target.Reset(MakeHdrTarget(Shot.Size));
				Capture = SpawnSkyCapture(W, Target.Get(), SCS_FinalColorHDR, Shot.Camera, float(2.0 * HalfWidthDeg));
				USceneCaptureComponent2D* Component = Capture->GetCaptureComponent2D();
				Component->ShowFlags.SetEyeAdaptation(false);
				Component->ShowFlags.SetBloom(false);
				Component->ShowFlags.SetMotionBlur(false);
				Component->ShowFlags.SetAntiAliasing(false);
				Component->ShowFlags.SetDepthOfField(false);
				Component->PostProcessBlendWeight = 1.0f;
				// No local exposure (the engine skips it when all three are 1): it would spread the flare's light over the
				// picture as it evens the exposure out, so a part of the flare would change pixels far from where it draws.
				FPostProcessSettings& Post = Component->PostProcessSettings;
				Post.bOverride_LocalExposureHighlightContrastScale = true;
				Post.LocalExposureHighlightContrastScale = 1.0f;
				Post.bOverride_LocalExposureShadowContrastScale = true;
				Post.LocalExposureShadowContrastScale = 1.0f;
				Post.bOverride_LocalExposureDetailStrength = true;
				Post.LocalExposureDetailStrength = 1.0f;
				if (Shot.bProfile)
				{
					UE_LOG(LogTemp, Display, TEXT("DreamQA.Lens.Same: ProfileGPU from %s"), *Shot.Name);
					GEngine->Exec(W, TEXT("ProfileGPU"));
				}
				++Frame;
				return false;
			}
			if (Frame <= 6)
			{
				if (Capture.IsValid())
				{
					Time.Pin();
					Capture->GetCaptureComponent2D()->CaptureScene();
				}
				++Frame;
				return false;
			}
			if (Frame == 7)
			{
				FHdrPicture Picture = ReadHdr(Target.Get());
				if (Format.IsEmpty() && Target.IsValid())
				{
					Format = GetPixelFormatString(Target->GetFormat());
				}
				if (Capture.IsValid())
				{
					Capture->Destroy();
				}
				Target.Reset();
				if (Shot.bProfile)
				{
					UE_LOG(LogTemp, Display, TEXT("DreamQA.Lens.Same: ProfileGPU to %s"), *Shot.Name);
				}
				Keep(Shot, MoveTemp(Picture));
				++Frame;
				return false;
			}
			if (Frame < 9)
			{
				++Frame;
				return false;
			}
			Frame = 0;
			return true;
		}

		void Keep(const FShot& Shot, FHdrPicture&& Picture)
		{
			++Taken;
			const bool bRead = Picture.IsValid() && Picture.Size == Shot.Size;
			const int64 Bytes = bRead ? int64(Picture.Pixels.Num()) * int64(sizeof(FLinearColor)) : 0;
			const FString Hash = bRead ? FSHA1::HashBuffer(Picture.Pixels.GetData(), uint64(Bytes)).ToString() : FString(TEXT("unread"));
			const int32 Bad = bRead ? NotFinite(Picture) : -1;
			Write(TEXT("pictures.txt"), FString::Printf(TEXT("%s\t%s\t%s\t%d"), *Shot.Name, *SizeName(Shot.Size), *Hash, Bad));
			if (!bRead)
			{
				Test->AddError(FString::Printf(TEXT("%s: not read back at its size"), *Shot.Name));
			}
			else if (Bad != 0)
			{
				Test->AddError(FString::Printf(TEXT("%s: %d pixels are no numbers"), *Shot.Name, Bad));
			}
			if (GShaderCompilingManager->GetNumRemainingJobs() > 0)
			{
				Test->AddError(FString::Printf(TEXT("%s: shaders were being compiled as it was taken (%d)"), *Shot.Name, GShaderCompilingManager->GetNumRemainingJobs()));
			}
			bool bSave = bRaw;
			if (Against.Num() > 0)
			{
				const FString* Was = Against.Find(Shot.Name);
				if (!Was)
				{
					Test->AddError(FString::Printf(TEXT("%s: not in the earlier run"), *Shot.Name));
				}
				else if (*Was != Hash)
				{
					bSave = true;
					if (!AgainstRaw.IsEmpty() && bRead)
					{
						// (Across two launches every place is held to within FarOutTolerance of the earlier run's picture; within one launch
						// the places' own checks still want P1-P4 the same to the bit.)
						FHdrPicture Earlier;
						TArray64<uint8> Bytes64;
						const FString File = FPaths::Combine(AgainstRaw, RawName(Shot.Name));
						if (FFileHelper::LoadFileToArray(Bytes64, *File) && Bytes64.Num() == Bytes)
						{
							Earlier.Size = Picture.Size;
							Earlier.Pixels.SetNumUninitialized(Picture.Pixels.Num());
							FMemory::Memcpy(Earlier.Pixels.GetData(), Bytes64.GetData(), Bytes);
						}
						const FDifference D = Earlier.IsValid() ? CompareWithin(Picture, Earlier, FarOutTolerance) : FDifference();
						const FString Line = FString::Printf(TEXT("%s: against the earlier run (%s, then %s): %s"), *Shot.Name, *Hash, **Was,
							Earlier.IsValid() ? *D.Describe(FarOutTolerance) : *FString::Printf(TEXT("%s not read"), *File));
						Write(TEXT("against.txt"), Line);
						if (!D.Within())
						{
							Test->AddError(Line);
						}
					}
					else
					{
						Test->AddError(FString::Printf(TEXT("%s: not the same to the bit as in the earlier run (%s, then %s)"), *Shot.Name, *Hash, **Was));
					}
				}
			}
			if (bSave && bRead)
			{
				const FString File = FPaths::Combine(Out, TEXT("raw"), RawName(Shot.Name));
				if (!FFileHelper::SaveArrayToFile(TArrayView64<const uint8>(reinterpret_cast<const uint8*>(Picture.Pixels.GetData()), Bytes), *File))
				{
					Test->AddError(FString::Printf(TEXT("%s: not saved to %s"), *Shot.Name, *File));
				}
			}
			Pictures.Add(Shot.Name, MoveTemp(Picture));
		}

		/** An 8-bit picture to look at (x / (1 + x), as sRGB). */
		void Preview(const FString& Name, const FString& File) const
		{
			const FHdrPicture* P = Find(Name);
			if (!P || !P->IsValid())
			{
				return;
			}
			TArray64<FColor> Colors;
			Colors.SetNumUninitialized(P->Pixels.Num());
			for (int32 i = 0; i < P->Pixels.Num(); ++i)
			{
				const FLinearColor& C = P->Pixels[i];
				auto Map = [](float V) { V = FMath::Max(V, 0.0f); return V / (1.0f + V); };
				Colors[i] = FLinearColor(Map(C.R), Map(C.G), Map(C.B), 1.0f).ToFColor(true);
			}
			TArray64<uint8> Png;
			FImageUtils::PNGCompressImageArray(P->Size.X, P->Size.Y, Colors, Png);
			FFileHelper::SaveArrayToFile(Png, *FPaths::Combine(Out, File));
		}

		/** The sky as it is for the day, or the night (and the lamp for it). */
		void SetHours(float Hours)
		{
			if (UDreamWorldSubsystem* Clock = World.IsValid() ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr)
			{
				Clock->SetPaused(true);
				Clock->SetTimeOfDay(Hours);
			}
		}
	};

	/** Waits Frames frames, as a step. */
	TFunction<bool()> Wait(int32 Frames)
	{
		TSharedRef<int32> Left = MakeShared<int32>(Frames);
		return [Left]() { return --(*Left) < 0; };
	}

	/** A step taking a picture (the run holds its steps, and is held while they run). */
	TFunction<bool()> Shoot(FRun& Run, FShot Shot)
	{
		return [Run = &Run, Shot = MoveTemp(Shot)]() { return Run->Take(Shot); };
	}

	/** Edits for the flare's preset and its parameters. */
	TFunction<void(UDreamSkyStyle&)> FlareEdit(int32 Preset, int32 Param, bool bLeak, TFunction<void(UDreamSkyStyle&)> More = nullptr)
	{
		return [Preset, Param, bLeak, More](UDreamSkyStyle& S)
		{
			S.LensFlare.Preset = EDreamSkyLensFlarePreset(Preset);
			S.LensLeak.bEnabled = bLeak;
			switch (Param)
			{
			case 1:
				S.LensFlare.Dispersion = 0.0f;
				break;
			case 2:
				S.LensFlare.Dispersion = 1.6f;
				S.OpticsSaturation = 1.0f;
				break;
			case 3:
				S.LensFlare.Ghosts = 1.7f;
				S.LensFlare.Halo = 0.6f;
				S.LensFlare.HaloRadius = 1.4f;
				S.LensFlare.Intensity = 1.6f;
				S.LensFlare.Threshold = 0.6f;
				S.LensFlare.Tint = FLinearColor(1.0f, 0.85f, 0.7f);
				break;
			default:
				break;
			}
			if (More)
			{
				More(S);
			}
		};
	}

	/** Whether the leak is on at a place (in the handover and just outside the view). */
	bool LeakAt(int32 Place)
	{
		return Place == 2 || Place == 3;
	}

	/** The pictures of a place that its checks need (Prefix: the candidate's in the trial), and those Record adds. */
	void AddPlaceShots(TArray<FShot>& Shots, const FString& Prefix, int32 Place, FIntPoint Size, const FRotator& Camera, bool bRecord, UTexture2D* DirtTexture)
	{
		const FString Where = FString::Printf(TEXT("%s/%s"), PlaceNames[Place], *SizeName(Size));
		const bool bLeak = LeakAt(Place);
		const bool bFirst = Size == Sizes[0];
		auto Add = [&](const FString& Name, TFunction<void(UDreamSkyStyle&)> Edit, TArray<TPair<const TCHAR*, int32>> Variables = {})
		{
			FShot Shot;
			Shot.Name = Prefix + Name + TEXT("/") + Where;
			Shot.Size = Size;
			Shot.Camera = Camera;
			Shot.Edit = MoveTemp(Edit);
			Shot.Variables = MoveTemp(Variables);
			Shot.bProfile = Place == 0 && bFirst && (Name == TEXT("A/Natural/Default") || Name == TEXT("A/None/Default"));
			Shots.Add(MoveTemp(Shot));
		};
		for (int32 Preset = 0; Preset < 4; ++Preset)
		{
			for (int32 Param = 0; Param < (bRecord ? 4 : 1); ++Param)
			{
				Add(FString::Printf(TEXT("A/%s/%s"), PresetNames[Preset], ParamNames[Param]), FlareEdit(Preset, Param, bLeak));
			}
		}
		Add(TEXT("Z"), FlareEdit(1, 0, bLeak), { { TEXT("DreamSky.LensFlare"), 0 } });
		if (bRecord)
		{
			for (int32 Forced = 1; Forced <= 3; ++Forced)
			{
				Add(FString::Printf(TEXT("B/%d"), Forced), FlareEdit(0, 0, bLeak), { { TEXT("DreamSky.LensFlare.Preset"), Forced } });
			}
			if (bFirst)
			{
				Add(TEXT("B/4"), FlareEdit(0, 0, bLeak), { { TEXT("DreamSky.LensFlare.Preset"), 4 } });
			}
		}
		if (!bRecord || bFirst)
		{
			for (int32 Preset = 1; Preset < 4; ++Preset)
			{
				if (Place <= 2)
				{
					Add(FString::Printf(TEXT("D/Ghosts0/%s"), PresetNames[Preset]), FlareEdit(Preset, 0, bLeak, [](UDreamSkyStyle& S) { S.LensFlare.Ghosts = 0.0f; }));
					Add(FString::Printf(TEXT("D/Halo0/%s"), PresetNames[Preset]), FlareEdit(Preset, 0, bLeak, [](UDreamSkyStyle& S) { S.LensFlare.Halo = 0.0f; }));
				}
				if (bLeak)
				{
					Add(FString::Printf(TEXT("D/LeakGhosts0/%s"), PresetNames[Preset]), FlareEdit(Preset, 0, bLeak, [](UDreamSkyStyle& S) { S.LensLeak.Ghosts = 0.0f; }));
				}
			}
		}
		if (Place == 0)
		{
			// The sun's own spikes and rays, each alone (against Z: nothing drawn).
			Add(TEXT("G/SunStar"), [](UDreamSkyStyle& S)
			{
				S.LensGlare.bEnabled = true;
				S.LensGlare.Star = 0.0f;
				S.LensGlare.Streak = 0.0f;
				S.LensGlare.SunRays = 0.0f;
			});
			Add(TEXT("G/SunRays"), [](UDreamSkyStyle& S)
			{
				S.LensGlare.bEnabled = true;
				S.LensGlare.Star = 0.0f;
				S.LensGlare.Streak = 0.0f;
				S.LensGlare.SunStar = 0.0f;
			});
		}
		if (Place == 3)
		{
			// The other effects of the flare's pass, the sun just outside the view: each alone, against all off.
			Add(TEXT("F/Off"), nullptr);
			Add(TEXT("F/LeakZero"), [](UDreamSkyStyle& S) { S.LensLeak.bEnabled = true; S.LensLeak.Intensity = 0.0f; });
			Add(TEXT("F/Dirt"), [](UDreamSkyStyle& S) { S.LensDirt.bEnabled = true; S.LensDirt.Texture = nullptr; S.LensDirt.WetTexture = nullptr; });
			Add(TEXT("F/DirtTexture"), [DirtTexture](UDreamSkyStyle& S) { S.LensDirt.bEnabled = true; S.LensDirt.Texture = DirtTexture; S.LensDirt.WetTexture = nullptr; });
			Add(TEXT("F/Veil"), [](UDreamSkyStyle& S) { S.LensLeak.bEnabled = true; S.LensLeak.Ghosts = 0.0f; S.LensLeak.Arc = 0.0f; });
			Add(TEXT("F/Arc"), [](UDreamSkyStyle& S) { S.LensLeak.bEnabled = true; S.LensLeak.Ghosts = 0.0f; S.LensLeak.Veil = 0.0f; });
		}
	}

	/** The lamp's pictures, at night (Record: all of them; the trial: those its checks need). */
	void AddLampShots(TArray<FShot>& Shots, FIntPoint Size, bool bRecord)
	{
		const FString Where = FString::Printf(TEXT("Lamp/%s"), *SizeName(Size));
		auto Add = [&](const FString& Name, TFunction<void(UDreamSkyStyle&)> Edit, TArray<TPair<const TCHAR*, int32>> Variables = {})
		{
			FShot Shot;
			Shot.Name = Name + TEXT("/") + Where;
			Shot.Size = Size;
			Shot.Camera = FRotator(42.0, 220.0, 0.0);
			Shot.Edit = MoveTemp(Edit);
			Shot.Variables = MoveTemp(Variables);
			Shots.Add(MoveTemp(Shot));
		};
		auto Glare = [](TFunction<void(FDreamSkyLensGlare&)> Change)
		{
			return [Change](UDreamSkyStyle& S)
			{
				S.LensGlare.bEnabled = true;
				if (Change)
				{
					Change(S.LensGlare);
				}
			};
		};
		if (bRecord)
		{
			Add(TEXT("G/Default"), Glare(nullptr));
			for (int32 Blades = 4; Blades <= 8; ++Blades)
			{
				Add(FString::Printf(TEXT("G/Blades%d"), Blades), Glare([Blades](FDreamSkyLensGlare& G) { G.Blades = Blades; }));
			}
			Add(TEXT("G/Rotation"), Glare([](FDreamSkyLensGlare& G) { G.Rotation = 40.0f; }));
			Add(TEXT("G/Threshold"), Glare([](FDreamSkyLensGlare& G) { G.Threshold = 2.0f; }));
			Add(TEXT("G/Knee"), Glare([](FDreamSkyLensGlare& G) { G.Knee = 0.9f; }));
			Add(TEXT("G/MaxBrightness"), Glare([](FDreamSkyLensGlare& G) { G.MaxBrightness = 60.0f; }));
			Add(TEXT("G/Star"), Glare([](FDreamSkyLensGlare& G) { G.Star = 2.0f; }));
			Add(TEXT("G/StarLength"), Glare([](FDreamSkyLensGlare& G) { G.StarLength = 0.15f; }));
			Add(TEXT("G/Streak"), Glare([](FDreamSkyLensGlare& G) { G.Streak = 1.0f; }));
			Add(TEXT("G/StreakLength"), Glare([](FDreamSkyLensGlare& G) { G.StreakLength = 0.4f; }));
			Add(TEXT("G/StreakTint"), Glare([](FDreamSkyLensGlare& G) { G.StreakTint = FLinearColor(1.0f, 0.6f, 0.3f); }));
		}
		Add(TEXT("G/StarOnly"), Glare([](FDreamSkyLensGlare& G) { G.Streak = 0.0f; G.SunStar = 0.0f; G.SunRays = 0.0f; }));
		Add(TEXT("G/StreakOnly"), Glare([](FDreamSkyLensGlare& G) { G.Star = 0.0f; G.SunStar = 0.0f; G.SunRays = 0.0f; }));
		Add(TEXT("G/PillarOnly"), [](UDreamSkyStyle& S) { S.LightPillars.bEnabled = true; }, { { TEXT("DreamSky.LightPillars.Ice"), 1 } });
		Add(TEXT("G/Off"), nullptr);
	}

	/** Changed pixels of two pictures, outside a circle round a bright point (radius: 4 % of the height). */
	int32 ChangedAround(const FHdrPicture& A, const FHdrPicture& B, const FVector2D& Point)
	{
		const double Radius = 0.04 * A.Size.Y;
		return CountChanged(A, B, [&Point, Radius](int32 X, int32 Y) { return FVector2D::DistSquared(FVector2D(X + 0.5, Y + 0.5), Point) > Radius * Radius; });
	}

	/**
	 * The checks of a place at a size (Prefix: a candidate's in the trial). bError: an error when one does not hold (Record);
	 * the trial only writes them down and goes on to the next candidate.
	 */
	bool CheckPlace(FRun& R, const FString& Prefix, int32 Place, FIntPoint Size, const FRotator& Camera, bool bError)
	{
		const FString Where = FString::Printf(TEXT("%s/%s"), PlaceNames[Place], *SizeName(Size));
		const FString Tag = Prefix + Where;
		auto Get = [&](const FString& Name) { return R.Find(Prefix + Name + TEXT("/") + Where); };
		bool bAll = true;
		auto Need = [&](const FString& What, bool bHolds) { bAll &= R.Check(Tag + TEXT(": ") + What, bHolds, bError); };

		const FWhere W = Locate(R.Sun, Camera, Size, R.Lens);
		FString Why;
		const bool bInPlace = IsInPlace(Place, W, R.Lens, Why);
		Need(TEXT("the sun is in its place: ") + Why, bInPlace);

		const FHdrPicture* Z = Get(TEXT("Z"));
		const int32 Total = Z ? Z->Pixels.Num() : 0;
		if (!Z)
		{
			Need(TEXT("Z taken"), false);
			return false;
		}
		const FHdrPicture* NonePicture = Get(TEXT("A/None/Default"));
		if (Place <= 2)
		{
			for (int32 Preset = 1; Preset < 4; ++Preset)
			{
				const FHdrPicture* A = Get(FString::Printf(TEXT("A/%s/Default"), PresetNames[Preset]));
				const int32 Flare = A ? CountChanged(*A, *Z, [](int32, int32) { return true; }) : -1;
				Need(FString::Printf(TEXT("%s shows a flare: %d of %d pixels changed against LensFlare 0 (1 %% wanted)"), PresetNames[Preset], Flare, Total),
					Flare >= 0 && int64(Flare) * 100 >= Total);
				const FHdrPicture* Ghosts = Get(FString::Printf(TEXT("D/Ghosts0/%s"), PresetNames[Preset]));
				if (A && Ghosts)
				{
					// (Along the line from the sun through the middle, 5 % of the height either side.)
					const FVector2D Sun = W.Pixel;
					const FVector2D Middle(0.5 * Size.X, 0.5 * Size.Y);
					const FVector2D Along = (Middle - Sun).GetSafeNormal();
					const double Band = 0.05 * Size.Y;
					const int32 All = CountChanged(*A, *Ghosts, [](int32, int32) { return true; });
					const int32 InBand = CountChanged(*A, *Ghosts, [&](int32 X, int32 Y)
					{
						const FVector2D P(X + 0.5, Y + 0.5);
						return FMath::Abs(FVector2D::CrossProduct(Along, P - Sun)) <= Band;
					});
					Need(FString::Printf(TEXT("%s has ghosts: %d pixels changed with Ghosts 0 (0.1 %% wanted), %d of them along the line from the sun through the middle (half wanted)"),
						PresetNames[Preset], All, InBand), All >= 0 && int64(All) * 1000 >= Total && int64(InBand) * 2 >= All);
				}
				else if (Size == Sizes[0] || !Prefix.IsEmpty())
				{
					Need(FString::Printf(TEXT("%s: the ghosts' pictures taken"), PresetNames[Preset]), false);
				}
				const FHdrPicture* Halo = Get(FString::Printf(TEXT("D/Halo0/%s"), PresetNames[Preset]));
				if (A && Halo)
				{
					if (Preset == 2)
					{
						const int32 Differ = CountDiffering(*A, *Halo);
						Need(FString::Printf(TEXT("Anamorphic has no halo: %d pixels differ with Halo 0 (none wanted)"), Differ), Differ == 0);
					}
					else
					{
						const int32 Halos = CountChanged(*A, *Halo, [](int32, int32) { return true; });
						Need(FString::Printf(TEXT("%s has a halo: %d pixels changed with Halo 0 (0.1 %% wanted)"), PresetNames[Preset], Halos), Halos >= 0 && int64(Halos) * 1000 >= Total);
					}
				}
			}
		}
		if (LeakAt(Place))
		{
			for (int32 Preset = 1; Preset < 4; ++Preset)
			{
				const FHdrPicture* A = Get(FString::Printf(TEXT("A/%s/Default"), PresetNames[Preset]));
				const FHdrPicture* Ghosts = Get(FString::Printf(TEXT("D/LeakGhosts0/%s"), PresetNames[Preset]));
				if (A && Ghosts)
				{
					const int32 Leak = CountChanged(*A, *Ghosts, [](int32, int32) { return true; });
					Need(FString::Printf(TEXT("%s's leak has ghosts: %d pixels changed with LensLeak.Ghosts 0 (0.1 %% wanted)"), PresetNames[Preset], Leak),
						Leak >= 0 && int64(Leak) * 1000 >= Total);
				}
				else if (Size == Sizes[0] || !Prefix.IsEmpty())
				{
					Need(FString::Printf(TEXT("%s: the leak's ghosts' pictures taken"), PresetNames[Preset]), false);
				}
			}
		}
		if (Place == 4)
		{
			for (int32 Preset = 1; Preset < 4; ++Preset)
			{
				const FHdrPicture* A = Get(FString::Printf(TEXT("A/%s/Default"), PresetNames[Preset]));
				// (Within FarOutTolerance: the pictures this way do not repeat to the bit.)
				const FDifference D = A ? CompareWithin(*A, *Z, FarOutTolerance) : FDifference();
				Need(FString::Printf(TEXT("%s draws nothing 20 degrees out, against LensFlare 0: %s"), PresetNames[Preset], *D.Describe(FarOutTolerance)), D.Within());
			}
		}
		if (Place <= 1)
		{
			const int32 Differ = NonePicture ? CountDiffering(*NonePicture, *Z) : -1;
			Need(FString::Printf(TEXT("None draws nothing: %d pixels differ from LensFlare 0 (none wanted)"), Differ), Differ == 0);
		}
		if (Place == 0)
		{
			for (const TCHAR* Name : { TEXT("SunStar"), TEXT("SunRays") })
			{
				const FHdrPicture* G = Get(FString::Printf(TEXT("G/%s"), Name));
				const int32 Count = G ? ChangedAround(*G, *Z, W.Pixel) : -1;
				Need(FString::Printf(TEXT("%s shows: %d pixels changed against nothing drawn, outside the sun's 4 %% (1 %% wanted)"), Name, Count),
					Count >= 0 && int64(Count) * 100 >= Total);
			}
		}
		if (Place == 3)
		{
			const FHdrPicture* Off = Get(TEXT("F/Off"));
			for (const TCHAR* Name : { TEXT("Dirt"), TEXT("DirtTexture"), TEXT("Veil"), TEXT("Arc") })
			{
				const FHdrPicture* F = Get(FString::Printf(TEXT("F/%s"), Name));
				const int32 Count = (F && Off) ? ChangedAround(*F, *Off, W.Pixel) : -1;
				Need(FString::Printf(TEXT("%s shows: %d pixels changed against all off (1 %% wanted)"), Name, Count), Count >= 0 && int64(Count) * 100 >= Total);
			}
			const FHdrPicture* Zero = Get(TEXT("F/LeakZero"));
			R.Check(Tag + FString::Printf(TEXT(": (written down only) the leak at intensity 0 against all off: %d pixels differ"), (Zero && Off) ? CountDiffering(*Zero, *Off) : -1), true, false);
		}
		return bAll;
	}

	/** The lamp's checks at a size: each glare alone shows outside the lamp. */
	bool CheckLamp(FRun& R, FIntPoint Size, bool bError)
	{
		const FString Where = FString::Printf(TEXT("Lamp/%s"), *SizeName(Size));
		const FHdrPicture* Off = R.Find(TEXT("G/Off/") + Where);
		bool bAll = true;
		for (const TCHAR* Name : { TEXT("StarOnly"), TEXT("StreakOnly"), TEXT("PillarOnly") })
		{
			const FHdrPicture* G = R.Find(FString::Printf(TEXT("G/%s/"), Name) + Where);
			const int32 Count = (G && Off) ? ChangedAround(*G, *Off, FVector2D(0.5 * Size.X, 0.5 * Size.Y)) : -1;
			const int32 Total = Off ? Off->Pixels.Num() : 0;
			bAll &= R.Check(FString::Printf(TEXT("%s: %s shows: %d of %d pixels changed against all off, outside the lamp's 4 %% (1 %% wanted)"), *Where, Name, Count, Total),
				Count >= 0 && int64(Count) * 100 >= Total, bError);
		}
		return bAll;
	}

	/** Drops the pictures whose names start so (once their checks are done). */
	void Forget(FRun& R, const FString& Ending)
	{
		for (auto It = R.Pictures.CreateIterator(); It; ++It)
		{
			if (It->Key.EndsWith(Ending))
			{
				It.RemoveCurrent();
			}
		}
	}

	FString Number(double V)
	{
		return FString::Printf(TEXT("%.9g"), V);
	}

	/** The sun and the lens as this run finds them: setup.txt's first lines. */
	TArray<FString> Situation(const FRun& R)
	{
		return {
			FString::Printf(TEXT("sun %s %s %s"), *Number(R.Sun.X), *Number(R.Sun.Y), *Number(R.Sun.Z)),
			FString::Printf(TEXT("elevation %s"), *Number(R.Elevation)),
			FString::Printf(TEXT("lens %s %s %s %s %s"), *Number(R.Lens.DiskDeg), *Number(R.Lens.HandoverDeg), *Number(R.Lens.FieldDeg), *Number(R.Lens.DirtFieldDeg), *Number(R.Lens.DirtAhead)),
		};
	}

	/** The compiled lens shaders' hashes and their parameters' (written down, not judged). */
	void WriteShaders(FRun& R)
	{
		const TCHAR* Names[] = { TEXT("FDreamSkyLensFlareMeasureCS"), TEXT("FDreamSkyLensFlarePS"), TEXT("FDreamSkyLensFringePS"), TEXT("FDreamSkyLensGlareBrightCS"),
			TEXT("FDreamSkyLensGlareStreakCS"), TEXT("FDreamSkyLensGlareAccumulateCS"), TEXT("FDreamSkyLensGlareCompositePS") };
		FGlobalShaderMap* Map = GetGlobalShaderMap(GMaxRHIShaderPlatform);
		for (const TCHAR* Name : Names)
		{
			FShaderType* Type = FindShaderTypeByName(FHashedName(Name));
			const TShaderRef<FShader> Shader = (Type && Map) ? Map->GetShader(Type, 0) : TShaderRef<FShader>();
			if (Shader.IsValid())
			{
				R.Write(TEXT("shaders.txt"), FString::Printf(TEXT("%s\t%s\t%016llx"), Name, *LexToString(static_cast<const FXxHash64&>(Shader->GetOutputHash())),
					(unsigned long long)Shader->ParameterMapInfo.Hash));
			}
			else
			{
				R.Write(TEXT("shaders.txt"), FString::Printf(TEXT("%s\tnot found%s"), Name, Type ? TEXT("") : TEXT(" (no such type)")));
			}
		}
	}

	/**
	 * Loads the map and sets the day: the clock stopped at DayHours, a clear sky, no lightning; the sky shows a copy of its
	 * style the pictures change. Then Body adds the run's steps.
	 */
	void Begin(FAutomationTestBase* Test, const TSharedRef<FRestore>& Restore, const TSharedRef<FRun>& Run, TFunction<void(FRun&)> Body)
	{
		GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = false;
		FAutomationEditorCommonUtils::LoadMap(SkyTestMap);
		WaitFrames(30);
		Then([Test, Restore, Run]()
		{
			UWorld* World = GEditor->GetEditorWorldContext().World();
			Run->World = World;
			Restore->Hold(World);
			GetMutableDefault<UDreamWeatherSettings>()->StrikesPerMinute = 0.0f;
			// No wind: what it moves runs on real time, which no clock stops (the ground fog's drift sums the wind's speed
			// times each frame's real length), so two pictures of one look would differ by the frames between them.
			if (!Run->Variables.Set(TEXT("DreamWind.Enable"), 0))
			{
				Test->AddError(TEXT("DreamWind.Enable 0 not set"));
			}
			Run->SetHours(DayHours);
			GEngine->Exec(World, TEXT("DreamWeather.Set WP_Clear 0"));
			UDreamSkySubsystem* Skies = World ? World->GetSubsystem<UDreamSkySubsystem>() : nullptr;
			ADreamSky* Sky = Skies ? Skies->GetSky() : nullptr;
			int32 Count = 0;
			for (TActorIterator<ADreamSky> It(World); It; ++It)
			{
				++Count;
			}
			if (!Test->TestTrue(FString::Printf(TEXT("one Dream Sky in the map (%d)"), Count), Sky && Count == 1))
			{
				return;
			}
			Run->Sky = Sky;
			Run->WasStyle = Sky->Style;
			Run->bWasDirty = World->GetOutermost()->IsDirty();
			UDreamSkyStyle* Copy = Sky->Style ? DuplicateObject<UDreamSkyStyle>(Sky->Style, GetTransientPackage()) : NewObject<UDreamSkyStyle>(GetTransientPackage());
			Copy->SetFlags(RF_Transient);
			Run->Style.Reset(Copy);
			FBase& B = Run->Base;
			B.Flare = Copy->LensFlare;
			B.Leak = Copy->LensLeak;
			B.Dirt = Copy->LensDirt;
			B.Glare = Copy->LensGlare;
			B.Pillars = Copy->LightPillars;
			B.OpticsSaturation = Copy->OpticsSaturation;
			Sky->Style = Copy;
			Run->Neutral();
			Sky->RefreshOverrides();
			Run->DirtTexture.Reset(MakeDirtTexture());
			GShaderCompilingManager->FinishAllCompilation();
			FlushRenderingCommands();
		});
		WaitFrames(120);
		Then([Run, Body]()
		{
			if (!Run->Sky.IsValid())
			{
				return;
			}
			UWorld* World = Run->World.Get();
			const UDreamWorldSubsystem* Clock = World->GetSubsystem<UDreamWorldSubsystem>();
			const UDreamSkySubsystem* Skies = World->GetSubsystem<UDreamSkySubsystem>();
			Run->Sun = Clock->GetCelestial().SunDirection.GetSafeNormal();
			Run->Elevation = Clock->GetCelestial().SunElevation;
			const UDreamSkyStyle& S = *Run->Style;
			FLens& L = Run->Lens;
			L.DiskDeg = FMath::Max(double(S.SunDiskSize) * Skies->GetLook().SunDiskScale, 0.05);
			L.HandoverDeg = FMath::Max(double(S.LensLeak.HandoverDegrees), 0.1);
			L.FieldDeg = FMath::Max(double(S.LensLeak.FieldDegrees), 1.0);
			L.DirtFieldDeg = FMath::Max(double(S.LensDirt.FieldDegrees), 1.0);
			L.DirtAhead = FMath::Clamp(double(S.LensDirt.AheadShare), 0.0, 1.0);
			WriteShaders(*Run);
			Run->Time.Begin(World);
			Body(*Run);
		});
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Run]() { return Run->Drain(); }));
		Then([Run]()
		{
			if (Run->Lamp.IsValid())
			{
				Run->Lamp->Destroy();
			}
			if (ADreamSky* Sky = Run->Sky.Get())
			{
				Sky->Style = Run->WasStyle.Get();
				Sky->RefreshOverrides();
				Sky->GetWorld()->GetOutermost()->SetDirtyFlag(Run->bWasDirty);
			}
			FString Said;
			const bool bTimeBack = Run->Time.End(Said);
			UE_LOG(LogTemp, Display, TEXT("DreamQA.Lens.Same: the world's time %s"), *Said);
			Run->Test->TestTrue(FString::Printf(TEXT("the world's time put back (%s)"), *Said), bTimeBack);
			Run->Variables.Restore();
			Run->Test->TestEqual(TEXT("console variables not as they were found"), Run->Variables.NotRestored(), FString());
			Run->Pictures.Reset();
			Run->Tasks.Reset();
		});
		Finish(Restore);
	}

	/** The night, and the lamp for its glare. */
	void AddNight(FRun& R)
	{
		R.Tasks.Add([&R]()
		{
			R.SetHours(NightHours);
			R.Lamp = SpawnLamp(R.World.Get());
			GShaderCompilingManager->FinishAllCompilation();
			return true;
		});
		R.Tasks.Add(Wait(120));
		R.Tasks.Add([&R]()
		{
			const UDreamWorldSubsystem* Clock = R.World.IsValid() ? R.World->GetSubsystem<UDreamWorldSubsystem>() : nullptr;
			R.NightElevation = Clock ? Clock->GetCelestial().SunElevation : 0.0;
			R.Check(FString::Printf(TEXT("(written down only) night: the sun %.3f degrees under the horizon"), -R.NightElevation), true, false);
			return true;
		});
	}

	bool Folder(FAutomationTestBase* Test, FString& Out)
	{
		if (!FParse::Value(FCommandLine::Get(), TEXT("DreamQALensSameOut="), Out) || Out.IsEmpty())
		{
			Test->AddError(TEXT("Give the folder for what it writes: -DreamQALensSameOut=<folder>."));
			return false;
		}
		if (IFileManager::Get().FileExists(*FPaths::Combine(Out, TEXT("pictures.txt"))))
		{
			Test->AddError(FString::Printf(TEXT("%s has pictures.txt already: give a new folder."), *Out));
			return false;
		}
		IFileManager::Get().MakeDirectory(*FPaths::Combine(Out, TEXT("raw")), true);
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQALensSameTrialTest, "DreamQA.Lens.Same.Trial", DreamQA::Flags)
bool FDreamQALensSameTrialTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	using namespace DreamQA::LensSame;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRun> Run = MakeShared<FRun>();
	Run->Test = this;
	if (!Folder(this, Run->Out))
	{
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	Begin(this, Restore, Run, [](FRun& R)
	{
		struct FPass
		{
			bool bPasses[NumPlaces][NumCandidates][2] = {};
			FRotator Cameras[NumPlaces][NumCandidates][2];
		};
		TSharedRef<FPass> Pass = MakeShared<FPass>();
		for (int32 Place = 0; Place < NumPlaces; ++Place)
		{
			for (int32 Index = 0; Index < NumCandidates; ++Index)
			{
				for (int32 SizeIndex = 0; SizeIndex < 2; ++SizeIndex)
				{
					const FIntPoint Size = Sizes[SizeIndex];
					const FRotator Camera = CameraFor(R.Sun, Candidate(Place, Index, Size, R.Lens));
					Pass->Cameras[Place][Index][SizeIndex] = Camera;
					const FString Prefix = FString::Printf(TEXT("c%d:"), Index);
					TArray<FShot> Shots;
					AddPlaceShots(Shots, Prefix, Place, Size, Camera, false, R.DirtTexture.Get());
					for (FShot& Shot : Shots)
					{
						Shot.bProfile = Shot.bProfile && Index == 0;
						R.Tasks.Add(Shoot(R, MoveTemp(Shot)));
					}
					R.Tasks.Add([&R, Pass, Place, Index, SizeIndex, Size, Camera, Prefix]()
					{
						Pass->bPasses[Place][Index][SizeIndex] = CheckPlace(R, Prefix, Place, Size, Camera, false);
						if (SizeIndex == 0)
						{
							R.Preview(Prefix + FString::Printf(TEXT("A/Natural/Default/%s/%s"), PlaceNames[Place], *SizeName(Size)),
								FString::Printf(TEXT("trial-%s-c%d.png"), PlaceNames[Place], Index));
						}
						Forget(R, FString::Printf(TEXT("/%s/%s"), PlaceNames[Place], *SizeName(Size)));
						return true;
					});
				}
			}
		}
		AddNight(R);
		for (const FIntPoint& Size : Sizes)
		{
			TArray<FShot> Shots;
			AddLampShots(Shots, Size, false);
			for (FShot& Shot : Shots)
			{
				R.Tasks.Add(Shoot(R, MoveTemp(Shot)));
			}
			R.Tasks.Add([&R, Size]()
			{
				CheckLamp(R, Size, true);
				Forget(R, TEXT("/Lamp/") + SizeName(Size));
				return true;
			});
		}
		R.Tasks.Add([&R, Pass]()
		{
			TArray<FString> Setup = Situation(R);
			Setup.Add(TEXT("night ") + Number(R.NightElevation));
			Setup.Add(TEXT("format ") + R.Format);
			for (int32 Place = 0; Place < NumPlaces; ++Place)
			{
				int32 Chosen = INDEX_NONE;
				for (int32 Index = 0; Index < NumCandidates && Chosen == INDEX_NONE; ++Index)
				{
					Chosen = Pass->bPasses[Place][Index][0] && Pass->bPasses[Place][Index][1] ? Index : INDEX_NONE;
				}
				if (!R.Check(FString::Printf(TEXT("%s: a camera whose pictures pass at both sizes (%d)"), PlaceNames[Place], Chosen), Chosen != INDEX_NONE, true))
				{
					continue;
				}
				Setup.Add(FString::Printf(TEXT("choice %s %d"), PlaceNames[Place], Chosen));
				for (int32 SizeIndex = 0; SizeIndex < 2; ++SizeIndex)
				{
					const FIntPoint Size = Sizes[SizeIndex];
					const FRotator& C = Pass->Cameras[Place][Chosen][SizeIndex];
					Setup.Add(FString::Printf(TEXT("camera %s %s %s %s %s"), PlaceNames[Place], *SizeName(Size), *Number(C.Pitch), *Number(C.Yaw), *Number(C.Roll)));
					const FWhere W = Locate(R.Sun, C, Size, R.Lens);
					// (What EvaluateLeak is given for it, in DreamQA.Lens.Same.Settings: the sun in the camera's frame, the
					// projection, the disk, the leak's field and handover, the dirt's field and its share ahead; radians.)
					Setup.Add(FString::Printf(TEXT("leak %s %s %s %s %s %s %s %s %s %s %s %s %s %s"), PlaceNames[Place], *SizeName(Size),
						*Number(W.View.X), *Number(W.View.Y), *Number(W.View.Z), *Number(W.ProjX), *Number(W.ProjY), *Number(W.Aspect),
						*Number(FMath::DegreesToRadians(R.Lens.DiskDeg)), *Number(FMath::DegreesToRadians(R.Lens.FieldDeg)), *Number(FMath::DegreesToRadians(R.Lens.HandoverDeg)),
						*Number(FMath::DegreesToRadians(R.Lens.DirtFieldDeg)), *Number(R.Lens.DirtAhead), *Number(W.OutsideDeg)));
				}
			}
			FFileHelper::SaveStringArrayToFile(Setup, *FPaths::Combine(R.Out, TEXT("setup.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			R.Check(FString::Printf(TEXT("pictures taken: %d"), R.Taken), true, false);
			return true;
		});
	});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamQALensSameRecordTest, "DreamQA.Lens.Same.Record", DreamQA::Flags)
bool FDreamQALensSameRecordTest::RunTest(const FString& Parameters)
{
	using namespace DreamQA;
	using namespace DreamQA::LensSame;
	if (!FApp::CanEverRender() || !GEditor)
	{
		AddWarning(TEXT("Needs the editor with a renderer (not -nullrhi)."));
		return true;
	}
	TSharedRef<FRun> Run = MakeShared<FRun>();
	Run->Test = this;
	FString SetupFile;
	TArray<FString> Setup;
	if (!FParse::Value(FCommandLine::Get(), TEXT("DreamQALensSameSetup="), SetupFile) || !FFileHelper::LoadFileToStringArray(Setup, *SetupFile))
	{
		AddError(TEXT("Give the cameras the trial kept: -DreamQALensSameSetup=<setup.txt>."));
		return true;
	}
	if (!Folder(this, Run->Out))
	{
		return true;
	}
	Run->bRaw = FParse::Param(FCommandLine::Get(), TEXT("DreamQALensSameRaw"));
	FParse::Value(FCommandLine::Get(), TEXT("DreamQALensSameAgainstRaw="), Run->AgainstRaw);
	FString AgainstFile;
	if (FParse::Value(FCommandLine::Get(), TEXT("DreamQALensSameAgainst="), AgainstFile))
	{
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *AgainstFile) || Lines.Num() == 0)
		{
			AddError(FString::Printf(TEXT("%s: not read"), *AgainstFile));
			return true;
		}
		for (const FString& Line : Lines)
		{
			TArray<FString> Fields;
			Line.ParseIntoArray(Fields, TEXT("\t"));
			if (Fields.Num() >= 3)
			{
				Run->Against.Add(Fields[0], Fields[2]);
			}
		}
	}
	// The cameras, as the trial wrote them (the 1920 x 1080 pictures are of 960 x 540's).
	TSharedRef<TMap<FString, FRotator>> Cameras = MakeShared<TMap<FString, FRotator>>();
	for (const FString& Line : Setup)
	{
		TArray<FString> F;
		Line.ParseIntoArrayWS(F);
		if (F.Num() == 6 && F[0] == TEXT("camera"))
		{
			Cameras->Add(F[1] + TEXT("/") + F[2], FRotator(FCString::Atod(*F[3]), FCString::Atod(*F[4]), FCString::Atod(*F[5])));
		}
	}
	if (!TestEqual(TEXT("cameras in the setup"), Cameras->Num(), NumPlaces * 2))
	{
		return true;
	}
	TSharedRef<FRestore> Restore = MakeShared<FRestore>();
	Begin(this, Restore, Run, [Cameras, Setup](FRun& R)
	{
		// The sun and the lens as the trial found them.
		const TArray<FString> Now = Situation(R);
		for (const FString& Line : Now)
		{
			R.Check(FString::Printf(TEXT("as in the trial: %s"), *Line), Setup.Contains(Line), true);
		}
		auto CameraOf = [Cameras](int32 Place, FIntPoint Size)
		{
			const FRotator* C = Cameras->Find(FString(PlaceNames[Place]) + TEXT("/") + SizeName(Size == Large ? Sizes[0] : Size));
			return C ? *C : FRotator::ZeroRotator;
		};
		for (int32 Place = 0; Place < NumPlaces; ++Place)
		{
			for (const FIntPoint& Size : Sizes)
			{
				const FRotator Camera = CameraOf(Place, Size);
				TArray<FShot> Shots;
				AddPlaceShots(Shots, FString(), Place, Size, Camera, true, R.DirtTexture.Get());
				for (FShot& Shot : Shots)
				{
					R.Tasks.Add(Shoot(R, MoveTemp(Shot)));
				}
				R.Tasks.Add([&R, Place, Size, Camera]()
				{
					const FString Where = FString::Printf(TEXT("/%s/%s"), PlaceNames[Place], *SizeName(Size));
					// The console's preset is the style's: 1..3 as each, 4 as 3.
					for (int32 Forced = 1; Forced <= 3; ++Forced)
					{
						const FHdrPicture* B = R.Find(FString::Printf(TEXT("B/%d"), Forced) + Where);
						const FHdrPicture* A = R.Find(FString::Printf(TEXT("A/%s/Default"), PresetNames[Forced]) + Where);
						if (Place == 4)
						{
							// (Within FarOutTolerance, as the place's own checks.)
							const FDifference D = (A && B) ? CompareWithin(*A, *B, FarOutTolerance) : FDifference();
							R.Check(FString::Printf(TEXT("%s: DreamSky.LensFlare.Preset %d is the style's %s: %s"), *Where, Forced, PresetNames[Forced], *D.Describe(FarOutTolerance)), D.Within(), true);
							continue;
						}
						const int32 Differ = (A && B) ? CountDiffering(*A, *B) : -1;
						R.Check(FString::Printf(TEXT("%s: DreamSky.LensFlare.Preset %d is the style's %s: %d pixels differ (none wanted)"), *Where, Forced, PresetNames[Forced], Differ), Differ == 0, true);
					}
					if (Size == Sizes[0])
					{
						const FHdrPicture* Four = R.Find(TEXT("B/4") + Where);
						const FHdrPicture* Three = R.Find(TEXT("B/3") + Where);
						if (Place == 4)
						{
							const FDifference D = (Four && Three) ? CompareWithin(*Four, *Three, FarOutTolerance) : FDifference();
							R.Check(FString::Printf(TEXT("%s: DreamSky.LensFlare.Preset 4 is 3: %s"), *Where, *D.Describe(FarOutTolerance)), D.Within(), true);
						}
						else
						{
							const int32 Differ = (Four && Three) ? CountDiffering(*Four, *Three) : -1;
							R.Check(FString::Printf(TEXT("%s: DreamSky.LensFlare.Preset 4 is 3: %d pixels differ (none wanted)"), *Where, Differ), Differ == 0, true);
						}
					}
					CheckPlace(R, FString(), Place, Size, Camera, true);
					Forget(R, Where);
					return true;
				});
			}
		}
		for (int32 Place = 0; Place < NumPlaces; ++Place)
		{
			for (int32 Preset = 0; Preset < 4; ++Preset)
			{
				FShot Shot;
				Shot.Name = FString::Printf(TEXT("H/%s/%s/%s"), PresetNames[Preset], PlaceNames[Place], *SizeName(Large));
				Shot.Size = Large;
				Shot.Camera = CameraOf(Place, Large);
				Shot.Edit = FlareEdit(Preset, 0, LeakAt(Place));
				R.Tasks.Add(Shoot(R, MoveTemp(Shot)));
			}
			R.Tasks.Add([&R, Place]() { Forget(R, FString::Printf(TEXT("/%s/%s"), PlaceNames[Place], *SizeName(Large))); return true; });
		}
		AddNight(R);
		for (const FIntPoint& Size : Sizes)
		{
			TArray<FShot> Shots;
			AddLampShots(Shots, Size, true);
			for (FShot& Shot : Shots)
			{
				R.Tasks.Add(Shoot(R, MoveTemp(Shot)));
			}
			R.Tasks.Add([&R, Size]()
			{
				CheckLamp(R, Size, true);
				Forget(R, TEXT("/Lamp/") + SizeName(Size));
				return true;
			});
		}
		R.Tasks.Add([&R]()
		{
			R.Check(FString::Printf(TEXT("pictures taken: %d (303 wanted)"), R.Taken), R.Taken == 303, true);
			R.Check(TEXT("format ") + R.Format, true, false);
			return true;
		});
	});
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
