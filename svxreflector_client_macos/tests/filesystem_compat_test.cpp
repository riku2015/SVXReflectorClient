#include "../src/filesystem_compat.hpp"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>

namespace {
namespace fs = svx_filesystem;

void printParts(const fs::path& p) {
  for (const auto& part : p) {
    (void)part;
  }
}

std::string readFile(const fs::path& p) {
  std::ifstream in(p.string(), std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void writeFile(const fs::path& p, const std::string& contents) {
  std::ofstream out(p.string(), std::ios::binary | std::ios::trunc);
  out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
  assert(out);
}
}  // namespace

int main() {
  printParts(fs::path("/tmp/a/b"));

  // Unique mkdtemp root: remove_all on a fixed /tmp path would be unsafe
  // if another user's data happened to live there.
  char tmpl[] = "/tmp/svx-fs-compat-XXXXXX";
  assert(::mkdtemp(tmpl) != nullptr);
  const fs::path root(tmpl);
  std::error_code ec;
  assert(fs::create_directories(root / "a" / "b", ec));
  assert(!ec);

  writeFile(root / "a" / "b" / "one.opus", "hello");
  writeFile(root / "a" / "two.part", "part");
  writeFile(root / ".hidden", "hidden");
  writeFile(root / "bare", "bare");

  // Path decomposition must match std::filesystem for these inputs.
  assert((fs::path("/tmp/x") / "y.opus").string() == "/tmp/x/y.opus");

  // operator/= regressions vs std::filesystem (verified against libstdc++):
  // absolute rhs replaces lhs entirely, it must never be appended.
  assert((fs::path("/tmp/x") / "/etc/passwd").string() == "/etc/passwd");
  assert((fs::path("/tmp/x") / "/").string() == "/");
  assert((fs::path("/tmp/x/") / "/y").string() == "/y");
  assert((fs::path("") / "/y").string() == "/y");
  assert((fs::path("/tmp/x") / "//y").string() == "//y");
  // operator/= via mutable lhs must replace too, not append.
  {
    fs::path p("/tmp/x");
    p /= "/etc/passwd";
    assert(p.string() == "/etc/passwd");
  }
  // Empty rhs: lhs kept with a trailing separator (except empty lhs).
  assert((fs::path("/tmp/x") / "").string() == "/tmp/x/");
  assert((fs::path("/tmp/x/") / "").string() == "/tmp/x/");
  assert((fs::path("") / "").string().empty());
  // Dot rhs: lhs/d '.' is preserved literally, never dropped/normalized.
  assert((fs::path("/tmp/x") / ".").string() == "/tmp/x/.");
  assert((fs::path("") / ".").string() == ".");
  assert((fs::path("/tmp/x") / "./y").string() == "/tmp/x/./y");
  assert((fs::path("/tmp/x/.") / "y").string() == "/tmp/x/./y");
  assert((fs::path("/tmp/x") / "..").string() == "/tmp/x/..");
  assert((fs::path("/tmp/x") / "../y").string() == "/tmp/x/../y");
  // Trailing separator on lhs: no double separator is introduced.
  assert((fs::path("/tmp/x/") / "y").string() == "/tmp/x/y");
  assert((fs::path("/") / "y").string() == "/y");
  // Trailing separator on rhs is preserved (filename becomes empty, as in std).
  assert((fs::path("/tmp/x") / "y/").string() == "/tmp/x/y/");
  assert((fs::path("/tmp/x") / "y/").filename().string().empty());
  assert((fs::path("/tmp/x") / "y//z").string() == "/tmp/x/y//z");
  // Empty lhs takes rhs verbatim.
  assert((fs::path("") / "y").string() == "y");
  assert((fs::path("/a/b/c.txt").filename().string() == "c.txt"));
  assert((fs::path("/a/b/c.txt").stem().string() == "c"));
  assert((fs::path("/a/b/c.txt").extension().string() == ".txt"));
  assert(fs::path("/a/b/c.txt").parent_path().string() == "/a/b");
  assert(fs::path("file").stem().string() == "file");
  assert(fs::path("file").extension().string().empty());
  assert(fs::path(".hidden").stem().string() == ".hidden");
  assert(fs::path(".hidden").extension().string().empty());
  assert(fs::path("/").is_absolute());

  // Iteration over components: root first, then plain components.
  {
    std::vector<std::string> parts;
    for (const auto& part : fs::path("/x/y/z.txt")) parts.push_back(part.string());
    assert((parts == std::vector<std::string>{"/", "x", "y", "z.txt"}));
  }
  {
    std::vector<std::string> parts;
    for (const auto& part : fs::path("rel/dir/file")) parts.push_back(part.string());
    assert((parts == std::vector<std::string>{"rel", "dir", "file"}));
  }

  // += appends without a separator (settings .tmp suffix).
  {
    fs::path p = root / "settings.ini";
    p += ".tmp";
    assert(p.string().size() >= 4 && p.string().substr(p.string().size() - 4) == ".tmp");
  }

  // Exists / file_size error semantics mirror std::filesystem.
  assert(fs::exists(root / "a" / "b" / "one.opus", ec) && !ec);
  assert(!fs::exists(root / "missing", ec) && !ec);
  const std::uintmax_t missing_size = fs::file_size(root / "missing", ec);
  assert(missing_size == static_cast<std::uintmax_t>(-1));
  assert(ec.value() == ENOENT);

  // Directory iteration sees regular files, skips dot entries.
  {
    std::set<std::string> names;
    std::uintmax_t total = 0;
    for (const auto& item : fs::directory_iterator(root / "a", ec)) {
      assert(!ec);
      names.insert(item.path().filename().string());
      const bool regular = item.is_regular_file(ec);
      assert(!ec);
      if (!regular) continue;  // subdirectories are not counted
      total += item.file_size(ec);
      assert(!ec);
    }
    assert(names.count("two.part") == 1);
    assert(total == 4);
  }

  // Missing directory: iterator is end and error is reported.
  {
    fs::directory_iterator missing(root / "nope", ec);
    assert(missing == fs::directory_iterator());
    assert(ec.value() == ENOENT);
  }

  // Symlinks: is_regular_file follows the link; dangling link is not regular.
  {
    assert(::symlink("a/b/one.opus", (root / "link.opus").c_str()) == 0);
    std::error_code link_ec;
    const fs::directory_entry entry(root / "link.opus");
    assert(entry.is_regular_file(link_ec));
    assert(fs::exists(root / "link.opus", link_ec));

    assert(::symlink("does-not-exist-target", (root / "dangling.opus").c_str()) == 0);
    const fs::directory_entry dangling(root / "dangling.opus");
    assert(!dangling.is_regular_file(link_ec));
    assert(link_ec.value() == ENOENT);  // Matches std::filesystem (libc++): dangling link sets ENOENT.

    // remove unlinks the link itself, not the target.
    assert(fs::remove(root / "link.opus", link_ec) && !link_ec);
    assert(fs::exists(root / "a" / "b" / "one.opus", link_ec));
  }

  // Permissions replace.
  {
    writeFile(root / "perm.bin", "x");
    fs::permissions(root / "perm.bin", fs::perms::owner_read | fs::perms::owner_write,
                    fs::perm_options::replace, ec);
    assert(!ec);
    struct stat st {};
    assert(::stat((root / "perm.bin").c_str(), &st) == 0);
    assert((st.st_mode & 0777) == 0600);
  }

  // Rename replaces an existing destination file.
  {
    writeFile(root / "old.bin", "old");
    writeFile(root / "new.bin", "new");
    fs::rename(root / "old.bin", root / "new.bin", ec);
    assert(!ec);
    assert(readFile(root / "new.bin") == "old");
    assert(!fs::exists(root / "old.bin", ec));
  }

  // remove of a missing path is false without error.
  assert(!fs::remove(root / "missing.bin", ec) && !ec);

  // remove_all removes a tree but not symlink targets outside it.
  {
    const fs::path tree = root / "tree";
    assert(fs::create_directories(tree / "sub", ec));
    writeFile(tree / "sub" / "f.bin", "data");
    writeFile(root / "outside.bin", "keepme");
    assert(::symlink("../outside.bin", (tree / "sub" / "escape.bin").c_str()) == 0);
    const std::uintmax_t removed = fs::remove_all(tree, ec);
    assert(!ec);
    assert(removed >= 3);
    assert(!fs::exists(tree, ec));
    assert(readFile(root / "outside.bin") == "keepme");
  }

  fs::remove_all(root, ec);
  assert(!ec);
  std::puts("filesystem_compat_test passed");
  return 0;
}
