// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "GlueMapWindow.hpp"
#include "Look/MapLook.hpp"
#include "ui/canvas/Icon.hpp"
#include "Language/Language.hpp"
#include "Screen/Layout.hpp"
#include "Task/ProtectedTaskManager.hpp"
#include "Engine/Task/TaskManager.hpp"
#include "Engine/Task/Ordered/OrderedTask.hpp"
#include "Renderer/TextInBox.hpp"
#include "Weather/Rasp/RaspRenderer.hpp"
#include "Formatter/UserUnits.hpp"
#include "Formatter/UserGeoPointFormatter.hpp"
#include "UIState.hpp"
#include "Renderer/FinalGlideBarRenderer.hpp"
#include "Terrain/RasterTerrain.hpp"
#include "util/Macros.hpp"
#include "util/StringAPI.hxx"
#include "Look/GestureLook.hpp"
#include "Renderer/GestureRenderer.hpp"
#include "Input/InputEvents.hpp"
#include "Renderer/MapScaleRenderer.hpp"
#include "Components.hpp"
#include "BackendComponents.hpp"
#include "Replay/Replay.hpp"
#include "ui/canvas/Pen.hpp"
#include "ui/canvas/Brush.hpp"
#include "Asset.hpp"
#include "util/UTF8.hpp"

#ifdef ENABLE_OPENGL
#include "Hardware/CPU.hpp"
#include "ui/canvas/opengl/Scope.hpp"
#endif

#include <algorithm> // for std::clamp()

#ifdef ENABLE_OPENGL
#include "Renderer/BoxShadowRenderer.hpp"
#include "Hardware/CPU.hpp"
#endif

#if DEBUG_ALL_MAP_OVERLAYS
#include "Engine/Task/Stats/ElementStat.hpp"
#include "Engine/GlideSolvers/GlideResult.hpp"
#include "NMEA/Derived.hpp"
#include "NMEA/MoreData.hpp"

/*
 * Feeds the bar renderers synthetic data so every overlay is on screen
 * at once and each bar reaches its full extent in both directions.
 */
[[gnu::pure]]
static DerivedInfo
DebugFinalGlideData(DerivedInfo calculated) noexcept
{
  /* The renderer bails out without a valid task.  ±468 m drives the
     two bars to opposite ends of the range, so both clipping arrows
     show; mc0 must be valid, or only the upward bar is drawn. */
  ElementStat &total = calculated.task_stats.total;

  calculated.task_stats.task_valid = true;
  total.solution_remaining.validity = GlideResult::Validity::OK;
  total.solution_remaining.altitude_difference = 468;
  total.solution_remaining.pure_glide_altitude_difference = 468;
  total.solution_mc0.validity = GlideResult::Validity::OK;
  total.solution_mc0.altitude_difference = -468;
  total.solution_mc0.pure_glide_altitude_difference = -468;

  return calculated;
}
#endif

void
GlueMapWindow::DrawGesture(Canvas &canvas) const noexcept
{
  if (!gestures.HasPoints())
    return;

  const char *gesture = gestures.GetGesture();
  const bool valid = gesture == nullptr || InputEvents::IsGesture(gesture);

  GestureRenderer::Draw(canvas, gesture_look, gestures.GetPoints(), valid);

  /* name the action which lifting the finger now would trigger */
  const char *label = gesture != nullptr
    ? InputEvents::GetGestureLabel(gesture)
    : nullptr;
  if (label == nullptr)
    return;

  canvas.Select(*look.overlay.overlay_font);

  const PixelRect rc = GetClientRect();

  TextInBoxMode mode;
  mode.shape = LabelShape::PILL;
  mode.align = TextInBoxMode::Alignment::CENTER;
  mode.move_in_view = true;

  TextInBox(canvas, label, {rc.GetCenter().x, rc.top + Layout::Scale(12)},
            mode, rc);
}

/**
 * How long the page indicator is visible after a page switch,
 * including #PAGE_INDICATOR_FADE_DURATION.
 */
static constexpr std::chrono::milliseconds PAGE_INDICATOR_DURATION{2000};

/**
 * How long the page indicator takes to fade out.
 */
static constexpr std::chrono::milliseconds PAGE_INDICATOR_FADE_DURATION{300};

