// Copyright DreamMoon. All Rights Reserved.

#include "DreamTuningCatalog.h"

#include "UObject/EnumProperty.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "DreamTuning"

namespace DreamWorld::Tuning::CatalogImpl
{
	static FVariable MakeVariable(const TCHAR* Name, EVariableUse Use, const FText& Effect)
	{
		FVariable Variable;
		Variable.Name = Name;
		Variable.Use = Use;
		Variable.Effect = Effect;
		return Variable;
	}

	/** The one that sets an effect's strength, on or off in the style. */
	static FVariable MakeStrength(const TCHAR* Name)
	{
		return MakeVariable(Name, EVariableUse::Replaces,
			LOCTEXT("StrengthEffect", "it sets how strong the effect is (0 is none), whether or not it is enabled here"));
	}

	static TArray<FCard> MakeCards()
	{
		TArray<FCard> Cards;
		auto Add = [&Cards](FName Member, const FText& Title, FName Switch, TArray<FName> Common, TArray<FName> Advanced, TArray<FVariable> Variables)
		{
			FCard& Card = Cards.AddDefaulted_GetRef();
			Card.Member = Member;
			Card.Category = ECategory::Lens;
			Card.Title = Title;
			Card.Switch = Switch;
			Card.Common = MoveTemp(Common);
			Card.Advanced = MoveTemp(Advanced);
			Card.Variables = MoveTemp(Variables);
		};
		Add("LensFlare", LOCTEXT("LensFlareCard", "Lens Flare"), NAME_None,
			{ "Preset", "Intensity", "Threshold", "Tint" },
			{ "Ghosts", "Halo", "HaloRadius", "Dispersion" },
			{
				MakeVariable(TEXT("DreamSky.LensFlare"), EVariableUse::Scales, LOCTEXT("FlareScaleEffect", "it multiplies how bright the flare is (0 is none)")),
				MakeVariable(TEXT("DreamSky.LensFlare.Preset"), EVariableUse::Replaces,
					LOCTEXT("FlarePresetEffect", "it picks the preset (0 none, 1 natural, 2 anamorphic, 3 stylized), whatever is picked here")),
				MakeVariable(TEXT("DreamSky.LensFlare.Debug"), EVariableUse::Debugs, LOCTEXT("FlareDebugEffect", "it draws two debug bars over the view")),
			});
		Add("LensGlare", LOCTEXT("LensGlareCard", "Star Bursts and Streaks"), "bEnabled",
			{ "bEnabled", "Threshold", "Star", "StarLength", "Streak", "StreakLength" },
			{ "Knee", "MaxBrightness", "Blades", "Rotation", "StreakTint", "SunStar", "SunRays", "SunStarLength" },
			{ MakeStrength(TEXT("DreamSky.LensGlare")) });
		Add("LightPillars", LOCTEXT("LightPillarsCard", "Light Pillars"), "bEnabled",
			{ "bEnabled", "Intensity", "Length", "Tint" },
			{ "DownShare", "Width", "DarkFrom", "DarkBelow" },
			{
				MakeStrength(TEXT("DreamSky.LightPillars")),
				MakeVariable(TEXT("DreamSky.LightPillars.Ice"), EVariableUse::Replaces,
					LOCTEXT("PillarIceEffect", "it sets how much ice there is in the air for them, whatever the weather")),
			});
		Add("LensLeak", LOCTEXT("LensLeakCard", "Light Leaks"), "bEnabled",
			{ "bEnabled", "Intensity", "Veil", "Ghosts", "Arc" },
			{ "FieldDegrees", "HandoverDegrees", "ShadeDistance", "ShadeSeconds", "Fringe" },
			{
				MakeStrength(TEXT("DreamSky.LensLeak")),
				MakeVariable(TEXT("DreamSky.LensLeak.Fringe"), EVariableUse::Replaces,
					LOCTEXT("LeakFringeEffect", "it sets how far the leaking light parts the picture's colours, whatever Fringe is here")),
			});
		Add("LensDirt", LOCTEXT("LensDirtCard", "Lens Dirt"), "bEnabled",
			{ "bEnabled", "Intensity", "Scale", "Tint", "Texture" },
			{ "AheadShare", "FieldDegrees", "WetFull", "WetTexture" },
			{ MakeStrength(TEXT("DreamSky.LensDirt")) });
		Add("LensFog", LOCTEXT("LensFogCard", "Lens Fogging"), "bEnabled",
			{ "bEnabled", "Intensity", "Blur", "Whiten", "Tint" },
			{ "FogsAbove", "FullAbove", "IndoorTemperature", "WarmSeconds", "FormSeconds" },
			{
				MakeStrength(TEXT("DreamSky.LensFog")),
				MakeVariable(TEXT("DreamSky.LensFog.Amount"), EVariableUse::Replaces,
					LOCTEXT("FogAmountEffect", "it sets how fogged the lens is, whatever the weather")),
			});
		Add("LensSplash", LOCTEXT("LensSplashCard", "Lens Splashes"), "bEnabled",
			{ "bEnabled", "WaterSeconds", "MudSeconds", "SnowSeconds", "Refraction" },
			{ "SnowMeltSeconds", "MeltsAbove", "RainWashes", "MudTint", "MudOpacity", "SnowTint" },
			{ MakeVariable(TEXT("DreamSky.LensSplash"), EVariableUse::Allows, LOCTEXT("SplashEffect", "new splashes are ignored")) });
		Add("ScreenDroplets", LOCTEXT("ScreenDropletsCard", "Screen Droplets"), "bEnabled",
			{ "bEnabled", "Intensity", "DropSize", "Refraction" },
			{ "WetSeconds", "DrySeconds" },
			{ MakeStrength(TEXT("DreamSky.ScreenDroplets")) });
		Add("ScreenFrost", LOCTEXT("ScreenFrostCard", "Screen Frost"), "bEnabled",
			{ "bEnabled", "Intensity", "CrystalSize", "Blur", "Tint" },
			{ "Refraction", "StartsBelow", "FullBelow", "FreezeSeconds", "MeltSeconds", "LingerSeconds" },
			{ MakeStrength(TEXT("DreamSky.ScreenFrost")) });
		return Cards;
	}

