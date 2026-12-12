#define SDL_MAIN_HANDLED
#include "simple_gui.hpp"
#include "audio_header_gesture.hpp"

#include "native_language_menu.hpp"
#include "simple_gui_format.hpp"
#include "simple_gui_meter.hpp"
#include "simple_gui_renderer_policy.hpp"
#include "history_scrollbar.hpp"
#include "history_day_duration.hpp"
#include "ui_texts.hpp"
#include "username.hpp"
#include "voice_history.hpp"
#if defined(_WIN32) || defined(SVX_GUI_RECOVERY_TESTING)
#include "../../svxreflector_client_windows/src/windows_power_signal.hpp"
#endif

#include <SDL.h>
#ifdef _WIN32
#include <SDL_syswm.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

void activateWindow(SDL_Window* target) {
  if (!activateNativeWindowIfAppActive(target)) {
    return;
  }
  SDL_RaiseWindow(target);
  SDL_SetWindowInputFocus(target);
}

constexpr int kCanvasWidth = 400;
constexpr int kCanvasHeight = 680;
constexpr int kSettingsWidth = 440;
constexpr int kSettingsHeight = 660;
enum class SettingsPage { Home, Server, Audio, Ptt, General, Info };
const SDL_Rect kPttButton{20, 405, 360, 130};
const SDL_Rect kLatestPlaybackButton{20, 545, 142, 42};
const SDL_Rect kToggleSlider{170, 545, 210, 42};
const SDL_Rect kConnectionRect{268, 132, 112, 86};
const SDL_Rect kSettingsButton{342, 31, 36, 36};
const SDL_Rect kAudioSettingsButton{300, 31, 38, 36};
const SDL_Rect kHistoryButton{258, 31, 36, 36};
const SDL_Rect kSettingsRxVolumeTrack{112, 117, 198, 8};
const SDL_Rect kSettingsMicGainTrack{112, 170, 198, 8};
const SDL_Rect kSettingsTxBassTrack{112, 223, 198, 8};
const SDL_Rect kSettingsTxTrebleTrack{112, 276, 198, 8};
const SDL_Rect kSettingsRxVolumeHitArea{104, 106, 220, 28};
const SDL_Rect kSettingsMicGainHitArea{104, 159, 220, 28};
const SDL_Rect kSettingsTxBassHitArea{104, 212, 220, 28};
const SDL_Rect kSettingsTxTrebleHitArea{104, 265, 220, 28};
const SDL_Rect kSettingsPttLockTrack{112, 300, 198, 8};
const SDL_Rect kSettingsTxTimerTrack{112, 365, 198, 8};
const SDL_Rect kSettingsPttLockHitArea{104, 289, 220, 28};
const SDL_Rect kSettingsTxTimerHitArea{104, 354, 220, 28};
const SDL_Rect kSettingsServerButton{24, 90, 392, 52};
const SDL_Rect kSettingsAudioButton{24, 151, 392, 52};
const SDL_Rect kSettingsPttButton{24, 212, 392, 52};
const SDL_Rect kSettingsGeneralButton{24, 273, 392, 52};
const SDL_Rect kSettingsInfoButton{24, 334, 392, 52};
const SDL_Rect kSettingsHomeBackButton{24, 590, 392, 54};
const SDL_Rect kSettingsGeneralLanguageSelector{226, 91, 190, 44};
const SDL_Rect kSettingsAutoReconnectRow{24, 161, 392, 70};
const SDL_Rect kSettingsAutoReconnectSwitch{340, 182, 54, 28};
const SDL_Rect kSettingsHistoryRecordingRow{24, 238, 392, 58};
const SDL_Rect kSettingsHistoryRecordingSwitch{340, 253, 54, 28};
const SDL_Rect kSettingsHistoryLimitDown{278, 324, 42, 42};
const SDL_Rect kSettingsHistoryLimitUp{372, 324, 42, 42};
const SDL_Rect kSettingsHistoryClear{24, 390, 392, 48};
const SDL_Rect kSettingsProfileSelector{24, 83, 242, 40};
const SDL_Rect kSettingsProfileNewButton{278, 83, 62, 40};
const SDL_Rect kSettingsProfileDeleteButton{348, 83, 68, 40};
const SDL_Rect kSettingsPttSetButton{24, 132, 392, 54};
const SDL_Rect kSettingsPttResetButton{24, 208, 392, 54};
const SDL_Rect kSettingsPttBackButton{24, 590, 392, 54};
const SDL_Rect kSettingsCancelButton{24, 590, 174, 54};
const SDL_Rect kSettingsSaveButton{242, 590, 174, 54};
constexpr int kSettingsFieldCount = 5;
constexpr int kSettingsProfileSelectorFocus = kSettingsFieldCount;
constexpr int kSettingsProfileNewFocus = kSettingsFieldCount + 1;
constexpr int kSettingsProfileDeleteFocus = kSettingsFieldCount + 2;
constexpr int kSettingsCancelFocus = kSettingsFieldCount + 3;
constexpr int kSettingsSaveFocus = kSettingsFieldCount + 4;
constexpr int kSettingsServerFocusCount = kSettingsFieldCount + 5;
constexpr int kSettingsHomeGeneralFocus = 3;
constexpr int kSettingsHomeInfoFocus = 4;
constexpr int kSettingsHomeBackFocus = 5;
constexpr int kSettingsHomeFocusCount = 6;
constexpr int kSettingsGeneralLanguageFocus = 0;
constexpr int kSettingsGeneralReconnectFocus = 1;
constexpr int kSettingsGeneralRecordingFocus = 2;
constexpr int kSettingsGeneralHistoryLimitFocus = 3;
constexpr int kSettingsGeneralHistoryClearFocus = 4;
constexpr int kSettingsGeneralBackFocus = 5;
constexpr int kSettingsGeneralFocusCount = 6;
constexpr int kSettingsInfoBackFocus = 0;
constexpr int kSettingsInfoFocusCount = 1;
constexpr int kSettingsAudioBackFocus = 4;
constexpr int kSettingsAudioFocusCount = 5;
constexpr int kSettingsPttBackFocus = 4;
constexpr int kSettingsPttFocusCount = 5;
const SDL_Rect kProfileCard{20, 132, 240, 86};
constexpr int kServerProfileMenuTop = 142;
constexpr int kServerProfileMenuHeaderHeight = 42;
constexpr int kServerProfileMenuRowHeight = 38;
constexpr int kServerProfileMenuFooterHeight = 42;
constexpr int kServerProfileMenuVisibleRows = 8;

const SDL_Color kBackground{9, 15, 22, 255};
const SDL_Color kPanel{17, 27, 38, 255};
const SDL_Color kPanelRaised{25, 38, 51, 255};
const SDL_Color kBorder{43, 61, 76, 255};
const SDL_Color kText{231, 239, 243, 255};
const SDL_Color kMuted{126, 148, 161, 255};
const SDL_Color kGreen{89, 226, 153, 255};
const SDL_Color kGreenDark{18, 76, 53, 255};
const SDL_Color kRed{255, 101, 111, 255};
const SDL_Color kRedDark{100, 35, 43, 255};
const SDL_Color kAmber{255, 190, 87, 255};
const SDL_Color kAmberDark{82, 60, 31, 255};
const SDL_Color kBlue{103, 180, 255, 255};
const SDL_Color kWhite{255, 255, 255, 255};
const SDL_Color kSwitchOff{74, 87, 98, 255};

using Glyph = std::array<uint8_t, 7>;

Glyph glyphRows(uint32_t input) {
  if (input == 0x00e4 || input == 0x00c4) {
    return {10, 14, 17, 17, 31, 17, 17};
  }
  if (input == 0x00f6 || input == 0x00d6) {
    return {10, 14, 17, 17, 17, 17, 14};
  }
  if (input == 0x00e5 || input == 0x00c5) {
    return {4, 10, 4, 14, 17, 17, 31};
  }
  if (input > 0x7f) {
    input = '?';
  }
  const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(input)));
  switch (c) {
    case 'A': return {14, 17, 17, 31, 17, 17, 17};
    case 'B': return {30, 17, 17, 30, 17, 17, 30};
    case 'C': return {14, 17, 16, 16, 16, 17, 14};
    case 'D': return {30, 17, 17, 17, 17, 17, 30};
    case 'E': return {31, 16, 16, 30, 16, 16, 31};
    case 'F': return {31, 16, 16, 30, 16, 16, 16};
    case 'G': return {14, 17, 16, 23, 17, 17, 15};
    case 'H': return {17, 17, 17, 31, 17, 17, 17};
    case 'I': return {14, 4, 4, 4, 4, 4, 14};
    case 'J': return {7, 2, 2, 2, 2, 18, 12};
    case 'K': return {17, 18, 20, 24, 20, 18, 17};
    case 'L': return {16, 16, 16, 16, 16, 16, 31};
    case 'M': return {17, 27, 21, 21, 17, 17, 17};
    case 'N': return {17, 25, 25, 21, 19, 19, 17};
    case 'O': return {14, 17, 17, 17, 17, 17, 14};
    case 'P': return {30, 17, 17, 30, 16, 16, 16};
    case 'Q': return {14, 17, 17, 17, 21, 18, 13};
    case 'R': return {30, 17, 17, 30, 20, 18, 17};
    case 'S': return {15, 16, 16, 14, 1, 1, 30};
    case 'T': return {31, 4, 4, 4, 4, 4, 4};
    case 'U': return {17, 17, 17, 17, 17, 17, 14};
    case 'V': return {17, 17, 17, 17, 17, 10, 4};
    case 'W': return {17, 17, 17, 21, 21, 21, 10};
    case 'X': return {17, 17, 10, 4, 10, 17, 17};
    case 'Y': return {17, 17, 10, 4, 4, 4, 4};
    case 'Z': return {31, 1, 2, 4, 8, 16, 31};
    case '0': return {14, 17, 19, 21, 25, 17, 14};
    case '1': return {4, 12, 4, 4, 4, 4, 14};
    case '2': return {30, 1, 1, 14, 16, 16, 31};
    case '3': return {30, 1, 1, 14, 1, 1, 30};
    case '4': return {18, 18, 18, 31, 2, 2, 2};
    case '5': return {31, 16, 16, 30, 1, 1, 30};
    case '6': return {14, 16, 16, 30, 17, 17, 14};
    case '7': return {31, 1, 2, 4, 8, 8, 8};
    case '8': return {14, 17, 17, 14, 17, 17, 14};
    case '9': return {14, 17, 17, 15, 1, 1, 14};
    case ':': return {0, 4, 4, 0, 4, 4, 0};
    case '.': return {0, 0, 0, 0, 0, 12, 12};
    case ',': return {0, 0, 0, 0, 4, 4, 8};
    case '-': return {0, 0, 0, 31, 0, 0, 0};
    case '_': return {0, 0, 0, 0, 0, 0, 31};
    case '/': return {1, 2, 2, 4, 8, 8, 16};
    case '[': return {14, 8, 8, 8, 8, 8, 14};
    case ']': return {14, 2, 2, 2, 2, 2, 14};
    case '(': return {2, 4, 8, 8, 8, 4, 2};
    case ')': return {8, 4, 2, 2, 2, 4, 8};
    case '+': return {0, 4, 4, 31, 4, 4, 0};
    case '!': return {4, 4, 4, 4, 4, 0, 4};
    case '?': return {14, 17, 1, 2, 4, 0, 4};
    case '=': return {0, 31, 0, 31, 0, 0, 0};
    case '*': return {0, 4, 21, 14, 21, 4, 0};
    case ' ': return {0, 0, 0, 0, 0, 0, 0};
    default: return {0, 0, 0, 0, 0, 0, 0};
  }
}

void setColor(SDL_Renderer* renderer, SDL_Color color) {
  SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
}

void fillRect(SDL_Renderer* renderer, const SDL_Rect& rect, SDL_Color color) {
  setColor(renderer, color);
  SDL_RenderFillRect(renderer, &rect);
}

void outlineRect(SDL_Renderer* renderer, const SDL_Rect& rect, SDL_Color color) {
  setColor(renderer, color);
  SDL_RenderDrawRect(renderer, &rect);
}

void focusOutlineRect(SDL_Renderer* renderer, const SDL_Rect& rect) {
  const SDL_Rect outer{rect.x - 2, rect.y - 2, rect.w + 4, rect.h + 4};
  const SDL_Rect inner{rect.x + 1, rect.y + 1, rect.w - 2, rect.h - 2};
  outlineRect(renderer, outer, kBlue);
  outlineRect(renderer, inner, kBlue);
}

void drawCircleOutline(SDL_Renderer* renderer, int center_x, int center_y, int radius,
                       SDL_Color color) {
  setColor(renderer, color);
  for (int y = -radius; y <= radius; ++y) {
    const int outer_x = static_cast<int>(std::round(
        std::sqrt(static_cast<double>(radius * radius - y * y))));
    const int inner_radius = std::max(0, radius - 2);
    const int inner_x = std::abs(y) <= inner_radius
                            ? static_cast<int>(std::round(std::sqrt(static_cast<double>(
                                  inner_radius * inner_radius - y * y))))
                            : -1;
    SDL_RenderDrawLine(renderer, center_x - outer_x, center_y + y,
                       center_x - inner_x, center_y + y);
    SDL_RenderDrawLine(renderer, center_x + inner_x, center_y + y,
                       center_x + outer_x, center_y + y);
  }
}

void fillPill(SDL_Renderer* renderer, const SDL_Rect& rect, SDL_Color color) {
  setColor(renderer, color);
  const int radius = rect.h / 2;
  for (int y = 0; y < rect.h; ++y) {
    const int relative_y = y - radius;
    const int dx = static_cast<int>(std::round(std::sqrt(static_cast<double>(
        radius * radius - relative_y * relative_y))));
    SDL_RenderDrawLine(renderer, rect.x + radius - dx, rect.y + y,
                       rect.x + rect.w - radius + dx, rect.y + y);
  }
}

void fillCircle(SDL_Renderer* renderer, int center_x, int center_y, int radius,
                SDL_Color color) {
  setColor(renderer, color);
  for (int y = -radius; y <= radius; ++y) {
    const int dx = static_cast<int>(std::round(std::sqrt(static_cast<double>(
        radius * radius - y * y))));
    SDL_RenderDrawLine(renderer, center_x - dx, center_y + y,
                       center_x + dx, center_y + y);
  }
}

struct Utf8Unit {
  uint32_t codepoint = '?';
  size_t length = 1;
  bool valid = false;
};

Utf8Unit decodeUtf8(const std::string& text, size_t offset) {
  if (offset >= text.size()) {
    return {0, 0, false};
  }
  const auto byte = static_cast<unsigned char>(text[offset]);
  if (byte <= 0x7f) {
    return {byte, 1, true};
  }
  size_t length = 0;
  uint32_t codepoint = 0;
  uint32_t minimum = 0;
  if (byte >= 0xc2 && byte <= 0xdf) {
    length = 2;
    codepoint = byte & 0x1fu;
    minimum = 0x80;
  } else if (byte >= 0xe0 && byte <= 0xef) {
    length = 3;
    codepoint = byte & 0x0fu;
    minimum = 0x800;
  } else if (byte >= 0xf0 && byte <= 0xf4) {
    length = 4;
    codepoint = byte & 0x07u;
    minimum = 0x10000;
  } else {
    return {'?', 1, false};
  }
  if (offset + length > text.size()) {
    return {'?', 1, false};
  }
  for (size_t index = 1; index < length; ++index) {
    const auto continuation = static_cast<unsigned char>(text[offset + index]);
    if ((continuation & 0xc0u) != 0x80u) {
      return {'?', 1, false};
    }
    codepoint = (codepoint << 6) | (continuation & 0x3fu);
  }
  if (codepoint < minimum || codepoint > 0x10ffff ||
      (codepoint >= 0xd800 && codepoint <= 0xdfff)) {
    return {'?', 1, false};
  }
  return {codepoint, length, true};
}

size_t utf8Length(const std::string& text) {
  size_t count = 0;
  for (size_t offset = 0; offset < text.size(); ++count) {
    const Utf8Unit unit = decodeUtf8(text, offset);
    offset += unit.length;
  }
  return count;
}

size_t utf8PrefixBytes(const std::string& text, size_t codepoints) {
  size_t offset = 0;
  while (offset < text.size() && codepoints > 0) {
    const Utf8Unit unit = decodeUtf8(text, offset);
    offset += unit.length;
    --codepoints;
  }
  return offset;
}

size_t utf8SuffixOffset(const std::string& text, size_t codepoints) {
  size_t offset = 0;
  const size_t skip = utf8Length(text) > codepoints
                          ? utf8Length(text) - codepoints
                          : 0;
  for (size_t index = 0; index < skip && offset < text.size(); ++index) {
    offset += decodeUtf8(text, offset).length;
  }
  return offset;
}

std::string uiText(const std::string& language, std::string_view key) {
  const char* value = svxreflector_client_ui::text(language, key);
  return value == nullptr ? std::string(key) : std::string(value);
}

int textWidth(const std::string& text, int scale) {
  const size_t characters = utf8Length(text);
  if (characters == 0) {
    return 0;
  }
  return static_cast<int>(characters) * 6 * scale - scale;
}

void drawText(SDL_Renderer* renderer, const std::string& text, int x, int y,
              int scale, SDL_Color color) {
  std::vector<SDL_Rect> pixels;
  pixels.reserve(utf8Length(text) * 20);
  int cursor_x = x;
  for (size_t offset = 0; offset < text.size();) {
    const Utf8Unit unit = decodeUtf8(text, offset);
    const Glyph glyph = glyphRows(unit.valid ? unit.codepoint : '?');
    for (int row = 0; row < 7; ++row) {
      int column = 0;
      while (column < 5) {
        const bool lit = (glyph[static_cast<size_t>(row)] & (1u << (4 - column))) != 0;
        if (!lit) {
          ++column;
          continue;
        }
        const int run_start = column;
        do {
          ++column;
        } while (column < 5 &&
                 (glyph[static_cast<size_t>(row)] & (1u << (4 - column))) != 0);
        pixels.push_back({cursor_x + run_start * scale, y + row * scale,
                          (column - run_start) * scale, scale});
      }
    }
    cursor_x += 6 * scale;
    offset += unit.length;
  }
  if (!pixels.empty()) {
    setColor(renderer, color);
    SDL_RenderFillRects(renderer, pixels.data(), static_cast<int>(pixels.size()));
  }
}

void drawCenteredText(SDL_Renderer* renderer, const std::string& text, int center_x,
                      int y, int scale, SDL_Color color) {
  drawText(renderer, text, center_x - textWidth(text, scale) / 2, y, scale, color);
}

std::string fitText(const std::string& text, size_t max_characters) {
  const size_t characters = utf8Length(text);
  if (characters <= max_characters) {
    return text;
  }
  if (max_characters <= 3) {
    return text.substr(0, utf8PrefixBytes(text, max_characters));
  }
  return text.substr(0, utf8PrefixBytes(text, max_characters - 3)) + "...";
}

std::string tailFitText(const std::string& text, size_t max_characters) {
  const size_t characters = utf8Length(text);
  if (characters <= max_characters) {
    return text;
  }
  if (max_characters <= 3) {
    return text.substr(utf8SuffixOffset(text, max_characters));
  }
  return "..." + text.substr(utf8SuffixOffset(text, max_characters - 3));
}

void drawCard(SDL_Renderer* renderer, const SDL_Rect& rect) {
  fillRect(renderer, rect, kPanel);
  outlineRect(renderer, rect, kBorder);
}

bool pointInRect(float x, float y, const SDL_Rect& rect) {
  return x >= static_cast<float>(rect.x) &&
         y >= static_cast<float>(rect.y) &&
         x < static_cast<float>(rect.x + rect.w) &&
         y < static_cast<float>(rect.y + rect.h);
}

struct LogicalPoint {
  float x = 0.0f;
  float y = 0.0f;
};

LogicalPoint windowToLogical(SDL_Renderer* renderer, int x, int y) {
  LogicalPoint point;
  SDL_RenderWindowToLogical(renderer, x, y, &point.x, &point.y);
  return point;
}

}  // namespace