/**
 * Does the page indicator fade out, or does it just disappear?  Each
 * step of the fade repaints the map window, which a slow CPU would
 * only stutter through, and e-paper would only show ghosting.
 */
[[gnu::pure]]
static bool
PageIndicatorFades() noexcept
{
#ifdef ENABLE_OPENGL
  return !HasEPaper() && !IsSlowCPU();
#else
  return false;
#endif
}

void
GlueMapWindow::DrawPageIndicator(Canvas &canvas) const noexcept
{
  const unsigned n_pages = page_indicator_count;
  const unsigned current = page_indicator_index;
  if (n_pages < 2 || current >= n_pages)
    return;

  const auto remaining = PAGE_INDICATOR_DURATION -
    (std::chrono::steady_clock::now() - page_indicator_time);
  if (remaining <= remaining.zero())
    return;

  uint8_t opacity = 0xff;
  if (PageIndicatorFades() && remaining < PAGE_INDICATOR_FADE_DURATION)
    opacity = uint8_t(0xff * (std::chrono::duration<double>(remaining) /
                              PAGE_INDICATOR_FADE_DURATION));

  const Color color = ColorWithAlpha(COLOR_BLACK, opacity);

  /* dots of about 2.5 mm, 1.8 mm apart */
  const unsigned dot = Layout::VptScale(7);
  const unsigned gap = Layout::VptScale(5);
  const unsigned height = dot + 2 * Layout::VptScale(5);

  /* the round ends of the pill are half its height wide */
  const unsigned width = n_pages * dot + (n_pages - 1) * gap + height;

  /* bottom centre, as far from the bottom as the gesture label is from
     the top (see DrawGesture()); the map scale is on the left, the
     flight mode icon on the right */
  const PixelRect rc = GetClientRect();
  PixelRect pill;
  pill.left = rc.GetCenter().x - int(width / 2);
  pill.right = pill.left + int(width);
  pill.bottom = rc.bottom - int(bottom_margin) -
    (Layout::Scale(12) - int(Layout::GetTextPadding()));
  pill.top = pill.bottom - int(height);

  DrawPill(canvas, pill, COLOR_WHITE, -1, 0, opacity);

#ifdef ENABLE_OPENGL
  const ScopeAlphaBlend alpha_blend;
#endif

  /* the current page is a filled dot, the others are rings: the shape
     tells them apart, not the colour, which works on e-paper, too */
  const unsigned pen_width = Layout::ScaleFinePenWidth(1);
  canvas.Select(Pen(pen_width, color));
  const Brush brush(color);

  const unsigned radius = (dot - pen_width) / 2;
  PixelPoint center{pill.left + int(height / 2 + dot / 2),
                    pill.GetCenter().y};

  for (unsigned i = 0; i < n_pages; ++i) {
    if (i == current)
      canvas.Select(brush);
    else
      canvas.SelectHollowBrush();

    canvas.DrawCircle(center, radius);
    center.x += int(dot + gap);
  }
}

void
GlueMapWindow::OnPageIndicatorTimer() noexcept
{
  const auto remaining = PAGE_INDICATOR_DURATION -
    (std::chrono::steady_clock::now() - page_indicator_time);

  if (remaining <= remaining.zero()) {
    /* remove the page indicator */
    PaintWindow::Invalidate();
    return;
  }

  using Duration = std::chrono::steady_clock::duration;
  const Duration fade = PageIndicatorFades()
    ? Duration{PAGE_INDICATOR_FADE_DURATION}
    : Duration::zero();

  if (remaining > fade) {
    /* keep it until it starts fading out (or disappears) */
    page_indicator_timer.Schedule(remaining - fade);
    return;
  }

  /* one step of the fade */
  PaintWindow::Invalidate();
  page_indicator_timer.Schedule(std::min<Duration>(
    remaining, std::chrono::milliseconds{40}));
}

