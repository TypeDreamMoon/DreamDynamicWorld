// Copyright DreamMoon. All Rights Reserved.

#pragma once

/**
 * DreamDynamicWorld's public interface: the one header a plugin or a project that uses DreamDynamicWorld includes.
 *
 *   PrivateDependencyModuleNames.Add("DreamDynamicWorldInterface");
 *   #include "DreamDynamicWorldInterface.h"
 *   if (UDDWInterfaceSubsystem* DDW = UDDWInterfaceSubsystem::Get(this)) { const float Season = DDW->GetSeason(); }
 *
 * Its headers include the engine's alone, its types are its own (DDW prefix), and its units are the engine's: cm, cm/s,
 * seconds, hours for the time of day, degrees Celsius, 0..1. Call it on the game thread, except FDDWWindSnapshot.
 *
 * It only grows: DREAMDYNAMICWORLD_INTERFACE_VERSION goes up with what is added; nothing is renamed or changes meaning
 * (a change that would break comes as a new name, the old one kept a version longer). Check what you need with
 * #if DREAMDYNAMICWORLD_INTERFACE_VERSION >= N at compile time, UDDWInterfaceLibrary::GetInterfaceVersion() at run time.
 */
#define DREAMDYNAMICWORLD_INTERFACE_VERSION 1

#include "DDWInterfaceTypes.h"
#include "DDWWindSnapshot.h"
#include "DDWInterfaceLibrary.h"
#include "DDWInterfaceSubsystem.h"
