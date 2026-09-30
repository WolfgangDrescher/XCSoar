// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "DisplayMode.hpp"
#include "util/StaticString.hxx"
#include "PageState.hpp"
#include "Weather/WeatherUIState.hpp"

#include <chrono>

/**
 * The state of the user interface.
 */
struct UIState {
  /**
   * Is the display currently blanked?
   *
   * TODO: unimplemented
   */
  bool screen_blanked;

  /**
   * The display mode forced by the user.  If not NONE, it overrides
   * the automatic display mode.
   */
  DisplayMode force_display_mode;

  /**
   * The effective display mode.
   */
  DisplayMode display_mode;

  /**
   * Are the info boxes showing an "auxiliary" set?
   */
  bool auxiliary_enabled;

  /**
   * Which "auxiliary" set is visible if #auxiliary_enabled is true?
   */
  unsigned auxiliary_index;

  /**
   * The index of the InfoBox panel currently being displayed.  If
   * #auxiliary_enabled is true, then this is the same as
   * #auxiliary_index.
   */
  unsigned panel_index;

  /**
   * A copy of the current InfoBox panel name.  This copy is necessary
   * because the original name is in InfoBoxSettings, but MapWindow
   * does not know InfoBoxSettings or UISettings, and needs to know
   * the name for rendering the overlay.
   */
  StaticString<32u> panel_name;

  /**
   * The short title of the current page (see
   * PageSettings::MakeShortTitle()), shown next to the flight mode
   * icon on the map.
   */
  StaticString<64u> map_page_title;

  /**
   * The position of the current page, counting from 1, and the
   * number of pages; 0 on a page which is not configured, e.g. "Map
   * only".
   */
  unsigned map_page_number, map_page_count;

  /**
   * The first line of the weather pill on the map: the source of the
   * page's weather overlay.  Empty when the page has no weather
   * overlay.
   */
  StaticString<32> map_overlay_title;

  /**
   * The second line of the weather pill: the layer and the forecast
   * offset, while the bottom area does not show the weather controls.
   */
  StaticString<96> map_overlay_detail;

  /**
   * Does the weather pill describe the overlay in detail, i.e. are the
   * weather controls hidden?
   */
  bool map_overlay_detailed;

  /**
   * Is the internal battery low and not charging?  Shown as an error
   * pill on the map for as long as it lasts.
   */
  bool battery_low;

  /**
   * Overlay of the current map page.
   */
  PageLayout::Overlay page_overlay;

  PagesState pages;

  /**
   * When did the user last switch between configured pages?  The map
   * shows the page position (see #page_indicator_count) for a short
   * while after this.
   */
  std::chrono::steady_clock::time_point page_indicator_time;

  /**
   * The number of configured pages at #page_indicator_time.  The
   * current one is PagesState::current_index.
   */
  unsigned page_indicator_count;

  WeatherUIState weather;

  void Clear();
};