void
GlueMapWindow::DrawCrossHairs(Canvas &canvas) const noexcept
{
  if (!render_projection.IsValid())
    return;

  canvas.Select(look.overlay.crosshair_pen);

  const auto center = render_projection.GetScreenOrigin();

  auto FullLength = Layout::FastScale(20);
  auto HalfLength = Layout::FastScale(10);
  auto EdgeLength = Layout::FastScale(30);

  // Edges
  canvas.DrawLine(center.At(FullLength, FullLength), center.At(HalfLength, FullLength));
  canvas.DrawLine(center.At(FullLength, FullLength), center.At(FullLength, HalfLength));

  canvas.DrawLine(center.At(-FullLength, FullLength), center.At(-HalfLength, FullLength));
  canvas.DrawLine(center.At(-FullLength, FullLength), center.At(-FullLength, HalfLength));

  canvas.DrawLine(center.At(-FullLength, -FullLength), center.At(-HalfLength, -FullLength));
  canvas.DrawLine(center.At(-FullLength, -FullLength), center.At(-FullLength, -HalfLength));

  canvas.DrawLine(center.At(FullLength, -FullLength), center.At(FullLength, -HalfLength));
  canvas.DrawLine(center.At(FullLength, -FullLength), center.At(HalfLength, -FullLength));

  // Crosshair
  canvas.Select(look.overlay.crosshair_pen_alias);
  canvas.DrawLine(center.At(0, -EdgeLength), center.At(0, -HalfLength));
  canvas.DrawLine(center.At(0, EdgeLength), center.At(0, HalfLength));

  canvas.DrawLine(center.At(-EdgeLength, 0), center.At(-HalfLength, 0));
  canvas.DrawLine(center.At(EdgeLength, 0), center.At(HalfLength, 0));

}

void
GlueMapWindow::DrawPanInfo(Canvas &canvas) const noexcept
{
  if (!render_projection.IsValid())
    return;

  GeoPoint location = render_projection.GetGeoLocation();

  TextInBoxMode mode;
  mode.shape = LabelShape::OUTLINED;
  mode.align = TextInBoxMode::Alignment::RIGHT;

  const Font &font = *look.overlay.overlay_font;
  canvas.Select(font);

  unsigned padding = Layout::FastScale(4);
  unsigned height = font.GetHeight();
  PixelPoint p(render_projection.GetScreenSize().width - padding, padding);

  if (compass_visible)
    /* don't obscure the north arrow */
    /* TODO: obtain offset from CompassRenderer */
    p.y += Layout::Scale(19) + Layout::FastScale(13);

  if (terrain) {
    TerrainHeight elevation = terrain->GetTerrainHeight(location);
    if (!elevation.IsSpecial()) {
      StaticString<64> elevation_long;
      elevation_long.Format("%s: %s", _("Elevation"),
                            FormatUserAltitude(elevation.GetValue()).c_str());

      TextInBox(canvas, elevation_long, p, mode,
                render_projection.GetScreenSize());

      p.y += height;
    }
  }

  char buffer[256];
  FormatGeoPoint(location, buffer, ARRAY_SIZE(buffer), '\n');

  char *start = buffer;
  while (true) {
    auto *newline = StringFind(start, '\n');
    if (newline != nullptr)
      *newline = '\0';

    TextInBox(canvas, start, p, mode, render_projection.GetScreenSize());

    p.y += height;

    if (newline == nullptr)
      break;

    start = newline + 1;
  }

  /* RASP field value at the panned location, analogous to the "map
     items at this location" dialog. */
  if (rasp_renderer && rasp_renderer->IsInside(location)) {
    const char *label = rasp_renderer->GetLabel();
    if (label != nullptr && *label != '\0') {
      const auto value = FormatRaspValue(rasp_renderer->GetValueAt(location));

      StaticString<128> rasp_line;
      if (value.empty())
        rasp_line = label;
      else
        rasp_line.Format("%s: %s", label, value.c_str());

      TextInBox(canvas, rasp_line, p, mode,
                render_projection.GetScreenSize());

      p.y += height;
    }
  }
}

PixelRect
GlueMapWindow::GetFlightModeBulb(const PixelRect &rc) const noexcept
{
  /* like a thermometer in the bottom right corner, level with the map
     scale pill: the flight mode icon is the bulb, the short title of
     the page the tube; all flight mode icons have the same size */
  const int scale_height = GetPillHeight(look.overlay.scale_font);
  const int gap = Layout::Scale(4);
  const PixelSize icon_size = look.cruise_mode_icon.GetSize();
  const int middle = rc.bottom - (int)bottom_margin - gap - scale_height / 2;

  return {{rc.right - gap - (int)icon_size.width,
           middle - (int)icon_size.height / 2},
          icon_size};
}

