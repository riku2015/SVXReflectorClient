#pragma once

// Minimal std::filesystem replacement for the subset used by this client,
// for deployment targets below macOS 10.15 where std::filesystem is not
// available (libc++ marks it unavailable before macOS 10.15 / iOS 13).
//
// On platforms where std::filesystem is available it is used unchanged, so
// Windows and modern Apple builds keep their existing semantics exactly.
// The POSIX fallback below implements only the operations the client needs:
// path joining/splitting, directory iteration, file size, remove, rename,
// exists, create_directories and permissions. Error reporting mirrors
// std::filesystem: operations that take an std::error_code report failures
// there instead of throwing, missing paths yield -1 / false without an
// error where std::filesystem does the same. Symlink entries are
// classified by following the link (stat), like std::filesystem's
// directory_entry::is_regular_file; remove/rename act on the link itself.
//
// This header is macOS-client local; other platforms should not need it.

#include <system_error>

#if defined(__APPLE__) && defined(__has_include)
#if __has_include(<Availability.h>)
#include <Availability.h>
#endif
#endif

// std::filesystem requires macOS 10.15 / iOS 13 and newer.
#ifndef SVX_HAS_STD_FILESYSTEM
#if defined(__APPLE__) && defined(__MAC_10_15) && defined(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__) && \
    (__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__ < __MAC_10_15)
#define SVX_HAS_STD_FILESYSTEM 0
#elif defined(__IPHONE_OS_VERSION_MIN_REQUIRED__) && defined(__IPHONE_13_0) && \
    (__IPHONE_OS_VERSION_MIN_REQUIRED__ < __IPHONE_13_0)
#define SVX_HAS_STD_FILESYSTEM 0
#else
#define SVX_HAS_STD_FILESYSTEM 1
#endif
#endif

#if SVX_HAS_STD_FILESYSTEM
#include <filesystem>
namespace svx_filesystem = std::filesystem;
#else
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <ostream>
#include <string>
#include <vector>

#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace svx_filesystem {

class path {
 public:
  path() = default;
  path(const char* text) : value_(text ? text : "") {}
  path(const std::string& text) : value_(text) {}

  // std::filesystem::path::operator/= semantics (C++17 [fs.path.join]):
  // absolute rhs replaces lhs; empty and "." rhs keep lhs with a trailing
  // separator (except when lhs is already empty); otherwise a single
  // separator is added only if lhs does not already end with one (or is
  // empty). This matches libstdc++/libc++ exactly, including that lhs is
  // never normalized away (trailing '/', '.', '..' are preserved as-is).
  path& operator/=(const path& other) {
    const std::string& rhs = other.value_;
    if (other.is_absolute()) {
      value_ = rhs;
      return *this;
    }
    if (value_.empty()) {
      value_ = rhs;
      return *this;
    }
    if (value_.back() != '/') value_.push_back('/');
    value_.append(rhs);
    return *this;
  }
  path operator/(const path& other) const {
    path result(*this);
    result /= other;
    return result;
  }

  path& operator+=(const path& other) {
    value_ += other.value_;
    return *this;
  }
  path& operator+=(const char* text) {
    value_ += (text ? text : "");
    return *this;
  }
  path& operator+=(const std::string& text) {
    value_ += text;
    return *this;
  }

  bool empty() const { return value_.empty(); }
  bool is_absolute() const { return !value_.empty() && value_.front() == '/'; }
  const std::string& string() const { return value_; }
  const char* c_str() const { return value_.c_str(); }

  path parent_path() const {
    const std::string::size_type slash = value_.find_last_of('/');
    if (slash == std::string::npos) return path();
    if (slash == 0) return path("/");
    return path(value_.substr(0, slash));
  }

  path filename() const {
    const std::string::size_type slash = value_.find_last_of('/');
    if (slash == std::string::npos) return *this;
    return path(value_.substr(slash + 1));
  }

  path stem() const {
    const std::string name = filename().value_;
    const std::string::size_type dot = name.find_last_of('.');
    if (dot == std::string::npos || dot == 0) return path(name);
    return path(name.substr(0, dot));
  }

  path extension() const {
    const std::string name = filename().value_;
    const std::string::size_type dot = name.find_last_of('.');
    if (dot == std::string::npos || dot == 0) return path();
    return path(name.substr(dot));
  }

  bool operator==(const path& other) const { return value_ == other.value_; }
  bool operator!=(const path& other) const { return value_ != other.value_; }
  operator std::string() const { return value_; }

  friend inline std::ostream& operator<<(std::ostream& stream, const path& value) {
    return stream << '"' << value.value_ << '"';
  }
  friend inline std::istream& operator>>(std::istream& stream, path& value) {
    return stream >> value.value_;
  }
  friend inline void swap(path& lhs, path& rhs) noexcept { lhs.value_.swap(rhs.value_); }

