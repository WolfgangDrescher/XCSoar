// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "TextInBox.hpp"
#include "LabelBlock.hpp"
#include "BoxShadowRenderer.hpp"
#include "ui/canvas/Canvas.hpp"
#include "ui/canvas/Font.hpp"
#include "ui/canvas/Pen.hpp"
#include "Math/Angle.hpp"
#include "Screen/Layout.hpp"
#include "util/UTF8.hpp"
#include "Asset.hpp"

#include <algorithm>

#include <math.h>

#ifdef ENABLE_OPENGL
#include "Hardware/CPU.hpp"
#include "ui/canvas/opengl/Scope.hpp"
#include "ui/canvas/opengl/Triangulate.hpp"
#endif

static PixelPoint
TextInBoxMoveInView(PixelRect &rc, const PixelRect &map_rc) noexcept
{
  PixelPoint offset(0, 0);

  // If label is above maprect
  if (map_rc.top > rc.top) {
    // Move label down into maprect
    unsigned d = map_rc.top - rc.top;
    rc.top += d;
    rc.bottom += d;
    offset.y += d;
  }

  // If label is right of maprect
  if (map_rc.right < rc.right) {
    unsigned d = map_rc.right - rc.right;
    rc.right += d;
    rc.left += d;
    offset.x += d;
  }

  // If label is below maprect
  if (map_rc.bottom < rc.bottom) {
    unsigned d = map_rc.bottom - rc.bottom;
    rc.top += d;
    rc.bottom += d;
    offset.y += d;
  }

  // If label is left of maprect
  if (map_rc.left > rc.left) {
    unsigned d = map_rc.left - rc.left;
    rc.right += d;
    rc.left += d;
    offset.x += d;
  }

  return offset;
}

/**
 * Stamp the text along a circle of the given radius, one stamp per
 * ~1.5px of circumference so consecutive stamps always overlap.  The
 * four diagonal copies this used to be only close up while the offset
 * is 1px; beyond that they leave gaps along every stroke, which is
 * what high-DPI screens hit (offset 5 on a 3x iPhone).
 */
static void
DrawTextHalo(Canvas &canvas, const char *text, const PixelPoint p,
             const unsigned offset) noexcept
{
  /* 8 is the full neighbourhood of a 1px halo, 16 caps the cost */
  const unsigned n = std::clamp(4 * offset, 8u, 16u);

  for (unsigned i = 0; i < n; ++i) {
    const auto [sin, cos] =
      (Angle::FullCircle() * ((double)i / n)).SinCos();
    canvas.DrawText({p.x + (int)lround(cos * offset),
                     p.y + (int)lround(sin * offset)},
                    text);
  }
}

void
RenderShadowedText(Canvas &canvas, const char *text,
                   PixelPoint p,
                   bool inverted) noexcept
{
  if (text == nullptr || text[0] == '\0')
    return;

  canvas.SetBackgroundTransparent();

  canvas.SetTextColor(inverted ? COLOR_BLACK : COLOR_WHITE);

  /* at least 1px, or tiny fonts get no halo at all */
  DrawTextHalo(canvas, text, p, std::max(1u, canvas.GetFontHeight() / 12u));

  canvas.SetTextColor(inverted ? COLOR_WHITE : COLOR_BLACK);
  canvas.DrawText(p, text);
}

/**
 * The opacity of a #LabelShape::PILL.
 */
static constexpr uint8_t PILL_ALPHA = 0xf2;

/**
 * Half the height of a pill at the given x position.
 */
[[gnu::const]]
static double
PillHalfHeightAt(double x, double left_cx, double right_cx,
                 double r) noexcept
{
  const double dx = x < left_cx
    ? left_cx - x
    : (x > right_cx ? x - right_cx : 0);
  return dx < r ? sqrt(r * r - dx * dx) : 0;
}

/**
 * Draw the fill of a #LabelShape::PILL: the pill, cut off by a
 * vertical edge at the given fraction of its width.
 */
