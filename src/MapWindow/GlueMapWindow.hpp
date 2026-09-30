// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "MapWindow.hpp"
#include "time/PeriodClock.hpp"
#include "UIUtil/TrackingGestureManager.hpp"
#include "UIUtil/KineticManager.hpp"
#include "Renderer/ThermalBandRenderer.hpp"
#include "Renderer/FinalGlideBarRenderer.hpp"
#include "Renderer/VarioBarRenderer.hpp"
#include "ui/event/Timer.hpp"
#include "ui/event/Notify.hpp"
#include "ui/window/Features.hpp"

#ifdef ENABLE_OPENGL
#include "ui/event/PeriodicTimer.hpp"
#endif

#include <array>

struct Look;
struct GestureLook;
class TopographyThread;
class TerrainThread;
struct NMEAInfo;
struct ComputerSettings;
struct PolarSettings;
struct UIState;

/**
 * Debug aid for HUD layout work: draw every map overlay at once with
 * placeholder data, ignoring the conditions that normally make them
 * mutually exclusive — the GPS status only appears without a fix, the
 * pan info only while panning, the final glide bar only with a valid
 * task, and so on.  Enable with:
 *   make DEBUG_ALL_MAP_OVERLAYS=y …
 */
#ifndef DEBUG_ALL_MAP_OVERLAYS
#define DEBUG_ALL_MAP_OVERLAYS 0
#endif

class OffsetHistory
{
  unsigned int pos = 0;
  std::array<PixelPoint, 30> offsets;

public:
  OffsetHistory() noexcept {
    Reset();
  }

  void Reset() noexcept;
  void Add(PixelPoint p) noexcept;
  PixelPoint GetAverage() const noexcept;
};


class GlueMapWindow : public MapWindow {
  TopographyThread *topography_thread = nullptr;

  TerrainThread *terrain_thread = nullptr;

  PeriodClock mouse_down_clock;

  enum DragMode {
    DRAG_NONE,

#ifdef HAVE_MULTI_TOUCH
    /**
     * Two-finger drag without scale/rotation yet, or single-finger
     * continuation after a pinch; may enter the "real" pan mode when
     * the gesture ends.
     */
    DRAG_MULTI_TOUCH_PAN,

    /**
     * Two-finger pan, pinch-zoom and twist when both finger positions
     * are available.
     */
    DRAG_MULTI_TOUCH_PINCH,
#endif

    DRAG_PAN,
    DRAG_GESTURE,
    DRAG_SIMULATOR,

    /**
     * A press on a pill (see #pressed_pill); lifting the finger on it
     * runs its action.
     */
    DRAG_PILL,
  } drag_mode = DRAG_NONE;

  GeoPoint drag_start_geopoint;
  PixelPoint drag_start;
  TrackingGestureManager gestures;
  bool ignore_single_click = false;

  /**
   * A multi-touch gesture currently owns map projection updates
   * (location, scale, angle).  This is distinct from pan UI
   * (#FOLLOW_PAN, fullscreen layout, crosshair): the gesture may own
   * the map long before pan UI is committed.
   */
  [[gnu::pure]]
  bool GestureOwnsMap() const noexcept {
#ifdef HAVE_MULTI_TOUCH
    return drag_mode == DRAG_MULTI_TOUCH_PAN ||
      drag_mode == DRAG_MULTI_TOUCH_PINCH;
#else
    return false;
#endif
  }

public:
  /**
   * Is a gesture trail currently visible?  Under OpenGL, it may
   * extend beyond this window, because the pointer is captured while
   * the gesture is drawn.
   *
   * @see MainWindow::OnPaint()
   */
  [[gnu::pure]]
  bool HasGestureTrail() const noexcept {
    return gestures.HasPoints();
  }

private:
  /**
   * Should pan chrome (crosshair, pan info) be drawn?  Hidden during
   * an early multi-touch gesture that has not yet committed pan UI,
   * so the crosshair is not painted at the pre-fullscreen map centre.
   */
  [[gnu::pure]]
  bool IsPanChromeVisible() const noexcept {
#ifdef HAVE_MULTI_TOUCH
    if (GestureOwnsMap())
      return IsPanning() &&
        (multi_touch_pan_ui || multi_touch_was_panning);
#endif
    return IsPanning();
  }

#ifdef ENABLE_OPENGL
  KineticManager kinetic_x{std::chrono::milliseconds{700}};
  KineticManager kinetic_y{std::chrono::milliseconds{700}};
  UI::PeriodicTimer kinetic_timer{[this]{ OnKineticTimer(); }};