  // Iteration over path components, mirroring std::filesystem::path
  // iteration closely enough for this client's parent-directory walk:
  // "/" first for absolute paths, then each component without separators.
  class iterator {
   public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = path;
    using difference_type = std::ptrdiff_t;
    using pointer = path;
    using reference = path;

    iterator() = default;
    explicit iterator(const path& owner) {
      if (owner.is_absolute()) {
        current_text_ = "/";
        pending_ = split(owner.value_.substr(1));
        index_ = 0;
        state_ = 1;
      } else {
        pending_ = split(owner.value_);
        index_ = 0;
        state_ = pending_.empty() ? 0 : 2;
        if (state_ == 2) current_text_ = pending_[0];
      }
    }

    path operator*() const { return path(current_text_); }
    path operator->() const { return path(current_text_); }
    iterator& operator++() {
      if (state_ == 1) {
        if (pending_.empty()) {
          state_ = 0;
          current_text_.clear();
        } else {
          current_text_ = pending_[0];
          index_ = 0;
          state_ = 2;
        }
      } else if (state_ == 2) {
        ++index_;
        if (index_ >= pending_.size()) {
          state_ = 0;
          current_text_.clear();
        } else {
          current_text_ = pending_[index_];
        }
      }
      return *this;
    }
    iterator operator++(int) {
      iterator copy(*this);
      ++(*this);
      return copy;
    }
    bool operator==(const iterator& other) const {
      if (state_ == 0 || other.state_ == 0) return state_ == other.state_;
      return current_text_ == other.current_text_ && index_ == other.index_;
    }
    bool operator!=(const iterator& other) const { return !(*this == other); }

   private:
    static std::vector<std::string> split(const std::string& text) {
      std::vector<std::string> parts;
      std::string::size_type start = 0;
      while (start <= text.size()) {
        const std::string::size_type slash = text.find('/', start);
        const std::string part = text.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        if (!part.empty() && part != ".") parts.push_back(part);
        if (slash == std::string::npos) break;
        start = slash + 1;
      }
      return parts;
    }

    std::string current_text_;
    std::vector<std::string> pending_;
    std::size_t index_ = 0;
    int state_ = 0;
  };
  iterator begin() const { return iterator(*this); }
  iterator end() const { return iterator(); }

 private:
  std::string value_;
};

using path_iterator = typename path::iterator;

enum class perms : unsigned {
  none = 0,
  owner_read = 0400,
  owner_write = 0200,
  owner_exec = 0100,
  owner_all = 0700,
  group_read = 0040,
  group_write = 0020,
  group_exec = 0010,
  group_all = 0070,
  others_read = 0004,
  others_write = 0002,
  others_exec = 0001,
  others_all = 0007,
  all = 0777,
  set_uid = 04000,
  set_gid = 02000,
  sticky_bit = 01000
};

inline perms operator|(perms lhs, perms rhs) {
  return static_cast<perms>(static_cast<unsigned>(lhs) | static_cast<unsigned>(rhs));
}
inline perms operator&(perms lhs, perms rhs) {
  return static_cast<perms>(static_cast<unsigned>(lhs) & static_cast<unsigned>(rhs));
}
inline perms operator~(perms value) {
  return static_cast<perms>(~static_cast<unsigned>(value));
}

enum class perm_options { none = 0, replace = 1, add = 2, remove = 4 };

namespace detail {
inline std::error_code make_error() {
  return std::error_code(errno, std::generic_category());
}
inline void set_error(std::error_code& ec) { ec = make_error(); }
inline void clear_error(std::error_code& ec) { ec.clear(); }

inline bool lstat_path(const path& p, struct stat& st) {
  return ::lstat(p.c_str(), &st) == 0;
}
inline bool stat_path(const path& p, struct stat& st) {
  return ::stat(p.c_str(), &st) == 0;
}
inline bool is_directory(const path& p, std::error_code& ec) {
  struct stat st {};
  if (!stat_path(p, st)) {
    set_error(ec);
    return false;
  }
  clear_error(ec);
  return S_ISDIR(st.st_mode);
}
}  // namespace detail

inline path temp_directory_path() { return path("/tmp"); }
inline path temp_directory_path(std::error_code& ec) {
  ec.clear();
  return path("/tmp");
}

inline bool exists(const path& p) { return ::access(p.c_str(), F_OK) == 0; }
inline bool exists(const path& p, std::error_code& ec) {
  struct stat st {};
  if (detail::stat_path(p, st)) {
    ec.clear();
    return true;
  }
  if (errno == ENOENT || errno == ENOTDIR) {
    ec.clear();
    return false;
  }
  detail::set_error(ec);
  return false;
}

