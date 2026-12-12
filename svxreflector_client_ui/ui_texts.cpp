#include "ui_texts.hpp"

#include "ui_texts_generated.hpp"

namespace svxreflector_client_ui {

std::string_view normalizeLanguageCode(std::string_view code) noexcept {
  return code == "fi" ? std::string_view("fi") : std::string_view("en");
}

const char* text(std::string_view language_code,
                 std::string_view key) noexcept {
  const bool finnish = normalizeLanguageCode(language_code) == "fi";
  for (const generated::TextEntry& entry : generated::kTexts) {
    if (entry.key == key) {
      return (finnish ? entry.fi : entry.en).data();
    }
  }
  return nullptr;
}

bool contains(std::string_view key) noexcept {
  for (const generated::TextEntry& entry : generated::kTexts) {
    if (entry.key == key) {
      return true;
    }
  }
  return false;
}

}  // namespace svxreflector_client_ui