void
GlueMapWindow::DrawFlightMode(Canvas &canvas,
                              const PixelRect &rc) const noexcept
{
  const MaskedIcon *bmp;

  if (Calculated().common_stats.task_type == TaskType::ABORT)
    bmp = &look.abort_mode_icon;
  else if (GetDisplayMode() == DisplayMode::CIRCLING)
    bmp = &look.climb_mode_icon;
  else if (GetDisplayMode() == DisplayMode::FINAL_GLIDE)
    bmp = &look.final_glide_mode_icon;
  else
    bmp = &look.cruise_mode_icon;

  const Font &font = *look.overlay.overlay_font;
  canvas.Select(font);

  const PixelRect bulb = GetFlightModeBulb(rc);
  const PixelPoint centre = bulb.GetCenter();
  const unsigned radius = bulb.GetHeight() / 2;

#ifdef ENABLE_OPENGL
  /* the bulb's shadow first, so the tube covers it */
  if (!IsSlowCPU())
    DrawBoxShadow(bulb, BoxShadowStyle::FLOATING, radius);
#endif

  /* the tube names the page, unless it is a plain map page without a
     title */
  const auto &ui_state = GetUIState();
  if (!ui_state.map_page_title.empty()) {
    /* the tube ends at the middle of the bulb, which hides its round
       end */
    const int padding = Layout::GetTextPadding();
    const int height = GetPillHeight(font);
    const int text_width = font.TextSize(ui_state.map_page_title).width;
    const int text_right = bulb.left - padding;
    const PixelRect tube{
      {text_right - text_width - height / 2, centre.y - height / 2},
      PixelSize{centre.x + height / 2 - (text_right - text_width
                                         - height / 2),
                height},
    };
    DrawPill(canvas, tube);

    canvas.SetBackgroundTransparent();
    canvas.SetTextColor(COLOR_BLACK);
    canvas.DrawText({text_right - text_width,
                     centre.y - (int)font.GetHeight() / 2},
                    ui_state.map_page_title);
  }

  /* a smooth white disc under the icon covers the dark fringe of its
     own white disc */
  canvas.SelectNullPen();
  canvas.SelectWhiteBrush();
  canvas.DrawCircle(centre, radius);

  /* MaskedIcon::Draw() inverts greyscale icons when the canvas' text
     colour suggests a dark background */
  canvas.SetTextColor(COLOR_BLACK);
  bmp->Draw(canvas, bulb.GetTopLeft());

  // draw flarm status
  if (!GetMapSettings().show_flarm_alarm_level && !DEBUG_ALL_MAP_OVERLAYS)
    // Don't show indicator when the gauge is indicating the traffic anyway
    return;

  const FlarmStatus &flarm = Basic().flarm.status;
  if (!flarm.available) {
    if (!DEBUG_ALL_MAP_OVERLAYS)
      return;

    bmp = &look.traffic_safe_icon;
  } else
    switch (flarm.alarm_level) {
    case FlarmTraffic::AlarmType::NONE:
      bmp = &look.traffic_safe_icon;
      break;
    case FlarmTraffic::AlarmType::LOW:
    case FlarmTraffic::AlarmType::INFO_ALERT:
      bmp = &look.traffic_warning_icon;
      break;
    case FlarmTraffic::AlarmType::IMPORTANT:
    case FlarmTraffic::AlarmType::URGENT:
      bmp = &look.traffic_alarm_icon;
      break;
    };

  /* bottom right, above the flight mode icon */
  bmp->Draw(canvas,
            PixelPoint(centre.x - (int)bmp->GetSize().width / 2,
                       bulb.top - Layout::Scale(4)
                       - (int)bmp->GetSize().height));
}

void
GlueMapWindow::DrawFinalGlide(Canvas &canvas,
                              const PixelRect &rc) const noexcept
{
  const GlideSettings &glide_settings = GetComputerSettings().task.glide;

#if DEBUG_ALL_MAP_OVERLAYS
  final_glide_bar_renderer.Draw(canvas, rc,
                                DebugFinalGlideData(Calculated()),
                                glide_settings, true);
  return;
#else

  if (GetMapSettings().final_glide_bar_display_mode==FinalGlideBarDisplayMode::OFF)
    return;

  if (GetMapSettings().final_glide_bar_display_mode==FinalGlideBarDisplayMode::AUTO) {
    const TaskStats &task_stats = Calculated().task_stats;
    const ElementStat &total = task_stats.total;
    const GlideResult &solution = total.solution_remaining;
    const GlideResult &solution_mc0 = total.solution_mc0;

    if (!task_stats.task_valid || !solution.IsOk() || !solution_mc0.IsDefined())
      return;

    if (solution_mc0.SelectAltitudeDifference(glide_settings) < -1000 &&
        solution.SelectAltitudeDifference(glide_settings) < -1000)
      return;
  }

  final_glide_bar_renderer.Draw(canvas, rc, Calculated(),
                                glide_settings,
                                GetMapSettings().final_glide_bar_mc0_enabled);
#endif
}

