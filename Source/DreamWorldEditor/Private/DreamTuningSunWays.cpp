// Copyright DreamMoon. All Rights Reserved.

#include "DreamTuningSunWays.h"

#include "DreamSkyModifier.h"
#include "DreamSkySubsystem.h"
#include "DreamWorldCelestial.h"
#include "DreamWorldSubsystem.h"
#include "DreamWorldSunSplit.h"

#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/StyleColors.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "DreamTuning"

namespace DreamWorld::Tuning::SunWays
{
	/** The three ways, in FDreamSunSplit::EWay's order: each its colour on the compass, its name, its modifier field. */
	enum class EWay : uint8 { Picture, SceneLight, Air, Num };

	static const FDreamSkySunWay& WayOf(const FDreamSkySunSplit& Split, EWay Way)
	{
		return Way == EWay::Picture ? Split.Picture : Way == EWay::SceneLight ? Split.SceneLight : Split.CloudsFog;
	}

	static FLinearColor ColourOf(EWay Way)
	{
		// (Muted: amber the picture's, warm white the light's, a grey-blue the air's.)
		return Way == EWay::Picture ? FLinearColor(0.95f, 0.62f, 0.22f) : Way == EWay::SceneLight ? FLinearColor(0.92f, 0.9f, 0.82f) : FLinearColor(0.45f, 0.65f, 0.9f);
	}

	static FText NameOf(EWay Way)
	{
		return Way == EWay::Picture ? LOCTEXT("SunWayPicture", "The picture's sun")
			: Way == EWay::SceneLight ? LOCTEXT("SunWaySceneLight", "The sun light")
			: LOCTEXT("SunWayAir", "The clouds' and the fog's sun");
	}

	static FVector DirectionOf(const FDreamCelestialState& C, EWay Way)
	{
		return Way == EWay::Picture ? C.SunDiskDirection : Way == EWay::SceneLight ? C.SunDirection : C.AirSunDirection;
	}

