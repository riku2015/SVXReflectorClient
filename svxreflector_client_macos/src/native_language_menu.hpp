#pragma once

#include <SDL.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

std::optional<std::size_t> showNativeLanguageMenu(
    SDL_Window* window, const SDL_Rect& anchor,
    const std::vector<std::string>& labels, std::size_t selected_index);

bool activateNativeWindowIfAppActive(SDL_Window* window);
void restoreAndTrackMainWindowPosition(SDL_Window* window);
void positionSettingsWindowNearMain(SDL_Window* settings_window,
                                    SDL_Window* main_window);
