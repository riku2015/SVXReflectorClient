#include "desktop_output_policy.hpp"

#include <cstdio>
#include <sstream>
#include <stdexcept>
#include <string>
#ifdef _WIN32
#include <io.h>
#define TEST_DUP _dup
#define TEST_DUP2 _dup2
#define TEST_CLOSE _close
#define TEST_FILENO _fileno
#else
#include <unistd.h>
#define TEST_DUP dup
#define TEST_DUP2 dup2
#define TEST_CLOSE close
#define TEST_FILENO fileno
#endif

namespace {

void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

}  // namespace

int main() {
  require(!desktop_output_policy::validCrtDescriptor(-2) &&
              !desktop_output_policy::validCrtDescriptor(-1) &&
              desktop_output_policy::validCrtDescriptor(0),
          "CRT descriptor validity boundary is incorrect");
  require(!desktop_output_policy::validCrtDescriptorPair(0, -2) &&
              desktop_output_policy::validCrtDescriptorPair(0, 1),
          "CRT descriptor pair validity boundary is incorrect");
#ifdef _WIN32
  require(desktop_output_policy::duplicateCrtDescriptor(-2) == -1,
          "invalid CRT descriptor must not reach _dup");
  require(desktop_output_policy::duplicateToCrtDescriptor(0, -2) == -1 &&
              desktop_output_policy::duplicateToCrtDescriptor(-2, 1) == -1,
          "invalid CRT descriptor must not reach _dup2");
  FILE* valid_stream = std::tmpfile();
  require(valid_stream != nullptr, "could not create valid CRT stream");
  const int original_fd = _fileno(valid_stream);
  require(desktop_output_policy::bindMissingCrtStreamToHandle(
              valid_stream, INVALID_HANDLE_VALUE, "w") &&
              _fileno(valid_stream) == original_fd,
          "valid CRT stream was unnecessarily rebound");
  std::fclose(valid_stream);
#endif
  require(desktop_output_policy::quietGui(false, false),
          "ordinary GUI mode must be quiet");
  require(!desktop_output_policy::quietGui(true, false),
          "verbose GUI mode must retain diagnostics");
  require(!desktop_output_policy::quietGui(false, true),
          "text mode must retain console output");
  require(!desktop_output_policy::quietGui(true, true),
          "verbose text mode must retain console output");
  char program[] = "client";
  char* plain_args[]{program};
  char verbose_arg[] = "--verbose";
  char textmode_arg[] = "--textmode";
  char help_arg[] = "--help";
  char* verbose_args[]{program, verbose_arg};
  char* textmode_args[]{program, textmode_arg};
  char* help_args[]{program, help_arg};
  require(!desktop_output_policy::explicitConsoleRequested(1, plain_args),
          "ordinary GUI launch must not request a console");
  require(desktop_output_policy::explicitConsoleRequested(2, verbose_args),
          "verbose must request a diagnostic console");
  require(desktop_output_policy::explicitConsoleRequested(2, textmode_args),
          "textmode must request a console");
  require(desktop_output_policy::explicitConsoleRequested(2, help_args),
          "help must request a console before option parsing");

  std::ostringstream out;
  std::ostringstream err;
  std::ostringstream log;
  auto* old_out = std::cout.rdbuf(out.rdbuf());
  auto* old_err = std::cerr.rdbuf(err.rdbuf());
  auto* old_log = std::clog.rdbuf(log.rdbuf());
  FILE* c_out = std::tmpfile();
  FILE* c_err = std::tmpfile();
  require(c_out != nullptr && c_err != nullptr, "could not create stdio captures");
  const int saved_stdout = TEST_DUP(TEST_FILENO(stdout));
  const int saved_stderr = TEST_DUP(TEST_FILENO(stderr));
  require(saved_stdout >= 0 && saved_stderr >= 0 &&
              TEST_DUP2(TEST_FILENO(c_out), TEST_FILENO(stdout)) >= 0 &&
              TEST_DUP2(TEST_FILENO(c_err), TEST_FILENO(stderr)) >= 0,
          "could not redirect stdio captures");
  {
    desktop_output_policy::QuietStreams quiet(
        desktop_output_policy::quietGui(false, false));
    std::cout << "out-hidden";
    std::cerr << "err-hidden";
    std::clog << "log-hidden";
    std::fputs("c-out-hidden", stdout);
    std::fputs("c-err-hidden", stderr);
  }
  std::fputs("c-out-visible", stdout);
  std::fputs("c-err-visible", stderr);
  std::fflush(stdout);
  std::fflush(stderr);
  TEST_DUP2(saved_stdout, TEST_FILENO(stdout));
  TEST_DUP2(saved_stderr, TEST_FILENO(stderr));
  TEST_CLOSE(saved_stdout);
  TEST_CLOSE(saved_stderr);
  std::rewind(c_out);
  std::rewind(c_err);
  char c_out_text[64]{};
  char c_err_text[64]{};
  std::fread(c_out_text, 1, sizeof(c_out_text) - 1, c_out);
  std::fread(c_err_text, 1, sizeof(c_err_text) - 1, c_err);
  std::fclose(c_out);
  std::fclose(c_err);
  std::cout << "out-visible";
  std::cerr << "err-visible";
  std::clog << "log-visible";
  std::cout.rdbuf(old_out);
  std::cerr.rdbuf(old_err);
  std::clog.rdbuf(old_log);

  require(out.str() == "out-visible", "quiet stdout leaked or was not restored");
  require(err.str() == "err-visible", "quiet stderr leaked or was not restored");
  require(log.str() == "log-visible", "quiet clog leaked or was not restored");
  require(std::string(c_out_text) == "c-out-visible",
          "quiet C stdout leaked or was not restored");
  require(std::string(c_err_text) == "c-err-visible",
          "quiet C stderr leaked or was not restored");
  return 0;
}
