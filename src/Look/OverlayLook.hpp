// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "ui/canvas/Font.hpp"
#include "ui/canvas/Pen.hpp"

struct OverlayLook {

  const Font *overlay_font;

  /**
   * A smaller font for the map scale pill.
   */
  Font scale_font;

  Pen crosshair_pen;
  Pen crosshair_pen_alias;

  void Initialise(const Font &font, const Font &bold_font);
};
