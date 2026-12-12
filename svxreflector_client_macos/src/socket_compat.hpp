#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <conio.h>
#include <io.h>
#include <climits>
#include <stdexcept>

#ifndef POLLIN
#define POLLIN (POLLRDNORM | POLLRDBAND)
#endif
#ifndef POLLOUT
#define POLLOUT POLLWRNORM
#endif
#else
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace socket_compat {

#ifdef _WIN32
using Handle = SOCKET;
using Length = int;
using IoResult = std::ptrdiff_t;
using PollDescriptor = WSAPOLLFD;
using PollCount = ULONG;
inline constexpr Handle kInvalidSocket = INVALID_SOCKET;

class Runtime final {
 public:
  Runtime() {
    WSADATA data{};
    const int result = WSAStartup(MAKEWORD(2, 2), &data);
    if (result != 0) {
      throw std::runtime_error("WSAStartup failed with error " +
                               std::to_string(result));
    }
    initialized_ = true;
  }

  ~Runtime() {
    if (initialized_) {
      WSACleanup();
    }
  }

  Runtime(const Runtime&) = delete;
  Runtime& operator=(const Runtime&) = delete;

 private:
  bool initialized_ = false;
};
#else
using Handle = int;
using Length = socklen_t;
using IoResult = ssize_t;
using PollDescriptor = pollfd;
using PollCount = nfds_t;
inline constexpr Handle kInvalidSocket = -1;

class Runtime final {
 public:
  Runtime() = default;
};
#endif

inline int lastErrorCode() noexcept {
#ifdef _WIN32
  return WSAGetLastError();
#else
  return errno;
#endif
}

inline std::string errorMessage(int code) {
#ifdef _WIN32
  char* message_buffer = nullptr;
  const DWORD length = FormatMessageA(
      FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
          FORMAT_MESSAGE_IGNORE_INSERTS,
      nullptr, static_cast<DWORD>(code), 0,
      reinterpret_cast<LPSTR>(&message_buffer), 0, nullptr);
  std::string message = length != 0 && message_buffer != nullptr
                            ? std::string(message_buffer, length)
                            : "Windows socket error " + std::to_string(code);
  if (message_buffer != nullptr) {
    LocalFree(message_buffer);
  }
  while (!message.empty() &&
         (message.back() == '\r' || message.back() == '\n' ||
          message.back() == ' ')) {
    message.pop_back();
  }
  return message;
#else
  return std::strerror(code);
#endif
}

inline std::string lastErrorMessage() {
  return errorMessage(lastErrorCode());
}

inline std::string addressResolutionError(int code) {
#ifdef _WIN32
  return "Windows getaddrinfo error " + std::to_string(code);
#else
  return gai_strerror(code);
#endif
}

inline int parseNumericAddress(int family, const char* text, void* address) {
#ifdef _WIN32
  return InetPtonA(family, text, address);
#else
  return inet_pton(family, text, address);
#endif
}

inline int close(Handle handle) noexcept {
#ifdef _WIN32
  return closesocket(handle);
#else
  return ::close(handle);
#endif
}

inline IoResult send(Handle handle, const void* data, size_t size,
                     int flags = 0) noexcept {
#ifdef _WIN32
  if (size > static_cast<size_t>(INT_MAX)) {
    WSASetLastError(WSAEMSGSIZE);
    return SOCKET_ERROR;
  }
  return static_cast<IoResult>(::send(
      handle, static_cast<const char*>(data), static_cast<int>(size), flags));
#else
  return ::send(handle, data, size, flags);
#endif
}

inline IoResult receive(Handle handle, void* data, size_t size,
                        int flags = 0) noexcept {
#ifdef _WIN32
  if (size > static_cast<size_t>(INT_MAX)) {
    WSASetLastError(WSAEMSGSIZE);
    return SOCKET_ERROR;
  }
  return static_cast<IoResult>(
      ::recv(handle, static_cast<char*>(data), static_cast<int>(size), flags));
#else
  return ::recv(handle, data, size, flags);
#endif
}

inline bool isInterrupted(int code) noexcept {
#ifdef _WIN32
  return code == WSAEINTR;
#else
  return code == EINTR;
#endif
}

inline bool isWouldBlock(int code) noexcept {
#ifdef _WIN32
  return code == WSAEWOULDBLOCK;
#else
  return code == EAGAIN || code == EWOULDBLOCK;
#endif
}

inline int poll(PollDescriptor* descriptors, PollCount count, int timeout_ms) {
#ifdef _WIN32
  return WSAPoll(descriptors, count, timeout_ms);
#else
  return ::poll(descriptors, count, timeout_ms);
#endif
}

inline bool setNonBlocking(Handle handle, std::string& error) {
#ifdef _WIN32
  u_long enabled = 1;
  if (ioctlsocket(handle, FIONBIO, &enabled) == SOCKET_ERROR) {
    error = lastErrorMessage();
    return false;
  }
#else
  const int flags = fcntl(handle, F_GETFL, 0);
  if (flags < 0 || fcntl(handle, F_SETFL, flags | O_NONBLOCK) < 0) {
    error = lastErrorMessage();
    return false;
  }
#endif
  return true;
}

inline void setTimeout(Handle handle, int option, int timeout_ms) {
#ifdef _WIN32
  const DWORD timeout = static_cast<DWORD>(timeout_ms);
  (void)setsockopt(handle, SOL_SOCKET, option,
                   reinterpret_cast<const char*>(&timeout), sizeof(timeout));
#else
  timeval timeout{};
  timeout.tv_sec = timeout_ms / 1000;
  timeout.tv_usec = (timeout_ms % 1000) * 1000;
  (void)setsockopt(handle, SOL_SOCKET, option, &timeout, sizeof(timeout));
#endif
}

inline bool consoleIsInteractive() noexcept {
#ifdef _WIN32
  return _isatty(_fileno(stdin)) != 0;
#else
  return isatty(STDIN_FILENO) != 0;
#endif
}

inline bool consoleOutputIsInteractive() noexcept {
#ifdef _WIN32
  return _isatty(_fileno(stdout)) != 0;
#else
  return isatty(STDOUT_FILENO) != 0;
#endif
}

inline int readConsoleKey() noexcept {
#ifdef _WIN32
  return _kbhit() != 0 ? _getch() : -1;
#else
  return -1;
#endif
}

#ifdef _WIN32
inline int openSslSocketDescriptor(Handle handle) {
  if (handle > static_cast<Handle>(INT_MAX)) {
    throw std::runtime_error(
        "The Windows socket handle cannot be represented by OpenSSL's socket API");
  }
  return static_cast<int>(handle);
}
#else
inline int openSslSocketDescriptor(Handle handle) noexcept { return handle; }
#endif

}  // namespace socket_compat