static void
DrawPillFill(Canvas &canvas, const PixelRect &box, float fill) noexcept
{
  if (fill <= 0)
    return;

#ifdef ENABLE_OPENGL
  const PixelRect &rc = box;
#else
  /* stay inside the outline which this canvas draws */
  const PixelRect rc = box.WithPadding(1);
#endif

  const double r = rc.GetHeight() / 2.;
  const double cy = rc.top + r;
  const double left_cx = rc.left + r, right_cx = rc.right - r;
  const double edge = rc.left + std::min(fill, 1.f) * rc.GetWidth();
  const double edge_half_height =
    PillHalfHeightAt(edge, left_cx, right_cx, r);

  /* walk around the outline (left half circle, then the right one);
     move whatever lies right of the edge onto it */
  constexpr unsigned ARC_SEGMENTS = 12;
  BulkPixelPoint points[2 * (ARC_SEGMENTS + 1)];
  unsigned n = 0;
  for (const unsigned side : {0u, 1u}) {
    const double cx = side == 0 ? left_cx : right_cx;
    for (unsigned i = 0; i <= ARC_SEGMENTS; ++i) {
      const double a = M_PI * (0.5 + side + double(i) / ARC_SEGMENTS);
      double x = cx + r * cos(a), y = cy - r * sin(a);
      if (x > edge) {
        x = edge;
        y = std::clamp(y, cy - edge_half_height, cy + edge_half_height);
      }

      points[n++] = {int(lround(x)), int(lround(y))};
    }
  }

  /* light enough for the black text on top of it */
  canvas.Select(Brush(HasColors()
                      ? Color(0xc4, 0xec, 0xf6)
                      : COLOR_LIGHT_GRAY));
  canvas.SelectNullPen();
  canvas.DrawPolygon(points, n);
}

unsigned
GetPillHeight(const Font &font) noexcept
{
  return font.GetHeight() + 2 * (Layout::GetTextPadding() / 2);
}

void
DrawPill(Canvas &canvas, const PixelRect &rc, Color color,
         float fill, unsigned corner, uint8_t opacity) noexcept
{
  /* a pill: the diameter of the corners is the box's height */
  const PixelSize ellipse{corner > 0 ? corner : unsigned(rc.GetHeight())};

  canvas.SelectNullPen();

#ifdef ENABLE_OPENGL
  /* Android may choose an EGL config without a stencil buffer */
  GLint stencil_bits = 0;
  glGetIntegerv(GL_STENCIL_BITS, &stencil_bits);

  if (!IsSlowCPU() && stencil_bits > 0) {
    /* the pill is translucent, so keep its shadow out from under it:
       mark the pill's area in the stencil buffer, and draw the shadow
       only around it */
    const GLEnable<GL_STENCIL_TEST> stencil_test;
    glClear(GL_STENCIL_BUFFER_BIT);

    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilFunc(GL_ALWAYS, 1, 1);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);

    canvas.SelectWhiteBrush();
    canvas.DrawRoundRectangle(rc, ellipse);

    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glStencilFunc(GL_NOTEQUAL, 1, 1);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);

    BoxShadowStyle shadow = BoxShadowStyle::FLOATING;
    for (auto &layer : shadow.layers)
      layer.alpha = layer.alpha * opacity / 0xff;

    DrawBoxShadow(rc, shadow, ellipse.height / 2);
  } else
    /* no shadow on a slow CPU or without a stencil buffer: a black
       outline sets the pill off the map */
    canvas.Select(Pen(1, COLOR_BLACK.WithAlpha(opacity)));

  const ScopeAlphaBlend alpha_blend;
  canvas.Select(Brush(color.WithAlpha(PILL_ALPHA * opacity / 0xff)));
#else
  (void)opacity;

  /* no shadow without OpenGL: a black outline sets the pill off the
     map */
  canvas.SelectBlackPen();
  canvas.Select(Brush(color));
#endif

  canvas.DrawRoundRectangle(rc, ellipse);

  DrawPillFill(canvas, rc, fill);
}

