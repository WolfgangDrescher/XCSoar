// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "PageSettings.hpp"

#include <chrono>

class RaspStore;
struct BrokenDateTime;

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

/**
 * Determine the time which the page's weather overlay forecasts.
 *
 * @param now_utc the current time, to date a forecast which knows
 * only its time of day
 * @return the forecast time, or a default-constructed time_point if
 * the page has no overlay or its time is unknown
 */
[[gnu::pure]]
std::chrono::system_clock::time_point
GetOverlayForecastTime(const PageLayout &layout,
                       const BrokenDateTime &now_utc) noexcept;
