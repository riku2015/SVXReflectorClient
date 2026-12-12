#include "linux_port_policy.hpp"

#include <filesystem>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const char* message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

}  // namespace

int main() {
  const std::filesystem::path config = "/tmp/svx-config";
  require(svx::linux_port::configHome("/tmp/svx-config", "/home/user") == config,
          "an absolute XDG_CONFIG_HOME must be used as-is");
  require(svx::linux_port::configHome("relative/path", "/home/user") ==
              std::filesystem::path("/home/user/.config"),
          "a relative XDG_CONFIG_HOME must be ignored");
  require(svx::linux_port::configHome(nullptr, "").empty(),
          "a missing config root must stay empty");

  require(svx::linux_port::windowGeometryPath("/tmp/svx-config", "/home/user") ==
              config / "svxreflector-client" / "window-geometry",
          "window position file must live below the config root");
  require(svx::linux_port::windowGeometryPath(nullptr, "").empty(),
          "window position must not be persisted without a config root");

  const svx::linux_port::Bounds negative_origin{-200, -100, 1000, 900};
  require(svx::linux_port::pointInBounds(-20, -10, negative_origin),
          "a saved titlebar on a secondary monitor is visible");
  require(!svx::linux_port::pointInBounds(-1200, 0, negative_origin),
          "an off-screen saved titlebar must not be restored");
  require(!svx::linux_port::pointInBounds(0, 0, {0, 0, 0, 0}),
          "an empty monitor cannot contain a titlebar");

  const svx::linux_port::Bounds display{0, 0, 1024, 768};
  auto near = svx::linux_port::settingsPosition(
      {100, 100}, {200, 100}, {100, 50}, display);
  require(near.x == 312 && near.y == 100,
          "settings should open beside the main window");
  auto right_edge = svx::linux_port::settingsPosition(
      {900, 10}, {200, 100}, {100, 50}, display);
  require(right_edge.x == 924 && right_edge.y == 10,
          "settings must stay inside the usable display");
  auto bottom_edge = svx::linux_port::settingsPosition(
      {0, 740}, {200, 100}, {100, 50}, display);
  require(bottom_edge.y == 718,
          "settings must not open below the usable display");

  return 0;
}
