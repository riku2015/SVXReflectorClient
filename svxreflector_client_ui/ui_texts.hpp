#pragma once

#include <string_view>

namespace svxreflector_client_ui {

std::string_view normalizeLanguageCode(std::string_view code) noexcept;
const char* text(std::string_view language_code,
                 std::string_view key) noexcept;
bool contains(std::string_view key) noexcept;

}  // namespace svxreflector_client_ui