void
GlueMapWindow::DrawVario(Canvas &canvas, const PixelRect &rc) const noexcept
{
  const GlidePolar &polar = GetComputerSettings().polar.glide_polar_task;

#if DEBUG_ALL_MAP_OVERLAYS
  /* gross and average vario at opposite ends of the ±5 m/s range, so
     both bars reach their full extent in both directions */
  MoreData basic = Basic();
  DerivedInfo calculated = Calculated();
  basic.brutto_vario = basic.filtered_brutto_vario = 5;
  calculated.average = -5;

  vario_bar_renderer.Draw(canvas, rc, basic, calculated, polar, true);
#else
  if (!GetMapSettings().vario_bar_enabled)
   return;

  vario_bar_renderer.Draw(canvas, rc, Basic(), Calculated(),
                                polar,
                                true); //NOTE: AVG enabled for now, make it configurable ;
#endif
}

void
GlueMapWindow::SetBottomMargin(unsigned margin) noexcept
{
  if (margin == bottom_margin)
    /* no change, don't redraw */
    return;

  bottom_margin = margin;
  QuickRedraw();
}

void
GlueMapWindow::SetTopRightMargin(unsigned margin) noexcept
{
  if (margin == top_right_margin)
    /* no change, don't redraw */
    return;

  top_right_margin = margin;
  QuickRedraw();
}

void
GlueMapWindow::SetBottomMarginFactor(unsigned margin_factor) noexcept
{
  if (follow_mode != FOLLOW_PAN || Layout::landscape) {
    /* only apply bottom margin in portrait pan mode where
       overlay buttons cover the bottom of the screen */
    SetBottomMargin(0);
    return;
  }

  if (margin_factor == 0) {
    SetBottomMargin(0);
    return;
  }

  PixelRect parent_rect = GetParentClientRect();
  unsigned screen_height = parent_rect.GetHeight();

  SetBottomMargin(screen_height / margin_factor);
}

void
GlueMapWindow::DrawMapScale(Canvas &canvas, const PixelRect &rc,
                            const MapWindowProjection &projection) const noexcept
{

  PixelRect scale_pos(rc.left, rc.top, rc.right, rc.bottom - bottom_margin);

  unsigned contour_spacing_m = 0;
  const auto &terrain = GetMapSettings().terrain;
  if (projection.IsValid() &&
      terrain.enable && terrain.contours != Contours::OFF &&
      background.AreContoursVisible())
    contour_spacing_m = background.GetContourSpacing();

  RenderMapScale(canvas, projection, scale_pos, look.overlay,
                 contour_spacing_m, GetMapSettings().auto_zoom_enabled);
}

/**
 * Cut the given text off with an ellipsis where it gets wider than
 * the given width.
 */
template<std::size_t size>
static void
CutWithEllipsis(StaticString<size> &buffer, const Font &font,
                unsigned max_width) noexcept
{
  if (font.TextSize(buffer).width <= max_width)
    return;

  /* drop characters until the text with an ellipsis fits */
  StaticString<size> cut;
  do {
    buffer.buffer()[buffer.length() - 1] = '\0';
    CropIncompleteUTF8(buffer.buffer());
    cut.Format("%s…", buffer.c_str());
  } while (!buffer.empty() && font.TextSize(cut).width > max_width);

  buffer = cut;
}

