// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ActionInterface.hpp"
#include "Interface.hpp"
#include "thread/Mutex.hxx"
#include "MainWindow.hpp"
#include "Projection/MapWindowProjection.hpp"
#include "Language/Language.hpp"
#include "InfoBoxes/InfoBoxManager.hpp"
#include "FLARM/Glue.hpp"
#include "Device/MultipleDevices.hpp"
#include "Blackboard/DeviceBlackboard.hpp"
#include "CalculationThread.hpp"
#include "Task/ProtectedTaskManager.hpp"
#include "Profile/Profile.hpp"
#include "UIState.hpp"
#include "Operation/MessageOperationEnvironment.hpp"
#include "Components.hpp"
#include "BackendComponents.hpp"
#include "DataGlobals.hpp"
#include "PageActions.hpp"
#include "PageSettings.hpp"
#include "PageOverlayTitle.hpp"
#include "Weather/Features.hpp"
#include "DataComponents.hpp"
#include "LogFile.hpp"
#include "Terrain/RasterTerrain.hpp"
#include "Weather/Rasp/RaspStore.hpp"
#include "util/StringBuilder.hxx"
#include "util/UTF8.hpp"
#include "time/BrokenDateTime.hpp"

using namespace CommonInterface;

namespace ActionInterface {
static void
SendGetComputerSettings() noexcept;
}

static void
UpdateMapHudInfo(UIState &state) noexcept;

void
XCSoarInterface::ReceiveGPS() noexcept
{
  {
    auto &device_blackboard = *backend_components->device_blackboard;
    const std::lock_guard lock{device_blackboard.mutex};

    ReadBlackboardBasic(device_blackboard.Basic());

    const NMEAInfo &real = device_blackboard.RealState();
    Private::movement_detected = real.alive && real.gps.real &&
      real.MovementDetected();
  }

  BroadcastGPSUpdate();

  if (!Basic().flarm.traffic.IsEmpty())
    /* auto-load FlarmNet when traffic is seen */
    LoadFlarmDatabases();
}

void
XCSoarInterface::ReceiveCalculated() noexcept
{
  {
    auto &device_blackboard = *backend_components->device_blackboard;
    const std::lock_guard lock{device_blackboard.mutex};

    ReadBlackboardCalculated(device_blackboard.Calculated());
    device_blackboard.ReadComputerSettings(GetComputerSettings());
  }

  BroadcastCalculatedUpdate();
}

void
XCSoarInterface::ExchangeBlackboard() noexcept
{
  ExchangeDeviceBlackboard();
  ActionInterface::SendGetComputerSettings();
  ActionInterface::SendMapSettings();
}

void
XCSoarInterface::ExchangeDeviceBlackboard() noexcept
{
  auto &device_blackboard = *backend_components->device_blackboard;
  const std::lock_guard lock{device_blackboard.mutex};
  device_blackboard.ReadComputerSettings(GetComputerSettings());
}

void
ActionInterface::SendGetComputerSettings() noexcept
{
  assert(backend_components->calculation_thread != nullptr);

  main_window->SetComputerSettings(GetComputerSettings());

  backend_components->calculation_thread->SetComputerSettings(GetComputerSettings());
  backend_components->calculation_thread->SetScreenDistanceMeters(main_window->GetProjection().GetScreenDistanceMeters());
}

void
ActionInterface::SetBallastLitres(double ballast_litres, bool to_devices) noexcept
{
  GlidePolar &polar = SetComputerSettings().polar.glide_polar_task;
  polar.SetBallastLitres(ballast_litres);

  if (backend_components)
    backend_components->SetTaskPolar(GetComputerSettings().polar);

  if (to_devices && backend_components && backend_components->devices) {
    const double ref_mass = polar.GetReferenceMass();
    if (ref_mass > 0) {
      MessageOperationEnvironment env;
      backend_components->devices->PutBallast(polar.GetBallastFraction(),
                                              polar.GetBallastOverload(),
                                              env);
    }
  }
}

void
ActionInterface::SetBallastFraction(double fraction, bool to_devices) noexcept
{
  GlidePolar &polar = SetComputerSettings().polar.glide_polar_task;
  polar.SetBallastFraction(fraction);

  if (backend_components)
    backend_components->SetTaskPolar(GetComputerSettings().polar);

  if (to_devices && backend_components && backend_components->devices) {
    const double ref_mass = polar.GetReferenceMass();
    if (ref_mass > 0) {
      MessageOperationEnvironment env;
      backend_components->devices->PutBallast(polar.GetBallastFraction(),
                                              polar.GetBallastOverload(),
                                              env);
    }
  }
}