inline std::uintmax_t file_size(const path& p, std::error_code& ec) {
  struct stat st {};
  if (!detail::stat_path(p, st)) {
    detail::set_error(ec);
    return static_cast<std::uintmax_t>(-1);
  }
  ec.clear();
  if (!S_ISREG(st.st_mode)) {
    ec = std::make_error_code(std::errc::is_a_directory);
    return static_cast<std::uintmax_t>(-1);
  }
  return static_cast<std::uintmax_t>(st.st_size);
}
inline std::uintmax_t file_size(const path& p) {
  std::error_code ec;
  const std::uintmax_t size = file_size(p, ec);
  if (ec) throw std::system_error(ec);
  return size;
}

inline bool remove(const path& p, std::error_code& ec) {
  struct stat st {};
  if (!detail::lstat_path(p, st)) {
    if (errno == ENOENT || errno == ENOTDIR) {
      ec.clear();
      return false;
    }
    detail::set_error(ec);
    return false;
  }
  int result;
  if (S_ISDIR(st.st_mode)) {
    result = ::rmdir(p.c_str());
  } else {
    result = ::unlink(p.c_str());
  }
  if (result != 0) {
    detail::set_error(ec);
    return false;
  }
  ec.clear();
  return true;
}
inline bool remove(const path& p) {
  std::error_code ec;
  const bool removed = remove(p, ec);
  if (ec) throw std::system_error(ec);
  return removed;
}

inline void rename(const path& from, const path& to, std::error_code& ec) {
  if (::rename(from.c_str(), to.c_str()) != 0) {
    detail::set_error(ec);
    return;
  }
  ec.clear();
}
inline void rename(const path& from, const path& to) {
  std::error_code ec;
  rename(from, to, ec);
  if (ec) throw std::system_error(ec);
}

inline bool create_directories(const path& p, std::error_code& ec) {
  if (p.empty()) {
    ec.clear();
    return false;
  }
  struct stat st {};
  if (detail::stat_path(p, st)) {
    ec.clear();
    return false;
  }
  const path parent = p.parent_path();
  if (!parent.empty() && parent != p) {
    create_directories(parent, ec);
    if (ec) return false;
  }
  if (::mkdir(p.c_str(), 0777) != 0) {
    if (errno == EEXIST) {
      struct stat existing {};
      if (detail::stat_path(p, existing) && S_ISDIR(existing.st_mode)) {
        ec.clear();
        return false;
      }
    }
    detail::set_error(ec);
    return false;
  }
  ec.clear();
  return true;
}
inline bool create_directories(const path& p) {
  std::error_code ec;
  const bool created = create_directories(p, ec);
  if (ec) throw std::system_error(ec);
  return created;
}

inline void permissions(const path& p, perms value, perm_options options,
                        std::error_code& ec) {
  struct stat st {};
  if (!detail::stat_path(p, st)) {
    detail::set_error(ec);
    return;
  }
  mode_t mode = st.st_mode & 07777;
  const mode_t wanted = static_cast<mode_t>(value);
  switch (options) {
    case perm_options::replace:
      mode = wanted;
      break;
    case perm_options::add:
      mode = static_cast<mode_t>(mode | wanted);
      break;
    case perm_options::remove:
      mode = static_cast<mode_t>(mode & ~wanted);
      break;
    case perm_options::none:
      break;
  }
  if (::chmod(p.c_str(), mode) != 0) {
    detail::set_error(ec);
    return;
  }
  ec.clear();
}
inline void permissions(const path& p, perms value) {
  std::error_code ec;
  permissions(p, value, perm_options::replace, ec);
  if (ec) throw std::system_error(ec);
}
inline void permissions(const path& p, perms value, perm_options options) {
  std::error_code ec;
  permissions(p, value, options, ec);
  if (ec) throw std::system_error(ec);
}

class directory_entry {
 public:
  directory_entry() = default;
  explicit directory_entry(const path& p) : path_member_(p) {}

  const path& path() const { return path_member_; }

  bool is_regular_file(std::error_code& ec) const {
    struct stat st {};
    if (!detail::stat_path(path_member_, st)) {
      // Matches std::filesystem (libc++): a dangling link or missing path
      // yields false with ENOENT/ENOTDIR set, so callers that throw on ec
      // behave identically on both branches.
      detail::set_error(ec);
      return false;
    }
    ec.clear();
    return S_ISREG(st.st_mode);
  }
  bool is_regular_file() const {
    std::error_code ec;
    return is_regular_file(ec);
  }
  bool is_directory(std::error_code& ec) const {
    struct stat st {};
    if (!detail::stat_path(path_member_, st)) {
      // Matches std::filesystem (libc++): missing path yields false with
      // ENOENT/ENOTDIR set in ec.
      detail::set_error(ec);
      return false;
    }
    ec.clear();
    return S_ISDIR(st.st_mode);
  }
  bool is_directory() const {
    std::error_code ec;
    return is_directory(ec);
  }
  bool exists(std::error_code& ec) const { return svx_filesystem::exists(path_member_, ec); }
  bool exists() const { return svx_filesystem::exists(path_member_); }