void
GlueMapWindow::FormatWeatherPill(StaticString<32> &title,
                                 StaticString<128> &detail,
                                 const UIState &ui_state) const noexcept
{
  title = ui_state.map_overlay_title.c_str();
  detail = ui_state.map_overlay_detail.c_str();
  if (title.empty())
    return;

  /* say so if the overlay has nothing on the map, lest the pilot take
     the missing colours for a forecast of nothing */
  if (ui_state.map_overlay_detailed) {
    bool drawn = false;
    if (ui_state.page_overlay == PageLayout::Overlay::RASP)
      drawn = rasp_renderer != nullptr;
#ifdef ENABLE_OPENGL
    else {
#ifdef HAVE_HTTP
      for (unsigned i = 0; i < MapWindowOverlay::MAX_MAP_OVERLAYS; ++i)
        drawn = drawn || GetOverlay(i) != nullptr;
#else
      drawn = GetOverlay() != nullptr;
#endif
    }
#endif

    if (!drawn) {
      if (!detail.empty())
        detail += " ";
      detail += C_("Status", "No data");
    }
  }

  /* a long layer name must not reach far into the map: cut it off at
     half its width */
  const Font &font = *look.overlay.overlay_font;
  const unsigned max_width = GetClientRect().GetWidth() / 2
    - GetPillHeight(font);
  CutWithEllipsis(title, font, max_width);
  CutWithEllipsis(detail, font, max_width);
}

void
GlueMapWindow::FormatDataSource(StaticString<32> &buffer,
                                const NMEAInfo &basic) noexcept
{
  buffer.clear();

  if (basic.gps.replay) {
    buffer = _("Replay");
    if (backend_components != nullptr &&
        backend_components->replay != nullptr)
      buffer.AppendFormat(" %.0fx",
                          backend_components->replay->GetTimeScale());
  } else if (basic.gps.simulator || DEBUG_ALL_MAP_OVERLAYS)
    buffer = _("Simulator");
}

PixelRect
GlueMapWindow::GetStatusPillRect(unsigned row,
                                 const char *text) const noexcept
{
  const Font &font = *look.overlay.overlay_font;
  const int height = GetPillHeight(font);
  const int gap = Layout::Scale(4);

  /* the round ends of a pill take half its height on either side */
  const PixelPoint top_left{GetClientRect().left + gap,
                            GetClientRect().top + gap +
                            (int)row * (height + gap)};
  return {top_left,
          PixelSize{(int)font.TextSize(text).width + height, height}};
}

void
GlueMapWindow::FormatBallast(StaticString<32> &buffer, double litres) noexcept
{
  buffer.Format("%s %.0f l", _("Ballast"), litres);
}

PixelRect
GlueMapWindow::GetBallastPillRect(unsigned row,
                                  const PolarSettings &polar) const noexcept
{
  /* as wide as when the dump started, so the pill keeps its width
     while the digits change */
  StaticString<32> widest;
  FormatBallast(widest, std::max(polar.ballast_dump_start_litres,
                                 polar.glide_polar_task.GetBallastLitres()));
  return GetStatusPillRect(row, widest);
}

unsigned
GlueMapWindow::GetStatusPillRows(const ComputerSettings &settings) noexcept
{
  return settings.polar.ballast_timer_active || DEBUG_ALL_MAP_OVERLAYS;
}

/**
 * Draw a pill with the text left-aligned, and a value right-aligned.
 */
static void
DrawTextPill(Canvas &canvas, const Font &font, const PixelRect &pill,
             const char *text, const char *value = nullptr,
             float fill = -1, Color color = COLOR_WHITE,
             Color text_color = COLOR_BLACK) noexcept
{
  DrawPill(canvas, pill, color, fill);
  canvas.SetBackgroundTransparent();
  canvas.SetTextColor(text_color);
  const int text_top = pill.GetCenter().y - (int)font.GetHeight() / 2;
  canvas.DrawText({pill.left + (int)pill.GetHeight() / 2, text_top}, text);
  if (value != nullptr)
    canvas.DrawText({pill.right - (int)pill.GetHeight() / 2
                     - (int)canvas.CalcTextSize(value).width,
                     text_top},
                    value);
}

void
GlueMapWindow::DrawStatusPills(Canvas &canvas,
                               [[maybe_unused]] const PixelRect &rc) const noexcept
{
  const auto &polar = GetComputerSettings().polar;
  if (!polar.ballast_timer_active && !DEBUG_ALL_MAP_OVERLAYS)
    return;

  const Font &font = *look.overlay.overlay_font;
  canvas.Select(font);

  const auto &glide_polar = polar.glide_polar_task;
  StaticString<16> litres;
  litres.Format("%.0f l", glide_polar.GetBallastLitres());

  /* the pill empties along with the ballast, from what there was when
     the dump started */
  const double start = polar.ballast_dump_start_litres;
  DrawTextPill(canvas, font, GetBallastPillRect(0, polar), _("Ballast"),
               litres,
               start > 0 ? glide_polar.GetBallastLitres() / start : 0);
}

