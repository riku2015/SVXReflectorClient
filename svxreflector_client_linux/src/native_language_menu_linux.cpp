#include "native_language_menu.hpp"

#include "linux_port_policy.hpp"

#include <SDL_syswm.h>
#include <gtk/gtk.h>
#if defined(GDK_WINDOWING_X11)
#include <gdk/gdkx.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {

struct MenuState {
  std::optional<std::size_t> choice;
  bool ready = false;
  bool done = false;
};

void onMenuItemActivated(GtkWidget* item, gpointer context) {
  auto* state = static_cast<MenuState*>(context);
  if (state == nullptr || !state->ready || state->done) {
    return;
  }
  state->choice = static_cast<std::size_t>(
      GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(item), "svx-index")));
  state->done = true;
}

void onMenuDeactivated(GtkMenu*, gpointer context) {
  auto* state = static_cast<MenuState*>(context);
  if (state != nullptr) {
    state->done = true;
  }
}

Uint32 tracked_main_window = 0;

void persistMainWindowPosition(Uint32 window_id, int x, int y) {
  if (window_id != tracked_main_window) {
    return;
  }
  const std::filesystem::path path = svx::linux_port::nativeWindowGeometryPath();
  if (path.empty()) {
    return;
  }
  std::error_code error;
  std::filesystem::create_directories(path.parent_path(), error);
  if (error) {
    return;
  }
  const std::filesystem::path temporary = path.string() + ".tmp";
  {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) {
      return;
    }
    output << x << ' ' << y << '\n';
    output.flush();
    if (!output) {
      return;
    }
  }
  if (std::rename(temporary.c_str(), path.c_str()) != 0) {
    std::filesystem::remove(temporary, error);
  }
}

int SDLCALL onWindowMoved(void*, SDL_Event* event) {
  if (event != nullptr && event->type == SDL_WINDOWEVENT &&
      event->window.event == SDL_WINDOWEVENT_MOVED) {
    persistMainWindowPosition(event->window.windowID, event->window.data1,
                              event->window.data2);
  }
  return 1;
}

svx::linux_port::Bounds usableBounds(int display_index) {
  SDL_Rect rect{};
  if (SDL_GetDisplayUsableBounds(display_index, &rect) != 0) {
    return {};
  }
  return {rect.x, rect.y, rect.w, rect.h};
}

}  // namespace

std::optional<std::size_t> showNativeLanguageMenu(
    SDL_Window* window, const SDL_Rect& anchor,
    const std::vector<std::string>& labels, std::size_t selected_index) {
  if (labels.empty()) {
    return std::nullopt;
  }
  static bool gtk_ready = false;
  if (!gtk_ready) {
    if (gtk_init_check(nullptr, nullptr) == FALSE) {
      return std::nullopt;
    }
    gtk_ready = true;
  }

  MenuState state;
  GtkWidget* menu = gtk_menu_new();
  GtkWidget* first =
      gtk_radio_menu_item_new_with_label(nullptr, labels.front().c_str());
  GSList* group = gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(first));
  std::vector<GtkWidget*> items;
  items.reserve(labels.size());
  for (std::size_t i = 0; i < labels.size(); ++i) {
    GtkWidget* item = i == 0 ? first : gtk_radio_menu_item_new_with_label(
                                    group, labels[i].c_str());
    g_object_set_data(G_OBJECT(item), "svx-index",
                      GUINT_TO_POINTER(static_cast<guint>(i)));
    g_signal_connect(item, "activate", G_CALLBACK(onMenuItemActivated), &state);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    items.push_back(item);
  }
  if (selected_index < labels.size()) {
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(items[selected_index]), TRUE);
  }
  state.ready = true;
  g_signal_connect(menu, "deactivate", G_CALLBACK(onMenuDeactivated), &state);
  gtk_widget_show_all(menu);

  GdkWindow* parent = nullptr;
  bool owns_parent = false;
  bool relative_to_window = false;
  SDL_SysWMinfo wm{};
  SDL_VERSION(&wm.version);
  if (window != nullptr && SDL_GetWindowWMInfo(window, &wm) == SDL_TRUE) {
#if defined(GDK_WINDOWING_X11)
    if (wm.subsystem == SDL_SYSWM_X11 && wm.info.x11.display != nullptr &&
        wm.info.x11.window != 0) {
      GdkDisplay* display = gdk_display_get_default();
      // SDL may run through XWayland while GTK uses its Wayland backend;
      // creating an X11 foreign window on a non-X11 GDK display is invalid.
      if (display != nullptr && GDK_IS_X11_DISPLAY(display)) {
        parent = gdk_x11_window_foreign_new_for_display(
            display, wm.info.x11.window);
        owns_parent = parent != nullptr;
        relative_to_window = owns_parent;
      }
    }
#endif
  }

  // The anchor is expressed in the renderer's logical canvas, not in window
  // device pixels. Map it through the same letterboxed logical-size transform
  // SDL uses before handing coordinates to GTK; otherwise a resized or HiDPI
  // window opens the popup at the wrong place.
  GdkRectangle rectangle{};
  rectangle.x = anchor.x;
  rectangle.y = anchor.y + anchor.h;
  rectangle.width = std::max(0, anchor.w);
  rectangle.height = std::max(0, anchor.h);
  SDL_Renderer* renderer = window != nullptr ? SDL_GetRenderer(window) : nullptr;
  if (renderer != nullptr) {
    int window_width = 0;
    int window_height = 0;
    int logical_width = 0;
    int logical_height = 0;
    if (relative_to_window && parent != nullptr) {
      // Use the GTK window's own (application-pixel) size so that GDK scale
      // factors are honoured without a second conversion.
      window_width = gdk_window_get_width(parent);
      window_height = gdk_window_get_height(parent);
    } else {
      SDL_GetWindowSize(window, &window_width, &window_height);
    }
    SDL_RenderGetLogicalSize(renderer, &logical_width, &logical_height);
    if (logical_width <= 0 || logical_height <= 0) {
      logical_width = window_width;
      logical_height = window_height;
    }
    if (window_width > 0 && window_height > 0 && logical_width > 0 &&
        logical_height > 0) {
      const double scale =
          std::min(static_cast<double>(window_width) / logical_width,
                   static_cast<double>(window_height) / logical_height);
      const double padding_x =
          (window_width - logical_width * scale) / 2.0;
      const double padding_y =
          (window_height - logical_height * scale) / 2.0;
      rectangle.x = static_cast<int>(
          std::lround(padding_x + anchor.x * scale));
      rectangle.y = static_cast<int>(
          std::lround(padding_y + (anchor.y + anchor.h) * scale));
      rectangle.width = static_cast<int>(std::lround(anchor.w * scale));
      rectangle.height = static_cast<int>(std::lround(anchor.h * scale));
    }
  }
  if (!relative_to_window) {
    int window_x = 0;
    int window_y = 0;
    if (window != nullptr) {
      SDL_GetWindowPosition(window, &window_x, &window_y);
    }
    rectangle.x += window_x;
    rectangle.y += window_y;
  }

  if (parent != nullptr) {
    gtk_menu_popup_at_rect(GTK_MENU(menu), parent, &rectangle,
                           GDK_GRAVITY_SOUTH_WEST, GDK_GRAVITY_NORTH_WEST,
                           nullptr);
  } else {
    // Wayland and other non-X11 backends do not expose a global window
    // coordinate space. A pointer-anchored popup keeps the menu usable there.
    gtk_menu_popup_at_pointer(GTK_MENU(menu), nullptr);
  }
  if (owns_parent) {
    g_object_unref(parent);
  }

  // A native menu is modal for this window; never block the GUI forever if
  // the compositor does not deliver a deactivate signal.
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
  while (!state.done && std::chrono::steady_clock::now() < deadline) {
    if (gtk_main_iteration_do(FALSE) == FALSE) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  }
  gtk_widget_destroy(menu);
  while (gtk_events_pending()) {
    gtk_main_iteration();
  }
  return state.done ? state.choice : std::nullopt;
}