  std::uintmax_t file_size(std::error_code& ec) const {
    return svx_filesystem::file_size(path_member_, ec);
  }
  std::uintmax_t file_size() const { return svx_filesystem::file_size(path_member_); }

 private:
  ::svx_filesystem::path path_member_;
};

class directory_iterator {
 public:
  using iterator_category = std::input_iterator_tag;
  using value_type = directory_entry;
  using difference_type = std::ptrdiff_t;
  using pointer = const directory_entry*;
  using reference = const directory_entry&;

  // Single-pass input iterator: copies share the underlying directory
  // stream, matching how the range-for loops in this client use it.
  struct State {
    path dir;
    DIR* handle = nullptr;
    directory_entry current;
    std::error_code last_error;
    ~State() {
      if (handle != nullptr) ::closedir(handle);
    }
  };

  directory_iterator() = default;

  directory_iterator(const path& dir, std::error_code& ec) : state_(std::make_shared<State>()) {
    state_->dir = dir;
    state_->handle = ::opendir(dir.c_str());
    if (state_->handle == nullptr) {
      detail::set_error(ec);
      state_->last_error = ec;
      state_.reset();
      return;
    }
    ec.clear();
    advance();
    if (is_end()) {
      ec = state_->last_error;
    }
  }
  explicit directory_iterator(const path& dir) {
    std::error_code ec;
    *this = directory_iterator(dir, ec);
    if (ec) throw std::system_error(ec);
  }

  const directory_entry& operator*() const { return state_->current; }
  const directory_entry* operator->() const { return &state_->current; }

  directory_iterator& operator++() {
    advance();
    return *this;
  }
  directory_iterator operator++(int) {
    directory_iterator copy(*this);
    advance();
    return copy;
  }
  directory_iterator& increment(std::error_code& ec) {
    if (is_end()) {
      ec.clear();
      return *this;
    }
    advance();
    ec = state_->last_error;
    return *this;
  }

  directory_iterator begin() { return *this; }
  directory_iterator end() const { return directory_iterator(); }

  bool operator==(const directory_iterator& other) const {
    return is_end() == other.is_end();
  }
  bool operator!=(const directory_iterator& other) const { return !(*this == other); }

 private:
  bool is_end() const {
    return state_ == nullptr || state_->handle == nullptr;
  }

  void advance() {
    if (state_ == nullptr || state_->handle == nullptr) return;
    for (;;) {
      errno = 0;
      struct dirent* entry = ::readdir(state_->handle);
      if (entry == nullptr) {
        if (errno != 0) {
          state_->last_error = detail::make_error();
        } else {
          state_->last_error.clear();
        }
        ::closedir(state_->handle);
        state_->handle = nullptr;
        state_->current = directory_entry();
        return;
      }
      if (std::strcmp(entry->d_name, ".") == 0 || std::strcmp(entry->d_name, "..") == 0) continue;
      state_->current = directory_entry(state_->dir / entry->d_name);
      state_->last_error.clear();
      return;
    }
  }

  std::shared_ptr<State> state_;
};

inline std::uintmax_t remove_all(const path& p, std::error_code& ec) {
  struct stat st {};
  if (!detail::lstat_path(p, st)) {
    if (errno == ENOENT || errno == ENOTDIR) {
      ec.clear();
      return 0;
    }
    detail::set_error(ec);
    return static_cast<std::uintmax_t>(-1);
  }
  if (!S_ISDIR(st.st_mode)) {
    std::error_code remove_ec;
    const bool removed = remove(p, remove_ec);
    ec = remove_ec;
    return removed ? 1 : 0;
  }
  std::uintmax_t count = 0;
  {
    directory_iterator it(p, ec);
    if (ec) return static_cast<std::uintmax_t>(-1);
    for (; it != directory_iterator(); ++it) {
      const path child = it->path();
      std::error_code child_ec;
      const std::uintmax_t removed_count = remove_all(child, child_ec);
      if (child_ec) {
        ec = child_ec;
        return static_cast<std::uintmax_t>(-1);
      }
      count += removed_count;
    }
  }
  std::error_code remove_ec;
  const bool removed = remove(p, remove_ec);
  ec = remove_ec;
  if (removed) ++count;
  return count;
}
inline std::uintmax_t remove_all(const path& p) {
  std::error_code ec;
  const std::uintmax_t removed = remove_all(p, ec);
  if (ec) throw std::system_error(ec);
  return removed;
}

}  // namespace svx_filesystem

#endif  // SVX_HAS_STD_FILESYSTEM
