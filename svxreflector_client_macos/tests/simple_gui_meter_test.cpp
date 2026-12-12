#include "simple_gui_meter.hpp"

#include <chrono>
#include <stdexcept>

int main() {
  using simple_gui_meter::Segment;
  using Clock = simple_gui_meter::PeakHold::Clock;
  using namespace std::chrono_literals;
  simple_gui_meter::RxActivity rx_activity;
  simple_gui_meter::PresentationPolicy presentation;
  const auto t0 = Clock::time_point{};
  if (rx_activity.active()) {
    throw std::runtime_error("RX meter activity started active");
  }
  if (!rx_activity.onAudioPacket()) {
    throw std::runtime_error("Initial RX audio without TalkerStart did not activate fallback");
  }
  auto shown = presentation.update(-18.0f, -12.0f, rx_activity.active(), false, t0);
  if (!shown.active || shown.rms_dbfs != -18.0f || shown.peak_dbfs != -12.0f) {
    throw std::runtime_error("Startless RX fallback did not activate the live meter and peak");
  }
  rx_activity.onTalkerStop(false);
  shown = presentation.update(-18.0f, -12.0f, rx_activity.active(), false, t0 + 100ms);
  if (shown.rms_dbfs != simple_gui_meter::kFloorDbfs ||
      shown.peak_dbfs != -12.0f || !shown.active) {
    throw std::runtime_error("TalkerStop did not silence stale RMS while retaining its peak hold");
  }
  if (rx_activity.onAudioPacket()) {
    throw std::runtime_error("Late UDP tail reopened the stopped startless RX fallback");
  }
  shown = presentation.update(-18.0f, -12.0f, rx_activity.active(), false, t0 + 200ms);
  if (shown.rms_dbfs != simple_gui_meter::kFloorDbfs || shown.peak_dbfs != -12.0f) {
    throw std::runtime_error("Late UDP tail restored RMS or changed the held peak");
  }
  shown = presentation.update(-18.0f, -12.0f, rx_activity.active(), false, t0 + 2100ms);
  if (shown.peak_dbfs != simple_gui_meter::kFloorDbfs || shown.active) {
    throw std::runtime_error("Late UDP tail restarted peak hold after TalkerStop");
  }
  rx_activity.onTalkerStart();
  presentation.onRxStart();
  shown = presentation.update(-18.0f, -12.0f, rx_activity.active(), false, t0 + 2200ms);
  if (!shown.active || shown.rms_dbfs != -18.0f || shown.peak_dbfs != -12.0f) {
    throw std::runtime_error("A subsequent TalkerStart did not restore RX meter activity");
  }
  rx_activity.onTalkerStop(true);
  if (rx_activity.active()) {
    throw std::runtime_error("Matched TalkerStop did not end normal RX activity");
  }
  rx_activity.onTalkerStart();
  rx_activity.onTalkerStop(false);
  if (!rx_activity.active()) {
    throw std::runtime_error("Stale mismatched TalkerStop cleared a known active talker");
  }

  presentation.onRxStart();
  shown = presentation.update(-18.0f, -12.0f, true, false, t0);
  if (!shown.active || shown.rms_dbfs != -18.0f || shown.peak_dbfs != -12.0f) {
    throw std::runtime_error("Active RX meter presentation is incorrect");
  }
  shown = presentation.update(-18.0f, -12.0f, true, false, t0 + 1999ms);
  if (shown.rms_dbfs != -18.0f || shown.peak_dbfs != -12.0f) {
    throw std::runtime_error("Peak hold did not persist before two seconds");
  }
  shown = presentation.update(-18.0f, -12.0f, true, false, t0 + 2000ms);
  if (shown.peak_dbfs != -12.0f) {
    throw std::runtime_error("A higher/equal live sample unexpectedly cleared the peak");
  }
  shown = presentation.update(-18.0f, -6.0f, true, false, t0 + 2001ms);
  if (shown.peak_dbfs != -6.0f) {
    throw std::runtime_error("A higher peak did not replace the held peak");
  }
  shown = presentation.update(-18.0f, -20.0f, true, false, t0 + 2500ms);
  if (shown.peak_dbfs != -6.0f) {
    throw std::runtime_error("A lower peak replaced a higher held peak");
  }
  shown = presentation.update(-18.0f, -20.0f, false, false, t0 + 4000ms);
  if (shown.peak_dbfs != -6.0f || !shown.active) {
    throw std::runtime_error("Idle samples shortened a renewed peak hold");
  }
  shown = presentation.update(-18.0f, -20.0f, false, false, t0 + 4001ms);
  if (shown.peak_dbfs != simple_gui_meter::kFloorDbfs) {
    throw std::runtime_error("Renewed peak hold did not expire at its new deadline");
  }

  presentation.onRxStart();
  shown = presentation.update(-18.0f, -12.0f, true, false, t0 + 4100ms);
  if (shown.peak_dbfs != -12.0f) {
    throw std::runtime_error("TalkerStart did not reset immediately for a new RX");
  }
  shown = presentation.update(-18.0f, -12.0f, true, false, t0 + 4200ms);
  if (shown.peak_dbfs != -12.0f) {
    throw std::runtime_error("New RX peak was not displayed");
  }
  shown = presentation.update(-18.0f, -12.0f, false, false, t0 + 4201ms);
  if (shown.rms_dbfs != simple_gui_meter::kFloorDbfs ||
      shown.peak_dbfs != -12.0f || !shown.active) {
    throw std::runtime_error("TalkerStop did not silence RMS while holding peak");
  }
  shown = presentation.update(-18.0f, -12.0f, false, false, t0 + 6099ms);
  if (shown.rms_dbfs != simple_gui_meter::kFloorDbfs ||
      shown.peak_dbfs != -12.0f || !shown.active) {
    throw std::runtime_error("Idle RX did not retain peak until hold expiry");
  }
  shown = presentation.update(-18.0f, -12.0f, false, false, t0 + 6100ms);
  if (shown.rms_dbfs != simple_gui_meter::kFloorDbfs ||
      shown.peak_dbfs != simple_gui_meter::kFloorDbfs || shown.active) {
    throw std::runtime_error("Idle RX retained stale snapshot after peak expiry");
  }

  presentation.onRxStart();
  shown = presentation.update(-9.0f, -7.0f, true, false, t0 + 6200ms);
  shown = presentation.update(-9.0f, -7.0f, true, true, t0 + 6201ms);
  if (shown.peak_dbfs != -7.0f) {
    throw std::runtime_error("RX/TX direction switch inherited old peak hold");
  }
  shown = presentation.update(-9.0f, -25.0f, true, false, t0 + 6202ms);
  if (shown.peak_dbfs != -25.0f) {
    throw std::runtime_error("TX/RX direction switch inherited old peak hold");
  }
  if (simple_gui_meter::segmentAtIndex(0) != Segment::Green ||
      simple_gui_meter::segmentAtIndex(5) != Segment::Green ||
      simple_gui_meter::segmentAtIndex(6) != Segment::Yellow ||
      simple_gui_meter::segmentAtIndex(7) != Segment::Yellow ||
      simple_gui_meter::segmentAtIndex(8) != Segment::Red ||
      simple_gui_meter::segmentAtIndex(9) != Segment::Red) {
    throw std::runtime_error("Ten-segment color boundaries are incorrect");
  }
  const int led_width = simple_gui_meter::segmentWidth(328);
  if (simple_gui_meter::kSegmentCount != 10 || led_width != 31 ||
      simple_gui_meter::kSegmentGap != 2 ||
      simple_gui_meter::segmentOffset(0, led_width) != 0 ||
      simple_gui_meter::segmentOffset(9, led_width) + led_width != 328 ||
      simple_gui_meter::segmentOffset(1, led_width) -
              (simple_gui_meter::segmentOffset(0, led_width) + led_width) != 2 ||
      simple_gui_meter::segmentFillWidth(60.0f, 5, 328) != 31 ||
      simple_gui_meter::segmentFillWidth(60.0f, 6, 328) != 0 ||
      simple_gui_meter::segmentFillWidth(80.0f, 7, 328) != 31 ||
      simple_gui_meter::segmentFillWidth(80.0f, 8, 328) != 0 ||
      simple_gui_meter::segmentFillWidth(100.0f, 9, 328) != 31 ||
      simple_gui_meter::segmentFillWidth(0.0f, 0, 328) != 0 ||
      simple_gui_meter::kRefreshIntervalMs != 100 ||
      simple_gui_meter::kPeakHoldMs != 2000 ||
      simple_gui_meter::peakMarkerLeft(-60.0f, 328, 7) != 0 ||
      simple_gui_meter::peakMarkerLeft(0.0f, 328, 7) != 321 ||
      simple_gui_meter::peakMarkerLeft(-30.0f, 328, 7) != 161) {
    throw std::runtime_error("Meter pixel boundaries, fill or refresh interval are incorrect");
  }
}
