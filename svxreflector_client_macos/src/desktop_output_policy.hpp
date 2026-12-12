#pragma once

#include <cstdint>
#include <cstdio>
#include <iostream>
#include <streambuf>
#include <string_view>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace desktop_output_policy {

inline bool validCrtDescriptor(int descriptor) { return descriptor >= 0; }

inline bool validCrtDescriptorPair(int source, int target) {
  return validCrtDescriptor(source) && validCrtDescriptor(target);
}

#ifdef _WIN32
inline int duplicateCrtDescriptor(int descriptor) {
  return validCrtDescriptor(descriptor) ? _dup(descriptor) : -1;
}

inline int duplicateToCrtDescriptor(int source, int target) {
  return validCrtDescriptorPair(source, target) ? _dup2(source, target) : -1;
}

inline bool bindMissingCrtStreamToHandle(FILE* stream, HANDLE inherited_handle,
                                         const char* nul_mode) {
  if (stream == nullptr || _fileno(stream) >= 0) return stream != nullptr;
  HANDLE duplicate = nullptr;
  const bool has_inherited_handle =
      inherited_handle != nullptr && inherited_handle != INVALID_HANDLE_VALUE;
  if (has_inherited_handle &&
      !DuplicateHandle(GetCurrentProcess(), inherited_handle,
                       GetCurrentProcess(), &duplicate, 0, FALSE,
                       DUPLICATE_SAME_ACCESS)) {
    return false;
  }
  if (std::freopen("NUL", nul_mode, stream) == nullptr) {
    if (duplicate != nullptr) CloseHandle(duplicate);
    return false;
  }
  const int target_fd = _fileno(stream);
  if (target_fd < 0) {
    if (duplicate != nullptr) CloseHandle(duplicate);
    return false;
  }
  if (duplicate != nullptr) {
    const int access = nul_mode[0] == 'r' ? _O_RDONLY : _O_WRONLY;
    const int source_fd = _open_osfhandle(
        reinterpret_cast<intptr_t>(duplicate), access | _O_TEXT);
    if (source_fd < 0) {
      CloseHandle(duplicate);
      std::clearerr(stream);
      return false;
    }
    const bool bound = _dup2(source_fd, target_fd) == 0;
    _close(source_fd);
    std::clearerr(stream);
    return bound;
  }
  std::clearerr(stream);
  return true;
}
#endif

inline bool quietGui(bool verbose, bool textmode) {
  return !verbose && !textmode;
}

inline bool explicitConsoleRequested(int argc, char* const argv[]) {
  for (int index = 1; index < argc; ++index) {
    const std::string_view arg(argv[index]);
    if (arg == "--verbose" || arg == "-v" || arg == "--textmode" ||
        arg == "--console" || arg == "--help" || arg == "-h") {
      return true;
    }
  }
  return false;
}

class QuietCStdio {
 public:
  explicit QuietCStdio(bool enabled) {
    if (!enabled) return;
    std::fflush(stdout);
    std::fflush(stderr);
#ifdef _WIN32
    const int stdout_fd = _fileno(stdout);
    const int stderr_fd = _fileno(stderr);
    if (stdout_fd >= 0) saved_stdout_ = duplicateCrtDescriptor(stdout_fd);
    if (stderr_fd >= 0) saved_stderr_ = duplicateCrtDescriptor(stderr_fd);
    FILE* sink = std::fopen("NUL", "w");
    const int sink_fd = sink == nullptr ? -1 : _fileno(sink);
    bool redirected = sink_fd >= 0;
    if (redirected && stdout_fd >= 0) redirected = duplicateToCrtDescriptor(sink_fd, stdout_fd) == 0;
    if (redirected && stderr_fd >= 0) redirected = duplicateToCrtDescriptor(sink_fd, stderr_fd) == 0;
    if (redirected && stdout_fd < 0) redirected = std::freopen("NUL", "w", stdout) != nullptr;
    if (redirected && stderr_fd < 0) redirected = std::freopen("NUL", "w", stderr) != nullptr;
    if (sink != nullptr) std::fclose(sink);
#else
    saved_stdout_ = dup(fileno(stdout));
    saved_stderr_ = dup(fileno(stderr));
    FILE* sink = std::fopen("/dev/null", "w");
    const int sink_fd = sink == nullptr ? -1 : fileno(sink);
    const bool redirected = sink_fd >= 0 && saved_stdout_ >= 0 &&
        saved_stderr_ >= 0 && dup2(sink_fd, fileno(stdout)) >= 0 &&
        dup2(sink_fd, fileno(stderr)) >= 0;
    if (sink != nullptr) std::fclose(sink);
#endif
    enabled_ = redirected;
    if (!enabled_) restore();
  }

  ~QuietCStdio() { restore(); }
  QuietCStdio(const QuietCStdio&) = delete;
  QuietCStdio& operator=(const QuietCStdio&) = delete;

 private:
  void restore() {
    if (!enabled_ && saved_stdout_ < 0 && saved_stderr_ < 0) return;
    std::fflush(stdout);
    std::fflush(stderr);
#ifdef _WIN32
    if (saved_stdout_ >= 0 && _fileno(stdout) >= 0) {
      _dup2(saved_stdout_, _fileno(stdout));
      _close(saved_stdout_);
    }
    if (saved_stderr_ >= 0 && _fileno(stderr) >= 0) {
      _dup2(saved_stderr_, _fileno(stderr));
      _close(saved_stderr_);
    }
#else
    if (saved_stdout_ >= 0) {
      dup2(saved_stdout_, fileno(stdout));
      close(saved_stdout_);
    }
    if (saved_stderr_ >= 0) {
      dup2(saved_stderr_, fileno(stderr));
      close(saved_stderr_);
    }
#endif
    saved_stdout_ = -1;
    saved_stderr_ = -1;
    enabled_ = false;
  }

  int saved_stdout_ = -1;
  int saved_stderr_ = -1;
  bool enabled_ = false;
};

class QuietStreams {
 public:
  explicit QuietStreams(bool enabled) : quiet_stdio_(enabled) {
    if (!enabled) return;
    old_cout_ = std::cout.rdbuf(&sink_);
    old_cerr_ = std::cerr.rdbuf(&sink_);
    old_clog_ = std::clog.rdbuf(&sink_);
  }

  ~QuietStreams() {
    if (old_cout_ == nullptr) return;
    std::cout.rdbuf(old_cout_);
    std::cerr.rdbuf(old_cerr_);
    std::clog.rdbuf(old_clog_);
  }

  QuietStreams(const QuietStreams&) = delete;
  QuietStreams& operator=(const QuietStreams&) = delete;

 private:
  class Sink final : public std::streambuf {
   protected:
    int_type overflow(int_type ch) override {
      return traits_type::not_eof(ch);
    }

    std::streamsize xsputn(const char*, std::streamsize count) override {
      return count;
    }
  };

  QuietCStdio quiet_stdio_;
  Sink sink_;
  std::streambuf* old_cout_ = nullptr;
  std::streambuf* old_cerr_ = nullptr;
  std::streambuf* old_clog_ = nullptr;
};

}  // namespace desktop_output_policy