	/** Whether a member of the style is the lens page's, by the category it is in there. */
	static bool IsLensMember(const FProperty& Member)
	{
		const FString& Category = Member.GetMetaData(TEXT("Category"));
		return Category.StartsWith(TEXT("Lens ")) || Category.StartsWith(TEXT("Screen ")) || Category == TEXT("Light Pillars");
	}
}

FText DreamWorld::Tuning::CategoryName(ECategory Category)
{
	switch (Category)
	{
	case ECategory::Common: return LOCTEXT("CategoryCommon", "Common");
	case ECategory::Time: return LOCTEXT("CategoryTime", "Time, Sun and Moon");
	case ECategory::Sky: return LOCTEXT("CategorySky", "Sky and Lighting");
	case ECategory::Clouds: return LOCTEXT("CategoryClouds", "Clouds");
	case ECategory::Weather: return LOCTEXT("CategoryWeather", "Weather and Particles");
	case ECategory::Fog: return LOCTEXT("CategoryFog", "Fog and Light Shafts");
	case ECategory::Optics: return LOCTEXT("CategoryOptics", "Atmospheric Optics");
	case ECategory::Lens: return LOCTEXT("CategoryLens", "Lens");
	case ECategory::NightSky: return LOCTEXT("CategoryNightSky", "Night Sky");
	case ECategory::Wind: return LOCTEXT("CategoryWind", "Wind");
	case ECategory::Ground: return LOCTEXT("CategoryGround", "Ground and Water");
	case ECategory::Sound: return LOCTEXT("CategorySound", "Sound");
	case ECategory::Quality: return LOCTEXT("CategoryQuality", "Quality and Performance");
	default: return FText::GetEmpty();
	}
}