bool activateNativeWindowIfAppActive(SDL_Window* window) {
  if (window == nullptr) {
    return false;
  }
  // Match the macOS/Windows reference: activate the target only while this
  // application is active. Any focused window belongs to this process, so
  // keyboard focus means the app is active even when another of our windows
  // currently holds the focus.
  return SDL_GetKeyboardFocus() != nullptr;
}

void restoreAndTrackMainWindowPosition(SDL_Window* window) {
  if (window == nullptr) {
    return;
  }
  tracked_main_window = SDL_GetWindowID(window);
  const std::filesystem::path path = svx::linux_port::nativeWindowGeometryPath();
  int saved_x = 0;
  int saved_y = 0;
  std::ifstream input(path);
  if (input >> saved_x >> saved_y) {
    const int display_count = SDL_GetNumVideoDisplays();
    for (int index = 0; index < display_count; ++index) {
      if (svx::linux_port::pointInBounds(
              saved_x, saved_y, usableBounds(index))) {
        SDL_SetWindowPosition(window, saved_x, saved_y);
        break;
      }
    }
  }
  static bool watch_installed = false;
  if (!watch_installed) {
    SDL_AddEventWatch(onWindowMoved, nullptr);
    watch_installed = true;
  }
}

void positionSettingsWindowNearMain(SDL_Window* settings_window,
                                    SDL_Window* main_window) {
  if (settings_window == nullptr || main_window == nullptr) {
    return;
  }
  int main_x = 0;
  int main_y = 0;
  int main_width = 0;
  int main_height = 0;
  int settings_width = 0;
  int settings_height = 0;
  SDL_GetWindowPosition(main_window, &main_x, &main_y);
  SDL_GetWindowSize(main_window, &main_width, &main_height);
  SDL_GetWindowSize(settings_window, &settings_width, &settings_height);

  const int display_count = SDL_GetNumVideoDisplays();
  svx::linux_port::Bounds display;
  const int center_x = main_x + main_width / 2;
  const int center_y = main_y + main_height / 2;
  for (int index = 0; index < display_count; ++index) {
    const svx::linux_port::Bounds candidate = usableBounds(index);
    if (svx::linux_port::pointInBounds(center_x, center_y, candidate)) {
      display = candidate;
      break;
    }
  }
  if (display.width <= 0 || display.height <= 0) {
    display = usableBounds(0);
  }
  const svx::linux_port::Point position = svx::linux_port::settingsPosition(
      {main_x, main_y}, {main_width, main_height},
      {settings_width, settings_height}, display);
  SDL_SetWindowPosition(settings_window, position.x, position.y);
}
