// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "PageSettings.hpp"

class RaspStore;

template<typename T>
class BasicStringBuilder;

/**
 * Append the name of the page's weather overlay: its source and its
 * layer (e.g. "SkySight XC Speed", "EDL 1500 m").  Appends nothing if
 * the page has no overlay.
 *
 * @param with_layer false appends only the source
 */
void
AppendOverlayTitle(BasicStringBuilder<char> &builder,
                   const PageLayout &layout,
                   const RaspStore *rasp,
                   bool with_layer=true);

