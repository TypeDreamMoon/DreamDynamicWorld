// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamSkyTypes.h"
#include "DreamSkyDirecting.h"

class UDreamSkyStyle;

/**
 * What the Dream World Panel shows, and where: its categories, and the cards in them (an effect each). This is the one
 * place a setting is put in a category; DreamWorld.Tuning.Catalog fails while one of the sky style's is left out.
 */
namespace DreamWorld::Tuning
{
	enum class ECategory : uint8
	{
		Common,
		/** The tiers of every directed effect, together (a view of them: each is kept on its own card). */
		Directing,
		/** The moments (sky modifiers) in effect now and where they hold the sun: a page of what the sky is doing, not of
		 *  settings (a modifier's are kept on its asset). */
		Moments,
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

	/** Where a setting is kept, and so who else it changes. */
	enum class ELayer : uint8
	{
		/** The sky's style asset: every sky with that style. */
		Style,
		/** The project settings (DefaultGame.ini): the whole project. */
		Project,
		/** The Dream Sky in the level: that level. */
		Level,
	};

	FText LayerName(ELayer Layer);
	/** What a card's tag for it says when pointed at. */
	FText LayerToolTip(ELayer Layer);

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
	 * Settings of a card from one place: a struct of the owner (the style, a project settings class or the level's Dream
	 * Sky), or settings of the owner's own. Each part is a details view of its own on the card.
	 */
	struct FPart
	{
		ELayer Layer = ELayer::Style;
		/** Project: the settings class (its class defaults are what is edited), as "/Script/Module.Class". */
		FString Settings;
		/** Level: the class of the actor in the level whose settings these are, as "/Script/Module.Class"; none: the
		 *  Dream Sky. A level without one shows none of them. */
		FString Actor;
		/** The members, from the owner, that lead to the struct the settings are in ("Clock.Celestial"); none: they are
		 *  the owner's own. */
		FString Struct;
		/** The settings, in the order they are shown. */
		TArray<FName> Common;
		TArray<FName> Advanced;
		/** The struct's settings on neither list are advanced ones, not "not sorted". */
		bool bRestAdvanced = false;
		/** The level's overrides of the style's settings on the card (with their own switches): shown while the card's
		 *  "Override in This Level" is on. */
		bool bOverrides = false;
		/** Shown only while the sky draws its clouds with this look. */
		TOptional<EDreamSkyCloudLook> Look;

		/** A setting's path from the owner. */
		FString PathOf(FName Property) const;
		/** What a star on it is kept as: the style's settings by their path (as they always were), the others by where. */
		FString KeyOf(FName Property) const;
		/** The class of what it edits (null for settings whose module is not loaded). */
		const UClass* OwnerClass() const;
		/** The struct its settings are in: OwnerClass, or the struct Struct leads to. */
		const UStruct* SettingsStruct() const;
		/** Its settings: the lists', then the rest of the struct's when bRestAdvanced. */
		TArray<FName> All() const;
	};

	/** An effect's card. */
	struct FCard
	{
		/** The card's name in the code (for the style's effects, the style's member that holds the settings). */
		FName Member;
		ECategory Category = ECategory::Common;
		FText Title;
		/** The setting (a bool of the first part) that turns the effect on; none for an effect that has none, or for the
		 *  lens flare, which is on with any preset but None. */
		FName Switch;
		TArray<FPart> Parts;
		TArray<FVariable> Variables;
		/** Its title has a menu for the Dream Sky's Cloud Look. */
		bool bLookMenu = false;
		/** The setting of its first part that directs the effect (an FDreamSkyDirecting of the style), first on the card
		 *  and on the Directing page; none for an effect that is not directed. Found in the settings, not listed. */
		FName Directing;

		bool IsDirected() const { return !Directing.IsNone(); }

		/** A setting's path in its first part (the effect's struct). */
		FString PathOf(FName Property) const { return Parts.IsEmpty() ? Property.ToString() : Parts[0].PathOf(Property); }
		/** Whether it has the level's overrides. */
		bool HasOverrides() const;
		/** The places its settings are kept, but for the overrides, in the order of its parts. */
		TArray<ELayer> GetLayers() const;
	};

	const TArray<FCard>& GetCards();

	/** Whether any card is in this category (the others are not connected yet); the Directing page, while a card is directed. */
	bool IsConnected(ECategory Category);

	/** Whether a setting directs an effect: an FDreamSkyDirecting. */
	bool IsDirecting(const FProperty& Property);

	/** Whether a setting is the looks of the sky's layers (an FDreamSkyLayerLooks): a card of its own on the Directing page. */
	bool IsLayerLooks(const FProperty& Property);

	/** Whether a setting is one layer's look (an EDreamSkyLayerLook): a row of choices. */
	bool IsLayerLook(const FProperty& Property);

	/** A directed card's directing in a style; null for a card that is not directed. */
	FDreamSkyDirecting* DirectingOf(UDreamSkyStyle& Style, const FCard& Card);

	/** The effect a directed card's directing directs (Num for a card that is not directed). */
	EDreamSkyDirected EffectOf(const FCard& Card);

	/** The struct the first part of a card is in, or null. */
	const UScriptStruct* StructOf(const FCard& Card, const UStruct* Style);

	/** Whether a property can be edited in a details view at all. */
	bool IsEditable(const FProperty& Property);

	/** A property by its path from a struct ("Celestial.Latitude"), and the members that lead to it; null when there is none. */
	FProperty* FindByPath(const UStruct* Owner, const FString& Path, TArray<FProperty*>* Chain = nullptr);

	/** The settings of a style part's struct on neither of its lists. None for the owner's own settings, which go on no list, nor for the
	 *  level's and the project's: their structs are shared between cards, each showing what is on its lists alone. */
	TArray<FName> FindUnsorted(const FPart& Part);

	/**
	 * What is wrong with the cards, a line each: a setting of the style on no card, or on two; one that is not sorted or
	 * on a card twice; a name that is no setting; a part of nothing.
	 */
	TArray<FString> FindFaults(TConstArrayView<FCard> Cards, const UStruct* Style);

	/**
	 * The settings of the project's and the level's that are on no card, a line each ("DreamWeatherSettings:Rates.WetHours
	 * is on no card"): every editable setting of a settings class or actor some card shows, and of every struct of it a
	 * card shows settings of, is on a card (a struct's on the cards together), or under one shown whole, or among
	 * GetNotOnPanel. The level's overrides are the style's settings again, and are not counted.
	 */
	TArray<FString> FindUncovered(TConstArrayView<FCard> Cards);

	/** The project's and the level's settings left off the panel, by where and path ("DreamSky:SkyMaterial"). */
	const TArray<FString>& GetNotOnPanel();

	/** The style's editable members that are on no card. */
	TArray<FName> FindUnconnected(TConstArrayView<FCard> Cards, const UStruct* Style);

	/** The bool that turns a level override on: the value's inline edit condition ("bOverride_..."); null for none. */
	const FBoolProperty* FindOverrideSwitch(const FProperty& Value);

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
	TArray<FFieldText> GatherFieldTexts(TConstArrayView<FCard> Cards);
}