bool DreamWorld::Tuning::FVariable::Overrides(float Value) const
{
	switch (Use)
	{
	case EVariableUse::Replaces: return Value >= 0.0f;
	case EVariableUse::Scales: return Value != 1.0f;
	case EVariableUse::Allows: return Value == 0.0f;
	case EVariableUse::Debugs: return Value != 0.0f;
	default: return false;
	}
}

const TArray<DreamWorld::Tuning::FCard>& DreamWorld::Tuning::GetCards()
{
	static const TArray<FCard> Cards = CatalogImpl::MakeCards();
	return Cards;
}

bool DreamWorld::Tuning::IsConnected(ECategory Category)
{
	return GetCards().ContainsByPredicate([Category](const FCard& Card) { return Card.Category == Category; });
}

const UScriptStruct* DreamWorld::Tuning::StructOf(const FCard& Card, const UStruct* Style)
{
	const FStructProperty* Member = Style ? CastField<FStructProperty>(Style->FindPropertyByName(Card.Member)) : nullptr;
	return Member ? Member->Struct.Get() : nullptr;
}

bool DreamWorld::Tuning::IsEditable(const FProperty& Property)
{
	return Property.HasAnyPropertyFlags(CPF_Edit) && !Property.HasAnyPropertyFlags(CPF_EditConst | CPF_Deprecated);
}

TArray<FName> DreamWorld::Tuning::FindUnsorted(const FCard& Card, const UStruct* Style)
{
	TArray<FName> Out;
	if (const UScriptStruct* Struct = StructOf(Card, Style))
	{
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			if (IsEditable(**It) && !Card.Common.Contains(It->GetFName()) && !Card.Advanced.Contains(It->GetFName()))
			{
				Out.Add(It->GetFName());
			}
		}
	}
	return Out;
}

TArray<FString> DreamWorld::Tuning::FindFaults(TConstArrayView<FCard> Cards, const UStruct* Style)
{
	using namespace CatalogImpl;
	TArray<FString> Faults;
	TSet<FName> Members;
	for (const FCard& Card : Cards)
	{
		bool bAlready = false;
		Members.Add(Card.Member, &bAlready);
		if (bAlready)
		{
			Faults.Add(FString::Printf(TEXT("%s has two cards"), *Card.Member.ToString()));
		}
		const UScriptStruct* Struct = StructOf(Card, Style);
		if (!Struct)
		{
			Faults.Add(FString::Printf(TEXT("%s is no struct of the style"), *Card.Member.ToString()));
			continue;
		}
		TSet<FName> Seen;
		TArray<FName> Listed = Card.Common;
		Listed.Append(Card.Advanced);
		for (const FName& Name : Listed)
		{
			const FProperty* Property = Struct->FindPropertyByName(Name);
			if (!Property || !IsEditable(*Property))
			{
				Faults.Add(FString::Printf(TEXT("%s is no setting"), *Card.PathOf(Name)));
			}
			bool bTwice = false;
			Seen.Add(Name, &bTwice);
			if (bTwice)
			{
				Faults.Add(FString::Printf(TEXT("%s is on its card twice"), *Card.PathOf(Name)));
			}
		}
		for (const FName& Name : FindUnsorted(Card, Style))
		{
			Faults.Add(FString::Printf(TEXT("%s is not sorted"), *Card.PathOf(Name)));
		}
		if (!Card.Switch.IsNone() && (!CastField<FBoolProperty>(Struct->FindPropertyByName(Card.Switch)) || !Card.Common.Contains(Card.Switch)))
		{
			Faults.Add(FString::Printf(TEXT("%s does not turn its effect on, or is not among its common settings"), *Card.PathOf(Card.Switch)));
		}
	}
	for (TFieldIterator<FProperty> It(Style); It; ++It)
	{
		if (IsEditable(**It) && IsLensMember(**It) && !Members.Contains(It->GetFName()))
		{
			Faults.Add(FString::Printf(TEXT("%s has no card"), *It->GetName()));
		}
	}
	return Faults;
}