struct SimpleGui::Impl {
  SimpleGui::LanguageMenuSelector language_menu_selector;
  SDL_Window* window = nullptr;
  SDL_Renderer* renderer = nullptr;
  SDL_Window* settings_window = nullptr;
  SDL_Renderer* settings_renderer = nullptr;
  SDL_Window* history_window = nullptr;
  SDL_Renderer* history_renderer = nullptr;
  voice_history::Service* history_service = nullptr;
#if defined(_WIN32) || defined(SVX_GUI_RECOVERY_TESTING)
  windows_power_signal::Bridge power_bridge;
  bool pending_power_ptt_release = false;
#endif
#ifdef _WIN32
  windows_power_signal::Hook power_hook;
#endif
#ifdef SVX_GUI_RECOVERY_TESTING
  void* power_test_hwnd = nullptr;
  std::size_t power_recovery_count_for_testing = 0;
#endif
  voice_history::Snapshot history_snapshot;
  std::string history_selected_id;
  bool history_selection_changed_since_pause = false;
  struct HistoryRow { bool day_header = false; std::string day; int entry_index = -1; int day_count = 0; std::int64_t day_duration_ms = 0; };
  mutable std::vector<HistoryRow> cached_history_rows;
  mutable bool history_rows_dirty = true;
  bool history_groups_initialized = false;
  std::set<std::string> known_history_days;
  const std::vector<HistoryRow>& historyRows() const {
    if (!history_rows_dirty) return cached_history_rows;
    std::map<std::string, std::vector<int>, std::greater<>> days;
    for (std::size_t i = 0; i < history_snapshot.entries.size(); ++i) {
      const auto timestamp = static_cast<std::time_t>(history_snapshot.entries[i].started_unix_ms / 1000);
      std::tm local{};
#if defined(_WIN32)
      localtime_s(&local, &timestamp);
#else
      localtime_r(&timestamp, &local);
#endif
      char date[16]{};
      if (local.tm_year != 0 || local.tm_mon != 0 || local.tm_mday != 0)
        std::strftime(date, sizeof(date), "%Y-%m-%d", &local);
      days[date].push_back(static_cast<int>(i));
    }
    cached_history_rows.clear();
    for (const auto& [day, indices] : days) {
      std::int64_t duration_ms = 0;
      for (const int index : indices)
        duration_ms += std::max<std::int64_t>(0, history_snapshot.entries[static_cast<std::size_t>(index)].duration_ms);
      cached_history_rows.push_back({true, day, -1, static_cast<int>(indices.size()), duration_ms});
      if (collapsed_history_days.count(day) == 0)
        for (const int index : indices) cached_history_rows.push_back({false, day, index, 0});
    }
    history_rows_dirty = false;
    return cached_history_rows;
  }
  static std::string historyDay(const voice_history::Entry& entry) {
    const auto timestamp = static_cast<std::time_t>(entry.started_unix_ms / 1000);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &timestamp);
#else
    localtime_r(&timestamp, &local);
#endif
    char date[16]{};
    std::strftime(date, sizeof(date), "%Y-%m-%d", &local);
    return date;
  }
  int historyMaxScroll() const {
    return std::max(0, static_cast<int>(historyRows().size()) - 8);
  }
  void initializeHistoryGroups() {
    if (history_groups_initialized || history_snapshot.entries.empty()) return;
    std::set<std::string, std::greater<>> days;
    for (const auto& entry : history_snapshot.entries) days.insert(historyDay(entry));
    if (!days.empty()) {
      const std::string newest_day = *days.begin();
      for (const auto& day : days) {
        known_history_days.insert(day);
        if (day != newest_day) collapsed_history_days.insert(day);
      }
    }
    history_groups_initialized = true;
    history_rows_dirty = true;
  }
  void updateHistoryDays() {
    if (history_snapshot.entries.empty()) return;
    if (!history_groups_initialized) {
      initializeHistoryGroups();
      return;
    }
    for (const auto& entry : history_snapshot.entries) {
      const std::string day = historyDay(entry);
      if (known_history_days.insert(day).second) collapsed_history_days.insert(day);
    }
  }
  std::chrono::steady_clock::time_point next_history_snapshot;
  Uint32 history_window_id = 0;
  int history_scroll = 0;
  bool history_scrollbar_dragging = false;
  int history_scrollbar_drag_offset = 0;
  std::set<std::string> collapsed_history_days;
  std::string history_auto_open_day;
  std::string history_notice;
  std::chrono::steady_clock::time_point history_notice_until{};
  SimpleGuiSettings current_settings;
  SimpleGuiSettings settings_form;
  std::vector<client_settings::ServerProfile> server_profiles;
  int selected_server_profile = -1;
  std::string settings_profile_name;
  std::string language_code = "en";
  int settings_focused_field = 0;
  SettingsPage settings_page = SettingsPage::Home;
  bool audio_shortcut_entry = false;
  std::string settings_error;
  std::string settings_message;
  std::string ptt_key_message;
  bool settings_needs_redraw = false;
  bool settings_close_after_mouse_up = false;
  bool capturing_ptt_key = false;
  SDL_Keycode ptt_key_code = SDLK_SPACE;
  bool last_ptt_supported = true;
  bool last_channel_busy = false;
  bool last_transmitting = false;
  bool last_connected = false;
  bool last_settings_enabled = true;
  bool last_auto_reconnect = true;
  bool last_history_recording_enabled = true;
  bool last_playback_muted = false;
  std::string app_version = "development";
  std::string app_build_number = "development";
  AudioHeaderGesture audio_mouse_gesture;
  AudioHeaderGesture audio_touch_gesture;
  int last_history_limit_mb = 100;
  bool last_history_available = false;
  bool history_live_busy = false;
  bool history_clear_confirmation = false;
  bool server_profile_menu_open = false;
  int server_profile_menu_cursor = -1;
  int server_profile_menu_first_visible = 0;
  bool profile_switch_pending = false;
  bool profile_switch_waiting_for_disconnect = false;
  std::string profile_switch_endpoint;
  std::string profile_switch_username;
  bool last_audio_controls_enabled = true;
  int last_microphone_gain_percent = 100;
  int last_rx_volume_percent = 100;
  int last_tx_bass_percent = 50;
  int last_tx_treble_percent = 50;
  int last_ptt_lock_timer_seconds = 60;
  int last_tx_timer_seconds = 61;
  bool ptt_inhibited_until_released = false;
  bool ptt_key_down = false;
  bool ptt_mouse_button_down = false;
  bool ptt_touch_active = false;
  SDL_FingerID ptt_touch_finger = -1;
  bool main_mouse_button_down = false;
  bool main_touch_active = false;
  SDL_FingerID main_touch_finger = -1;
  bool key_holds_ptt = false;
  bool mouse_holds_ptt = false;
  bool touch_holds_ptt = false;
  int settings_audio_slider = -1;
  int settings_ptt_timer_slider = -1;
  int settings_touch_audio_slider = -1;
  int settings_touch_ptt_timer_slider = -1;
  bool settings_touch_active = false;
  SDL_FingerID settings_touch_finger = -1;

  explicit Impl(SimpleGui::LanguageMenuSelector selector)
      : language_menu_selector(std::move(selector)) {
    SDL_SetMainReady();
#if defined(__APPLE__)
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
#endif
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    if (!simple_gui_renderer_policy::applyWindowsRendererHints(
            simple_gui_renderer_policy::windowsSoftwarePolicy())) {
      throw std::runtime_error(std::string("Could not apply SDL software-renderer policy: ") + SDL_GetError());
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
      throw std::runtime_error(std::string("SDL initialization failed: ") + SDL_GetError());
    }

    window = SDL_CreateWindow("SVXReflectorClient", SDL_WINDOWPOS_CENTERED,
                              SDL_WINDOWPOS_CENTERED, kCanvasWidth, kCanvasHeight,
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (window == nullptr) {
      const std::string error = SDL_GetError();
      SDL_Quit();
      throw std::runtime_error("Could not create the GUI window: " + error);
    }
    SDL_SetWindowMinimumSize(window, 320, 540);

    renderer = createRenderer(window);
    if (renderer == nullptr) {
      const std::string error = SDL_GetError();
      SDL_DestroyWindow(window);
      window = nullptr;
      SDL_Quit();
      throw std::runtime_error("Could not create the GUI renderer: " + error);
    }
    if (!configureRenderer(renderer, kCanvasWidth, kCanvasHeight)) {
      const std::string error = SDL_GetError();
      SDL_DestroyRenderer(renderer);
      SDL_DestroyWindow(window);
      renderer = nullptr;
      window = nullptr;
      SDL_Quit();
      throw std::runtime_error("Could not set the GUI layout size: " + error);
    }
    SDL_ShowWindow(window);
#ifdef SVX_GUI_RECOVERY_TESTING
    power_test_hwnd = window;
    power_bridge.registerWindow(power_test_hwnd);
#endif
#ifdef _WIN32
    SDL_SysWMinfo wm_info{};
    SDL_VERSION(&wm_info.version);
    if (SDL_GetWindowWMInfo(window, &wm_info) == SDL_TRUE) {
      power_hook.registerForMainWindow(wm_info.info.win.window, power_bridge);
    }
#endif
    restoreAndTrackMainWindowPosition(window);
  }

  ~Impl() {
#ifdef _WIN32
    power_hook.unregister();
#endif
    closeSettingsWindow();
    closeHistoryWindow();
    if (renderer != nullptr) {
      SDL_DestroyRenderer(renderer);
    }
    if (window != nullptr) {
      SDL_DestroyWindow(window);
    }
    SDL_Quit();
  }

  static SDL_Renderer* createRenderer(SDL_Window* target_window,
                                     bool present_vsync = true) {
    const bool windows_software =
        simple_gui_renderer_policy::windowsSoftwarePolicy();
    const Uint32 flags =
        simple_gui_renderer_policy::rendererFlags(windows_software,
                                                   present_vsync);
    SDL_Renderer* target_renderer = SDL_CreateRenderer(target_window, -1, flags);
    if (target_renderer == nullptr && !windows_software) {
      target_renderer = SDL_CreateRenderer(target_window, -1,
                                           SDL_RENDERER_SOFTWARE);
    }
    return target_renderer;
  }

  static bool createConfiguredRenderer(SDL_Window* target_window,
                                       SDL_Renderer*& target_renderer,
                                       int width, int height,
                                       bool present_vsync) {
    target_renderer = createRenderer(target_window, present_vsync);
    if (configureRenderer(target_renderer, width, height)) return true;
    if (target_renderer != nullptr) {
      SDL_DestroyRenderer(target_renderer);
      target_renderer = nullptr;
    }
    target_renderer = SDL_CreateRenderer(target_window, -1, SDL_RENDERER_SOFTWARE);
    if (configureRenderer(target_renderer, width, height)) return true;
    if (target_renderer != nullptr) SDL_DestroyRenderer(target_renderer);
    target_renderer = nullptr;
    return false;
  }

  static bool configureRenderer(SDL_Renderer* target_renderer, int width,
                                int height) {
    return target_renderer != nullptr &&
           SDL_RenderSetLogicalSize(target_renderer, width, height) == 0 &&
           SDL_SetRenderDrawBlendMode(target_renderer, SDL_BLENDMODE_NONE) == 0 &&
           SDL_SetRenderTarget(target_renderer, nullptr) == 0;
  }

  static bool recreateRenderer(SDL_Window* target_window,
                               SDL_Renderer*& target_renderer, int width,
                               int height, bool present_vsync = true) {
    if (target_renderer != nullptr) {
      SDL_DestroyRenderer(target_renderer);
      target_renderer = nullptr;
    }
    return createConfiguredRenderer(target_window, target_renderer, width,
                                    height, present_vsync);
  }

#ifdef SVX_GUI_RECOVERY_TESTING
  static inline bool fail_next_renderer_recovery_for_testing = false;
#endif

  bool recoverRenderers(bool recreate) {
#ifdef SVX_GUI_RECOVERY_TESTING
    if (fail_next_renderer_recovery_for_testing) {
      fail_next_renderer_recovery_for_testing = false;
      SDL_SetError("injected renderer recovery failure");
      return false;
    }
#endif
    bool recovered = true;
    auto recover = [&](SDL_Window* target_window, SDL_Renderer*& target_renderer,
                       int width, int height, bool present_vsync) {
      if (target_window == nullptr) return;
      if (recreate || target_renderer == nullptr ||
          !configureRenderer(target_renderer, width, height)) {
        recovered = recreateRenderer(target_window, target_renderer, width,
                                     height, present_vsync) && recovered;
      }
    };
    recover(window, renderer, kCanvasWidth, kCanvasHeight, true);
    recover(settings_window, settings_renderer, kSettingsWidth,
            kSettingsHeight, false);
    recover(history_window, history_renderer, 620, 520, true);
    settings_needs_redraw = settings_window != nullptr;
    history_rows_dirty = true;
    return recovered;
  }

  Uint32 mainWindowId() const { return SDL_GetWindowID(window); }

  Uint32 settingsWindowId() const {
    return settings_window == nullptr ? 0 : SDL_GetWindowID(settings_window);
  }

  void closeHistoryWindow() {
    const bool was_open = history_window != nullptr;
    invokeHistory([](voice_history::Service& service) { service.stop(); });
    if (history_renderer != nullptr) SDL_DestroyRenderer(history_renderer);
    if (history_window != nullptr) SDL_DestroyWindow(history_window);
    history_renderer = nullptr;
    history_window = nullptr;
    history_window_id = 0;
    if (was_open && window != nullptr) activateWindow(window);
  }

  template <typename Fn>
  void invokeHistory(Fn&& operation) {
    if (history_service == nullptr) return;
    try { operation(*history_service); }
    catch (const std::exception& error) { history_snapshot.error = error.what(); }
    catch (...) { history_snapshot.error = text("history.error"); }
  }
  void playHistoryEntry(const std::string& id) {
    if (history_service == nullptr) return;
    invokeHistory([&](voice_history::Service& service) {
      const auto playback = service.snapshot();
      if (playback.current_id == id &&
          playback.playback == voice_history::PlaybackState::Playing) return;
      if (playback.current_id == id &&
          playback.playback == voice_history::PlaybackState::Paused) service.play();
      else service.play(id);
    });
  }
  void playSelectedHistoryEntry() {
    if (history_selected_id.empty()) return;
    const std::string id = history_selected_id;
    playHistoryEntry(id);
  }
  void playHistoryControl() {
    if (history_service == nullptr) return;
    const auto playback = history_service->snapshot();
    if (playback.playback == voice_history::PlaybackState::Playing) {
      invokeHistory([](voice_history::Service& service) { service.pause(); });
    } else if (playback.playback == voice_history::PlaybackState::Paused &&
        (!history_selection_changed_since_pause || history_selected_id == playback.current_id)) {
      invokeHistory([](voice_history::Service& service) { service.play(); });
    } else if (!history_selected_id.empty()) {
      playSelectedHistoryEntry();
    } else {
      invokeHistory([](voice_history::Service& service) { service.play(); });
    }
    history_selection_changed_since_pause = false;
  }
  void pauseHistory() {
    if (history_service != nullptr &&
        history_service->snapshot().playback ==
            voice_history::PlaybackState::Playing)
      invokeHistory([](voice_history::Service& service) { service.pause(); });
  }
  void collapseAllHistoryDays() {
    for (const auto& entry : history_snapshot.entries)
      collapsed_history_days.insert(historyDay(entry));
    history_rows_dirty = true;
    history_scroll = std::min(history_scroll, historyMaxScroll());
  }
  void playLatestHistoryEntry() {
    if (history_service == nullptr || history_snapshot.entries.empty()) return;
    const auto& latest = history_snapshot.entries.back();
    const std::string latest_day = historyDay(latest);
    collapsed_history_days.clear();
    for (const auto& entry : history_snapshot.entries) {
      const std::string day = historyDay(entry);
      if (day != latest_day) collapsed_history_days.insert(day);
    }
    history_rows_dirty = true;
    history_auto_open_day = latest_day;
    history_selected_id = latest.id;
    history_selection_changed_since_pause = false;
    const auto& rows = historyRows();
    const auto row = std::find_if(rows.begin(), rows.end(), [&](const HistoryRow& item) {
      return !item.day_header &&
          history_snapshot.entries[static_cast<std::size_t>(item.entry_index)].id == latest.id;
    });
    if (row != rows.end()) {
      const int row_index = static_cast<int>(std::distance(rows.begin(), row));
      if (row_index < history_scroll) history_scroll = row_index;
      else if (row_index >= history_scroll + kHistoryVisibleRows)
        history_scroll = row_index - kHistoryVisibleRows + 1;
      history_scroll = std::clamp(history_scroll, 0, historyMaxScroll());
    }
    const std::string latest_id = latest.id;
    history_notice.clear();
    invokeHistory([&](voice_history::Service& service) { service.play(latest_id); });
  }

  void playTodayHistoryEntry() {
    if (history_service == nullptr) return;
    if (history_snapshot.entries.empty()) {
      history_notice = text("history.play_today_empty");
      history_notice_until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
      return;
    }
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char date[16]{};
    std::strftime(date, sizeof(date), "%Y-%m-%d", &local);
    const std::string today(date);

    auto it = std::find_if(history_snapshot.entries.begin(), history_snapshot.entries.end(), [&](const voice_history::Entry& entry) {
      return historyDay(entry) == today;
    });
    if (it == history_snapshot.entries.end()) {
      history_notice = text("history.play_today_empty");
      history_notice_until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
      return;
    }

    collapsed_history_days.clear();
    for (const auto& entry : history_snapshot.entries) {
      const std::string day = historyDay(entry);
      if (day != today) collapsed_history_days.insert(day);
    }
    history_rows_dirty = true;
    history_auto_open_day = today;
    history_selected_id = it->id;
    history_selection_changed_since_pause = false;
    const auto& rows = historyRows();
    const auto row = std::find_if(rows.begin(), rows.end(), [&](const HistoryRow& item) {
      return !item.day_header &&
          history_snapshot.entries[static_cast<std::size_t>(item.entry_index)].id == it->id;
    });
    if (row != rows.end()) {
      const int row_index = static_cast<int>(std::distance(rows.begin(), row));
      if (row_index < history_scroll) history_scroll = row_index;
      else if (row_index >= history_scroll + kHistoryVisibleRows)
        history_scroll = row_index - kHistoryVisibleRows + 1;
      history_scroll = std::clamp(history_scroll, 0, historyMaxScroll());
    }
    const std::string today_id = it->id;
    history_notice.clear();
    invokeHistory([&](voice_history::Service& service) { service.play(today_id); });
  }

  bool openHistoryWindow() {
    if (history_window != nullptr) {
      activateWindow(history_window);
      return true;
    }
    history_window = SDL_CreateWindow(text("history.title").c_str(),
                                      SDL_WINDOWPOS_CENTERED,
                                      SDL_WINDOWPOS_CENTERED, 620, 520,
                                      SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (history_window == nullptr) return false;
    history_renderer = createRenderer(history_window);
    if (history_renderer == nullptr || SDL_RenderSetLogicalSize(history_renderer, 620, 520) != 0) {
      closeHistoryWindow();
      return false;
    }
    history_window_id = SDL_GetWindowID(history_window);
    SDL_ShowWindow(history_window);
    activateWindow(history_window);
    return true;
  }

  void drawHistoryWindow() {
    if (history_renderer == nullptr) return;
    SDL_Renderer* target = history_renderer;
    setColor(target, kBackground);
    SDL_RenderClear(target);
    fillRect(target, {0, 0, 620, 5}, kBlue);
    drawText(target, text("history.title"), 20, 18, 2, kText);
    const SDL_Rect toggle_rect{20, 46, 70, 34};
    const SDL_Rect stop_rect{96, 46, 70, 34};
    const SDL_Rect collapse_days{414, 46, 76, 34};
    const SDL_Rect today_rect{496, 46, 60, 34};
    const SDL_Rect jump_latest{562, 46, 42, 34};

    const bool playing_or_paused = (history_snapshot.playback == voice_history::PlaybackState::Playing ||
                                    history_snapshot.playback == voice_history::PlaybackState::Paused);
    fillRect(target, toggle_rect, playing_or_paused ? kGreenDark : kPanelRaised);
    outlineRect(target, toggle_rect, playing_or_paused ? kGreen : kBorder);
    drawCenteredText(target, text(history_snapshot.playback == voice_history::PlaybackState::Playing ? "history.pause" : "history.play"), toggle_rect.x + toggle_rect.w / 2,
                     toggle_rect.y + toggle_rect.h / 2, 1, playing_or_paused ? kWhite : kBlue);

    fillRect(target, stop_rect, kPanelRaised);
    outlineRect(target, stop_rect, kBorder);
    drawCenteredText(target, text("history.stop"), stop_rect.x + stop_rect.w / 2,
                     stop_rect.y + stop_rect.h / 2, 1, kBlue);

    const std::array<std::string, 4> speeds{{"0.75x", "1x", "1.5x", "2x"}};
    for (int i = 0; i < 4; ++i) {
      const SDL_Rect speed_button{172 + i * 60, 46, 56, 34};
      fillRect(target, speed_button, std::abs(history_snapshot.speed - std::array<double, 4>{{0.75, 1.0, 1.5, 2.0}}[static_cast<std::size_t>(i)]) < 0.01 ? kGreenDark : kPanelRaised);
      outlineRect(target, speed_button, kBorder);
      drawCenteredText(target, speeds[static_cast<std::size_t>(i)], speed_button.x + speed_button.w / 2,
                       speed_button.y + speed_button.h / 2, 1, kText);
    }

    fillRect(target, collapse_days, kPanelRaised);
    outlineRect(target, collapse_days, kBorder);
    drawCenteredText(target, text("history.collapse_all"), collapse_days.x + collapse_days.w / 2,
                     collapse_days.y + collapse_days.h / 2, 1, kText);

    fillRect(target, today_rect, kPanelRaised);
    outlineRect(target, today_rect, kBorder);
    drawCenteredText(target, text("history.play_today"), today_rect.x + today_rect.w / 2,
                     today_rect.y + today_rect.h / 2, 1, kText);

    fillRect(target, jump_latest, kPanelRaised);
    outlineRect(target, jump_latest, kBorder);
    drawCenteredText(target, text("history.jump_latest"), jump_latest.x + jump_latest.w / 2,
                     jump_latest.y + jump_latest.h / 2, 1, kText);
    const int row_height = 48;
    const int visible = 8;
    const auto& rows = historyRows();
    if (!history_service) {
      drawText(target, text("history.unavailable"), 24, 110, 1, kMuted);
    } else if (!history_snapshot.error.empty()) {
      drawText(target, fitText(history_snapshot.error, 76), 24, 110, 1, kRed);
    } else if (history_snapshot.entries.empty()) {
      drawText(target, text("history.empty"), 24, 110, 1, kMuted);
    }
    for (int i = 0; i < visible; ++i) {
      const int row_index = history_scroll + i;
      if (row_index >= static_cast<int>(rows.size())) break;
      const auto& item = rows[static_cast<std::size_t>(row_index)];
      const SDL_Rect row{18, 92 + i * row_height, 584, 42};
      if (item.day_header) {
        fillRect(target, row, kPanelRaised);
        outlineRect(target, row, kBorder);
        const bool collapsed = collapsed_history_days.count(item.day) != 0;
        std::string label = std::string(collapsed ? "> " : "v ") + item.day + " (" +
                            std::to_string(item.day_count) + ")";
        label += "  " + historyDayDuration(item.day_duration_ms);
        drawText(target, label, 28, row.y + 12, 1, kText);
        continue;
      }
      const auto& entry = history_snapshot.entries[static_cast<std::size_t>(item.entry_index)];
      const bool active = entry.id == history_snapshot.current_id;
      const bool selected = entry.id == history_selected_id;
      fillRect(target, row, active ? kGreenDark : selected ? kBlue : kPanel);
      outlineRect(target, row, active || selected ? kGreen : kBorder);
      const std::string direction = entry.outgoing ? "TX" : "RX";
      drawText(target, fitText(entry.callsign + "  " + direction, 48), 36, row.y + 5, 1, kText);
      const std::time_t timestamp = static_cast<std::time_t>(entry.started_unix_ms / 1000);
      std::tm local{};
#if defined(_WIN32)
      localtime_s(&local, &timestamp);
#else
      localtime_r(&timestamp, &local);
#endif
      char date_time[32]{};
      std::strftime(date_time, sizeof(date_time), "%H:%M:%S", &local);
      drawText(target, date_time, 36, row.y + 22, 1, kMuted);
      const std::string duration = simple_gui_format::formatSeconds(static_cast<int>(entry.duration_ms / 1000), "s");
      drawText(target, duration, 520, row.y + 13, 1, kText);
    }
    if (static_cast<int>(rows.size()) > visible) {
      const auto geometry = historyScrollbarGeometry(
          kHistoryScrollTrackY, kHistoryScrollTrackHeight,
          static_cast<int>(rows.size()), visible, history_scroll);
      fillRect(target, {kHistoryScrollTrackX, geometry.track_y,
                        kHistoryScrollTrackWidth, geometry.track_height}, kPanelRaised);
      fillRect(target, {kHistoryScrollTrackX, geometry.thumb_y,
                        kHistoryScrollTrackWidth, geometry.thumb_height}, kBlue);
      outlineRect(target, {kHistoryScrollTrackX, geometry.thumb_y,
                           kHistoryScrollTrackWidth, geometry.thumb_height}, kText);
    }
    if (history_live_busy) drawText(target, text("history.live_busy"), 20, 490, 1, kAmber);
    else if (!history_snapshot.error.empty()) drawText(target, fitText(history_snapshot.error, 76), 20, 490, 1, kRed);
    else if (!history_notice.empty() && std::chrono::steady_clock::now() < history_notice_until)
      drawText(target, fitText(history_notice, 76), 20, 490, 1, kAmber);
    SDL_RenderPresent(target);
  }

  std::string text(std::string_view key) const {
    return uiText(language_code, key);
  }

  void changeLanguage(const std::string& code, SimpleGuiEvents& events) {
    const std::string_view normalized =
        svxreflector_client_ui::normalizeLanguageCode(code);
    if (std::string_view(language_code) == normalized) {
      return;
    }
    language_code.assign(normalized.data(), normalized.size());
    events.language_changed = true;
    events.language = language_code;
    if (settings_window != nullptr) {
      SDL_SetWindowTitle(settings_window, text("window.settings_title").c_str());
      settings_needs_redraw = true;
    }
    if (history_window != nullptr) {
      SDL_SetWindowTitle(history_window, text("history.title").c_str());
    }
  }

  void openLanguageMenu(SimpleGuiEvents& events) {
    const std::vector<std::string> labels{
        text("settings.language_english"),
        text("settings.language_finnish")};
    const std::size_t selected_index = language_code == "fi" ? 1u : 0u;
    const std::optional<std::size_t> selected = language_menu_selector
        ? language_menu_selector(labels, selected_index)
        : showNativeLanguageMenu(settings_window,
                                 kSettingsGeneralLanguageSelector,
                                 labels, selected_index);
    if (!selected || *selected >= labels.size()) {
      return;
    }
    changeLanguage(*selected == 0 ? "en" : "fi", events);
  }

  int profileIndexForSettings(const SimpleGuiSettings& settings) const {
    int first_matching_profile = -1;
    for (std::size_t index = 0; index < server_profiles.size(); ++index) {
      const client_settings::ServerProfile& profile = server_profiles[index];
      const bool matches_settings =
          profile.server == settings.server && profile.port == settings.port &&
          client_settings::uppercaseUsername(profile.username) ==
              client_settings::uppercaseUsername(settings.username) &&
          profile.password == settings.password;
      if (!matches_settings) {
        continue;
      }
      if (first_matching_profile < 0) {
        first_matching_profile = static_cast<int>(index);
      }
      if (!settings.active_server_profile_name.empty() &&
          profile.name == settings.active_server_profile_name) {
        return static_cast<int>(index);
      }
    }
    return first_matching_profile;
  }

  std::string profileMenuLabel(
      const client_settings::ServerProfile& profile) const {
    return profile.name + " - " + profile.server + ":" + profile.port +
           " (" + profile.username + ")";
  }

  void openSettingsProfileMenu() {
    if (server_profiles.empty()) {
      return;
    }
    std::vector<std::string> labels;
    labels.reserve(server_profiles.size());
    for (std::size_t index = 0; index < server_profiles.size(); ++index) {
      const client_settings::ServerProfile& profile = server_profiles[index];
      std::string label = profileMenuLabel(profile);
      const std::size_t same_name_count = static_cast<std::size_t>(std::count_if(
          server_profiles.begin(), server_profiles.end(),
          [&profile](const client_settings::ServerProfile& candidate) {
            return candidate.name == profile.name;
          }));
      if (same_name_count > 1) {
        label += " #" + std::to_string(index + 1);
      }
      labels.push_back(std::move(label));
    }
    const std::size_t selected_index = selected_server_profile >= 0 &&
                                               static_cast<std::size_t>(selected_server_profile) <
                                                   server_profiles.size()
                                           ? static_cast<std::size_t>(selected_server_profile)
                                           : 0u;
    const std::optional<std::size_t> selected = language_menu_selector
        ? language_menu_selector(labels, selected_index)
        : showNativeLanguageMenu(settings_window, kSettingsProfileSelector,
                                 labels, selected_index);
    if (!selected || *selected >= server_profiles.size()) {
      return;
    }
    selected_server_profile = static_cast<int>(*selected);
    const client_settings::ServerProfile& profile = server_profiles[*selected];
    settings_profile_name = profile.name;
    settings_form = {profile.server, profile.port,
                     client_settings::uppercaseUsername(profile.username),
                     profile.password, profile.name};
    settings_focused_field = 1;
    settings_error.clear();
    settings_message.clear();
    SDL_StartTextInput();
  }

  int visibleServerProfileRows() const {
    return std::min(kServerProfileMenuVisibleRows,
                    static_cast<int>(server_profiles.size()));
  }

  SDL_Rect serverProfileMenuPanel() const {
    const int height = kServerProfileMenuHeaderHeight +
                       visibleServerProfileRows() * kServerProfileMenuRowHeight +
                       kServerProfileMenuFooterHeight;
    return {24, kServerProfileMenuTop, 352, height};
  }

  void keepServerProfileMenuCursorVisible() {
    const int visible_rows = visibleServerProfileRows();
    if (visible_rows == 0) {
      server_profile_menu_first_visible = 0;
      return;
    }
    if (server_profile_menu_cursor < server_profile_menu_first_visible) {
      server_profile_menu_first_visible = server_profile_menu_cursor;
    } else if (server_profile_menu_cursor >=
               server_profile_menu_first_visible + visible_rows) {
      server_profile_menu_first_visible =
          server_profile_menu_cursor - visible_rows + 1;
    }
    server_profile_menu_first_visible = std::clamp(
        server_profile_menu_first_visible, 0,
        std::max(0, static_cast<int>(server_profiles.size()) - visible_rows));
  }

  void blockPttAndRelease(SimpleGuiEvents& events) {
    ptt_inhibited_until_released = true;
    releaseAllInput(events);
  }

#if defined(_WIN32) || defined(SVX_GUI_RECOVERY_TESTING)
  void consumePowerIntent(SimpleGuiEvents& events) {
    const auto intent = power_bridge.takeIntent();
    if (intent.release_ptt) {
      ptt_inhibited_until_released = true;
      releaseAllInput(events);
      pending_power_ptt_release = true;
    }
    if (intent.recover) {
#ifdef SVX_GUI_RECOVERY_TESTING
      ++power_recovery_count_for_testing;
#endif
      if (!recoverRenderers(true)) {
        throw GuiRendererRecoveryError(std::string("GUI renderer recovery failed after power resume: ") + SDL_GetError());
      }
    }
  }

  void pumpAndConsumePower(SimpleGuiEvents& events) {
#if defined(_WIN32) || defined(SVX_GUI_RECOVERY_TESTING)
    SDL_PumpEvents();
    consumePowerIntent(events);
#else
    (void)events;
#endif
  }
#endif

  void openMainServerProfileMenu(SimpleGuiEvents& events) {
    if (server_profiles.empty()) {
      if (!last_settings_enabled || !openSettingsWindow()) {
        return;
      }
      showServerSettings();
      blockPttAndRelease(events);
      events.settings_opened = true;
      return;
    }
    blockPttAndRelease(events);
    const int current_profile = profileIndexForSettings(current_settings);
    server_profile_menu_cursor = current_profile >= 0 ? current_profile : 0;
    server_profile_menu_first_visible = 0;
    keepServerProfileMenuCursorVisible();
    server_profile_menu_open = true;
    events.settings_opened = true;
  }

  void moveServerProfileMenuCursor(int direction) {
    if (server_profiles.empty()) {
      return;
    }
    const int count = static_cast<int>(server_profiles.size());
    server_profile_menu_cursor =
        (server_profile_menu_cursor + direction + count) % count;
    keepServerProfileMenuCursorVisible();
  }

  void selectMainServerProfile(int index, SimpleGuiEvents& events) {
    if (index < 0 || static_cast<std::size_t>(index) >= server_profiles.size()) {
      return;
    }
    server_profile_menu_open = false;
    if (profileIndexForSettings(current_settings) == index) {
      return;
    }
    const client_settings::ServerProfile& profile =
        server_profiles[static_cast<std::size_t>(index)];
    current_settings = {profile.server, profile.port,
                        client_settings::uppercaseUsername(profile.username),
                        profile.password, profile.name};
    settings_form = current_settings;
    selected_server_profile = index;
    settings_profile_name = profile.name;
    profile_switch_pending = true;
    profile_switch_waiting_for_disconnect = last_connected;
    profile_switch_endpoint = profile.server + ":" + profile.port;
    profile_switch_username = current_settings.username;
    blockPttAndRelease(events);
    events.settings = current_settings;
    events.settings_applied = true;
  }

  void activateServerProfileMenu(SimpleGuiEvents& events) {
    if (server_profile_menu_cursor >= 0) {
      selectMainServerProfile(server_profile_menu_cursor, events);
    }
  }

  void setAutoReconnect(bool enabled, SimpleGuiEvents& events) {
    if (last_auto_reconnect == enabled) {
      return;
    }
    last_auto_reconnect = enabled;
    events.auto_reconnect_changed = true;
    events.auto_reconnect = enabled;
  }

  void beginNewServerProfile() {
    selected_server_profile = -1;
    settings_profile_name.clear();
    settings_form = {};
    settings_form.port = "5300";
    settings_focused_field = 0;
    settings_error.clear();
    settings_message.clear();
    SDL_StartTextInput();
  }

  void deleteSelectedServerProfile(SimpleGuiEvents& events) {
    if (selected_server_profile < 0 ||
        static_cast<std::size_t>(selected_server_profile) >= server_profiles.size()) {
      return;
    }
    server_profiles.erase(server_profiles.begin() + selected_server_profile);
    selected_server_profile = -1;
    settings_profile_name.clear();
    settings_form = {};
    settings_form.port = "5300";
    settings_error.clear();
    settings_message = "settings.profile_deleted";
    settings_focused_field = kSettingsProfileSelectorFocus;
    events.server_profiles_changed = true;
    events.server_profiles = server_profiles;
  }

  std::string generatedProfileName() const {
    std::string name = settings_form.server + ":" + settings_form.port +
                       " (" + settings_form.username + ")";
    if (name.size() > 64) {
      name.resize(utf8PrefixBytes(name, 64));
    }
    return name;
  }

  bool canStartPtt(bool accept_ptt) const {
    return accept_ptt && last_ptt_supported && !last_channel_busy &&
           settings_window == nullptr && !server_profile_menu_open &&
           !profile_switch_pending && !ptt_inhibited_until_released;
  }

  bool canTogglePtt(bool accept_ptt) const {
    return last_ptt_supported && settings_window == nullptr &&
           !server_profile_menu_open && !profile_switch_pending &&
           !ptt_inhibited_until_released &&
           (last_transmitting || canStartPtt(accept_ptt));
  }

  bool physicalPttSourcesHeld() const {
    return ptt_key_down || ptt_mouse_button_down || ptt_touch_active;
  }

  void refreshPttInhibit() {
    if (ptt_inhibited_until_released && !physicalPttSourcesHeld()) {
      ptt_inhibited_until_released = false;
    }
  }

  bool anyPttSourceHeld() const {
    return key_holds_ptt || mouse_holds_ptt || touch_holds_ptt;
  }

  void beginHold(bool& source, SimpleGuiEvents& events, bool accept_ptt) {
    if (!canStartPtt(accept_ptt) || source) {
      return;
    }
    const bool already_holding = anyPttSourceHeld();
    source = true;
    if (!already_holding) {
      events.ptt_actions.push_back(SimpleGuiPttAction::Press);
    }
  }

  void endHold(bool& source, SimpleGuiEvents& events) {
    if (!source) {
      return;
    }
    source = false;
    if (!anyPttSourceHeld()) {
      events.ptt_actions.push_back(SimpleGuiPttAction::Release);
    }
  }

  void releaseAllInput(SimpleGuiEvents& events) {
    const bool was_holding = anyPttSourceHeld();
    key_holds_ptt = false;
    mouse_holds_ptt = false;
    touch_holds_ptt = false;
    if (!ptt_inhibited_until_released) {
      ptt_key_down = false;
      ptt_mouse_button_down = false;
      ptt_touch_active = false;
      ptt_touch_finger = -1;
    }
    main_mouse_button_down = false;
    main_touch_active = false;
    main_touch_finger = -1;
    audio_mouse_gesture.cancel();
    audio_touch_gesture.cancel();

    if (was_holding) {
      events.ptt_actions.push_back(SimpleGuiPttAction::Release);
    }
    refreshPttInhibit();
  }

  void changeAudioSlider(int slider, float x, SimpleGuiEvents& events) {
    if (!last_audio_controls_enabled || slider < 0 || slider > 1) {
      return;
    }
    const SDL_Rect& track = slider == 0 ? kSettingsMicGainTrack
                                        : kSettingsRxVolumeTrack;
    const int maximum = slider == 0 ? 200 : 100;
    const float bounded_x = std::clamp(x, static_cast<float>(track.x),
                                       static_cast<float>(track.x + track.w));
    const float position = (bounded_x - static_cast<float>(track.x)) /
                           static_cast<float>(track.w);
    const int value = static_cast<int>(std::lround(position * maximum));
    int& current_value = slider == 0 ? last_microphone_gain_percent
                                     : last_rx_volume_percent;
    if (value == current_value) {
      return;
    }
    current_value = value;
    events.audio_levels_changed = true;
    events.microphone_gain_percent = last_microphone_gain_percent;
    events.rx_volume_percent = last_rx_volume_percent;
  }

  void changeToneSlider(int slider, float x, SimpleGuiEvents& events) {
    if (slider < 0 || slider > 1) {
      return;
    }
    const SDL_Rect& track = slider == 0 ? kSettingsTxBassTrack
                                        : kSettingsTxTrebleTrack;
    const float bounded_x = std::clamp(x, static_cast<float>(track.x),
                                       static_cast<float>(track.x + track.w));
    const float position = (bounded_x - static_cast<float>(track.x)) /
                           static_cast<float>(track.w);
    const int value = static_cast<int>(std::lround(position * 100.0f));
    int& current_value = slider == 0 ? last_tx_bass_percent
                                     : last_tx_treble_percent;
    if (value == current_value) {
      return;
    }
    current_value = value;
    events.tx_tone_changed = true;
    events.tx_bass_percent = last_tx_bass_percent;
    events.tx_treble_percent = last_tx_treble_percent;
  }

  void changeSettingsAudioSlider(int slider, float x, SimpleGuiEvents& events) {
    if (slider <= 1) {
      changeAudioSlider(slider, x, events);
    } else {
      changeToneSlider(slider - 2, x, events);
    }
  }

  void stepSettingsAudioSlider(int focused_item, int direction,
                               SimpleGuiEvents& events) {
    if (!last_audio_controls_enabled || focused_item < 0 || focused_item > 3) {
      return;
    }
    if (focused_item <= 1) {
      const int slider = focused_item == 0 ? 1 : 0;
      const int maximum = slider == 0 ? 200 : 100;
      int& current_value = slider == 0 ? last_microphone_gain_percent
                                       : last_rx_volume_percent;
      const int next_value = std::clamp(current_value + direction * 5, 0, maximum);
      if (next_value == current_value) {
        return;
      }
      current_value = next_value;
      events.audio_levels_changed = true;
      events.microphone_gain_percent = last_microphone_gain_percent;
      events.rx_volume_percent = last_rx_volume_percent;
      return;
    }
    int& current_value = focused_item == 2 ? last_tx_bass_percent
                                           : last_tx_treble_percent;
    const int next_value = std::clamp(current_value + direction * 5, 0, 100);
    if (next_value == current_value) {
      return;
    }
    current_value = next_value;
    events.tx_tone_changed = true;
    events.tx_bass_percent = last_tx_bass_percent;
    events.tx_treble_percent = last_tx_treble_percent;
  }

  void stepPttTimer(int focused_item, int direction,
                    SimpleGuiEvents& events) {
    if (focused_item != 2 && focused_item != 3) {
      return;
    }
    int& current_value = focused_item == 2 ? last_ptt_lock_timer_seconds
                                           : last_tx_timer_seconds;
    const int maximum = focused_item == 2 ? 60 : 300;
    const int next_value = std::clamp(current_value + direction, 1, maximum);
    if (next_value == current_value) {
      return;
    }
    current_value = next_value;
    events.ptt_timers_changed = true;
    events.ptt_lock_timer_seconds = last_ptt_lock_timer_seconds;
    events.tx_timer_seconds = last_tx_timer_seconds;
  }

  void changePttTimerSlider(int slider, float x, SimpleGuiEvents& events) {
    if (slider < 0 || slider > 1) {
      return;
    }
    const SDL_Rect& track = slider == 0 ? kSettingsPttLockTrack
                                        : kSettingsTxTimerTrack;
    const float bounded_x = std::clamp(x, static_cast<float>(track.x),
                                       static_cast<float>(track.x + track.w));
    const float position = (bounded_x - static_cast<float>(track.x)) /
                           static_cast<float>(track.w);
    const int minimum = 1;
    const int maximum = slider == 0 ? 60 : 300;
    const int value = minimum + static_cast<int>(std::lround(position *
                                                              (maximum - minimum)));
    int& current_value = slider == 0 ? last_ptt_lock_timer_seconds
                                     : last_tx_timer_seconds;
    if (value == current_value) {
      return;
    }
    current_value = value;
    events.ptt_timers_changed = true;
    events.ptt_lock_timer_seconds = last_ptt_lock_timer_seconds;
    events.tx_timer_seconds = last_tx_timer_seconds;
  }

  void drawAudioSlider(SDL_Renderer* target, const char* label, int value,
                       int maximum, const SDL_Rect& track, int text_y,
                       bool enabled, int minimum = 0,
                       const char* suffix = "%") {
    const SDL_Color track_color = enabled ? kSwitchOff : kPanelRaised;
    const SDL_Color fill_color = enabled ? kBlue : kBorder;
    const SDL_Color thumb_color = enabled ? kWhite : kMuted;
    fillPill(target, track, track_color);
    const int thumb_x = track.x + static_cast<int>(std::lround(
        static_cast<double>(value - minimum) * track.w /
        static_cast<double>(maximum - minimum)));
    if (enabled && thumb_x - track.x >= track.h / 2) {
      const SDL_Rect filled{track.x, track.y, thumb_x - track.x, track.h};
      fillPill(target, filled, fill_color);
    }
    fillCircle(target, thumb_x, track.y + track.h / 2, 8, thumb_color);
    drawText(target, label, 36, text_y, 1, enabled ? kText : kMuted);
    const std::string displayed_value = suffix == nullptr
        ? simple_gui_format::formatSeconds(value, text("main.seconds_short"))
        : std::to_string(value) + suffix;
    drawText(target, displayed_value, 330, text_y, 1,
             enabled ? kText : kMuted);
  }

  void closeSettingsWindow(bool restore_main_focus = false) {
    settings_form = current_settings;
    selected_server_profile = profileIndexForSettings(current_settings);
    settings_profile_name = selected_server_profile >= 0
                                ? server_profiles[static_cast<std::size_t>(selected_server_profile)].name
                                : std::string{};
    if (settings_renderer != nullptr) {
      SDL_DestroyRenderer(settings_renderer);
      settings_renderer = nullptr;
    }
    if (settings_window != nullptr) {
      SDL_DestroyWindow(settings_window);
      settings_window = nullptr;
    }
    SDL_StopTextInput();
    settings_page = SettingsPage::Home;
    audio_shortcut_entry = false;
    settings_close_after_mouse_up = false;
    capturing_ptt_key = false;
    settings_audio_slider = -1;
    settings_ptt_timer_slider = -1;
    settings_touch_audio_slider = -1;
    settings_touch_ptt_timer_slider = -1;
    settings_touch_active = false;
    settings_needs_redraw = false;
    if (restore_main_focus && window != nullptr) {
      activateWindow(window);
    }
  }

  bool openSettingsWindow() {
    if (settings_window != nullptr) {
      return false;
    }
    settings_form = current_settings;
    selected_server_profile = profileIndexForSettings(current_settings);
    settings_profile_name = selected_server_profile >= 0
                                ? server_profiles[static_cast<std::size_t>(selected_server_profile)].name
                                : std::string{};
    settings_page = SettingsPage::Home;
    settings_focused_field = 0;
    settings_error.clear();
    settings_message.clear();
    ptt_key_message.clear();
    capturing_ptt_key = false;
    settings_window = SDL_CreateWindow(
        text("window.settings_title").c_str(), SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED, kSettingsWidth, kSettingsHeight,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (settings_window == nullptr) {
      return false;
    }
    SDL_SetWindowMinimumSize(settings_window, 400, 620);
    // The network/audio loop already waits for the main window's VSync.
    // A second VSync here can stall UDP audio processing while Settings is open.
    settings_renderer = createRenderer(settings_window, false);
    if (settings_renderer == nullptr ||
        SDL_RenderSetLogicalSize(settings_renderer, kSettingsWidth,
                                 kSettingsHeight) != 0) {
      if (settings_renderer != nullptr) {
        SDL_DestroyRenderer(settings_renderer);
        settings_renderer = nullptr;
      }
      SDL_DestroyWindow(settings_window);
      settings_window = nullptr;
      return false;
    }
    settings_needs_redraw = true;
    positionSettingsWindowNearMain(settings_window, window);
    SDL_ShowWindow(settings_window);
    activateWindow(settings_window);
    SDL_StopTextInput();
    return true;
  }

  void showSettingsHome() {
    settings_page = SettingsPage::Home;
    audio_shortcut_entry = false;
    settings_focused_field = 0;
    settings_error.clear();
    settings_message.clear();
    ptt_key_message.clear();
    capturing_ptt_key = false;
    settings_audio_slider = -1;
    settings_ptt_timer_slider = -1;
    SDL_StopTextInput();
  }

  void showServerSettings() {
    settings_page = SettingsPage::Server;
    settings_form = current_settings;
    selected_server_profile = profileIndexForSettings(current_settings);
    settings_profile_name = selected_server_profile >= 0
                                ? server_profiles[static_cast<std::size_t>(selected_server_profile)].name
                                : std::string{};
    settings_focused_field = 1;
    settings_error.clear();
    settings_message.clear();
    capturing_ptt_key = false;
    settings_audio_slider = -1;
    settings_ptt_timer_slider = -1;
    SDL_StartTextInput();
  }

  void showAudioSettings() {
    settings_page = SettingsPage::Audio;
    settings_focused_field = 0;
    settings_error.clear();
    settings_message.clear();
    settings_audio_slider = -1;
    settings_ptt_timer_slider = -1;
    SDL_StopTextInput();
  }

  void showPttSettings() {
    settings_page = SettingsPage::Ptt;
    settings_focused_field = 0;
    settings_error.clear();
    settings_message.clear();
    ptt_key_message.clear();
    capturing_ptt_key = false;
    settings_audio_slider = -1;
    settings_ptt_timer_slider = -1;
    SDL_StopTextInput();
  }

  void showGeneralSettings() {
    settings_page = SettingsPage::General;
    history_clear_confirmation = false;
    settings_focused_field = kSettingsGeneralLanguageFocus;
    settings_error.clear();
    settings_message.clear();
    capturing_ptt_key = false;
    SDL_StopTextInput();
  }

  void toggleAutoReconnect(SimpleGuiEvents& events) {
    setAutoReconnect(!last_auto_reconnect, events);
  }

  void setHistoryRecordingEnabled(bool enabled, SimpleGuiEvents& events) {
    if (last_history_recording_enabled == enabled) return;
    last_history_recording_enabled = enabled;
    events.history_recording_changed = true;
    events.history_recording_enabled = enabled;
  }

  void toggleHistoryRecording(SimpleGuiEvents& events) {
    setHistoryRecordingEnabled(!last_history_recording_enabled, events);
  }

  void adjustHistoryLimit(int delta, SimpleGuiEvents& events) {
    if (!last_history_available) return;
    last_history_limit_mb = std::clamp(last_history_limit_mb + delta, 10, 2000);
    events.history_limit_changed = true;
    events.history_limit_mb = last_history_limit_mb;
  }

  void activateHistoryClear(SimpleGuiEvents& events) {
    if (!last_history_available) return;
    if (history_clear_confirmation) events.history_clear_requested = true;
    history_clear_confirmation = !history_clear_confirmation;
  }

  int settingsFocusCount() const {
    switch (settings_page) {
      case SettingsPage::Home: return kSettingsHomeFocusCount;
      case SettingsPage::Server: return kSettingsServerFocusCount;
      case SettingsPage::Audio: return kSettingsAudioFocusCount;
      case SettingsPage::Ptt: return kSettingsPttFocusCount;
      case SettingsPage::General: return kSettingsGeneralFocusCount;
      case SettingsPage::Info: return kSettingsInfoFocusCount;
    }
    return kSettingsHomeFocusCount;
  }

  std::string& fieldValue(int field) {
    switch (field) {
      case 0: return settings_profile_name;
      case 1: return settings_form.server;
      case 2: return settings_form.port;
      case 3: return settings_form.username;
      default: return settings_form.password;
    }
  }

  const std::string& fieldValue(int field) const {
    switch (field) {
      case 0: return settings_profile_name;
      case 1: return settings_form.server;
      case 2: return settings_form.port;
      case 3: return settings_form.username;
      default: return settings_form.password;
    }
  }

  static size_t fieldMaximumLength(int field) {
    switch (field) {
      case 0: return 64;
      case 1: return 253;
      case 2: return 5;
      case 3: return 64;
      default: return 128;
    }
  }

  static SDL_Rect serverFieldRect(int field) {
    const int label_y = 126 + field * 67;
    return {24, label_y + 14, 392, 42};
  }

  void appendText(const char* input) {
    if (settings_page != SettingsPage::Server || settings_focused_field < 0 ||
        settings_focused_field >= kSettingsFieldCount) {
      return;
    }
    const std::string input_text(input);
    std::string& value = fieldValue(settings_focused_field);
    const size_t max_length = fieldMaximumLength(settings_focused_field);
    bool changed = false;
    for (size_t offset = 0; offset < input_text.size();) {
      const Utf8Unit unit = decodeUtf8(input_text, offset);
      if (unit.valid && unit.codepoint >= 0x20 &&
          value.size() + unit.length <= max_length) {
        value.append(input_text, offset, unit.length);
        changed = true;
      }
      offset += unit.length;
    }
    if (changed) {
      if (settings_focused_field == 3) {
        settings_form.username =
            client_settings::uppercaseUsername(settings_form.username);
      }
      settings_error.clear();
      settings_message.clear();
    }
  }

  void eraseLastCodepoint() {
    if (settings_page != SettingsPage::Server || settings_focused_field < 0 ||
        settings_focused_field >= kSettingsFieldCount) {
      return;
    }
    std::string& value = fieldValue(settings_focused_field);
    if (value.empty()) {
      return;
    }
    size_t start = value.size() - 1;
    while (start > 0 &&
           (static_cast<unsigned char>(value[start]) & 0xC0u) == 0x80u) {
      --start;
    }
    value.erase(start);
    settings_error.clear();
    settings_message.clear();
  }

  void advanceSettingsFocus(bool backwards) {
    const int focus_count = settingsFocusCount();
    settings_focused_field =
        (settings_focused_field + (backwards ? -1 : 1) + focus_count) % focus_count;
  }

  void drawSettingsButton(SDL_Renderer* target, const SDL_Rect& rect,
                          const std::string& label, bool focused,
                          bool primary = false, bool enabled = true) {
    fillRect(target, rect, !enabled ? kPanel : (primary ? kGreenDark : kPanelRaised));
    outlineRect(target, rect, !enabled ? kPanelRaised : (primary ? kGreen : kBorder));
    if (focused) {
      focusOutlineRect(target, rect);
    }
    drawCenteredText(target, label, rect.x + rect.w / 2, rect.y + rect.h / 2,
                     2, !enabled ? kMuted : (focused ? kWhite : (primary ? kGreen : kText)));
  }

  void drawLanguageSelector(SDL_Renderer* target, const SDL_Rect& rect,
                            int focused_item) {
    fillRect(target, rect, kPanelRaised);
    outlineRect(target, rect, kBorder);
    if (settings_focused_field == focused_item) {
      focusOutlineRect(target, rect);
    }
    const std::string selected_language =
        text(language_code == "fi" ? "settings.language_finnish"
                                   : "settings.language_english");
    drawCenteredText(target, selected_language, rect.x + rect.w / 2 - 8,
                     rect.y + rect.h / 2, 1, kText);
    setColor(target, kMuted);
    SDL_RenderDrawLine(target, rect.x + rect.w - 22, rect.y + 18,
                       rect.x + rect.w - 17, rect.y + 24);
    SDL_RenderDrawLine(target, rect.x + rect.w - 17, rect.y + 24,
                       rect.x + rect.w - 12, rect.y + 18);
  }

  void drawSettingsHome(SDL_Renderer* target) {
    drawText(target, text("settings.title"), 24, 25, 2, kText);
    drawText(target, text("settings.subtitle"), 24, 47, 1, kMuted);
    drawSettingsButton(target, kSettingsServerButton,
                       text("settings.server_title"), settings_focused_field == 0);
    drawSettingsButton(target, kSettingsAudioButton,
                       text("settings.audio_title"), settings_focused_field == 1);
    drawSettingsButton(target, kSettingsPttButton,
                       text("settings.ptt_title"), settings_focused_field == 2);
    drawSettingsButton(target, kSettingsGeneralButton,
                       text("settings.general_title"),
                       settings_focused_field == kSettingsHomeGeneralFocus);
    drawSettingsButton(target, kSettingsInfoButton, text("settings.info_title"),
                       settings_focused_field == kSettingsHomeInfoFocus);
    drawSettingsButton(target, kSettingsHomeBackButton, text("settings.back"),
                       settings_focused_field == kSettingsHomeBackFocus);
  }

  void drawGeneralSettings(SDL_Renderer* target) {
    drawText(target, text("settings.general_title"), 24, 25, 2, kText);
    drawText(target, text("settings.general_subtitle"), 24, 47, 1, kMuted);
    drawText(target, text("settings.language"), 26, 107, 1, kMuted);
    drawLanguageSelector(target, kSettingsGeneralLanguageSelector,
                         kSettingsGeneralLanguageFocus);

    fillRect(target, kSettingsAutoReconnectRow, kPanel);
    outlineRect(target, kSettingsAutoReconnectRow, kBorder);
    if (settings_focused_field == kSettingsGeneralReconnectFocus) {
      focusOutlineRect(target, kSettingsAutoReconnectRow);
    }
    drawText(target, text("settings.auto_reconnect"), 40, 190, 1, kText);
    drawText(target, text(last_auto_reconnect ? "main.on" : "main.off"),
             300, 190, 1, last_auto_reconnect ? kGreen : kMuted);
    fillPill(target, kSettingsAutoReconnectSwitch,
             last_auto_reconnect ? kGreen : kSwitchOff);
    fillCircle(target, last_auto_reconnect
                           ? kSettingsAutoReconnectSwitch.x +
                                 kSettingsAutoReconnectSwitch.w - 13
                           : kSettingsAutoReconnectSwitch.x + 13,
               kSettingsAutoReconnectSwitch.y +
                   kSettingsAutoReconnectSwitch.h / 2,
               10, kWhite);
    fillRect(target, kSettingsHistoryRecordingRow, kPanel);
    outlineRect(target, kSettingsHistoryRecordingRow, kBorder);
    if (settings_focused_field == kSettingsGeneralRecordingFocus) {
      focusOutlineRect(target, kSettingsHistoryRecordingRow);
    }
    drawText(target, text("settings.history_recording"), 40, 267, 1, kText);
    drawText(target, text(last_history_recording_enabled ? "main.on" : "main.off"),
             300, 267, 1, last_history_recording_enabled ? kGreen : kMuted);
    fillPill(target, kSettingsHistoryRecordingSwitch,
             last_history_recording_enabled ? kGreen : kSwitchOff);
    fillCircle(target, last_history_recording_enabled
                           ? kSettingsHistoryRecordingSwitch.x + kSettingsHistoryRecordingSwitch.w - 13
                           : kSettingsHistoryRecordingSwitch.x + 13,
               kSettingsHistoryRecordingSwitch.y + kSettingsHistoryRecordingSwitch.h / 2,
               10, kWhite);
    drawText(target, text("settings.history_limit"), 26, 314, 1, kMuted);
    if (settings_focused_field == kSettingsGeneralHistoryLimitFocus) {
      focusOutlineRect(target, {24, 304, 392, 70});
    }
    drawSettingsButton(target, kSettingsHistoryLimitDown, "-", false, false, last_history_available);
    drawText(target, std::to_string(last_history_limit_mb) + " MB", 326, 342, 1, kText);
    drawSettingsButton(target, kSettingsHistoryLimitUp, "+", false, false, last_history_available);
    drawSettingsButton(target, kSettingsHistoryClear,
                       text(history_clear_confirmation ? "settings.history_clear_confirm" : "settings.history_clear"),
                       settings_focused_field == kSettingsGeneralHistoryClearFocus,
                       false, last_history_available);
    if (history_clear_confirmation) {
      drawText(target, text("settings.history_clear_warning"), 26, 444, 1, kAmber);
    }
    drawText(target, text("settings.history_used") + ": " +
                 std::to_string(history_snapshot.used_bytes / 1000000) + " MB",
             26, history_clear_confirmation ? 468 : 454, 1, kMuted);
    drawSettingsButton(target, kSettingsHomeBackButton, text("settings.back"),
                       settings_focused_field == kSettingsGeneralBackFocus);
  }

  void drawInfoSettings(SDL_Renderer* target) {
    drawText(target, text("settings.info_title"), 24, 25, 2, kText);
    drawText(target, text("app.version") + ": " + app_version, 26, 112, 1, kText);
    drawText(target, text("app.build") + ": " + app_build_number, 26, 150, 1, kText);
    drawText(target, text("app.author") + ": " + text("app.author_name"),
             26, 188, 1, kText);
    drawSettingsButton(target, kSettingsHomeBackButton, text("settings.back"),
                       settings_focused_field == kSettingsInfoBackFocus);
  }

  void drawAudioSettings(SDL_Renderer* target) {
    drawText(target, text("settings.audio_title"), 24, 25, 2, kText);
    drawText(target, text("settings.audio_subtitle"), 24, 47, 1, kMuted);
    drawText(target, text("main.audio_levels"), 24, 76, 1, kMuted);
    drawAudioSlider(target, text("main.rx_volume").c_str(), last_rx_volume_percent,
                    100, kSettingsRxVolumeTrack, 111, last_audio_controls_enabled);
    drawAudioSlider(target, text("main.mic_gain").c_str(),
                    last_microphone_gain_percent, 200, kSettingsMicGainTrack,
                    164, last_audio_controls_enabled);
    drawAudioSlider(target, text("settings.tx_bass").c_str(),
                    last_tx_bass_percent, 100, kSettingsTxBassTrack, 217,
                    last_audio_controls_enabled);
    drawAudioSlider(target, text("settings.tx_treble").c_str(),
                    last_tx_treble_percent, 100, kSettingsTxTrebleTrack, 270,
                    last_audio_controls_enabled);
    const std::array<SDL_Rect, 4> hit_areas{{
        kSettingsRxVolumeHitArea, kSettingsMicGainHitArea,
        kSettingsTxBassHitArea, kSettingsTxTrebleHitArea}};
    if (settings_focused_field >= 0 && settings_focused_field < 4) {
      focusOutlineRect(target, hit_areas[static_cast<std::size_t>(settings_focused_field)]);
    }
    drawSettingsButton(target, kSettingsPttBackButton, text("settings.back"),
                       settings_focused_field == kSettingsAudioBackFocus);
  }

  void drawServerSettings(SDL_Renderer* target) {
    drawText(target, text("settings.server_title"), 24, 25, 2, kText);
    drawText(target, fitText(text("settings.server_subtitle"), 65), 24, 47, 1,
             kMuted);
    drawText(target, text("settings.profiles"), 26, 69, 1, kMuted);
    fillRect(target, kSettingsProfileSelector, kPanel);
    outlineRect(target, kSettingsProfileSelector, kBorder);
    if (settings_focused_field == kSettingsProfileSelectorFocus) {
      focusOutlineRect(target, kSettingsProfileSelector);
    }
    const bool selected_profile = selected_server_profile >= 0 &&
        static_cast<std::size_t>(selected_server_profile) < server_profiles.size();
    const std::string displayed_profile = selected_profile
        ? settings_profile_name
        : text("settings.profile_none");
    drawText(target, fitText(displayed_profile, 29), 36, 100, 1, kText);
    setColor(target, kMuted);
    SDL_RenderDrawLine(target, 250, 97, 255, 103);
    SDL_RenderDrawLine(target, 255, 103, 260, 97);

    fillRect(target, kSettingsProfileNewButton, kPanelRaised);
    outlineRect(target, kSettingsProfileNewButton, kBorder);
    if (settings_focused_field == kSettingsProfileNewFocus) {
      focusOutlineRect(target, kSettingsProfileNewButton);
    }
    drawCenteredText(target, text("settings.profile_new"),
                     kSettingsProfileNewButton.x + kSettingsProfileNewButton.w / 2,
                     kSettingsProfileNewButton.y + kSettingsProfileNewButton.h / 2,
                     1, kText);

    const SDL_Color delete_color = selected_profile ? kText : kMuted;
    fillRect(target, kSettingsProfileDeleteButton,
             selected_profile ? kPanelRaised : kPanel);
    outlineRect(target, kSettingsProfileDeleteButton,
                selected_profile ? kBorder : kPanelRaised);
    if (settings_focused_field == kSettingsProfileDeleteFocus) {
      focusOutlineRect(target, kSettingsProfileDeleteButton);
    }
    drawCenteredText(target, text("settings.profile_delete"),
                     kSettingsProfileDeleteButton.x + kSettingsProfileDeleteButton.w / 2,
                     kSettingsProfileDeleteButton.y + kSettingsProfileDeleteButton.h / 2,
                     1, delete_color);

    const std::array<std::string, 5> labels{{
        text("settings.profile_name_label"), text("settings.server_label"),
        text("settings.port_label"), text("settings.username_label"),
        text("settings.password_label")}};
    for (int field = 0; field < kSettingsFieldCount; ++field) {
      const SDL_Rect field_rect = serverFieldRect(field);
      const int label_y = field_rect.y - 14;
      drawText(target, labels[static_cast<size_t>(field)], 26, label_y, 1, kMuted);
      fillRect(target, field_rect, kPanel);
      if (settings_focused_field == field) {
        focusOutlineRect(target, field_rect);
      } else {
        outlineRect(target, field_rect, kBorder);
      }

      std::string value = fieldValue(field);
      if (field == 4) {
        value.assign(value.size(), '*');
      }
      value = tailFitText(value, 32);
      const int text_x = field_rect.x + 14;
      const int text_y = field_rect.y + 13;
      drawText(target, value, text_x, text_y, 2, kText);
      if (settings_focused_field == field) {
        const int cursor_x = std::min(text_x + textWidth(value, 2) + 3,
                                      field_rect.x + field_rect.w - 8);
        fillRect(target, {cursor_x, field_rect.y + 8, 2, 26}, kBlue);
      }
    }

    if (!settings_error.empty()) {
      drawText(target, fitText(text(settings_error), 62), 24, 467, 1, kRed);
    } else if (!settings_message.empty()) {
      drawText(target, fitText(text(settings_message), 62), 24, 467, 1, kGreen);
    }
    drawSettingsButton(target, kSettingsCancelButton, text("settings.cancel"),
                       settings_focused_field == kSettingsCancelFocus);
    drawSettingsButton(target, kSettingsSaveButton, text("settings.save"),
                       settings_focused_field == kSettingsSaveFocus, true);
  }

  void drawPttSettings(SDL_Renderer* target) {
    drawText(target, text("settings.ptt_title"), 24, 25, 2, kText);
    drawText(target, text("settings.ptt_subtitle"), 24, 47, 1, kMuted);
    drawText(target, text("settings.current_ptt_key"), 24, 82, 1, kMuted);
    const char* key_name = SDL_GetKeyName(ptt_key_code);
    drawText(target, fitText(std::string(key_name == nullptr
                                             ? text("settings.unknown_key")
                                             : key_name), 32),
             24, 108, 2, kBlue);
    if (capturing_ptt_key) {
      drawText(target, text("settings.press_key_to_assign"), 24, 424, 1, kBlue);
      drawText(target, text("settings.escape_cancels"), 24, 438, 1, kMuted);
    } else if (!ptt_key_message.empty()) {
      drawText(target, fitText(text(ptt_key_message), 54), 24, 432, 1, kGreen);
    }
    drawSettingsButton(target, kSettingsPttSetButton,
                       text("settings.set_ptt_key"),
                       settings_focused_field == 0, true);
    drawSettingsButton(target, kSettingsPttResetButton,
                       text("settings.reset_to_space"),
                       settings_focused_field == 1);
    drawAudioSlider(target, text("settings.ptt_lock_timer").c_str(),
                    last_ptt_lock_timer_seconds, 60, kSettingsPttLockTrack,
                    286, true, 1, nullptr);
    drawAudioSlider(target, text("settings.tx_timer").c_str(),
                    last_tx_timer_seconds, 300, kSettingsTxTimerTrack,
                    351, true, 1, nullptr);
    if (settings_focused_field == 2) {
      focusOutlineRect(target, kSettingsPttLockHitArea);
    } else if (settings_focused_field == 3) {
      focusOutlineRect(target, kSettingsTxTimerHitArea);
    }
    drawSettingsButton(target, kSettingsPttBackButton, text("settings.back"),
                       settings_focused_field == kSettingsPttBackFocus);
  }

  void drawSettings() {
    if (settings_renderer == nullptr || !settings_needs_redraw) {
      return;
    }
    SDL_Renderer* target = settings_renderer;
    setColor(target, kBackground);
    SDL_RenderClear(target);
    fillRect(target, {0, 0, kSettingsWidth, 5}, kGreen);
    switch (settings_page) {
      case SettingsPage::Home:
        drawSettingsHome(target);
        break;
      case SettingsPage::Server:
        drawServerSettings(target);
        break;
      case SettingsPage::Audio:
        drawAudioSettings(target);
        break;
      case SettingsPage::Ptt:
        drawPttSettings(target);
        break;
      case SettingsPage::General:
        drawGeneralSettings(target);
        break;
      case SettingsPage::Info:
        drawInfoSettings(target);
        break;
    }
    SDL_RenderPresent(target);
    settings_needs_redraw = false;
  }

  bool validateSettings() {
    const bool server_is_empty = std::all_of(
        settings_form.server.begin(), settings_form.server.end(),
        [](unsigned char character) { return std::isspace(character) != 0; });
    if (server_is_empty) {
      settings_error = "settings.error_server_required";
      return false;
    }
    const bool username_is_empty = std::all_of(
        settings_form.username.begin(), settings_form.username.end(),
        [](unsigned char character) { return std::isspace(character) != 0; });
    if (username_is_empty) {
      settings_error = "settings.error_username_required";
      return false;
    }

    int port = 0;
    bool valid_port = !settings_form.port.empty();
    for (const unsigned char character : settings_form.port) {
      if (std::isdigit(character) == 0) {
        valid_port = false;
        break;
      }
      const int digit = character - static_cast<unsigned char>('0');
      if (port > (65535 - digit) / 10) {
        valid_port = false;
        break;
      }
      port = port * 10 + digit;
    }
    if (!valid_port || port < 1 || port > 65535) {
      settings_error = "settings.error_port_range";
      return false;
    }
    settings_error.clear();
    return true;
  }

  void cancelServerSettings() {
    settings_form = current_settings;
    selected_server_profile = profileIndexForSettings(current_settings);
    settings_profile_name = selected_server_profile >= 0
                                ? server_profiles[static_cast<std::size_t>(selected_server_profile)].name
                                : std::string{};
    showSettingsHome();
  }

  void applySettings(SimpleGuiEvents& events,
                     bool defer_close_until_mouse_up = false) {
    if (!validateSettings()) {
      return;
    }
    if (settings_profile_name.empty()) {
      settings_profile_name = generatedProfileName();
    }
    for (std::size_t index = 0; index < server_profiles.size(); ++index) {
      if (static_cast<int>(index) != selected_server_profile &&
          server_profiles[index].name == settings_profile_name) {
        settings_error = "settings.error_profile_name_exists";
        return;
      }
    }
    current_settings = settings_form;
    profile_switch_pending = false;
    profile_switch_waiting_for_disconnect = false;
    current_settings.username =
        client_settings::uppercaseUsername(current_settings.username);
    current_settings.active_server_profile_name = settings_profile_name;
    settings_form.username = current_settings.username;
    const client_settings::ServerProfile profile{
        settings_profile_name, current_settings.server, current_settings.port,
        current_settings.username, current_settings.password};
    if (selected_server_profile >= 0 &&
        static_cast<std::size_t>(selected_server_profile) < server_profiles.size()) {
      server_profiles[static_cast<std::size_t>(selected_server_profile)] = profile;
    } else {
      server_profiles.push_back(profile);
      selected_server_profile = static_cast<int>(server_profiles.size() - 1);
    }
    events.server_profiles_changed = true;
    events.server_profiles = server_profiles;
    events.settings = current_settings;
    events.settings_applied = true;
    if (defer_close_until_mouse_up) {
      settings_close_after_mouse_up = true;
    } else {
      closeSettingsWindow(true);
    }
  }

  void resetPttKey(SimpleGuiEvents& events) {
    settings_focused_field = 1;
    if (ptt_key_code != SDLK_SPACE) {
      ptt_key_code = SDLK_SPACE;
      events.ptt_key_changed = true;
      events.ptt_key_code = static_cast<int>(ptt_key_code);
    }
    capturing_ptt_key = false;
    ptt_key_message = "settings.ptt_default_restored";
  }

  void activateSettingsFocus(SimpleGuiEvents& events) {
    if (settings_page == SettingsPage::Home) {
      if (settings_focused_field == 0) {
        showServerSettings();
      } else if (settings_focused_field == 1) {
        showAudioSettings();
      } else if (settings_focused_field == 2) {
        showPttSettings();
      } else if (settings_focused_field == kSettingsHomeGeneralFocus) {
        showGeneralSettings();
      } else if (settings_focused_field == kSettingsHomeInfoFocus) {
        settings_page = SettingsPage::Info;
        settings_focused_field = kSettingsInfoBackFocus;
      } else if (settings_focused_field == kSettingsHomeBackFocus) {
        closeSettingsWindow(true);
      }
    } else if (settings_page == SettingsPage::Server) {
      if (settings_focused_field == kSettingsProfileSelectorFocus) {
        openSettingsProfileMenu();
      } else if (settings_focused_field == kSettingsProfileNewFocus) {
        beginNewServerProfile();
      } else if (settings_focused_field == kSettingsProfileDeleteFocus) {
        deleteSelectedServerProfile(events);
      } else if (settings_focused_field == kSettingsCancelFocus) {
        cancelServerSettings();
      } else if (settings_focused_field == kSettingsSaveFocus) {
        applySettings(events);
      }
    } else if (settings_page == SettingsPage::Audio) {
      if (settings_focused_field == kSettingsAudioBackFocus) {
        if (audio_shortcut_entry) {
          closeSettingsWindow(true);
        } else {
          showSettingsHome();
        }
      }
    } else if (settings_page == SettingsPage::Ptt) {
      if (settings_focused_field == 0) {
        capturing_ptt_key = true;
        ptt_key_message.clear();
      } else if (settings_focused_field == 1) {
        resetPttKey(events);
      } else if (settings_focused_field == kSettingsPttBackFocus) {
        showSettingsHome();
      }
    } else if (settings_page == SettingsPage::General) {
      if (settings_focused_field == kSettingsGeneralLanguageFocus) {
        openLanguageMenu(events);
      } else if (settings_focused_field == kSettingsGeneralReconnectFocus) {
        toggleAutoReconnect(events);
      } else if (settings_focused_field == kSettingsGeneralRecordingFocus) {
        toggleHistoryRecording(events);
      } else if (settings_focused_field == kSettingsGeneralHistoryLimitFocus) {
        adjustHistoryLimit(10, events);
      } else if (settings_focused_field == kSettingsGeneralHistoryClearFocus) {
        activateHistoryClear(events);
      } else if (settings_focused_field == kSettingsGeneralBackFocus) {
        showSettingsHome();
      }
    } else if (settings_page == SettingsPage::Info &&
               settings_focused_field == kSettingsInfoBackFocus) {
      showSettingsHome();
    }
  }

  void capturePttKey(SDL_Keycode candidate, SimpleGuiEvents& events) {
    if (candidate == SDLK_ESCAPE) {
      capturing_ptt_key = false;
      ptt_key_message = "settings.ptt_assignment_cancelled";
      return;
    }
    if (candidate == SDLK_q) {
      ptt_key_message = "settings.ptt_q_reserved";
      return;
    }
    if (candidate == SDLK_UNKNOWN || candidate == SDLK_LSHIFT ||
        candidate == SDLK_RSHIFT || candidate == SDLK_LCTRL ||
        candidate == SDLK_RCTRL || candidate == SDLK_LALT ||
        candidate == SDLK_RALT || candidate == SDLK_LGUI ||
        candidate == SDLK_RGUI) {
      ptt_key_message = "settings.ptt_non_modifier";
      return;
    }
    ptt_key_code = candidate;
    capturing_ptt_key = false;
    ptt_key_message = "settings.ptt_key_updated";
    events.ptt_key_changed = true;
    events.ptt_key_code = static_cast<int>(ptt_key_code);
  }

  void handleSettingsPoint(const LogicalPoint& point, SimpleGuiEvents& events,
                           bool defer_close_until_mouse_up = false) {

    if (settings_page == SettingsPage::Home) {
      if (pointInRect(point.x, point.y, kSettingsServerButton)) {
        showServerSettings();
      } else if (pointInRect(point.x, point.y, kSettingsAudioButton)) {
        showAudioSettings();
      } else if (pointInRect(point.x, point.y, kSettingsPttButton)) {
        showPttSettings();
      } else if (pointInRect(point.x, point.y, kSettingsGeneralButton)) {
        showGeneralSettings();
      } else if (pointInRect(point.x, point.y, kSettingsInfoButton)) {
        settings_page = SettingsPage::Info;
        settings_focused_field = kSettingsInfoBackFocus;
        settings_needs_redraw = true;
      } else if (pointInRect(point.x, point.y, kSettingsHomeBackButton)) {
        if (defer_close_until_mouse_up) {
          settings_close_after_mouse_up = true;
        } else {
          closeSettingsWindow(true);
        }
      }
      return;
    }

    if (settings_page == SettingsPage::General) {
      if (pointInRect(point.x, point.y, kSettingsGeneralLanguageSelector)) {
        settings_focused_field = kSettingsGeneralLanguageFocus;
        openLanguageMenu(events);
      } else if (pointInRect(point.x, point.y, kSettingsAutoReconnectRow)) {
        settings_focused_field = kSettingsGeneralReconnectFocus;
        toggleAutoReconnect(events);
      } else if (pointInRect(point.x, point.y, kSettingsHistoryRecordingRow)) {
        settings_focused_field = kSettingsGeneralRecordingFocus;
        toggleHistoryRecording(events);
      } else if (last_history_available &&
                 (pointInRect(point.x, point.y, kSettingsHistoryLimitDown) ||
                  pointInRect(point.x, point.y, kSettingsHistoryLimitUp))) {
        settings_focused_field = kSettingsGeneralHistoryLimitFocus;
        adjustHistoryLimit(pointInRect(point.x, point.y, kSettingsHistoryLimitUp) ? 10 : -10, events);
      } else if (last_history_available && pointInRect(point.x, point.y, kSettingsHistoryClear)) {
        settings_focused_field = kSettingsGeneralHistoryClearFocus;
        activateHistoryClear(events);
      } else if (pointInRect(point.x, point.y, kSettingsHomeBackButton)) {
        showSettingsHome();
      }
      return;
    }

    if (settings_page == SettingsPage::Info) {
      if (pointInRect(point.x, point.y, kSettingsHomeBackButton)) {
        showSettingsHome();
      }
      return;
    }

    if (settings_page == SettingsPage::Audio) {
      const std::array<SDL_Rect, 4> hit_areas{{
          kSettingsRxVolumeHitArea, kSettingsMicGainHitArea,
          kSettingsTxBassHitArea, kSettingsTxTrebleHitArea}};
      for (int slider = 0; slider < static_cast<int>(hit_areas.size()); ++slider) {
        if (last_audio_controls_enabled &&
            pointInRect(point.x, point.y, hit_areas[static_cast<std::size_t>(slider)])) {
          settings_focused_field = slider;
          settings_audio_slider = slider == 0 ? 1 : (slider == 1 ? 0 : slider);
          changeSettingsAudioSlider(settings_audio_slider, point.x, events);
          return;
        }
      }
      if (pointInRect(point.x, point.y, kSettingsPttBackButton)) {
        if (audio_shortcut_entry) {
          if (defer_close_until_mouse_up) {
            settings_close_after_mouse_up = true;
          } else {
            closeSettingsWindow(true);
          }
        } else {
          showSettingsHome();
        }
      }
      return;
    }

    if (settings_page == SettingsPage::Server) {
      if (pointInRect(point.x, point.y, kSettingsProfileSelector)) {
        settings_focused_field = kSettingsProfileSelectorFocus;
        openSettingsProfileMenu();
        return;
      }
      if (pointInRect(point.x, point.y, kSettingsProfileNewButton)) {
        settings_focused_field = kSettingsProfileNewFocus;
        beginNewServerProfile();
        return;
      }
      if (pointInRect(point.x, point.y, kSettingsProfileDeleteButton)) {
        settings_focused_field = kSettingsProfileDeleteFocus;
        deleteSelectedServerProfile(events);
        return;
      }
      for (int field = 0; field < kSettingsFieldCount; ++field) {
        if (pointInRect(point.x, point.y, serverFieldRect(field))) {
          settings_focused_field = field;
          return;
        }
      }
      if (pointInRect(point.x, point.y, kSettingsCancelButton)) {
        settings_focused_field = kSettingsCancelFocus;
        cancelServerSettings();
      } else if (pointInRect(point.x, point.y, kSettingsSaveButton)) {
        settings_focused_field = kSettingsSaveFocus;
        applySettings(events, defer_close_until_mouse_up);
      }
      return;
    }

    if (pointInRect(point.x, point.y, kSettingsPttSetButton)) {
      settings_focused_field = 0;
      capturing_ptt_key = true;
      ptt_key_message.clear();
    } else if (pointInRect(point.x, point.y, kSettingsPttResetButton)) {
      resetPttKey(events);
    } else if (pointInRect(point.x, point.y, kSettingsPttLockHitArea)) {
      settings_focused_field = 2;
      settings_audio_slider = -1;
      settings_ptt_timer_slider = 0;
      changePttTimerSlider(0, point.x, events);
    } else if (pointInRect(point.x, point.y, kSettingsTxTimerHitArea)) {
      settings_focused_field = 3;
      settings_audio_slider = -1;
      settings_ptt_timer_slider = 1;
      changePttTimerSlider(1, point.x, events);
    } else if (pointInRect(point.x, point.y, kSettingsPttBackButton)) {
      showSettingsHome();
    }
  }

  void handleServerProfileMenuPoint(const LogicalPoint& point,
                                    SimpleGuiEvents& events) {
    const SDL_Rect panel = serverProfileMenuPanel();
    if (!pointInRect(point.x, point.y, panel)) {
      server_profile_menu_open = false;
      return;
    }
    const int first_row_y = panel.y + kServerProfileMenuHeaderHeight;
    const int visible_rows = visibleServerProfileRows();
    for (int row = 0; row < visible_rows; ++row) {
      const SDL_Rect row_rect{
          panel.x + 8, first_row_y + row * kServerProfileMenuRowHeight,
          panel.w - 16, kServerProfileMenuRowHeight};
      if (pointInRect(point.x, point.y, row_rect)) {
        const int profile_index = server_profile_menu_first_visible + row;
        if (profile_index < static_cast<int>(server_profiles.size())) {
          server_profile_menu_cursor = profile_index;
          selectMainServerProfile(profile_index, events);
        }
        return;
      }
    }
    const SDL_Rect settings_row{
        panel.x + 8, first_row_y + visible_rows * kServerProfileMenuRowHeight,
        panel.w - 16, kServerProfileMenuFooterHeight};
    if (pointInRect(point.x, point.y, settings_row)) {
      server_profile_menu_open = false;
      if (last_settings_enabled && openSettingsWindow()) {
        showServerSettings();
        blockPttAndRelease(events);
        events.settings_opened = true;
      }
    }
  }

  void applyAudioHeaderGesture(AudioHeaderGesture::Action action,
                                SimpleGuiEvents& events) {
    if (action == AudioHeaderGesture::Action::ToggleMute) {
      last_playback_muted = !last_playback_muted;
      events.playback_mute_changed = true;
      events.playback_muted = last_playback_muted;
    } else if (action == AudioHeaderGesture::Action::OpenSettings &&
               last_settings_enabled && openSettingsWindow()) {
      audio_shortcut_entry = true;
      showAudioSettings();
      blockPttAndRelease(events);
      events.settings_opened = true;
    }
  }

  void handleMainPoint(const LogicalPoint& point, bool accept_ptt,
                       bool& effective_toggle_mode, SimpleGuiEvents& events) {
    if (server_profile_menu_open) {
      handleServerProfileMenuPoint(point, events);
      return;
    }
    if (pointInRect(point.x, point.y, kConnectionRect)) {
      blockPttAndRelease(events);
      events.connection_toggle_requested = true;
    } else if (pointInRect(point.x, point.y, kPttButton)) {
      ptt_mouse_button_down = true;
      main_mouse_button_down = true;
      if (effective_toggle_mode) {
        if (canTogglePtt(accept_ptt)) {
          events.ptt_actions.push_back(SimpleGuiPttAction::Toggle);
        }
      } else {
        beginHold(mouse_holds_ptt, events, accept_ptt);
      }
    } else if (pointInRect(point.x, point.y, kLatestPlaybackButton)) {
      invokeHistory([](voice_history::Service& service) {
        if (service.snapshot().playback != voice_history::PlaybackState::Stopped) service.stop();
        else service.playLatest();
      });
    } else if (pointInRect(point.x, point.y, kToggleSlider)) {
      effective_toggle_mode = !effective_toggle_mode;
      events.toggle_mode_changed = true;
      events.toggle_mode = effective_toggle_mode;
      main_mouse_button_down = true;
    } else if (pointInRect(point.x, point.y, kHistoryButton)) {
      (void)openHistoryWindow();
    } else if (pointInRect(point.x, point.y, kSettingsButton)) {
      if (last_settings_enabled && openSettingsWindow()) {
        blockPttAndRelease(events);
        events.settings_opened = true;
      }
    } else if (pointInRect(point.x, point.y, kAudioSettingsButton)) {
      // Header audio gestures are deliberately dispatched on release/timeout.
    } else if (pointInRect(point.x, point.y, kProfileCard)) {
      if (last_settings_enabled) {
        openMainServerProfileMenu(events);
      }
    } else {
      main_mouse_button_down = true;
    }
  }

  void handleMainTouchPoint(const LogicalPoint& point, SDL_FingerID finger,
                            bool accept_ptt, bool& effective_toggle_mode,
                            SimpleGuiEvents& events) {
    if (main_touch_active) {
      return;
    }
    if (server_profile_menu_open) {
      main_touch_active = true;
      main_touch_finger = finger;
      handleServerProfileMenuPoint(point, events);
      return;
    }
    if (pointInRect(point.x, point.y, kConnectionRect)) {
      main_touch_active = true;
      main_touch_finger = finger;
      blockPttAndRelease(events);
      events.connection_toggle_requested = true;
    } else if (pointInRect(point.x, point.y, kPttButton)) {
      main_touch_active = true;
      main_touch_finger = finger;
      ptt_touch_active = true;
      ptt_touch_finger = finger;
      if (effective_toggle_mode) {
        if (canTogglePtt(accept_ptt)) {
          events.ptt_actions.push_back(SimpleGuiPttAction::Toggle);
        }
      } else {
        beginHold(touch_holds_ptt, events, accept_ptt);
      }
    } else if (pointInRect(point.x, point.y, kLatestPlaybackButton)) {
      main_touch_active = true;
      main_touch_finger = finger;
      invokeHistory([](voice_history::Service& service) {
        if (service.snapshot().playback != voice_history::PlaybackState::Stopped) service.stop();
        else service.playLatest();
      });
    } else if (pointInRect(point.x, point.y, kToggleSlider)) {
      main_touch_active = true;
      main_touch_finger = finger;
      effective_toggle_mode = !effective_toggle_mode;
      events.toggle_mode_changed = true;
      events.toggle_mode = effective_toggle_mode;
    } else if (pointInRect(point.x, point.y, kHistoryButton)) {
      main_touch_active = true;
      main_touch_finger = finger;
      (void)openHistoryWindow();
    } else if (pointInRect(point.x, point.y, kSettingsButton)) {
      main_touch_active = true;
      main_touch_finger = finger;
      if (last_settings_enabled && openSettingsWindow()) {
        blockPttAndRelease(events);
        events.settings_opened = true;
      }
    } else if (pointInRect(point.x, point.y, kAudioSettingsButton)) {
      main_touch_active = true;
      main_touch_finger = finger;
      audio_touch_gesture.begin(AudioHeaderGesture::Clock::now());
    } else if (pointInRect(point.x, point.y, kProfileCard)) {
      main_touch_active = true;
      main_touch_finger = finger;
      if (last_settings_enabled) {
        openMainServerProfileMenu(events);
      }
    }
  }

  void drawAudioMeter(SDL_Renderer* target, const SimpleGuiState& state) {
    const SDL_Color text_color = state.audio_meter_active ? kText : kMuted;
    const std::string rms = state.audio_meter_active
                                ? simple_gui_meter::formatDbfs(state.audio_rms_dbfs)
                                : "--.-";
    const std::string peak = state.audio_meter_active
                                 ? simple_gui_meter::formatDbfs(state.audio_peak_dbfs)
                                 : "--.-";
    const std::string direction = text(state.transmitting ? "main.meter_tx"
                                                          : "main.meter_rx");
    drawText(target, direction + " RMS " + rms + " PEAK " + peak + " dBFS",
             36, 357, 1, text_color);

    const SDL_Rect track{36, 370, 328, 7};
    fillRect(target, track, kPanelRaised);
    drawText(target, "-60", track.x, track.y + track.h + 4, 1, kMuted);
    drawText(target, "0", track.x + track.w - 5, track.y + track.h + 4, 1, kMuted);
    if (state.audio_meter_active) {
      const int segment_width = simple_gui_meter::segmentWidth(track.w);
      for (int index = 0; index < simple_gui_meter::kSegmentCount; ++index) {
        const int fill_width = simple_gui_meter::segmentFillWidth(
            100.0f * simple_gui_meter::barWidth(state.audio_rms_dbfs, track.w) /
                track.w,
            index, track.w);
        const auto segment = simple_gui_meter::segmentAtIndex(index);
        const SDL_Color segment_color = segment == simple_gui_meter::Segment::Green
                                            ? kGreen
                                        : segment == simple_gui_meter::Segment::Yellow
                                            ? kAmber
                                            : kRed;
        if (fill_width > 0) {
          fillRect(target,
                   {track.x + simple_gui_meter::segmentOffset(index, segment_width),
                    track.y, fill_width, track.h},
                   segment_color);
        }
      }
      constexpr int peak_marker_total_width = 7;
      constexpr int peak_marker_width = 5;
      const int peak_left = track.x + simple_gui_meter::peakMarkerLeft(
          state.audio_peak_dbfs, track.w, peak_marker_total_width) + 1;
      const bool clipping =
          simple_gui_meter::isClipping(state.audio_peak_dbfs);
      const SDL_Color peak_edge = clipping ? kRedDark : kPanel;
      const SDL_Color peak_face = clipping ? kRed : kWhite;
      fillRect(target, {peak_left, track.y, peak_marker_width, track.h}, peak_edge);
      if (peak_marker_width > 2) {
        fillRect(target, {peak_left + 1, track.y, peak_marker_width - 2, track.h},
                 peak_face);
      }
      fillRect(target, {peak_left - 1, track.y - 3, peak_marker_total_width, 3},
               peak_edge);
      fillRect(target, {peak_left, track.y - 2, peak_marker_width, 1}, peak_face);
      if (simple_gui_meter::isClipping(state.audio_peak_dbfs)) {
        drawText(target, text("main.meter_clip"), 330, 357, 1, kRed);
      }
    }
  }

  void drawServerProfileMenu(SDL_Renderer* target) {
    if (!server_profile_menu_open) {
      return;
    }
    const SDL_Rect panel = serverProfileMenuPanel();
    fillRect(target, panel, kBackground);
    outlineRect(target, panel, kBlue);
    drawText(target, text("settings.profiles"), panel.x + 12, panel.y + 12,
             1, kText);
    drawText(target, text("main.profile_menu_cancel"), panel.x + 177,
             panel.y + 12, 1, kMuted);

    const int first_row_y = panel.y + kServerProfileMenuHeaderHeight;
    const int visible_rows = visibleServerProfileRows();
    const int active_profile = profileIndexForSettings(current_settings);
    for (int row = 0; row < visible_rows; ++row) {
      const int profile_index = server_profile_menu_first_visible + row;
      if (profile_index >= static_cast<int>(server_profiles.size())) {
        break;
      }
      const SDL_Rect row_rect{
          panel.x + 8, first_row_y + row * kServerProfileMenuRowHeight,
          panel.w - 16, kServerProfileMenuRowHeight - 2};
      const bool focused = profile_index == server_profile_menu_cursor;
      fillRect(target, row_rect, focused ? kPanelRaised : kPanel);
      outlineRect(target, row_rect, focused ? kBlue : kBorder);
      if (profile_index == active_profile) {
        drawText(target, "*", row_rect.x + 7, row_rect.y + 11, 1, kGreen);
      }
      const client_settings::ServerProfile& profile =
          server_profiles[static_cast<std::size_t>(profile_index)];
      std::string label = profileMenuLabel(profile);
      const std::size_t same_name_count = static_cast<std::size_t>(std::count_if(
          server_profiles.begin(), server_profiles.end(),
          [&profile](const client_settings::ServerProfile& candidate) {
            return candidate.name == profile.name;
          }));
      if (same_name_count > 1) {
        label += " #" + std::to_string(profile_index + 1);
      }
      drawText(target, fitText(label, 51),
               row_rect.x + (profile_index == active_profile ? 21 : 8),
               row_rect.y + 11, 1, kText);
    }

    const SDL_Rect settings_row{
        panel.x + 8, first_row_y + visible_rows * kServerProfileMenuRowHeight,
        panel.w - 16, kServerProfileMenuFooterHeight - 4};
    fillRect(target, settings_row, kPanelRaised);
    outlineRect(target, settings_row, kBorder);
    drawText(target, text("settings.server_title"),
             settings_row.x + 12, settings_row.y + 12, 1, kText);
  }

  void drawMain(const SimpleGuiState& state) {
    last_ptt_supported = state.ptt_supported;
    last_channel_busy = state.channel_busy;
    last_transmitting = state.transmitting;
    last_connected = state.connected;
    last_settings_enabled = state.settings_enabled;
    last_auto_reconnect = state.auto_reconnect;
    last_history_recording_enabled = state.history_recording_enabled;
    if (profile_switch_pending) {
      if (!state.connected) {
        profile_switch_waiting_for_disconnect = false;
      } else if (!profile_switch_waiting_for_disconnect &&
                 state.endpoint == profile_switch_endpoint &&
                 client_settings::uppercaseUsername(state.identity) ==
                     profile_switch_username) {
        profile_switch_pending = false;
      }
    }
    last_audio_controls_enabled = state.audio_controls_enabled;
    last_microphone_gain_percent = std::clamp(state.microphone_gain_percent, 0, 200);
    last_rx_volume_percent = std::clamp(state.rx_volume_percent, 0, 100);
    last_tx_bass_percent = std::clamp(state.tx_bass_percent, 0, 100);
    last_tx_treble_percent = std::clamp(state.tx_treble_percent, 0, 100);
    last_ptt_lock_timer_seconds =
        std::clamp(state.ptt_lock_timer_seconds, 1, 60);
    last_tx_timer_seconds = std::clamp(state.tx_timer_seconds, 1, 300);
    last_history_limit_mb = std::clamp(state.history_limit_mb, 10, 2000);
    last_history_available = state.history_available || history_service != nullptr;
    history_live_busy = state.transmitting;

    const bool history_enabled = state.history_available || history_service != nullptr;
    SDL_Renderer* target = renderer;
    setColor(target, kBackground);
    SDL_RenderClear(target);

    fillRect(target, {0, 0, kCanvasWidth, 5}, kGreen);
    drawText(target, "SVX", 24, 22, 4, kGreen);
    drawText(target, text("main.field_radio"), 24, 65, 2, kText);
    drawText(target, text("main.digital_reflector_client"), 24, 92, 1, kMuted);

    const SDL_Color gear_color = state.settings_enabled ? kMuted : kBorder;
    fillRect(target, kSettingsButton,
             state.settings_enabled ? kPanelRaised : kPanel);
    outlineRect(target, kSettingsButton, kBorder);
    const int gear_x = kSettingsButton.x + kSettingsButton.w / 2;
    const int gear_y = kSettingsButton.y + kSettingsButton.h / 2;
    fillRect(target, {gear_x - 2, gear_y - 12, 4, 24}, gear_color);
    fillRect(target, {gear_x - 12, gear_y - 2, 24, 4}, gear_color);
    fillRect(target, {gear_x - 9, gear_y - 9, 5, 5}, gear_color);
    fillRect(target, {gear_x + 4, gear_y - 9, 5, 5}, gear_color);
    fillRect(target, {gear_x - 9, gear_y + 4, 5, 5}, gear_color);
    fillRect(target, {gear_x + 4, gear_y + 4, 5, 5}, gear_color);
    drawCircleOutline(target, gear_x, gear_y, 8, gear_color);
    drawCircleOutline(target, gear_x, gear_y, 3, gear_color);

    fillRect(target, kHistoryButton, history_enabled ? kPanelRaised : kPanel);
    outlineRect(target, kHistoryButton, history_enabled ? kBorder : kPanelRaised);
    const int history_x = kHistoryButton.x + 19;
    const int history_y = kHistoryButton.y + 18;
    drawCircleOutline(target, history_x, history_y, 10, history_enabled ? kBlue : kMuted);
    setColor(target, history_enabled ? kBlue : kMuted);
    SDL_RenderDrawLine(target, history_x, history_y, history_x, history_y - 6);
    SDL_RenderDrawLine(target, history_x, history_y, history_x + 5, history_y);

    fillRect(target, kAudioSettingsButton, kPanelRaised);
    outlineRect(target, kAudioSettingsButton, kBorder);
    const SDL_Color audio_icon_color = state.playback_muted
                                           ? kRed
                                           : (state.settings_enabled ? kMuted : kBorder);
    const int speaker_x = kAudioSettingsButton.x + 8;
    const int speaker_y = kAudioSettingsButton.y + 18;
    setColor(target, audio_icon_color);
    SDL_RenderDrawLine(target, speaker_x, speaker_y - 4,
                       speaker_x + 5, speaker_y - 4);
    SDL_RenderDrawLine(target, speaker_x + 5, speaker_y - 4,
                       speaker_x + 12, speaker_y - 10);
    SDL_RenderDrawLine(target, speaker_x + 12, speaker_y - 10,
                       speaker_x + 12, speaker_y + 10);
    SDL_RenderDrawLine(target, speaker_x + 12, speaker_y + 10,
                       speaker_x + 5, speaker_y + 4);
    SDL_RenderDrawLine(target, speaker_x + 5, speaker_y + 4,
                       speaker_x, speaker_y + 4);
    SDL_RenderDrawLine(target, speaker_x, speaker_y + 4,
                       speaker_x, speaker_y - 4);
    SDL_RenderDrawLine(target, speaker_x + 17, speaker_y - 6,
                       speaker_x + 21, speaker_y - 2);
    SDL_RenderDrawLine(target, speaker_x + 21, speaker_y - 2,
                       speaker_x + 21, speaker_y + 2);
    SDL_RenderDrawLine(target, speaker_x + 21, speaker_y + 2,
                       speaker_x + 17, speaker_y + 6);
    if (state.playback_muted) {
      SDL_RenderDrawLine(target, speaker_x + 16, speaker_y - 9,
                         speaker_x + 25, speaker_y + 9);
      SDL_RenderDrawLine(target, speaker_x + 25, speaker_y - 9,
                         speaker_x + 16, speaker_y + 9);
    }

    drawCard(target, kProfileCard);
    drawCard(target, kConnectionRect);
    fillRect(target, kConnectionRect,
             state.connected ? kGreenDark : kRedDark);
    outlineRect(target, kConnectionRect,
                state.connected ? kGreen : kRed);
    drawCenteredText(target, fitText(text(state.status), 14),
                     kConnectionRect.x + kConnectionRect.w / 2,
                     kConnectionRect.y + kConnectionRect.h / 2 - 8, 1,
                     state.connected ? kGreen : kRed);
    if (!state.connected && state.auto_reconnect && state.reconnect_wait_seconds >= 0) {
      const std::string countdown = text("status.reconnect_wait_short") + " " +
          std::to_string(state.reconnect_wait_seconds) + " s";
      drawCenteredText(target, fitText(countdown, 14),
                       kConnectionRect.x + kConnectionRect.w / 2,
                       kConnectionRect.y + kConnectionRect.h - 12, 1, kAmber);
    }
    drawText(target, fitText(text("main.reflector_endpoint"), 40),
             kProfileCard.x + 16, kProfileCard.y + 14, 1, kMuted);
    const int active_profile_index = profileIndexForSettings(current_settings);
    std::string profile_name = active_profile_index >= 0
        ? server_profiles[static_cast<std::size_t>(active_profile_index)].name
        : std::string{};
    if (profile_name.empty()) {
      profile_name = state.endpoint;
    }
    drawText(target, fitText(profile_name, 18), kProfileCard.x + 16,
             kProfileCard.y + 38, 2, kText);
    if (active_profile_index >= 0) {
      const auto& profile = server_profiles[static_cast<std::size_t>(active_profile_index)];
      drawText(target, fitText(profile.server + ":" + profile.port, 32),
               kProfileCard.x + 16, kProfileCard.y + 66, 1, kMuted);
    }


    const SDL_Rect identity_card{20, 232, 174, 88};
    const SDL_Rect talker_card{206, 232, 174, 88};
    drawCard(target, identity_card);
    drawCard(target, talker_card);
    drawText(target, text("main.my_callsign"), 34, 246, 1, kMuted);
    drawText(target, fitText(state.identity, 12), 34, 272, 2, kBlue);
    drawText(target, state.channel_busy ? text("main.channel_busy")
                                        : text("main.on_air"),
             220, 246, 1, state.channel_busy ? kAmber : kMuted);
    const std::string talker = state.talker.empty() || state.talker == "NONE"
                                   ? text("main.no_talker")
                                   : state.talker;
    drawText(target, fitText(talker, 12), 220, 272, 2,
             state.talker == "NONE" || state.talker.empty() ? kMuted : kAmber);

    const SDL_Rect rx_card{20, 334, 360, 68};
    drawCard(target, rx_card);
    drawText(target, text("main.audio_levels"), 36, 345, 1, kMuted);
    const std::string rx_count = state.received_audio_packets == 0
                                     ? text("main.rx_waiting")
                                     : text("main.rx_prefix") +
                                           std::to_string(state.received_audio_packets);
    drawText(target, fitText(rx_count, 12), 306, 345, 1,
             state.received_audio_packets == 0 ? kMuted : kGreen);
    drawAudioMeter(target, state);

    if (!state.ptt_supported) {
      fillRect(target, kPttButton, kPanelRaised);
      outlineRect(target, kPttButton, kBorder);
      drawCenteredText(target, text("main.connect_only"), 200, 441, 2, kMuted);
      drawCenteredText(target, text("main.audio_ptt_unavailable"), 200, 476, 1, kMuted);
    } else if (state.tx_timeout) {
      fillRect(target, kPttButton, kRedDark);
      outlineRect(target, kPttButton, kRed);
      drawCenteredText(target, text("main.tx_timeout"), 200, 435, 3, kRed);
      drawCenteredText(target, text("main.tx_timeout_release"), 200, 486, 1, kText);
    } else if (state.transmitting) {
      fillRect(target, kPttButton, kRedDark);
      outlineRect(target, kPttButton, kRed);
      drawCenteredText(target, text("main.tx_on"), 200, 429, 4, kRed);
      const std::string detail = state.channel_busy
                                     ? fitText(text("main.busy_prefix") +
                                                   state.talker, 29)
                                     : (state.toggle_mode
                                            ? text("main.tap_to_stop")
                                            : text("main.release_to_stop"));
      drawCenteredText(target, detail, 200, 486, 2,
                       state.channel_busy ? kAmber : kText);
    } else if (state.channel_busy) {
      fillRect(target, kPttButton, kAmberDark);
      outlineRect(target, kPttButton, kAmber);
      drawCenteredText(target, text("main.channel_busy"), 200, 429, 3, kAmber);
      if (state.talker_elapsed_seconds >= 0) {
        const std::string elapsed = simple_gui_format::formatSeconds(
            state.talker_elapsed_seconds, text("main.seconds_short"));
        drawCenteredText(target, elapsed, 200, 455, 2, kAmber);
      }
      const std::string talker = state.talker.empty() || state.talker == "NONE"
                                     ? text("main.another_station_active")
                                     : fitText(text("main.talker_prefix") +
                                                   state.talker, 32);
      drawCenteredText(target, talker, 200, 486, 1, kText);
    } else if (state.ptt_available && !profile_switch_pending) {
      fillRect(target, kPttButton, kGreenDark);
      outlineRect(target, kPttButton, kGreen);
      drawCenteredText(target, text("main.tx_off"), 200, 429, 4, kGreen);
      drawCenteredText(target, state.toggle_mode
                                   ? text("main.tap_to_transmit")
                                   : text("main.hold_to_talk"),
                       200, 486, 2, kText);
    } else {
      fillRect(target, kPttButton, kPanelRaised);
      outlineRect(target, kPttButton, kBorder);
      drawCenteredText(target, text("status.connecting"), 200, 441, 2, kMuted);
      drawCenteredText(target, text("main.ptt_ready_online"), 200, 476, 1, kMuted);
    }
    if (state.ptt_supported && state.tx_remaining_seconds >= 0) {
      const std::string remaining = text("main.tx_time_left") +
          simple_gui_format::formatSeconds(state.tx_remaining_seconds,
                                           text("main.seconds_short"));
      drawCenteredText(target, remaining, 200, 515, 1,
                       state.tx_timeout ? kRed : (state.tx_remaining_seconds <= 10
                                                      ? kAmber
                                                      : kMuted));
    }

    const SDL_Rect& latest_area = kLatestPlaybackButton;
    const SDL_Rect& toggle_area = kToggleSlider;
    fillRect(target, toggle_area, kPanel);
    outlineRect(target, toggle_area, kBorder);
    drawText(target, text("main.toggle_mode"), 180, 561, 1, kText);
    drawText(target, state.toggle_mode ? text("main.ptt_lock_on")
                                       : text("main.ptt_lock_off"),
             295, 561, 1, state.toggle_mode ? kGreen : kMuted);
    const SDL_Rect switch_track{325, 553, 40, 26};
    fillPill(target, switch_track, state.toggle_mode ? kGreen : kSwitchOff);
    fillCircle(target, state.toggle_mode ? switch_track.x + switch_track.w - 13
                                         : switch_track.x + 13,
               switch_track.y + switch_track.h / 2, 10, kWhite);
    fillRect(target, latest_area, history_enabled ? kPanelRaised : kPanel);
    outlineRect(target, latest_area, history_enabled ? kBlue : kPanelRaised);
    const bool latest_playing = history_snapshot.playback != voice_history::PlaybackState::Stopped;
    if (latest_playing) {
      drawCenteredText(target, text("history.stop"), 91, 566, 1, kRed);
      fillRect(target, {30, 559, 10, 10}, kRed);
    } else {
      drawCenteredText(target, text("history.latest"), 91, 557, 1,
                       history_enabled ? kBlue : kMuted);
    }
    if (history_snapshot.entries.empty()) {
      drawCenteredText(target, "--:--:--", 91, 577, 1, kMuted);
    } else {
      const auto timestamp = static_cast<std::time_t>(
          history_snapshot.entries.back().started_unix_ms / 1000);
      std::tm local{};
#if defined(_WIN32)
      localtime_s(&local, &timestamp);
#else
      localtime_r(&timestamp, &local);
#endif
      char latest_time[16]{};
      std::strftime(latest_time, sizeof(latest_time), "%H:%M:%S", &local);
      drawCenteredText(target, latest_time, 91, 577, 1, kMuted);
    }

    const std::string control_hint =
        !state.ptt_supported
            ? text("main.quit_hint")
            : (state.ptt_available
                   ? (state.toggle_mode ? text("main.toggle_tx_hint")
                                        : text("main.hold_ptt_hint"))
                   : text("main.ptt_ready_online"));
    drawCenteredText(target, control_hint, 200, 620, 1, kMuted);
    drawCenteredText(target, text("main.quit_full_hint"), 200, 650, 1, kMuted);
    const std::string version_label = text("app.version") + " " + app_version;
    drawText(target, version_label, kCanvasWidth - textWidth(version_label, 1) - 8,
             666, 1, kMuted);
    drawServerProfileMenu(target);
    SDL_RenderPresent(target);
  }
};

SimpleGui::SimpleGui(LanguageMenuSelector language_menu_selector)
    : impl_(std::make_unique<Impl>(std::move(language_menu_selector))) {}
SimpleGui::~SimpleGui() = default;

void SimpleGui::openServerSettings() {
  if (!impl_->last_settings_enabled || impl_->settings_window != nullptr) {
    return;
  }
  if (impl_->openSettingsWindow()) {
    impl_->showServerSettings();
  }
}

void SimpleGui::setSettings(const SimpleGuiSettings& settings) {
  if (impl_->settings_window == nullptr) {
    impl_->current_settings = settings;
    impl_->current_settings.username =
        client_settings::uppercaseUsername(impl_->current_settings.username);
    impl_->settings_form = impl_->current_settings;
    impl_->selected_server_profile =
        impl_->profileIndexForSettings(impl_->current_settings);
    impl_->settings_profile_name = impl_->selected_server_profile >= 0
        ? impl_->server_profiles[static_cast<std::size_t>(
              impl_->selected_server_profile)].name
        : std::string{};
    impl_->current_settings.active_server_profile_name =
        impl_->settings_profile_name;
  }
}

void SimpleGui::setServerProfiles(
    const std::vector<client_settings::ServerProfile>& profiles) {
  impl_->server_profiles = profiles;
  for (client_settings::ServerProfile& profile : impl_->server_profiles) {
    profile.username = client_settings::uppercaseUsername(profile.username);
  }
  if (impl_->settings_window == nullptr) {
    impl_->selected_server_profile =
        impl_->profileIndexForSettings(impl_->current_settings);
    impl_->settings_profile_name = impl_->selected_server_profile >= 0
        ? impl_->server_profiles[static_cast<std::size_t>(
              impl_->selected_server_profile)].name
        : std::string{};
    impl_->current_settings.active_server_profile_name =
        impl_->settings_profile_name;
  } else {
    impl_->settings_needs_redraw = true;
  }
}

void SimpleGui::inhibitPttUntilReleased() {
  impl_->ptt_inhibited_until_released = impl_->physicalPttSourcesHeld();
}

void SimpleGui::setLanguage(const std::string& code) {
  const std::string_view normalized =
      svxreflector_client_ui::normalizeLanguageCode(code);
  impl_->language_code.assign(normalized.data(), normalized.size());
  if (impl_->settings_window != nullptr) {
    SDL_SetWindowTitle(impl_->settings_window,
                       impl_->text("window.settings_title").c_str());
    impl_->settings_needs_redraw = true;
  }
  if (impl_->history_window != nullptr) {
    SDL_SetWindowTitle(impl_->history_window,
                       impl_->text("history.title").c_str());
  }
}

void SimpleGui::setPttKey(int key_code) {
  const SDL_Keycode candidate = static_cast<SDL_Keycode>(key_code);
  if (candidate == SDLK_UNKNOWN || candidate == SDLK_ESCAPE ||
      candidate == SDLK_q || candidate < SDLK_SPACE) {
    impl_->ptt_key_code = SDLK_SPACE;
  } else {
    impl_->ptt_key_code = candidate;
  }
}

#ifdef SVX_GUI_RECOVERY_TESTING
void SimpleGui::failNextRendererRecoveryForTesting() {
  Impl::fail_next_renderer_recovery_for_testing = true;
}

void SimpleGui::injectWindowsPowerSignalForTesting(std::uint64_t signal,
                                                    bool main_window) {
  int unrelated_window = 0;
  impl_->power_bridge.receive(
      main_window ? impl_->power_test_hwnd : &unrelated_window,
      windows_power_signal::Bridge::power_broadcast_message, signal);
}

std::size_t SimpleGui::powerRecoveryCountForTesting() const {
  return impl_->power_recovery_count_for_testing;
}

void SimpleGui::setPowerTestWindowsOpen(bool settings, bool history) {
  if (settings) (void)impl_->openSettingsWindow();
  else impl_->closeSettingsWindow();
  if (history) (void)impl_->openHistoryWindow();
  else impl_->closeHistoryWindow();
}

bool SimpleGui::settingsWindowOpenForTesting() const {
  return impl_->settings_window != nullptr;
}

bool SimpleGui::historyWindowOpenForTesting() const {
  return impl_->history_window != nullptr;
}

namespace {
std::uint32_t rendererFlagsForTesting(SDL_Renderer* renderer) {
  SDL_RendererInfo info{};
  return renderer != nullptr && SDL_GetRendererInfo(renderer, &info) == 0
             ? info.flags
             : 0u;
}
}  // namespace

std::uint32_t SimpleGui::mainRendererFlagsForTesting() const {
  return rendererFlagsForTesting(impl_->renderer);
}

std::uint32_t SimpleGui::settingsRendererFlagsForTesting() const {
  return rendererFlagsForTesting(impl_->settings_renderer);
}

std::uint32_t SimpleGui::historyRendererFlagsForTesting() const {
  return rendererFlagsForTesting(impl_->history_renderer);
}
#endif

SimpleGuiEvents SimpleGui::pollEvents(bool accept_ptt, bool toggle_mode) {
  SimpleGuiEvents result;
#if defined(_WIN32) || defined(SVX_GUI_RECOVERY_TESTING)
  impl_->pumpAndConsumePower(result);
  if (impl_->pending_power_ptt_release) {
    result.ptt_actions.push_back(SimpleGuiPttAction::Release);
    impl_->pending_power_ptt_release = false;
  }
#endif
  bool effective_toggle_mode = toggle_mode;
  SDL_Event event{};
  while (SDL_PollEvent(&event) != 0) {
    result.visual_change = true;
    const Uint32 main_window_id = impl_->mainWindowId();
    const Uint32 settings_window_id = impl_->settingsWindowId();

    if (event.type == SDL_QUIT) {
      result.quit_requested = true;
      continue;
    }

    if (event.type == SDL_RENDER_DEVICE_RESET ||
        event.type == SDL_RENDER_TARGETS_RESET) {
      impl_->blockPttAndRelease(result);
      if (!impl_->recoverRenderers(event.type == SDL_RENDER_DEVICE_RESET)) {
        throw GuiRendererRecoveryError(std::string("GUI renderer recovery failed: ") +
                                       SDL_GetError());
      }
      continue;
    }

    if (event.type == SDL_APP_DIDENTERFOREGROUND) {
      impl_->blockPttAndRelease(result);
      if (!impl_->recoverRenderers(true)) {
        throw GuiRendererRecoveryError(std::string("GUI renderer recovery failed: ") +
                                       SDL_GetError());
      }
      continue;
    }

    if (event.type == SDL_WINDOWEVENT) {
      if (event.window.windowID == main_window_id &&
          event.window.event == SDL_WINDOWEVENT_CLOSE) {
        result.quit_requested = true;
      } else if (event.window.windowID == settings_window_id &&
                 event.window.event == SDL_WINDOWEVENT_CLOSE) {
        impl_->closeSettingsWindow(true);
      } else if (event.window.windowID == impl_->history_window_id &&
                 event.window.event == SDL_WINDOWEVENT_CLOSE) {
        impl_->closeHistoryWindow();
      } else if ((event.window.event == SDL_WINDOWEVENT_EXPOSED ||
                  event.window.event == SDL_WINDOWEVENT_RESTORED ||
                  event.window.event == SDL_WINDOWEVENT_RESIZED ||
                  event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED)) {
        if (event.window.event == SDL_WINDOWEVENT_RESTORED) {
          impl_->blockPttAndRelease(result);
          if (!impl_->recoverRenderers(true)) {
            throw GuiRendererRecoveryError(
                std::string("GUI renderer recovery failed: ") + SDL_GetError());
          }
        }
        if (event.window.windowID == settings_window_id) {
          impl_->settings_needs_redraw = true;
        }
      } else if (event.window.windowID == main_window_id &&
                 event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
        impl_->server_profile_menu_open = false;
        impl_->releaseAllInput(result);
      } else if (event.window.windowID == main_window_id &&
                 event.window.event == SDL_WINDOWEVENT_LEAVE) {
        impl_->audio_mouse_gesture.cancel();
      }
      continue;
    }

    if (event.type == SDL_KEYDOWN) {
      if (event.key.windowID == impl_->history_window_id && impl_->history_window_id != 0) {
        if (event.key.keysym.sym == SDLK_ESCAPE) impl_->closeHistoryWindow();
        else if (event.key.keysym.sym == SDLK_UP) impl_->history_scroll = std::max(0, impl_->history_scroll - 1);
        else if (event.key.keysym.sym == SDLK_DOWN) impl_->history_scroll = std::min(impl_->historyMaxScroll(), impl_->history_scroll + 1);
        else if (impl_->history_service && event.key.keysym.sym == SDLK_SPACE) {
          if (impl_->history_snapshot.playback == voice_history::PlaybackState::Playing)
            impl_->pauseHistory();
          else
            impl_->playHistoryControl();
        }
        continue;
      }
      if (event.key.windowID == settings_window_id && settings_window_id != 0) {
        if (impl_->capturing_ptt_key) {
          if (event.key.repeat == 0) {
            impl_->capturePttKey(event.key.keysym.sym, result);
          }
        } else if (event.key.keysym.sym == SDLK_ESCAPE) {
          if (impl_->settings_page == SettingsPage::Home) {
            impl_->closeSettingsWindow(true);
          } else if (impl_->settings_page == SettingsPage::Server) {
            impl_->cancelServerSettings();
          } else if (impl_->settings_page == SettingsPage::Audio &&
                     impl_->audio_shortcut_entry) {
            impl_->closeSettingsWindow(true);
          } else {
            impl_->showSettingsHome();
          }
        } else if (event.key.keysym.sym == SDLK_RETURN ||
                   event.key.keysym.sym == SDLK_KP_ENTER ||
                   event.key.keysym.sym == SDLK_SPACE) {
          impl_->activateSettingsFocus(result);
        } else if (event.key.keysym.sym == SDLK_TAB) {
          impl_->advanceSettingsFocus((event.key.keysym.mod & KMOD_SHIFT) != 0);
        } else if (event.key.keysym.sym == SDLK_DOWN) {
          impl_->advanceSettingsFocus(false);
        } else if (event.key.keysym.sym == SDLK_UP) {
          impl_->advanceSettingsFocus(true);
        } else if (event.key.keysym.sym == SDLK_LEFT) {
          if (impl_->settings_page == SettingsPage::General &&
              impl_->settings_focused_field == kSettingsGeneralLanguageFocus) {
            impl_->openLanguageMenu(result);
          } else if (impl_->settings_page == SettingsPage::General &&
                     impl_->settings_focused_field ==
                         kSettingsGeneralReconnectFocus) {
            impl_->setAutoReconnect(false, result);
          } else if (impl_->settings_page == SettingsPage::General &&
                     impl_->settings_focused_field == kSettingsGeneralRecordingFocus) {
            impl_->setHistoryRecordingEnabled(false, result);
          } else if (impl_->settings_page == SettingsPage::General &&
                     impl_->settings_focused_field == kSettingsGeneralHistoryLimitFocus) {
            impl_->adjustHistoryLimit(-10, result);
          } else if (impl_->settings_page == SettingsPage::Audio) {
            impl_->stepSettingsAudioSlider(impl_->settings_focused_field, -1,
                                           result);
          } else if (impl_->settings_page == SettingsPage::Server &&
                     impl_->settings_focused_field == kSettingsProfileSelectorFocus) {
            impl_->openSettingsProfileMenu();
          } else if (impl_->settings_page == SettingsPage::Ptt) {
            impl_->stepPttTimer(impl_->settings_focused_field, -1, result);
          }
        } else if (event.key.keysym.sym == SDLK_RIGHT) {
          if (impl_->settings_page == SettingsPage::General &&
              impl_->settings_focused_field == kSettingsGeneralLanguageFocus) {
            impl_->openLanguageMenu(result);
          } else if (impl_->settings_page == SettingsPage::General &&
                     impl_->settings_focused_field ==
                         kSettingsGeneralReconnectFocus) {
            impl_->setAutoReconnect(true, result);
          } else if (impl_->settings_page == SettingsPage::General &&
                     impl_->settings_focused_field == kSettingsGeneralRecordingFocus) {
            impl_->setHistoryRecordingEnabled(true, result);
          } else if (impl_->settings_page == SettingsPage::General &&
                     impl_->settings_focused_field == kSettingsGeneralHistoryLimitFocus) {
            impl_->adjustHistoryLimit(10, result);
          } else if (impl_->settings_page == SettingsPage::Audio) {
            impl_->stepSettingsAudioSlider(impl_->settings_focused_field, 1,
                                           result);
          } else if (impl_->settings_page == SettingsPage::Server &&
                     impl_->settings_focused_field == kSettingsProfileSelectorFocus) {
            impl_->openSettingsProfileMenu();
          } else if (impl_->settings_page == SettingsPage::Ptt) {
            impl_->stepPttTimer(impl_->settings_focused_field, 1, result);
          }
        } else if (event.key.keysym.sym == SDLK_BACKSPACE) {
          impl_->eraseLastCodepoint();
        }
        if (impl_->settings_renderer != nullptr) {
          impl_->settings_needs_redraw = true;
        }
      } else if (event.key.windowID == main_window_id) {
        if (impl_->server_profile_menu_open) {
          if (event.key.keysym.sym == SDLK_ESCAPE) {
            impl_->server_profile_menu_open = false;
          } else if (event.key.keysym.sym == SDLK_UP) {
            impl_->moveServerProfileMenuCursor(-1);
          } else if (event.key.keysym.sym == SDLK_DOWN) {
            impl_->moveServerProfileMenuCursor(1);
          } else if (event.key.keysym.sym == SDLK_RETURN ||
                     event.key.keysym.sym == SDLK_KP_ENTER ||
                     event.key.keysym.sym == SDLK_SPACE) {
            impl_->activateServerProfileMenu(result);
          }
        } else if (event.key.repeat == 0 &&
                   (event.key.keysym.sym == SDLK_ESCAPE ||
                    event.key.keysym.sym == SDLK_q)) {
          result.quit_requested = true;
        } else if (event.key.keysym.sym == impl_->ptt_key_code &&
                   event.key.repeat == 0 && !impl_->ptt_key_down) {
          impl_->ptt_key_down = true;
          if (effective_toggle_mode) {
            if (impl_->canTogglePtt(accept_ptt)) {
              result.ptt_actions.push_back(SimpleGuiPttAction::Toggle);
            }
          } else {
            impl_->beginHold(impl_->key_holds_ptt, result, accept_ptt);
          }
        }
      }
      continue;
    }

    if (event.type == SDL_KEYUP &&
        event.key.keysym.sym == impl_->ptt_key_code && impl_->ptt_key_down) {
      impl_->ptt_key_down = false;
      impl_->endHold(impl_->key_holds_ptt, result);
      impl_->refreshPttInhibit();
      continue;
    }

    if (event.type == SDL_TEXTINPUT && settings_window_id != 0 &&
        event.text.windowID == settings_window_id) {
      impl_->appendText(event.text.text);
      impl_->settings_needs_redraw = true;
      continue;
    }

    if (event.type == SDL_MOUSEBUTTONDOWN &&
        event.button.button == SDL_BUTTON_LEFT) {
      if (event.button.windowID == main_window_id &&
          !impl_->main_mouse_button_down) {
        const LogicalPoint point = windowToLogical(impl_->renderer, event.button.x,
                                                   event.button.y);
        impl_->main_mouse_button_down = true;
        if (pointInRect(point.x, point.y, kAudioSettingsButton)) {
          impl_->audio_mouse_gesture.begin(AudioHeaderGesture::Clock::now());
        } else {
          impl_->handleMainPoint(point, accept_ptt, effective_toggle_mode, result);
        }
      } else if (event.button.windowID == impl_->history_window_id && impl_->history_renderer != nullptr) {
        const LogicalPoint point = windowToLogical(impl_->history_renderer, event.button.x, event.button.y);
        if (impl_->history_service) {
          const auto& history_rows = impl_->historyRows();
          if (point.x >= kHistoryScrollTrackX - 4 &&
              point.y >= kHistoryScrollTrackY &&
              point.y < kHistoryScrollTrackY + kHistoryScrollTrackHeight &&
              static_cast<int>(history_rows.size()) > kHistoryVisibleRows) {
            const auto geometry = historyScrollbarGeometry(
                kHistoryScrollTrackY, kHistoryScrollTrackHeight,
                static_cast<int>(history_rows.size()), kHistoryVisibleRows,
                impl_->history_scroll);
            impl_->history_scrollbar_dragging = true;
            if (point.y >= geometry.thumb_y &&
                point.y < geometry.thumb_y + geometry.thumb_height) {
              impl_->history_scrollbar_drag_offset = point.y - geometry.thumb_y;
            } else {
              impl_->history_scrollbar_drag_offset = geometry.thumb_height / 2;
              const int thumb_top = std::clamp(
                  static_cast<int>(point.y) - impl_->history_scrollbar_drag_offset,
                  geometry.track_y,
                  geometry.track_y + geometry.track_height - geometry.thumb_height);
              impl_->history_scroll = historyScrollbarScrollFromThumb(
                  thumb_top, geometry.track_y, geometry.track_height,
                  geometry.thumb_height, static_cast<int>(history_rows.size()),
                  kHistoryVisibleRows);
            }
          } else if (point.y >= 46 && point.y < 80) {
            if (point.x >= 20 && point.x < 90) {
              impl_->playHistoryControl();
            } else if (point.x >= 96 && point.x < 166) {
              impl_->history_selection_changed_since_pause = false;
              impl_->invokeHistory([](voice_history::Service& service) { service.stop(); });
            } else if (point.x >= 172 && point.x < 408 &&
                       (static_cast<int>(point.x) - 172) % 60 < 56) {
              const int selected = static_cast<int>((point.x - 172) / 60);
              static constexpr std::array<int, 4> speed_percent{{75, 100, 150, 200}};
              result.history_playback_speed_changed = true;
              result.history_playback_speed_percent = speed_percent[static_cast<std::size_t>(selected)];
              impl_->invokeHistory([&](voice_history::Service& service) {
                service.setSpeed(speed_percent[static_cast<std::size_t>(selected)] / 100.0);
              });
            } else if (point.x >= 414 && point.x < 490) {
              impl_->collapseAllHistoryDays();
            } else if (point.x >= 496 && point.x < 556) {
              impl_->playTodayHistoryEntry();
            } else if (point.x >= 562 && point.x < 604) {
              impl_->playLatestHistoryEntry();
            }
          } else if (point.y >= 92 && point.y < 476) {
            const int row = static_cast<int>((point.y - 92) / 48);
            const int index = impl_->history_scroll + row;
            const auto& rows = impl_->historyRows();
            if (row >= 0 && index >= 0 && index < static_cast<int>(rows.size())) {
              const auto& item = rows[static_cast<std::size_t>(index)];
              if (item.day_header) {
                if (impl_->collapsed_history_days.count(item.day))
                  impl_->collapsed_history_days.erase(item.day);
                else
                  impl_->collapsed_history_days.insert(item.day);
                impl_->history_rows_dirty = true;
                impl_->history_scroll = std::min(impl_->history_scroll, impl_->historyMaxScroll());
              } else {
                const std::string id = impl_->history_snapshot.entries[static_cast<std::size_t>(item.entry_index)].id;
                impl_->history_selection_changed_since_pause =
                    (impl_->history_snapshot.playback == voice_history::PlaybackState::Playing ||
                     impl_->history_snapshot.playback == voice_history::PlaybackState::Paused) &&
                    id != impl_->history_snapshot.current_id;
                impl_->history_selected_id = id;
                if (event.button.clicks >= 2) {
                  impl_->history_selection_changed_since_pause = false;
                  impl_->playHistoryEntry(id);
                }
              }
            }
          }
        }
      } else if (event.button.windowID == settings_window_id &&
                 settings_window_id != 0) {
        const LogicalPoint point = windowToLogical(
            impl_->settings_renderer, event.button.x, event.button.y);

        impl_->handleSettingsPoint(point, result, true);
        impl_->settings_needs_redraw = true;
      }
      continue;
    }

    if (event.type == SDL_MOUSEWHEEL && event.wheel.windowID == impl_->history_window_id) {
      impl_->history_scroll = std::clamp(impl_->history_scroll - event.wheel.y, 0,
          impl_->historyMaxScroll());
      continue;
    }

    if (event.type == SDL_MOUSEMOTION) {
      if (event.motion.windowID == main_window_id &&
          impl_->audio_mouse_gesture.active()) {
        const LogicalPoint point = windowToLogical(impl_->renderer,
                                                    event.motion.x,
                                                    event.motion.y);
        impl_->applyAudioHeaderGesture(
            impl_->audio_mouse_gesture.update(
                pointInRect(point.x, point.y, kAudioSettingsButton),
                AudioHeaderGesture::Clock::now()), result);
      }
      if (event.motion.windowID == impl_->history_window_id &&
          impl_->history_scrollbar_dragging && impl_->history_renderer != nullptr) {
        const LogicalPoint point = windowToLogical(impl_->history_renderer,
                                                    event.motion.x, event.motion.y);
        const auto& history_rows = impl_->historyRows();
        const auto geometry = historyScrollbarGeometry(
            kHistoryScrollTrackY, kHistoryScrollTrackHeight,
            static_cast<int>(history_rows.size()), kHistoryVisibleRows,
            impl_->history_scroll);
        const int thumb_top = std::clamp(
            static_cast<int>(point.y) - impl_->history_scrollbar_drag_offset,
            geometry.track_y,
            geometry.track_y + geometry.track_height - geometry.thumb_height);
        impl_->history_scroll = historyScrollbarScrollFromThumb(
            thumb_top, geometry.track_y, geometry.track_height,
            geometry.thumb_height, static_cast<int>(history_rows.size()),
            kHistoryVisibleRows);
      } else if (event.motion.windowID == settings_window_id &&
                 (event.motion.state & SDL_BUTTON_LMASK) != 0 &&
                 (impl_->settings_audio_slider >= 0 ||
                  impl_->settings_ptt_timer_slider >= 0)) {
        const LogicalPoint point = windowToLogical(
            impl_->settings_renderer, event.motion.x, event.motion.y);
        if (impl_->settings_audio_slider >= 0) {
          impl_->changeSettingsAudioSlider(impl_->settings_audio_slider,
                                           point.x, result);
        } else {
          impl_->changePttTimerSlider(impl_->settings_ptt_timer_slider,
                                      point.x, result);
        }
        impl_->settings_needs_redraw = true;
      }
      continue;
    }

    if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
      impl_->history_scrollbar_dragging = false;
      impl_->ptt_mouse_button_down = false;
      impl_->endHold(impl_->mouse_holds_ptt, result);
      impl_->refreshPttInhibit();
      if (impl_->audio_mouse_gesture.active()) {
        bool inside = false;
        if (event.button.windowID == main_window_id) {
          const LogicalPoint point = windowToLogical(impl_->renderer,
                                                      event.button.x,
                                                      event.button.y);
          inside = pointInRect(point.x, point.y, kAudioSettingsButton);
        }
        impl_->applyAudioHeaderGesture(
            impl_->audio_mouse_gesture.release(
                inside, AudioHeaderGesture::Clock::now()), result);
      }
      if (impl_->main_mouse_button_down) {
        impl_->main_mouse_button_down = false;
      }
      impl_->settings_audio_slider = -1;
      impl_->settings_ptt_timer_slider = -1;
      if (impl_->settings_close_after_mouse_up) {
        impl_->closeSettingsWindow(true);
      }
      continue;
    }

    if (event.type == SDL_FINGERDOWN) {
      if (event.tfinger.windowID == main_window_id && !impl_->main_touch_active) {
        int window_width = 0;
        int window_height = 0;
        SDL_GetWindowSize(impl_->window, &window_width, &window_height);
        const LogicalPoint point = windowToLogical(
            impl_->renderer,
            static_cast<int>(event.tfinger.x * window_width),
            static_cast<int>(event.tfinger.y * window_height));
        if (pointInRect(point.x, point.y, kAudioSettingsButton)) {
          impl_->main_touch_active = true;
          impl_->main_touch_finger = event.tfinger.fingerId;
          impl_->audio_touch_gesture.begin(AudioHeaderGesture::Clock::now());
        } else {
          impl_->handleMainTouchPoint(point, event.tfinger.fingerId, accept_ptt,
                                      effective_toggle_mode, result);
        }
      } else if (event.tfinger.windowID == settings_window_id &&
                 settings_window_id != 0) {
        int window_width = 0;
        int window_height = 0;
        SDL_GetWindowSize(impl_->settings_window, &window_width, &window_height);
        const LogicalPoint point = windowToLogical(
            impl_->settings_renderer,
            static_cast<int>(event.tfinger.x * window_width),
            static_cast<int>(event.tfinger.y * window_height));
        if (!impl_->settings_touch_active) {
          impl_->settings_audio_slider = -1;
          impl_->settings_ptt_timer_slider = -1;
          impl_->handleSettingsPoint(point, result);
          if (impl_->settings_audio_slider >= 0 ||
              impl_->settings_ptt_timer_slider >= 0) {
            impl_->settings_touch_active = true;
            impl_->settings_touch_finger = event.tfinger.fingerId;
            impl_->settings_touch_audio_slider = impl_->settings_audio_slider;
            impl_->settings_touch_ptt_timer_slider =
                impl_->settings_ptt_timer_slider;
          }
          impl_->settings_needs_redraw = true;
        }
      }
      continue;
    }


    if (event.type == SDL_FINGERMOTION && impl_->settings_touch_active &&
        (impl_->settings_touch_audio_slider >= 0 ||
         impl_->settings_touch_ptt_timer_slider >= 0) &&
        event.tfinger.windowID == settings_window_id &&
        event.tfinger.fingerId == impl_->settings_touch_finger) {
      int window_width = 0;
      int window_height = 0;
      SDL_GetWindowSize(impl_->settings_window, &window_width, &window_height);
      const LogicalPoint point = windowToLogical(
          impl_->settings_renderer,
          static_cast<int>(event.tfinger.x * window_width),
          static_cast<int>(event.tfinger.y * window_height));
      if (impl_->settings_touch_audio_slider >= 0) {
        impl_->changeSettingsAudioSlider(impl_->settings_touch_audio_slider,
                                         point.x, result);
      } else if (impl_->settings_touch_ptt_timer_slider >= 0) {
        impl_->changePttTimerSlider(impl_->settings_touch_ptt_timer_slider,
                                    point.x, result);
      }
      impl_->settings_needs_redraw = true;
      continue;
    }

    if (event.type == SDL_FINGERMOTION && impl_->audio_touch_gesture.active() &&
        event.tfinger.windowID == main_window_id &&
        event.tfinger.fingerId == impl_->main_touch_finger) {
      int window_width = 0;
      int window_height = 0;
      SDL_GetWindowSize(impl_->window, &window_width, &window_height);
      const LogicalPoint point = windowToLogical(
          impl_->renderer, static_cast<int>(event.tfinger.x * window_width),
          static_cast<int>(event.tfinger.y * window_height));
      impl_->applyAudioHeaderGesture(
          impl_->audio_touch_gesture.update(
              pointInRect(point.x, point.y, kAudioSettingsButton),
              AudioHeaderGesture::Clock::now()), result);
      continue;
    }

    if (event.type == SDL_FINGERUP) {
      if (impl_->ptt_touch_active &&
          event.tfinger.fingerId == impl_->ptt_touch_finger) {
        impl_->ptt_touch_active = false;
        impl_->ptt_touch_finger = -1;
        impl_->refreshPttInhibit();
      }
      if (impl_->main_touch_active &&
          event.tfinger.fingerId == impl_->main_touch_finger) {
        if (impl_->audio_touch_gesture.active()) {
          int window_width = 0;
          int window_height = 0;
          SDL_GetWindowSize(impl_->window, &window_width, &window_height);
          const LogicalPoint point = windowToLogical(
              impl_->renderer,
              static_cast<int>(event.tfinger.x * window_width),
              static_cast<int>(event.tfinger.y * window_height));
          impl_->applyAudioHeaderGesture(
              impl_->audio_touch_gesture.release(
                  pointInRect(point.x, point.y, kAudioSettingsButton),
                  AudioHeaderGesture::Clock::now()), result);
        }
        impl_->main_touch_active = false;
        impl_->main_touch_finger = -1;

        impl_->endHold(impl_->touch_holds_ptt, result);
      }
      if (impl_->settings_touch_active &&
          event.tfinger.fingerId == impl_->settings_touch_finger) {
        impl_->settings_touch_active = false;
        impl_->settings_touch_finger = -1;
        impl_->settings_touch_audio_slider = -1;
        impl_->settings_touch_ptt_timer_slider = -1;
        impl_->settings_audio_slider = -1;
        impl_->settings_ptt_timer_slider = -1;
      }
    }
  }

  const auto gesture_now = AudioHeaderGesture::Clock::now();
  impl_->applyAudioHeaderGesture(
      impl_->audio_mouse_gesture.update(true, gesture_now), result);
  impl_->applyAudioHeaderGesture(
      impl_->audio_touch_gesture.update(true, gesture_now), result);
  impl_->drawSettings();
  return result;
}

void SimpleGui::setHistoryService(voice_history::Service* service) {
  impl_->history_service = service;
}

void SimpleGui::render(const SimpleGuiState& state) {
  impl_->last_playback_muted = state.playback_muted;
  impl_->app_version = state.app_version.empty() ? "development" : state.app_version;
  impl_->app_build_number = state.app_build_number.empty()
                                ? "development"
                                : state.app_build_number;
#if defined(_WIN32) || defined(SVX_GUI_RECOVERY_TESTING)
  SimpleGuiEvents power_events;
  impl_->pumpAndConsumePower(power_events);
#endif
  if (impl_->history_service != nullptr &&
      std::chrono::steady_clock::now() >= impl_->next_history_snapshot) {
    try {
      const auto previous_revision = impl_->history_snapshot.revision;
      const std::string previous_current_id = impl_->history_snapshot.current_id;
      impl_->history_snapshot = impl_->history_service->snapshot();
      const bool history_data_changed =
          previous_revision != impl_->history_snapshot.revision;
      if (history_data_changed) {
        impl_->settings_needs_redraw = true;
        impl_->history_rows_dirty = true;
      }
      if (history_data_changed || !impl_->history_groups_initialized)
        impl_->updateHistoryDays();
      if (impl_->history_snapshot.current_id != previous_current_id &&
          !impl_->history_snapshot.current_id.empty()) {
        if (!impl_->history_selection_changed_since_pause &&
            impl_->history_selected_id == previous_current_id)
          impl_->history_selected_id = impl_->history_snapshot.current_id;
        const auto current = std::find_if(
            impl_->history_snapshot.entries.begin(),
            impl_->history_snapshot.entries.end(),
            [&](const voice_history::Entry& entry) {
              return entry.id == impl_->history_snapshot.current_id;
            });
        if (current != impl_->history_snapshot.entries.end()) {
          const std::string day = Impl::historyDay(*current);
          if (day != impl_->history_auto_open_day) {
            if (impl_->collapsed_history_days.erase(day) != 0)
              impl_->history_rows_dirty = true;
            impl_->history_auto_open_day = day;
          }
          const auto& rows = impl_->historyRows();
          const auto current_row = std::find_if(rows.begin(), rows.end(), [&](const Impl::HistoryRow& row) {
            return !row.day_header && impl_->history_snapshot.entries[static_cast<std::size_t>(row.entry_index)].id == current->id;
          });
          if (current_row != rows.end()) {
            const int row_index = static_cast<int>(std::distance(rows.begin(), current_row));
            if (row_index < impl_->history_scroll) impl_->history_scroll = row_index;
            else if (row_index >= impl_->history_scroll + 8) impl_->history_scroll = row_index - 7;
            impl_->history_scroll = std::clamp(impl_->history_scroll, 0, impl_->historyMaxScroll());
          }
        }
      }
    } catch (...) { impl_->history_snapshot.error = impl_->text("history.error"); }
    impl_->next_history_snapshot = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
  }
  impl_->drawMain(state);
  impl_->drawHistoryWindow();
}
