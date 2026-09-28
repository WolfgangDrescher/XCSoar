// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "OverlayLook.hpp"
#include "Screen/Layout.hpp"
#include "Look/FontDescription.hpp"

void
OverlayLook::Initialise([[maybe_unused]] const Font &font, const Font &bold_font)
{
  overlay_font = &bold_font;
  /* four fifths of the bold font's size, from its capital height,
     which is about 0.7 em */
  scale_font.Load(FontDescription(bold_font.GetCapitalHeight() * 8 / 7,
                                  true));
  crosshair_pen.Create(Pen::SOLID, Layout::ScalePenWidth(2), COLOR_DARK_GRAY);
  crosshair_pen_alias.Create(Pen::SOLID, Layout::ScalePenWidth(2), COLOR_WHITE);
}
