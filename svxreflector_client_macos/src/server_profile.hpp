#pragma once

#include <string>

namespace client_settings {

struct ServerProfile {
  std::string name;
  std::string server;
  std::string port;
  std::string username;
  std::string password;
};

}  // namespace client_settings