void
GlueMapWindow::LayoutPillStack(PillStack &stack, const NMEAInfo &basic,
                               const UIState &ui_state) const noexcept
{
  stack.size = 0;
  const auto add = [&stack](const char *text, PillSeverity severity,
                            MapPill tap = MapPill::NONE){
    if (stack.size < stack.pills.size()) {
      auto &pill = stack.pills[stack.size++];
      pill.text = text;
      pill.severity = severity;
      pill.tap = tap;
    }
  };

  /* error conditions first: they stay for as long as they last */
  if (!basic.alive)
    add(_("GPS not connected"), PillSeverity::ERROR);
  else if (!basic.location_available)
    add(_("GPS waiting for fix"), PillSeverity::CAUTION);
  else if (DEBUG_ALL_MAP_OVERLAYS)
    add("GPS status", PillSeverity::ERROR);

  const auto &flarm_error = basic.flarm.error;
  if (flarm_error.available.IsValid() && flarm_error.IsError())
    add(_("FLARM failure"), PillSeverity::ERROR);
  else if (flarm_error.available.IsValid() && flarm_error.IsWarning())
    add(_("FLARM reduced function"), PillSeverity::CAUTION);
  else if (DEBUG_ALL_MAP_OVERLAYS)
    add("FLARM failure", PillSeverity::ERROR);

  if (ui_state.battery_low || DEBUG_ALL_MAP_OVERLAYS)
    add(_("Battery low"), PillSeverity::ERROR);

  /* the simulator and the replay speed are unusual, but nothing is
     broken */
  StaticString<32> source;
  FormatDataSource(source, basic);
  if (!source.empty())
    add(source, PillSeverity::CAUTION,
        basic.gps.replay ? MapPill::REPLAY : MapPill::NONE);

  /* the weather overlay, and its layer below it */
  StaticString<32> weather;
  StaticString<128> detail;
  FormatWeatherPill(weather, detail, ui_state);
  if (!weather.empty()) {
    add(weather, PillSeverity::INFO, MapPill::WEATHER);
    if (!detail.empty())
      add(detail, PillSeverity::INFO, MapPill::WEATHER);
  }

  /* place them above the map scale, the last one nearest to it */
  const Font &font = *look.overlay.overlay_font;
  const int height = GetPillHeight(font);
  const int gap = Layout::Scale(4);
  const PixelRect client = GetClientRect();
  int bottom = client.bottom - (int)bottom_margin - gap
    - GetPillHeight(look.overlay.scale_font) - gap;
  for (unsigned i = stack.size; i-- > 0;) {
    auto &pill = stack.pills[i];
    const int width = (int)font.TextSize(pill.text).width + height;
    pill.rc = {{client.left + gap, bottom - height},
               PixelSize{width, height}};
    bottom -= height + gap;
  }
}

void
GlueMapWindow::DrawPillStack(Canvas &canvas,
                             [[maybe_unused]] const PixelRect &rc) const noexcept
{
  PillStack stack;
  LayoutPillStack(stack, Basic(), GetUIState());
  if (stack.size == 0)
    return;

  const Font &font = *look.overlay.overlay_font;
  canvas.Select(font);

  for (unsigned i = 0; i < stack.size; ++i) {
    const auto &pill = stack.pills[i];

    Color color = COLOR_WHITE, text_color = COLOR_BLACK;
    switch (pill.severity) {
    case PillSeverity::INFO:
      break;

    case PillSeverity::CAUTION:
      if (HasColors())
        color = COLOR_YELLOW;
      break;

    case PillSeverity::ERROR:
      /* without colours, inverted stands out from the white pills */
      if (HasColors())
        color = COLOR_RED;
      else
        color = COLOR_BLACK;
      text_color = COLOR_WHITE;
      break;
    }

    DrawTextPill(canvas, font, pill.rc, pill.text, nullptr, -1, color,
                 text_color);
  }
}