  /**
   * Re-render terrain at higher OpenGL quantisation after the user
   * stops interacting (see RasterRenderer::GetQuantisation()).
   */
  UI::Timer terrain_quantisation_timer{
    [this]{ OnTerrainQuantisationTimer(); }};

  /**
   * Set after a full-resolution idle terrain redraw so
   * PollTerrainQuantisationIdle() does not repaint every tick.
   */
  bool terrain_quantisation_idle_done = false;
#endif

  /** flag to indicate if the MapItemList should be shown on mouse up */
  bool arm_mapitem_list = false;

  /**
   * The projection which was active when dragging started.
   */
  Projection drag_projection;

#ifdef ENABLE_OPENGL
  /**
   * Animate keyboard / mouse-wheel free-scale zoom.  Pinch stays
   * instantaneous.
   */
  UI::Timer zoom_timer{[this]{ OnZoomTimer(); }};
  double zoom_from_map_scale = 0;
  double zoom_to_map_scale = 0;
  std::chrono::steady_clock::time_point zoom_start_time{};
#endif

#ifdef HAVE_MULTI_TOUCH
  double pinch_start_distance = 0;
  double pinch_start_map_scale = 0;
  GeoPoint pinch_anchor_geo = GeoPoint::Invalid();
  PixelPoint pinch_start_centroid{};
  PixelPoint pinch_last_a{}, pinch_last_b{};

  /** True after finger separation crosses the scale dead zone. */
  bool pinch_scaling = false;

  /** Pan UI was already active at multi-touch down. */
  bool multi_touch_was_panning = false;

  /**
   * Pan UI committed for this gesture (#CommitMultiTouchPanUI).
   * Pure pinch-zoom leaves this false and returns to follow.
   */
  bool multi_touch_pan_ui = false;

  /** Re-anchor single-finger pan after the second finger lifts. */
  bool resume_pan_after_pinch = false;

  Angle pinch_start_finger_angle = Angle::Zero();
  Angle pinch_start_screen_angle = Angle::Zero();

  /** True after finger twist crosses the rotate dead zone. */
  bool pinch_rotating = false;

  /**
   * Hold #manual_rotation_angle instead of the configured orientation.
   * Cleared by UpdateScreenAngle() when pan mode is left.
   */
  bool manual_rotation = false;
  Angle manual_rotation_angle = Angle::Zero();
#endif

  DisplayMode last_display_mode = DisplayMode::NONE;

  OffsetHistory offset_history;

  /*
   * Area of the map where no HUD items should be drawn
   */
  unsigned int bottom_margin = 0;

#ifndef ENABLE_OPENGL
  /**
   * This mutex protects the attributes that are read by the
   * DrawThread but written by another thread.
   */
  Mutex next_mutex;

  /**
   * The new map settings.  It is passed to
   * MapWindowBlackboard::ReadMapSettings() before the next frame.
   */
  MapSettings next_settings_map;

  /**
   * The new glide computer settings.  It is passed to
   * MapWindowBlackboard::ReadGetComputerSettings() before the next
   * frame.
   */
  ComputerSettings next_settings_computer;

  UIState next_ui_state;
#endif

  ThermalBandRenderer thermal_band_renderer;
  FinalGlideBarRenderer final_glide_bar_renderer;
  VarioBarRenderer vario_bar_renderer;
  const GestureLook &gesture_look;

  UI::Timer map_item_timer{[this]{ OnMapItemTimer(); }};

  /**
   * Repaints the page indicator while it fades out, and when it
   * disappears.
   */
  UI::Timer page_indicator_timer{[this]{ OnPageIndicatorTimer(); }};

  /**
   * The UIState::page_indicator_time #page_indicator_timer runs for.
   * Only used in the main thread.
   */
  std::chrono::steady_clock::time_point page_indicator_time{};

  /**
   * The number of configured pages and the current one, copied from
   * #UIState for the page indicator.  The count is zero on a "special"
   * page (e.g. "only map", or panning), which has no position in the
   * list.  Only used in the main thread.
   */
  unsigned page_indicator_count = 0, page_indicator_index = 0;