	static double DegreesApart(const FVector& A, const FVector& B)
	{
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(A.GetSafeNormal(), B.GetSafeNormal()), -1.0, 1.0)));
	}

	/** The modifier on top that moves a way now (in the stack's order, the last that does). */
	static const FDreamSkyModifierView* MovedBy(const TArray<FDreamSkyModifierView>& Stack, EWay Way)
	{
		const FDreamSkyModifierView* Top = nullptr;
		for (const FDreamSkyModifierView& View : Stack)
		{
			if (View.Modifier && View.Modifier->Settings.bOverride_SunSplit && View.Alpha > 0.0f
				&& WayOf(View.Modifier->Settings.SunSplit, Way).Mode != EDreamSkySunFollow::Follow)
			{
				Top = &View;
			}
		}
		return Top;
	}

	FText Describe(const UDreamWorldSubsystem& Clock, const UDreamSkySubsystem* Sky)
	{
		const FDreamCelestialState& C = Clock.GetCelestial();
		const TArray<FDreamSkyModifierView> Stack = Sky ? Sky->GetModifierStack() : TArray<FDreamSkyModifierView>();
		FNumberFormattingOptions OneDecimal;
		OneDecimal.SetMaximumFractionalDigits(1);
		TArray<FText> Lines;
		for (int32 Index = 0; Index < int32(EWay::Num); ++Index)
		{
			const EWay Way = EWay(Index);
			const FDreamSkyModifierView* By = MovedBy(Stack, Way);
			const double Apart = DegreesApart(DirectionOf(C, Way), C.SunMainDirection);
			// (Moved with no modifier moving it: the console's DreamSky.SunSplit.)
			Lines.Add(!By && Apart < 0.01 ? FText::Format(LOCTEXT("SunWayFollows", "{0}: follows the sun."), NameOf(Way))
				: !By ? FText::Format(LOCTEXT("SunWayConsole", "{0}: {1}° from where the sun is, moved from the console."), NameOf(Way), FText::AsNumber(Apart, &OneDecimal))
				: FText::Format(LOCTEXT("SunWayMoved", "{0}: {1}° from where the sun is, moved by {2} ({3})."), NameOf(Way),
					FText::AsNumber(Apart, &OneDecimal), FText::FromName(By->Modifier->GetFName()), FText::AsPercent(By->Alpha)));
		}
		return FText::Join(FText::FromString(TEXT("\n")), Lines);
	}

	FText DescribeSplit(const FDreamSkySunSplit& Split)
	{
		TArray<FText> Moved;
		for (int32 Index = 0; Index < int32(EWay::Num); ++Index)
		{
			const FDreamSkySunWay& W = WayOf(Split, EWay(Index));
			const FText Azimuth = FText::AsNumber(FMath::RoundToInt(W.Azimuth));
			const FText Elevation = FText::AsNumber(FMath::RoundToInt(W.Elevation));
			const FText Name = Index == int32(EWay::Picture) ? LOCTEXT("SunSplitPicture", "the picture's")
				: Index == int32(EWay::SceneLight) ? LOCTEXT("SunSplitSceneLight", "the light's") : LOCTEXT("SunSplitAir", "the clouds' and the fog's");
			if (W.Mode == EDreamSkySunFollow::Offset)
			{
				Moved.Add(FText::Format(LOCTEXT("SunSplitOffset", "{0} {1}° round, {2}° up"), Name, Azimuth, Elevation));
			}
			else if (W.Mode == EDreamSkySunFollow::Place)
			{
				Moved.Add(W.Frame == EDreamSkySunFrame::FromView
					? FText::Format(LOCTEXT("SunSplitPlaceView", "{0} at {1}° from the view, {2}° up"), Name, Azimuth, Elevation)
					: FText::Format(LOCTEXT("SunSplitPlace", "{0} at {1}° from north, {2}° up"), Name, Azimuth, Elevation));
			}
		}
		return Moved.IsEmpty() ? FText::GetEmpty()
			: FText::Format(LOCTEXT("SunSplitParts", "parts the sun: {0}"), FText::Join(LOCTEXT("SunSplitSeparator", ", "), Moved));
	}

	FName PartedBy(const UDreamSkySubsystem* Sky)
	{
		const TArray<FDreamSkyModifierView> Stack = Sky ? Sky->GetModifierStack() : TArray<FDreamSkyModifierView>();
		const FDreamSkyModifierView* Top = nullptr;
		for (int32 Index = 0; Index < int32(EWay::Num); ++Index)
		{
			const FDreamSkyModifierView* By = MovedBy(Stack, EWay(Index));
			Top = By && (!Top || By > Top) ? By : Top;
		}
		return Top ? Top->Modifier->GetFName() : NAME_None;
	}

	/** The sun and its ways seen from above: north up, the zenith in the middle, the horizon the rim (a little under it
	 *  outside the rim). The sun where it is a dot; each way a ring round where it is, the rings of different sizes so
	 *  that ways in one place all show. */
	class SDreamSunCompass : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SDreamSunCompass) {}
			SLATE_ATTRIBUTE(const UDreamWorldSubsystem*, Clock)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			Clock = Args._Clock;
		}

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			return FVector2D(180.0, 180.0);
		}

		// (Drawn anew each frame: the sun moves with the clock.)
		virtual bool ComputeVolatility() const override
		{
			return true;
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override
		{
			const FVector2D Size = Geometry.GetLocalSize();
			const FVector2D Centre = Size * 0.5;
			const double Rim = FMath::Max(FMath::Min(Size.X, Size.Y) * 0.5 - 16.0, 10.0);
			const FLinearColor Faint = FStyleColors::Foreground.GetSpecifiedColor().CopyWithNewOpacity(0.25f);
			auto Ring = [&](const FVector2D& At, double Radius, const FLinearColor& Colour, float Thickness, int32 OnLayer)
			{
				TArray<FVector2D> Points;
				const int32 Steps = Radius > 20.0 ? 64 : 20;
				for (int32 Step = 0; Step <= Steps; ++Step)
				{
					const double A = 2.0 * UE_DOUBLE_PI * Step / Steps;
					Points.Add(At + FVector2D(FMath::Cos(A), FMath::Sin(A)) * Radius);
				}
				FSlateDrawElement::MakeLines(Out, OnLayer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Colour, true, Thickness);
			};
			Ring(Centre, Rim, FStyleColors::Foreground.GetSpecifiedColor().CopyWithNewOpacity(0.6f), 1.0f, Layer);
			Ring(Centre, Rim * 2.0 / 3.0, Faint, 1.0f, Layer);
			Ring(Centre, Rim / 3.0, Faint, 1.0f, Layer);
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), { Centre - FVector2D(Rim, 0.0), Centre + FVector2D(Rim, 0.0) }, ESlateDrawEffect::None, Faint);
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), { Centre - FVector2D(0.0, Rim), Centre + FVector2D(0.0, Rim) }, ESlateDrawEffect::None, Faint);
			const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", 8);
			const FVector2D NSize = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(TEXT("N"), Font);
			FSlateDrawElement::MakeText(Out, Layer, Geometry.ToPaintGeometry(NSize, FSlateLayoutTransform(Centre - FVector2D(NSize.X * 0.5, Rim + NSize.Y + 1.0))),
				FString(TEXT("N")), Font, ESlateDrawEffect::None, FStyleColors::Foreground.GetSpecifiedColor());

			const UDreamWorldSubsystem* World = Clock.Get();
			if (!World)
			{
				return Layer;
			}
			const FDreamCelestialState& C = World->GetCelestial();
			const double NorthYaw = World->GetCelestialSettings().NorthYaw;
			auto Place = [&](const FVector& Direction)
			{
				const double Elevation = FMath::Clamp(DreamWorld::Celestial::ElevationOf(Direction), -20.0, 90.0);
				const double Azimuth = FMath::DegreesToRadians(DreamWorld::Celestial::AzimuthOf(Direction, NorthYaw));
				const double R = Rim * (90.0 - Elevation) / 90.0;
				return Centre + FVector2D(FMath::Sin(Azimuth), -FMath::Cos(Azimuth)) * R;
			};
			const FVector2D Main = Place(C.SunMainDirection);
			FSlateDrawElement::MakeBox(Out, Layer + 1, Geometry.ToPaintGeometry(FVector2D(6.0, 6.0), FSlateLayoutTransform(Main - FVector2D(3.0, 3.0))),
				FAppStyle::GetBrush("WhiteBrush"), ESlateDrawEffect::None, FStyleColors::Foreground.GetSpecifiedColor());
			for (int32 Index = 0; Index < int32(EWay::Num); ++Index)
			{
				const FVector2D At = Place(DirectionOf(C, EWay(Index)));
				if (FVector2D::Distance(At, Main) > 1.0)
				{
					FSlateDrawElement::MakeLines(Out, Layer + 1, Geometry.ToPaintGeometry(), { Main, At }, ESlateDrawEffect::None, ColourOf(EWay(Index)).CopyWithNewOpacity(0.5f));
				}
				Ring(At, 6.0 + 4.0 * Index, ColourOf(EWay(Index)), 2.0f, Layer + 2);
			}
			return Layer + 2;
		}

	private:
		TAttribute<const UDreamWorldSubsystem*> Clock;
	};

	TSharedRef<SWidget> MakeCompass(TAttribute<const UDreamWorldSubsystem*> Clock)
	{
		TSharedRef<SVerticalBox> Legend = SNew(SVerticalBox);
		for (int32 Index = 0; Index < int32(EWay::Num); ++Index)
		{
			Legend->AddSlot().AutoHeight().Padding(0.0f, 1.0f)
			[
				SNew(STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
				.ColorAndOpacity(FSlateColor(ColourOf(EWay(Index))))
				.Text(FText::Format(LOCTEXT("SunWayLegend", "○ {0}"), NameOf(EWay(Index))))
			];
		}
		Legend->AddSlot().AutoHeight().Padding(0.0f, 1.0f)
		[
			SNew(STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
			.Text(LOCTEXT("SunWayLegendMain", "■ Where the sun is (the clock's, or held)"))
		];
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 12.0f, 0.0f)
			[
				SNew(SDreamSunCompass).Clock(MoveTemp(Clock))
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[
				Legend
			];
	}
}

#undef LOCTEXT_NAMESPACE
