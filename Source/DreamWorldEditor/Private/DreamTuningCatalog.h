// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * What the Dream World Panel shows, and where: its categories, and the cards in them (an effect each). This is the one
 * place a setting is put in a category; DreamWorld.Tuning.Catalog fails while one of them is left out.
 */
namespace DreamWorld::Tuning
{
	enum class ECategory : uint8
	{
		Common,
		Time,
		Sky,
		Clouds,
		Weather,
		Fog,
		Optics,
		Lens,
		NightSky,
		Wind,
		Ground,
		Sound,
		Quality,
		Count
	};

	FText CategoryName(ECategory Category);

	/** What a console variable does to a card's settings, and so which of its values leaves them alone. */
	enum class EVariableUse : uint8
	{
		/** 0 or more is used in place of the style's own; -1 is the style's own. */
		Replaces,
		/** Multiplies it: 1 is the style's own. */
		Scales,
		/** 0 turns it off; anything else is the style's own. */
		Allows,
		/** Not 0 draws a debug picture over the view. */
		Debugs,
	};

	struct FVariable
	{
		const TCHAR* Name = nullptr;
		EVariableUse Use = EVariableUse::Replaces;
		/** What it does when it is in the way. */
		FText Effect;

		/** Whether this value of it changes what the card's settings do. */
		bool Overrides(float Value) const;
	};

	/**
	 * An effect's card: a struct of the sky style (UDreamSkyStyle), its settings named here in the order they are shown.
	 * Settings of it named in neither list are shown last, as not sorted.
	 */
	struct FCard
	{
		/** The style's member that holds the settings, and the card's name in the code. */
		FName Member;
		ECategory Category = ECategory::Common;
		FText Title;
		/** The setting (a bool) that turns the effect on; none for the lens flare, which is on with any preset but None. */
		FName Switch;
		TArray<FName> Common;
		TArray<FName> Advanced;
		TArray<FVariable> Variables;

		FString PathOf(FName Property) const { return FString::Printf(TEXT("%s.%s"), *Member.ToString(), *Property.ToString()); }
	};

	const TArray<FCard>& GetCards();

	/** Whether any card is in this category (the others are not connected yet). */
	bool IsConnected(ECategory Category);

	/** The struct a card's settings are in, or null. */
	const UScriptStruct* StructOf(const FCard& Card, const UStruct* Style);

	/** Whether a property can be edited in a details panel at all. */
	bool IsEditable(const FProperty& Property);

	/** The card's settings that are in neither of its lists. */
	TArray<FName> FindUnsorted(const FCard& Card, const UStruct* Style);

	/**
	 * What is wrong with the cards, a line each: a lens setting of the style on no card (by its own category: "Lens ...",
	 * "Screen ..." and "Light Pillars"), one that is not sorted or on a card twice, a name that is no setting.
	 */
	TArray<FString> FindFaults(TConstArrayView<FCard> Cards, const UStruct* Style);

	/** The style's editable members that are on no card (the other categories', not connected yet). */
	TArray<FName> FindUnconnected(TConstArrayView<FCard> Cards, const UStruct* Style);

	/**
	 * A text the engine shows for a setting on a card, under the namespace and key it looks a translation up by: the
	 * setting's name (UObjectDisplayNames, "Struct:Property"), its tooltip (UObjectToolTips), or the name or tooltip of a
	 * value of its enum ("Enum.Value"). Source is its English as the engine reads it, which a translation has to have been
	 * made from. The plugin's own translations of them are in Content/Localization/DreamDynamicWorldPropertyNames and
	 * ...ToolTips, the engine's own keys, so a localization tool that gathers the engine's metadata finds the same ones.
	 */
	struct FFieldText
	{
		FString Namespace;
		FString Key;
		FString Source;
	};

	/** Those of every setting on the cards, sorted by namespace and key. */
	TArray<FFieldText> GatherFieldTexts(TConstArrayView<FCard> Cards, const UStruct* Style);
}