  UI::Notify redraw_notify{[this]{ PartialRedraw(); }};

  /**
   * Nesting count for #BeginCoalesceFullRedraw() /
   * #EndCoalesceFullRedraw().  While non-zero, #FullRedraw() only
   * sets #full_redraw_pending.
   */
  unsigned coalesce_full_redraw = 0;

  /** A #FullRedraw() was requested while coalescing was active. */
  bool full_redraw_pending = false;

public:
  GlueMapWindow(const Look &look) noexcept;
  virtual ~GlueMapWindow() noexcept;

  void SetTopography(TopographyStore *_topography) noexcept;
  void SetTerrain(RasterTerrain *_terrain) noexcept;

  void SetMapSettings(const MapSettings &new_value) noexcept;
  void SetComputerSettings(const ComputerSettings &new_value) noexcept;
  void SetUIState(const UIState &new_value) noexcept;

  /**
   * Sets a relative margin at the bottom of the screen where no HUD
   * elements should be drawn.
   */
  void SetBottomMargin(unsigned margin) noexcept;

  void SetBottomMarginFactor(unsigned margin_factor) noexcept;

  /**
   * Sets the width at the right edge of the map that is covered by the
   * overlay buttons, so HUD elements in the top right corner can avoid
   * them.
   */
  void SetTopRightMargin(unsigned margin) noexcept;

  /**
   * Update the blackboard from DeviceBlackboard and
   * InterfaceBlackboard.
   */
  void ExchangeBlackboard() noexcept;

  /**
   * Suspend threads that are owned by this object.
   */
  void SuspendThreads() noexcept;

  /**
   * Resumt threads that are owned by this object.
   */
  void ResumeThreads() noexcept;

  /**
   * Coalesce #FullRedraw() calls until a matching
   * #EndCoalesceFullRedraw().  Used while the main window applies a
   * multi-step page layout so the map is not painted at intermediate
   * sizes.  Distinct from #DeferRedraw(), which schedules an async
   * invalidate.
   */
  void BeginCoalesceFullRedraw() noexcept {
    ++coalesce_full_redraw;
  }

  void EndCoalesceFullRedraw() noexcept;

  /**
   * Trigger a full redraw of the map.
   */
  void FullRedraw() noexcept;
  void PartialRedraw() noexcept;

  void QuickRedraw() noexcept;

#ifdef ENABLE_OPENGL
  /**
   * Re-evaluate idle terrain quantisation; called from the main timer
   * so simulator startup and async tile loads still refine without
   * a GNSS-driven redraw.
   */
  void PollTerrainQuantisationIdle() noexcept;
#endif

  /**
   * Trigger a deferred redraw.  It will occur in the main thread
   * after all other events have been handled.
   *
   * This method is thread-safe.
   */
  void InjectRedraw() noexcept;

  /**
   * Trigger a deferred redraw.  It will occur in the main thread
   * after all other events have been handled.
   */
  void DeferRedraw() noexcept {
#ifdef ENABLE_OPENGL
    /* with OpenGL, redraws are synchronous (no DrawThread), but
       Invalidate() defers this until the whole screen is redrawn */
    Invalidate();
#else
    /* without OpenGL, we have a DrawThread, and the redraw_notify
       will defer the DrawThread wakeup to merge adjacent calls to
       this method */
    InjectRedraw();
#endif
  }

  void SetPan(bool enable) noexcept;
  void TogglePan() noexcept;
  void PanTo(const GeoPoint &location) noexcept;

  bool ShowMapItems(const GeoPoint &location, bool show_empty_message = true,
                    bool pointer_in_use = true) const noexcept;

protected:
  /* virtual methods from class MapWindow */
  void Render(Canvas &canvas, const PixelRect &rc) noexcept override;
  void DrawThermalEstimate(Canvas &canvas) const noexcept override;
  void RenderTrail(Canvas &canvas,
                   const PixelPoint aircraft_pos) noexcept override;
  void RenderTrackBearing(Canvas &canvas,
                          const PixelPoint aircraft_pos) noexcept override;

