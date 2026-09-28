// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "LabelShape.hpp"
#include "ui/canvas/Color.hpp"

#include <cstdint>

struct PixelPoint;
struct PixelSize;
struct PixelRect;
class Canvas;
class Font;
class LabelBlock;
void
RenderShadowedText(Canvas &canvas, const char *text,
                   PixelPoint p,
                   bool inverted) noexcept;

struct TextInBoxMode {
  enum Alignment : uint8_t {
    LEFT,
    CENTER,
    RIGHT,
  };

  enum VerticalPosition : uint8_t {
    ABOVE,
    CENTERED,
    BELOW,
  };

  LabelShape shape = LabelShape::SIMPLE;
  Alignment align = Alignment::LEFT;
  VerticalPosition vertical_position = VerticalPosition::BELOW;
  bool move_in_view = false;

  /**
   * Fill this fraction (0..1) of a #LabelShape::PILL from the left,
   * like a progress bar.  Negative means no fill.
   */
  float fill = -1;

  /**
   * The colours of a #LabelShape::PILL, e.g. red and white for a
   * warning.
   */
  Color pill_color = COLOR_WHITE, text_color = COLOR_BLACK;
};

/**
 * The height of a #LabelShape::PILL with one line of text in the
 * given font.
 */
[[gnu::pure]]
unsigned
GetPillHeight(const Font &font) noexcept;

/**
 * Draw the box of a #LabelShape::PILL and its shadow, e.g. as the
 * background of something which is not text, or for a pill which
 * holds more than one line of text.
 *
 * @param fill see #TextInBoxMode::fill
 * @param corner the diameter of the round corners; 0 means the
 * height of the box, for fully round ends
 * @param opacity scales the pill's opacity, for fading it out; only
 * OpenGL honours it
 */
void
DrawPill(Canvas &canvas, const PixelRect &rc,
         Color color = COLOR_WHITE, float fill = -1,
         unsigned corner = 0, uint8_t opacity = 0xff) noexcept;

bool
TextInBox(Canvas &canvas, const char *value, PixelPoint p,
          TextInBoxMode mode, const PixelRect &map_rc,
          LabelBlock *label_block=nullptr) noexcept;

bool
TextInBox(Canvas &canvas, const char *value, PixelPoint p,
          TextInBoxMode mode,
          PixelSize screen_size,
          LabelBlock *label_block=nullptr) noexcept;
