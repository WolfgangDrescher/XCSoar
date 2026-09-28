// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "PageOverlayTitle.hpp"

#include "Language/Language.hpp"
#include "Weather/Features.hpp"
#include "Weather/Rasp/RaspStore.hpp"
#include "util/StaticString.hxx"
#include "util/StringBuilder.hxx"
#include "util/Compiler.h"
#include "Interface.hpp"
#include "UIState.hpp"
#include "time/BrokenDateTime.hpp"

#ifdef HAVE_EDL
#include "Formatter/UserUnits.hpp"
#include "Weather/EDL/Levels.hpp"
#include "Weather/EDL/StateController.hpp"
#endif
#ifdef HAVE_HTTP
#include "DataGlobals.hpp"
#include "Weather/SkySight/SkySightClient.hpp"
#include "Weather/xctherm/XCThermCatalog.hpp"
#endif

void
AppendOverlayTitle(BasicStringBuilder<char> &builder,
                   const PageLayout &layout,
                   const RaspStore *rasp,
                   bool with_layer)
{
  switch (layout.overlay) {
  case PageLayout::Overlay::NONE:
    break;

  case PageLayout::Overlay::RASP:
    builder.Append("RASP");
    if (!with_layer)
      break;

    if (rasp != nullptr &&
        layout.rasp_field >= 0 &&
        unsigned(layout.rasp_field) < rasp->GetItemCount()) {
      const auto &item = rasp->GetItemInfo(layout.rasp_field);
      const char *label = item.label != nullptr
        ? gettext(item.label)
        : item.name;
      if (label != nullptr && *label != '\0') {
        builder.Append(' ');
        builder.Append(label);
      }
    }
    break;

  case PageLayout::Overlay::EDL:
    builder.Append("EDL");
    if (!with_layer)
      break;

#ifdef HAVE_EDL
    {
      EDL::EnsureInitialised();
      char alt[32];
      if (layout.edl_isobar > 0 &&
          EDL::IsSupportedIsobar(unsigned(layout.edl_isobar)))
        FormatUserAltitude(
          EDL::GetAltitudeForIsobar(unsigned(layout.edl_isobar)), alt);
      else
        FormatUserAltitude(EDL::GetAltitude(), alt);
      if (alt[0] != '\0') {
        builder.Append(' ');
        builder.Append(alt);
      }
    }
#endif
    break;

  case PageLayout::Overlay::XCTHERM:
    builder.Append("XC Therm");
    if (!with_layer)
      break;

#ifdef HAVE_HTTP
    {
      builder.Append(' ');
      if (layout.xctherm_layer == PageLayout::XCTHERM_LAYER_AUTO)
        builder.Append(C_("Status", "Auto"));
      else {
        const auto &settings =
          CommonInterface::GetComputerSettings().weather.xctherm;
        const auto &region = XCTherm::GetRegion(settings.model);
        if (layout.xctherm_layer >= 0 &&
            unsigned(layout.xctherm_layer) < region.layer_count)
          builder.Append(
            gettext(region.layers[layout.xctherm_layer].short_label));
      }
    }
#endif
    break;

  case PageLayout::Overlay::SKYSIGHT:
    builder.Append("SkySight");
    if (!with_layer)
      break;

    if (!layout.skysight_overlay.empty()) {
      const char *label = layout.skysight_overlay.c_str();
#ifdef HAVE_HTTP
      if (const auto skysight = DataGlobals::GetSkySight();
          skysight != nullptr)
        if (const auto *layer = skysight->GetSelectedLayer(label);
            layer != nullptr)
          label = layer->name.c_str();
#endif
      builder.Append(' ');
      builder.Append(label);
    }
    break;

  case PageLayout::Overlay::MAX:
    gcc_unreachable();
  }
}

std::chrono::system_clock::time_point
GetOverlayForecastTime(const PageLayout &layout,
                       const BrokenDateTime &now_utc) noexcept
{
  const auto &weather = CommonInterface::GetUIState().weather;

  switch (layout.overlay) {
  case PageLayout::Overlay::NONE:
  case PageLayout::Overlay::MAX:
    break;

  case PageLayout::Overlay::RASP:
    /* RASP times are local times of the current day */
    if (weather.time.IsPlausible()) {
      const auto now_local = now_utc.ToLocal();
      return now_utc.ToTimePoint() +
        (BrokenDateTime{now_local.GetDate(), weather.time}.ToTimePoint() -
         now_local.ToTimePoint());
    }

    break;

  case PageLayout::Overlay::EDL:
    if (weather.edl.forecast_datetime.IsPlausible())
      return weather.edl.forecast_datetime.ToTimePoint();

    break;

  case PageLayout::Overlay::XCTHERM:
    /* XC Therm forecasts full UTC hours of the current day */
    return BrokenDateTime{now_utc.GetDate(),
                          BrokenTime(weather.xctherm_cursor.forecast_utc_hour,
                                     0)}.ToTimePoint();

  case PageLayout::Overlay::SKYSIGHT:
#ifdef HAVE_HTTP
    if (const auto skysight = DataGlobals::GetSkySight();
        skysight != nullptr && !layout.skysight_overlay.empty())
      if (const auto *layer =
            skysight->GetSelectedLayer(layout.skysight_overlay.c_str());
          layer != nullptr && !layer->SupportsLiveTiles() &&
          layer->forecast_time != 0)
        return std::chrono::system_clock::from_time_t(layer->forecast_time);
#endif

    break;
  }

  return {};
}