void
ActionInterface::SetBugs(double bugs, bool to_devices) noexcept
{
  CommonInterface::SetComputerSettings().polar.SetBugs(bugs);

  if (backend_components)
    backend_components->SetTaskPolar(GetComputerSettings().polar);

  if (to_devices && backend_components && backend_components->devices) {
    MessageOperationEnvironment env;
    backend_components->devices->PutBugs(bugs, env);
  }
}

void
ActionInterface::SetCrewMass(double crew_mass, bool to_devices) noexcept
{
  GlidePolar &polar = SetComputerSettings().polar.glide_polar_task;
  polar.SetCrewMass(crew_mass);

  if (backend_components)
    backend_components->SetTaskPolar(GetComputerSettings().polar);

  if (to_devices && backend_components && backend_components->devices) {
    MessageOperationEnvironment env;
    backend_components->devices->PutCrewMass(crew_mass, env);
  }
}

void
ActionInterface::SetEmptyMass(double empty_mass, bool to_devices) noexcept
{
  GlidePolar &polar = SetComputerSettings().polar.glide_polar_task;
  polar.SetEmptyMass(empty_mass);

  if (backend_components)
    backend_components->SetTaskPolar(GetComputerSettings().polar);

  if (to_devices && backend_components && backend_components->devices) {
    MessageOperationEnvironment env;
    backend_components->devices->PutEmptyMass(empty_mass, env);
  }
}

void
ActionInterface::SetMacCready(double mc, bool to_devices) noexcept
{
  // Repeated adjustment of MC with the +/- UI elements could result in
  // an MC which is slightly larger than 0. Since the calculations
  // fundamentally change depending on  "MC == 0" or "MC <> 0" force
  // a 0 for small MC values.
  if (mc < 0.01)
    mc = 0;

  /* update interface settings */

  GlidePolar &polar = SetComputerSettings().polar.glide_polar_task;
  polar.SetMC(mc);

  /* update InfoBoxes (that might show the MacCready setting) */

  InfoBoxManager::SetDirty();

  /* send to calculation thread and trigger recalculation */
  if (backend_components)
    backend_components->SetTaskPolar(GetComputerSettings().polar);

  /* send to external devices */

  if (to_devices && backend_components && backend_components->devices) {
    MessageOperationEnvironment env;
    backend_components->devices->PutMacCready(mc, env);
  }
}

void ActionInterface::SetManualMacCready(double mc, bool to_devices) noexcept
{
  TaskBehaviour &task_behaviour = CommonInterface::SetComputerSettings().task;
  if (task_behaviour.auto_mc) {
    task_behaviour.auto_mc = false;
    Profile::Set(ProfileKeys::AutoMc, false);
  }

  SetMacCready(mc, to_devices);
}

void
ActionInterface::OffsetManualMacCready(double offset, bool to_devices) noexcept
{
  const GlidePolar &polar = GetComputerSettings().polar.glide_polar_task;
  const auto old_mc = polar.GetMC();
  auto mc = old_mc + offset;
  if (mc < 0)
    mc = 0;
  else if (mc > 5)
    mc = 5;

  if (mc != old_mc)
    SetManualMacCready(mc, to_devices);
}

void
ActionInterface::SendMapSettings(const bool trigger_draw) noexcept
{
  if (trigger_draw) {
    main_window->UpdateGaugeVisibility();
    InfoBoxManager::ProcessTimer();
  }

  /* Don't show indicator when the gauge is indicating the traffic anyway */
  SetMapSettings().show_flarm_alarm_level =
    !GetUISettings().traffic.enable_gauge;

  main_window->SetMapSettings(GetMapSettings());

  if (trigger_draw) {
    main_window->FullRedraw();
    BroadcastUISettingsUpdate();
  }

  // TODO: trigger refresh if the settings are changed
}

void
ActionInterface::SendUIState(const bool trigger_draw) noexcept
{
  UpdateMapHudInfo(SetUIState());

  main_window->SetUIState(GetUIState());

  if (trigger_draw)
    main_window->FullRedraw();
}

[[gnu::pure]]
static unsigned
GetPanelIndex(const UIState &ui_state)
{
  if (ui_state.auxiliary_enabled) {
    unsigned panel = ui_state.auxiliary_index;
    if (panel >= InfoBoxSettings::MAX_PANELS)
      panel = InfoBoxSettings::PANEL_AUXILIARY;
    return panel;
  }
  else if (ui_state.display_mode == DisplayMode::CIRCLING)
    return InfoBoxSettings::PANEL_CIRCLING;
  else if (ui_state.display_mode == DisplayMode::FINAL_GLIDE)
    return InfoBoxSettings::PANEL_FINAL_GLIDE;
  else
    return InfoBoxSettings::PANEL_CRUISE;
}