void
GlueMapWindow::DrawThermalEstimate(Canvas &canvas) const noexcept
{
  if (InCirclingMode() && IsNearSelf()) {
    // in circling mode, draw thermal at actual estimated location
    const MapWindowProjection &projection = render_projection;
    const ThermalLocatorInfo &thermal_locator = Calculated().thermal_locator;
    if (thermal_locator.estimate_valid) {
      if (auto p = projection.GeoToScreenIfVisible(thermal_locator.estimate_location)) {
        look.thermal_source_icon.Draw(canvas, *p);
      }
    }
  } else {
    MapWindow::DrawThermalEstimate(canvas);
  }
}

void
GlueMapWindow::RenderTrail(Canvas &canvas,
                           const PixelPoint aircraft_pos) noexcept
{
  TimeStamp min_time;
  switch(GetMapSettings().trail.length) {
  case TrailSettings::Length::OFF:
    return;
  case TrailSettings::Length::LONG:
    min_time = std::max(Basic().time - std::chrono::hours{1}, TimeStamp{});
    break;
  case TrailSettings::Length::SHORT:
    min_time = std::max(Basic().time - std::chrono::minutes{10}, TimeStamp{});
    break;
  case TrailSettings::Length::FULL:
  default:
    min_time = {}; // full
    break;
  }

  /* Trail drift is for thermal centering at near zoom.  At overview
     scales a Full trail shifted by hours of wind looks like a wrong
     ground track (#2835, #709).  GetMapScale 2000 ≈ 16 km short edge. */
  static constexpr double TRAIL_DRIFT_MAX_MAP_SCALE = 2000;

  const bool enable_traildrift =
    GetMapSettings().trail.wind_drift_enabled &&
    InCirclingMode() &&
    render_projection.GetMapScale() <= TRAIL_DRIFT_MAX_MAP_SCALE;

  DrawTrail(canvas, aircraft_pos, min_time, enable_traildrift);
}

void
GlueMapWindow::RenderTrackBearing(Canvas &canvas,
                                  const PixelPoint aircraft_pos) noexcept
{
  DrawTrackBearing(canvas, aircraft_pos, InCirclingMode());
}

void
GlueMapWindow::DrawThermalBand(Canvas &canvas,
                               const PixelRect &rc) const noexcept
{
  if (Calculated().task_stats.total.solution_remaining.IsOk() &&
      Calculated().task_stats.total.solution_remaining.altitude_difference > 50
      && GetDisplayMode() == DisplayMode::FINAL_GLIDE)
    return;

  PixelRect tb_rect;
  tb_rect.left = rc.left;
  tb_rect.right = rc.left+Layout::Scale(25);
  tb_rect.top = Layout::Scale(2);
  tb_rect.bottom = (rc.bottom-rc.top)/5 - Layout::Scale(2);

  /* below the status pills in the top left corner */
  if (const unsigned rows =
        GetStatusPillRows(GetComputerSettings());
      rows > 0) {
    const int shift = GetStatusPillRect(rows - 1, "").bottom;
    tb_rect.top += shift;
    tb_rect.bottom += shift;
  }

  const ThermalBandRenderer &renderer = thermal_band_renderer;
  if (task != nullptr) {
    ProtectedTaskManager::Lease task_manager(*task);
    renderer.DrawThermalBand(Basic(),
                             Calculated(),
                             GetComputerSettings(),
                             canvas,
                             tb_rect,
                             GetComputerSettings().task,
                             true,
                             &task_manager->GetOrderedTask().GetOrderedTaskSettings());
  } else {
    renderer.DrawThermalBand(Basic(),
                             Calculated(),
                             GetComputerSettings(),
                             canvas,
                             tb_rect,
                             GetComputerSettings().task,
                             true);
  }
}

void
GlueMapWindow::DrawStallRatio(Canvas &canvas,
                              const PixelRect &rc) const noexcept
{
  // JMW experimental, display stall sensor
  if (!Basic().stall_ratio_available && !DEBUG_ALL_MAP_OVERLAYS)
    return;

  const auto s = DEBUG_ALL_MAP_OVERLAYS
    ? 0.5
    : std::clamp(Basic().stall_ratio, 0., 1.);
  const int m = rc.GetHeight() * s * s;

  const auto p = rc.GetBottomRight();

  canvas.SelectBlackPen();
  canvas.DrawLine(p.At(-1, -m), p.At(-11, -m));
}