  /* virtual methods from class Window */
  void OnCreate() override;
  void OnDestroy() noexcept override;
  bool OnMouseDouble(PixelPoint p) noexcept override;
  bool OnMouseMove(PixelPoint p, unsigned keys) noexcept override;
  bool OnMouseDown(PixelPoint p) noexcept override;
  bool OnMouseUp(PixelPoint p) noexcept override;
  bool OnMouseWheel(PixelPoint p, int delta) noexcept override;

#ifdef HAVE_MULTI_TOUCH
  bool OnMultiTouchDown() noexcept override;
  bool OnMultiTouchMove(PixelPoint a, PixelPoint b) noexcept override;
  bool OnMultiTouchUp() noexcept override;
#endif

  bool OnKeyDown(unsigned key_code) noexcept override;
  void OnCancelMode() noexcept override;
  void OnPaint(Canvas &canvas) noexcept override;
  void OnPaintBuffer(Canvas& canvas) noexcept override;

  /**
   * This event handler gets called when a gesture has
   * been painted by the user
   * @param gesture The gesture string (e.g. "ULR")
   * @return True if the gesture was handled by the
   * event handler, False otherwise
   */
  bool OnMouseGesture(const char* gesture) noexcept;

private:
  void DrawGesture(Canvas &canvas) const noexcept;
  void DrawMapScale(Canvas &canvas, const PixelRect &rc,
                    const MapWindowProjection &projection) const noexcept;
  /**
   * The screen area of the flight mode icon, in the bottom right
   * corner.
   */
  [[gnu::pure]]
  PixelRect GetFlightModeBulb(const PixelRect &rc) const noexcept;

  void DrawFlightMode(Canvas &canvas, const PixelRect &rc) const noexcept;

  /**
   * Format the overlay name and the layer of the weather pills, cut
   * off with an ellipsis if they are too long.  The detail is empty
   * while the weather controls show it.
   */
  void FormatWeatherPill(StaticString<32> &title,
                         StaticString<128> &detail,
                         const UIState &ui_state) const noexcept;

  /**
   * Format the text of the pill which tells about the data source
   * (simulator, replay).  Empty if the data comes from the GPS.
   */
  static void FormatDataSource(StaticString<32> &buffer,
                               const NMEAInfo &basic) noexcept;

  /**
   * The screen area of the status pill in the top left corner,
   * counting rows from the top.
   */
  [[gnu::pure]]
  PixelRect GetStatusPillRect(unsigned row,
                              const char *text) const noexcept;

  static void FormatBallast(StaticString<32> &buffer,
                            double litres) noexcept;

  /**
   * The screen area of the ballast pill: as wide as for the ballast
   * when the dump started.
   */
  [[gnu::pure]]
  PixelRect GetBallastPillRect(unsigned row,
                               const PolarSettings &polar) const noexcept;

  /**
   * How many status pills are there in the top left corner?
   */
  [[gnu::pure]]
  static unsigned GetStatusPillRows(const ComputerSettings &settings) noexcept;

  /**
   * Draw the pill in the top left corner which tells about a running
   * ballast dump.
   */
  void DrawStatusPills(Canvas &canvas, const PixelRect &rc) const noexcept;

  /**
   * The pills which react to a tap.
   */
  enum class MapPill : uint8_t {
    NONE,

    /** opens the replay dialog */
    REPLAY,

    /** opens the flight setup */
    BALLAST,

    /** shows and hides the weather controls */
    WEATHER,
  };

  /**
   * How urgent is a pill in the stack in the bottom left corner?
   */
  enum class PillSeverity : uint8_t {
    /** plain information: white */
    INFO,

    /** something unusual, like the simulator: yellow */
    CAUTION,

    /** something which does not work and stays until it is fixed:
        red */
    ERROR,
  };

  struct StackPill {
    StaticString<128> text;
    PillSeverity severity;

    /** what a tap on the pill does */
    MapPill tap;

    /** where the pill is on the screen; see LayoutPillStack() */
    PixelRect rc;
  };

  /**
   * The pills stacked above the map scale in the bottom left corner,
   * from the top: error conditions, simulator and replay, the weather
   * overlay and its layer.
   */
  struct PillStack {
    std::array<StackPill, 8> pills;
    unsigned size = 0;
  };

  /**
   * Fill the stack with the pills which are due now, and place them
   * above the map scale.
   */
  void LayoutPillStack(PillStack &stack, const NMEAInfo &basic,
                       const UIState &ui_state) const noexcept;

  void DrawPillStack(Canvas &canvas, const PixelRect &rc) const noexcept;