// returns true if really wrote something
bool
TextInBox(Canvas &canvas, const char *text, PixelPoint p,
          TextInBoxMode mode, const PixelRect &map_rc,
          LabelBlock *label_block) noexcept
{
  // landable waypoint label inside white box

  if (text == nullptr || text[0] == '\0' || !ValidateUTF8(text))
    text = "?";

  PixelSize tsize = canvas.CalcTextSize(text);

  if (mode.align == TextInBoxMode::Alignment::RIGHT)
    p.x -= tsize.width;
  else if (mode.align == TextInBoxMode::Alignment::CENTER)
    p.x -= tsize.width / 2;

  if (mode.vertical_position == TextInBoxMode::VerticalPosition::ABOVE)
    p.y -= tsize.height;
  else if (mode.vertical_position == TextInBoxMode::VerticalPosition::CENTERED)
    p.y -= tsize.height / 2;

  const unsigned padding = Layout::GetTextPadding();

  /* a pill is slimmer (see GetPillHeight()), and its round ends need
     room of their own */
  const bool pill = mode.shape == LabelShape::PILL;
  const unsigned vertical_padding = pill ? padding / 2 : padding;
  const unsigned side_padding = pill
    ? (tsize.height + 2 * vertical_padding) / 2
    : padding;

  PixelRect rc;
  rc.left = p.x - side_padding - 1;
  rc.right = p.x + tsize.width + side_padding;
  rc.top = p.y - (int)vertical_padding;
  rc.bottom = p.y + tsize.height + vertical_padding;

  if (mode.move_in_view) {
    auto offset = TextInBoxMoveInView(rc, map_rc);
    p.x += offset.x;
    p.y += offset.y;
  }

  if (label_block != nullptr && !label_block->check(rc))
    return false;

  if (mode.shape == LabelShape::ROUNDED_BLACK ||
      mode.shape == LabelShape::ROUNDED_WHITE) {
    /* A hairline pen breaks up along the rounded corners where the
       outline is emitted as a triangle strip: its half width (0.5px)
       rounds to zero on most of the arc segments, leaving a dotted
       edge.  Widen the pen only there.  Where GL_LINE_LOOP draws the
       outline (and on the non-OpenGL canvases), a DPI-scaled pen would
       merely make the box fat and - because LineToTriangles() rounds
       the segment offsets to whole pixels - ragged around the corners;
       on a 3x iPhone it turns the 1px hairline into 3px. */
    unsigned outline_width = 1;
#ifdef ENABLE_OPENGL
    if (!UseOpenGLLineLoopOutline(outline_width))
      outline_width = std::max(2u, Layout::ScaleFinePenWidth(1));
#endif

    const Pen outline_pen{outline_width,
                          mode.shape == LabelShape::ROUNDED_BLACK
                          ? COLOR_BLACK : COLOR_WHITE};
    canvas.Select(outline_pen);

    {
#ifdef ENABLE_OPENGL
      const ScopeAlphaBlend alpha_blend;
      canvas.Select(Brush(COLOR_WHITE.WithAlpha(0xa0)));
#else
      canvas.SelectWhiteBrush();
#endif

      /* DrawRoundRectangle takes an ellipse diameter (radius =
         diameter/2). Cap it so short labels stay rounded rectangles
         instead of pills. */
      const unsigned ellipse =
        std::min(Layout::VptScale(8),
                 std::max(2u, (unsigned)rc.GetHeight() / 2));
      canvas.DrawRoundRectangle(rc, PixelSize{ellipse});
    }

    canvas.SetBackgroundTransparent();
    canvas.SetTextColor(COLOR_BLACK);
    canvas.DrawText(p, text);
  } else if (mode.shape == LabelShape::PILL) {
    DrawPill(canvas, rc, mode.pill_color, mode.fill);

    canvas.SetBackgroundTransparent();
    canvas.SetTextColor(mode.text_color);
    canvas.DrawText(p, text);
  } else if (mode.shape == LabelShape::FILLED) {
    canvas.SetBackgroundColor(COLOR_WHITE);
    canvas.SetTextColor(COLOR_BLACK);
    canvas.DrawOpaqueText(p, rc, text);
  } else if (mode.shape == LabelShape::OUTLINED) {
    RenderShadowedText(canvas, text, p, false);
  } else if (mode.shape == LabelShape::OUTLINED_INVERTED) {
    RenderShadowedText(canvas, text, p, true);
  } else {
    canvas.SetBackgroundTransparent();
    canvas.SetTextColor(COLOR_BLACK);
    canvas.DrawText(p, text);
  }

  return true;
}

bool
TextInBox(Canvas &canvas, const char *text, PixelPoint p,
          TextInBoxMode mode,
          PixelSize screen_size,
          LabelBlock *label_block) noexcept
{
  return TextInBox(canvas, text, p, mode, PixelRect{screen_size}, label_block);
}
