// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "MapScaleRenderer.hpp"
#include "ui/canvas/Canvas.hpp"
#include "Screen/Layout.hpp"
#include "Projection/WindowProjection.hpp"
#include "Look/OverlayLook.hpp"
#include "util/StaticString.hxx"
#include "Formatter/UserUnits.hpp"
#include "Renderer/TextInBox.hpp"
#include "ui/canvas/Pen.hpp"

#include <algorithm>
#include <iterator>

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

  const Font &font = *look.overlay_font;
  canvas.Select(font);

  StaticString<80> buffer;
  FormatUserMapScale(projection.GetScreenWidthMeters(), buffer.buffer(),
                     true);
  const int text_width = canvas.CalcTextSize(buffer).width;

  // check if window too small to bother drawing
  if (text_width * 3 > (int)rc.GetWidth())
    return;

  const auto contour_buf = FormatUserAltitude((double)contour_spacing_m);

  /* a pill like the other labels above the map, holding the scale
     between its arrows, an "A" badge while auto zoom is on, and the
     contour spacing behind a vertical separator */
  const int padding = Layout::GetTextPadding();
  const int height = GetPillHeight(font);
  const int icon_height = (int)font.GetCapitalHeight() + padding;
  const int gap = Layout::Scale(4);
  const int left_icon_width =
    look.map_scale_left_icon.GetScaledSize(icon_height).width;
  const int right_icon_width =
    look.map_scale_right_icon.GetScaledSize(icon_height).width;
  const int contour_icon_width =
    look.contour_spacing_icon.GetScaledSize(icon_height).width;

  int width = height + left_icon_width + padding + text_width + padding
    + right_icon_width;
  if (auto_zoom)
    width += gap + icon_height;
  if (contour_spacing_m > 0)
    width += 3 * gap + contour_icon_width + padding
      + (int)canvas.CalcTextSize(contour_buf.c_str()).width;

  const PixelRect pill{{rc.left + gap, rc.bottom - gap - height},
                       PixelSize{width, height}};
  DrawPill(canvas, pill);

  /* centre the icons and the capital letters vertically */
  const int middle = pill.top + height / 2;
  const int icon_top = middle - icon_height / 2;
  const int text_top = middle + (int)font.GetCapitalHeight() / 2
    - (int)font.GetAscentHeight();

  /* MaskedIcon::Draw() inverts greyscale icons when the canvas' text
     colour suggests a dark background.  These icons always sit on a
     white pill, so pin the text colour before drawing them. */
  canvas.SetBackgroundTransparent();
  canvas.SetTextColor(COLOR_BLACK);

  int x = pill.left + height / 2;
  look.map_scale_left_icon.Draw(canvas, PixelPoint(x, icon_top),
                                icon_height);
  x += left_icon_width + padding;
  canvas.DrawText({x, text_top}, buffer);
  x += text_width + padding;
  look.map_scale_right_icon.Draw(canvas, PixelPoint(x, icon_top),
                                 icon_height);
  x += right_icon_width;

  if (auto_zoom) {
    /* a dark badge with a white "A" drawn in lines, so the letter
       keeps a dark margin all around */
    x += gap;
    const int size = icon_height;
    canvas.SelectNullPen();
    canvas.SelectBlackBrush();
    canvas.DrawRoundRectangle({{x, icon_top}, PixelSize{size, size}},
                              PixelSize(unsigned(size) / 2));

    const int margin = size / 4;
    const int left = x + margin, right = x + size - margin;
    const int top = icon_top + margin, bottom = icon_top + size - margin;
    const int middle_x = (left + right) / 2;
    /* the cross bar at two thirds of the height meets the legs */
    const int bar = top + (bottom - top) * 2 / 3;
    const int bar_half = (right - left) / 3;
    canvas.Select(Pen(std::max(1, size / 8), COLOR_WHITE));
    const BulkPixelPoint a[] = {
      {left, bottom}, {middle_x, top}, {right, bottom},
    };
    canvas.DrawPolyline(a, std::size(a));
    canvas.DrawLine({middle_x - bar_half, bar}, {middle_x + bar_half, bar});
    x += size;
  }

  if (contour_spacing_m > 0) {
    x += gap;
    /* a light, fine separator which only hints at the grouping */
    canvas.Select(Pen(Layout::ScaleFinePenWidth(1), COLOR_LIGHT_GRAY));
    canvas.DrawLine({x + gap / 2, icon_top + icon_height / 4},
                    {x + gap / 2, icon_top + icon_height * 3 / 4});
    x += 2 * gap;

    look.contour_spacing_icon.Draw(canvas, PixelPoint(x, icon_top),
                                   icon_height);
    x += contour_icon_width + padding;
    canvas.DrawText({x, text_top}, contour_buf.c_str());
  }
}