  /**
   * Which pill is at the given point?
   */
  [[gnu::pure]]
  MapPill GetPillAt(PixelPoint p) const noexcept;

  /**
   * The pill pressed in #DRAG_PILL.
   */
  MapPill pressed_pill = MapPill::NONE;
  void DrawCrossHairs(Canvas &canvas) const noexcept;
  void DrawPanInfo(Canvas &canvas) const noexcept;
  void DrawThermalBand(Canvas &canvas, const PixelRect &rc) const noexcept;
  void DrawFinalGlide(Canvas &canvas, const PixelRect &rc) const noexcept;
  void DrawVario(Canvas &canvas, const PixelRect &rc) const noexcept;
  void DrawStallRatio(Canvas &canvas, const PixelRect &rc) const noexcept;

  /**
   * Draw the position of the current page in the list of configured
   * pages for a short while after switching pages, over the buffered
   * map (see OnPaint()).
   */
  void DrawPageIndicator(Canvas &canvas) const noexcept;

  void SwitchZoomClimb() noexcept;

  void SaveDisplayModeScales() noexcept;

  /**
   * Persist the current projection scale as the circling or cruise
   * scale, depending on the active display mode.
   */
  void PersistCurrentScale() noexcept;

  /**
   * The attribute visible_projection has been edited.
   */
  void OnProjectionModified() noexcept {}

  /**
   * Invoke WindowProjection::UpdateScreenBounds() and trigger updates
   * of data file caches for the new bounds (e.g. topography).
   */
  void UpdateScreenBounds() noexcept;

  void UpdateScreenAngle() noexcept;
  void UpdateProjection() noexcept;

#ifdef HAVE_MULTI_TOUCH
  /**
   * Discard a pending one-finger gesture trail without firing it.
   */
  void DiscardPendingFingerGesture() noexcept;

  /**
   * Begin multi-touch ownership of the map projection (not pan UI).
   */
  void BeginMultiTouchOwnership() noexcept;

  /**
   * Clear multi-touch session flags (ownership, pinch, rotation).
   * Does not change #drag_mode or #follow_mode.
   */
  void ResetMultiTouchSessionState() noexcept;

  /**
   * Commit pan UI for the running gesture: fullscreen map and pan
   * menu, with #FOLLOW_PAN only after the layout has been applied.
   * No-op when already committed or pan UI was active at touch-down.
   */
  void CommitMultiTouchPanUI() noexcept;

  /**
   * Re-base pinch anchors after a layout change (pan UI commit) so the
   * next motion does not jump in scale, rotation, or location.
   */
  void RebasePinchAfterLayoutChange(PixelPoint a, PixelPoint b,
                                    double distance,
                                    PixelPoint centroid) noexcept;
#endif

public:
  void SetLocation(const GeoPoint location) noexcept;

  /**
   * Update the visible_projection location, but only if the new
   * location is sufficiently distant from the current one.  This
   * shall avoid unnecessary map jiggling.  This is a great
   * improvement for E Ink displays to reduce flickering.
   */
  void SetLocationLazy(const GeoPoint location) noexcept;

  void UpdateMapScale() noexcept;

  /**
   * Restore the map scale from MapSettings::cruise_scale or
   * MapSettings::circling_scale.
   */
  void RestoreMapScale() noexcept;

  void UpdateDisplayMode() noexcept;
  void SetMapScale(double scale) noexcept;
  void SetFreeMapScale(double scale) noexcept;

  /**
   * Smoothly animate to a free map scale (keyboard / mouse wheel).
   * No-op path on builds without OpenGL: applies the scale immediately.
   */
  void AnimateFreeMapScale(double scale) noexcept;

protected:
  DisplayMode GetDisplayMode() const noexcept {
    return GetUIState().display_mode;
  }

  bool InCirclingMode() const noexcept {
    return GetUIState().display_mode == DisplayMode::CIRCLING;
  }

private:
  void OnMapItemTimer() noexcept;
  void OnPageIndicatorTimer() noexcept;

#ifdef ENABLE_OPENGL
  void OnKineticTimer() noexcept;
  void CancelZoomAnimation() noexcept;
  void OnZoomTimer() noexcept;
  void NoteTerrainQuantisationUserActivity() noexcept;
  void OnTerrainQuantisationTimer() noexcept;
#endif
};
