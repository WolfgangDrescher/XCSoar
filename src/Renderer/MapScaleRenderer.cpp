// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "MapScaleRenderer.hpp"
#include "ui/canvas/Canvas.hpp"
#include "Screen/Layout.hpp"
#include "Projection/WindowProjection.hpp"
#include "Look/OverlayLook.hpp"
#include "util/StaticString.hxx"
#include "util/CharUtil.hxx"
#include "Formatter/UserUnits.hpp"
#include "Renderer/TextInBox.hpp"
#include "ui/canvas/Pen.hpp"

#include <algorithm>
#include <iterator>

/**
 * Draw a chevron pointing left or right, like the arrows at the ends
 * of a dimension line.
 */
static void
DrawChevron(Canvas &canvas, int x, int top, int size, bool left) noexcept
{
  const int tip = left ? x : x + size / 2;
  const int back = left ? x + size / 2 : x;
  const BulkPixelPoint points[] = {
    {back, top}, {tip, top + size / 2}, {back, top + size},
  };
  canvas.DrawPolyline(points, std::size(points));
}

void
RenderMapScale(Canvas &canvas,
               const WindowProjection& projection,
               const PixelRect &rc,
               const OverlayLook &look,
               unsigned contour_spacing_m,
               bool auto_zoom)
{
  if (!projection.IsValid())
    return;

  const Font &font = look.scale_font;
  canvas.Select(font);

  StaticString<80> buffer;
  FormatUserMapScale(projection.GetScreenWidthMeters(), buffer.buffer(),
                     true);

  /* the scale's field is as wide as three digits of it, so the pill
     keeps its width while zooming */
  StaticString<80> widest;
  widest = "000";
  const char *unit = buffer.c_str();
  while (*unit != '\0' && (IsDigitASCII(*unit) || *unit == '.' ||
                           *unit == ','))
    ++unit;
  widest += unit;
  const int text_width = std::max(canvas.CalcTextSize(buffer).width,
                                  canvas.CalcTextSize(widest).width);

  // check if window too small to bother drawing
  if (text_width * 3 > (int)rc.GetWidth())
    return;

  const auto contour_buf = FormatUserAltitude((double)contour_spacing_m);

  /* a pill like the other labels above the map, holding the scale
     between its arrows, an "A" badge while auto zoom is on, and the
     contour spacing behind a vertical separator; all symbols are drawn
     in lines, without a background of their own */
  const int padding = Layout::GetTextPadding();
  const int height = GetPillHeight(font);
  const int size = (int)font.GetCapitalHeight();
  const int gap = Layout::Scale(4);
  const int line_width = std::max(1, size / 8);

  int width = height + size / 2 + padding + text_width + padding + size / 2;
  if (auto_zoom)
    width += gap + size + padding;
  if (contour_spacing_m > 0)
    width += 3 * gap + size + padding
      + (int)canvas.CalcTextSize(contour_buf.c_str()).width;

  const PixelRect pill{{rc.left + gap, rc.bottom - gap - height},
                       PixelSize{width, height}};
  DrawPill(canvas, pill);

  /* centre the symbols and the capital letters vertically */
  const int middle = pill.top + height / 2;
  const int top = middle - size / 2;
  const int text_top = middle + size / 2 - (int)font.GetAscentHeight();

  canvas.SetBackgroundTransparent();
  canvas.SetTextColor(COLOR_BLACK);
  const Pen pen(line_width, COLOR_BLACK);
  canvas.Select(pen);

  int x = pill.left + height / 2;
  DrawChevron(canvas, x, top, size, true);
  x += size / 2 + padding;
  canvas.DrawText({x + (text_width - (int)canvas.CalcTextSize(buffer).width)
                   / 2, text_top},
                  buffer);
  x += text_width + padding;
  DrawChevron(canvas, x, top, size, false);
  x += size / 2;

  if (auto_zoom) {
    /* a dark badge with a white "A" drawn in lines, so the letter
       keeps a dark margin all around */
    x += gap;
    const int badge = size + padding;
    const int badge_top = middle - badge / 2;
    canvas.SelectNullPen();
    canvas.SelectBlackBrush();
    canvas.DrawRoundRectangle({{x, badge_top}, PixelSize{badge, badge}},
                              PixelSize(unsigned(badge) / 2));

    const int margin = badge / 4;
    const int left = x + margin, right = x + badge - margin;
    const int a_top = badge_top + margin;
    const int a_bottom = badge_top + badge - margin;
    const int middle_x = (left + right) / 2;
    /* the cross bar at two thirds of the height meets the legs */
    const int bar = a_top + (a_bottom - a_top) * 2 / 3;
    const int bar_half = (right - left) / 3;
    canvas.Select(Pen(std::max(1, badge / 8), COLOR_WHITE));
    const BulkPixelPoint a[] = {
      {left, a_bottom}, {middle_x, a_top}, {right, a_bottom},
    };
    canvas.DrawPolyline(a, std::size(a));
    canvas.DrawLine({middle_x - bar_half, bar}, {middle_x + bar_half, bar});
    canvas.Select(pen);
    x += badge;
  }

  if (contour_spacing_m > 0) {
    x += gap;
    /* a light, fine separator which only hints at the grouping */
    canvas.Select(Pen(Layout::ScaleFinePenWidth(1), COLOR_LIGHT_GRAY));
    canvas.DrawLine({x + gap / 2, top + size / 4},
                    {x + gap / 2, top + size * 3 / 4});
    x += 2 * gap;

    /* the contour symbol: two contour lines and the spacing between */
    canvas.Select(pen);
    const int middle_x = x + size / 2;
    canvas.DrawLine({x, top}, {x + size, top});
    canvas.DrawLine({x, top + size}, {x + size, top + size});
    canvas.DrawLine({middle_x, top}, {middle_x, top + size});
    x += size + padding;
    canvas.DrawText({x, text_top}, contour_buf.c_str());
  }
}