static void
UpdateMapHudInfo(UIState &state) noexcept
{
  const PagesState &pages = state.pages;
  const PageLayout &configured = PageActions::GetConfiguredLayout();
  const PageLayout &layout = PageActions::GetCurrentLayout();

  /* Pan fullscreen keeps the configured map overlay visible — retain its
     type for RASP HUD logic and show the active layer in its pill. */
  const PageLayout &overlay_layout =
    (pages.special_page.IsDefined() &&
     pages.special_page == PageLayout::FullScreen() &&
     configured.IsMapMain() &&
     configured.overlay != PageLayout::Overlay::NONE)
    ? configured
    : layout;

  state.page_overlay = overlay_layout.IsMapMain()
    ? overlay_layout.overlay
    : PageLayout::Overlay::NONE;

  /* the short title of the page; a page which is not configured
     (e.g. "Map only") has no position */
  const auto &page_settings = GetUISettings().pages;
  state.map_page_number = state.map_page_count = 0;
  if (!pages.special_page.IsDefined() &&
      pages.current_index < page_settings.n_pages) {
    char buffer[64];
    state.map_page_title =
      page_settings.MakeShortTitle(pages.current_index,
                                   GetUISettings().info_boxes,
                                   std::span{buffer});
    state.map_page_number = pages.current_index + 1;
    state.map_page_count = page_settings.n_pages;
  } else
    state.map_page_title = layout.infobox_config.enabled
      ? _("Map")
      : _("Full screen");

  state.map_overlay_title.clear();
  state.map_overlay_detail.clear();
  state.map_overlay_detailed = false;
  if (state.page_overlay == PageLayout::Overlay::NONE)
    return;

  const RaspStore *rasp = DataGlobals::GetRasp().get();

  {
    BasicStringBuilder<char> builder{state.map_overlay_title.buffer(),
                                     state.map_overlay_title.capacity()};
    try {
      AppendOverlayTitle(builder, overlay_layout, rasp, false);
    } catch (BasicStringBuilder<char>::Overflow) {
      CropIncompleteUTF8(state.map_overlay_title.buffer());
    }
  }

  /* the weather controls show the layer and the time themselves */
  state.map_overlay_detailed =
    PageActions::GetCurrentBottom() != PageLayout::Bottom::WEATHER_CONTROLS;
  if (!state.map_overlay_detailed)
    return;

  /* the layer is what follows the source */
  StaticString<128> full;
  full.clear();
  {
    BasicStringBuilder<char> builder{full.buffer(), full.capacity()};
    try {
      AppendOverlayTitle(builder, overlay_layout, rasp, true);
    } catch (BasicStringBuilder<char>::Overflow) {
      CropIncompleteUTF8(full.buffer());
    }
  }

  const std::size_t source_length = state.map_overlay_title.length();
  if (full.length() > source_length)
    state.map_overlay_detail = full.c_str() + source_length + 1;

  /* a forecast which is not for now (the pilot looks ahead, or the
     data is old) looks just like one which is: tell the difference,
     in whole hours, or in days beyond 99 hours; the forecasts are for
     the real day, even in a replay of an old flight, so compare with
     the clock */
  const BrokenDateTime now_utc = BrokenDateTime::NowUTC();
  const auto forecast_time = GetOverlayForecastTime(overlay_layout, now_utc);
  if (forecast_time != std::chrono::system_clock::time_point{}) {
    const auto hours = std::chrono::duration_cast<std::chrono::hours>
      (forecast_time - now_utc.ToTimePoint()).count();
    if (!state.map_overlay_detail.empty() && hours != 0)
      state.map_overlay_detail += " ";
    if (hours > 99 || hours < -99)
      state.map_overlay_detail.AppendFormat("%+d d", (int)(hours / 24));
    else if (hours != 0)
      state.map_overlay_detail.AppendFormat("%+d h", (int)hours);
  }
}

void
ActionInterface::UpdateDisplayMode() noexcept
{
  UIState &state = SetUIState();
  const UISettings &settings = GetUISettings();

  state.display_mode = GetNewDisplayMode(settings.info_boxes, state,
                                         Calculated());
  state.panel_index = GetPanelIndex(state);

  const auto &panel = settings.info_boxes.panels[state.panel_index];
  state.panel_name = gettext(panel.name);

  UpdateMapHudInfo(state);
}

void
ActionInterface::SendUIState() noexcept
{
  UpdateMapHudInfo(SetUIState());

  /* force-update all InfoBoxes just in case the display mode has
     changed */
  InfoBoxManager::SetDirty();
  InfoBoxManager::ProcessTimer();

  main_window->SetUIState(GetUIState());
}

void
ActionInterface::ScheduleSendUIState() noexcept
{
  if (main_window != nullptr)
    main_window->ScheduleRefreshInfoBoxes();
}