TArray<FName> DreamWorld::Tuning::FindUnconnected(TConstArrayView<FCard> Cards, const UStruct* Style)
{
	TArray<FName> Out;
	for (TFieldIterator<FProperty> It(Style); It; ++It)
	{
		const FName Name = It->GetFName();
		if (IsEditable(**It) && !Cards.ContainsByPredicate([Name](const FCard& Card) { return Card.Member == Name; }))
		{
			Out.Add(Name);
		}
	}
	return Out;
}

TArray<DreamWorld::Tuning::FFieldText> DreamWorld::Tuning::GatherFieldTexts(TConstArrayView<FCard> Cards, const UStruct* Style)
{
	static const FString Names = TEXT("UObjectDisplayNames");
	static const FString ToolTips = TEXT("UObjectToolTips");
	static const FName NAME_ToolTip(TEXT("ToolTip"));
	static const FName NAME_Hidden(TEXT("Hidden"));
	auto SourceOf = [](const FText& Text)
	{
		const FString* Source = FTextInspector::GetSourceString(Text);
		return Source ? *Source : Text.ToString();
	};

	TMap<TPair<FString, FString>, FString> Found;
	TSet<const UEnum*> Enums;
	for (const FCard& Card : Cards)
	{
		const UScriptStruct* Struct = StructOf(Card, Style);
		if (!Struct)
		{
			continue;
		}
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			const FProperty& Property = **It;
			if (!IsEditable(Property))
			{
				continue;
			}
			// (As FField::GetDisplayNameText and GetToolTipText look them up.)
			const FString Key = Property.GetFullGroupName(false);
			Found.Add({ Names, Key }, SourceOf(Property.GetDisplayNameText()));
			if (const FString ToolTip = Property.GetMetaData(NAME_ToolTip); !ToolTip.IsEmpty())
			{
				Found.Add({ ToolTips, Key }, ToolTip);
			}
			const FEnumProperty* EnumProperty = CastField<FEnumProperty>(&Property);
			const FByteProperty* ByteProperty = CastField<FByteProperty>(&Property);
			const UEnum* Enum = EnumProperty ? EnumProperty->GetEnum() : ByteProperty ? ByteProperty->Enum.Get() : nullptr;
			if (!Enum || Enums.Contains(Enum))
			{
				continue;
			}
			Enums.Add(Enum);
			const int32 Count = Enum->ContainsExistingMax() ? Enum->NumEnums() - 1 : Enum->NumEnums();
			for (int32 Index = 0; Index < Count; ++Index)
			{
				if (Enum->HasMetaData(*NAME_Hidden.ToString(), Index))
				{
					continue;
				}
				// (As UEnum::GetDisplayNameTextByIndex and GetToolTipTextByIndex look them up.)
				const FString ValueKey = Enum->GetFullGroupName(false) + TEXT(".") + Enum->GetNameStringByIndex(Index);
				Found.Add({ Names, ValueKey }, SourceOf(Enum->GetDisplayNameTextByIndex(Index)));
				if (const FString ToolTip = Enum->GetMetaData(*NAME_ToolTip.ToString(), Index); !ToolTip.IsEmpty())
				{
					Found.Add({ ToolTips, ValueKey }, ToolTip);
				}
			}
		}
	}

	TArray<FFieldText> Out;
	for (const TPair<TPair<FString, FString>, FString>& Entry : Found)
	{
		Out.Add({ Entry.Key.Key, Entry.Key.Value, Entry.Value });
	}
	Out.Sort([](const FFieldText& A, const FFieldText& B)
	{
		const int32 Namespace = A.Namespace.Compare(B.Namespace, ESearchCase::CaseSensitive);
		return Namespace != 0 ? Namespace < 0 : A.Key.Compare(B.Key, ESearchCase::CaseSensitive) < 0;
	});
	return Out;
}

#undef LOCTEXT_NAMESPACE