void
ActionInterface::SetActiveFrequency(const RadioFrequency freq,
                                    const char *freq_name,
                                    bool to_devices) noexcept
{
  assert(freq.IsDefined());

  /* update interface settings */

  SetComputerSettings().radio.active_frequency = freq;
  if(freq_name != nullptr) {
    SetComputerSettings().radio.active_name = freq_name;
  }
  else {
    SetComputerSettings().radio.active_name.clear();
  }

  /* update InfoBoxes (that might show the ActiveFrequency setting) */

  InfoBoxManager::SetDirty();

  /* send to external devices */

  if (to_devices && backend_components && backend_components->devices) {
    MessageOperationEnvironment env;
    backend_components->devices->PutActiveFrequency(freq, freq_name, env);
  }
}

void
ActionInterface::SetStandbyFrequency(const RadioFrequency freq,
                                     const char *freq_name,
                                     bool to_devices) noexcept
{
  assert(freq.IsDefined());

  /* update interface settings */

  SetComputerSettings().radio.standby_frequency = freq;
  if(freq_name != nullptr) {
    SetComputerSettings().radio.standby_name = freq_name;
  }
  else {
    SetComputerSettings().radio.standby_name.clear();
  }

  /* update InfoBoxes (that might show the ActiveFrequency setting) */

  InfoBoxManager::SetDirty();

  /* send to external devices */

  if (to_devices && backend_components && backend_components->devices) {
    MessageOperationEnvironment env;
    backend_components->devices->PutStandbyFrequency(freq, freq_name, env);
  }
}

void
ActionInterface::OffsetActiveFrequency(double offset_khz,
                                       bool to_devices) noexcept
{
  RadioFrequency new_active_freq = SetComputerSettings().radio.active_frequency;
  if(new_active_freq.IsDefined()) {
    new_active_freq.OffsetKiloHertz(offset_khz);
    if(new_active_freq.IsDefined()) {
      ActionInterface::SetActiveFrequency(new_active_freq, nullptr, to_devices);
    }
  }
}

void
ActionInterface::OffsetStandbyFrequency(double offset_khz,
                                        bool to_devices) noexcept
{
  RadioFrequency new_standby_freq = SetComputerSettings().radio.standby_frequency;
  if(new_standby_freq.IsDefined()) {
    new_standby_freq.OffsetKiloHertz(offset_khz);
    if(new_standby_freq.IsDefined()) {
      ActionInterface::SetStandbyFrequency(new_standby_freq, nullptr, to_devices);
    }
  }
}

void
ActionInterface::ExchangeRadioFrequencies(bool to_devices) noexcept
{
  /* send to external devices */
  if (to_devices && backend_components && backend_components->devices) {
    MessageOperationEnvironment env;
    backend_components->devices->ExchangeRadioFrequencies(env);
  }
}

void
ActionInterface::SetTransponderCode(TransponderCode code,
                                    bool to_devices) noexcept
{
  assert(code.IsDefined());

  /* update interface settings */
  SetComputerSettings().transponder.transponder_code = code;

  /* update InfoBoxes (that might show the code setting) */
  InfoBoxManager::SetDirty();

  /* send to external devices */
  if (to_devices && backend_components && backend_components->devices) {
    MessageOperationEnvironment env;
    backend_components->devices->PutTransponderCode(code, env);
  }
}

void
ActionInterface::SetTransponderMode(TransponderMode mode) noexcept
{
  /* update interface settings */
  SetComputerSettings().transponder.transponder_mode = mode;

  /* update InfoBoxes (that might show the mode setting) */
  InfoBoxManager::SetDirty();

  /* Note: no device API currently exists to send only the mode. */
}

void
ActionInterface::SetQNH(AtmosphericPressure qnh, bool to_devices) noexcept
{
  const NMEAInfo &basic = Basic();
  ComputerSettings &settings_computer = SetComputerSettings();

  settings_computer.pressure = qnh;
  settings_computer.pressure_available.Update(basic.clock);

  SendGetComputerSettings();

  InfoBoxManager::SetDirty();
  InfoBoxManager::ProcessTimer();

  if (to_devices && backend_components && backend_components->devices) {
    MessageOperationEnvironment env;
    backend_components->devices->PutQNH(qnh, env);
  }
}

void
ActionInterface::SetStartupLocation() noexcept
{
  if (backend_components == nullptr ||
      backend_components->device_blackboard == nullptr)
    return;

  const auto &poi = GetComputerSettings().poi;
  if (poi.home_location_available) {
    LogString("Start at home waypoint");
    const double alt = poi.home_elevation_available
      ? poi.home_elevation
      : 0;
    backend_components->device_blackboard->SetStartupLocation(poi.home_location,
                                                              alt);
  } else if (data_components != nullptr &&
             data_components->terrain != nullptr) {
    const auto &terrain = *data_components->terrain;
    const GeoPoint loc = terrain.GetTerrainCenter();
    LogString("Start at terrain center");
    backend_components->device_blackboard->SetStartupLocation(
        loc, terrain.GetTerrainHeight(loc).GetValueOr0());
  }
}
