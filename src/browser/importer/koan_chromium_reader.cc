// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

#include "koan/browser/importer/koan_chromium_reader.h"

#include <sys/stat.h>

#include <algorithm>
#include <optional>
#include <set>
#include <utility>

#include "base/files/file.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/synchronization/lock.h"
#include "base/values.h"
#include "build/build_config.h"
#include "components/user_data_importer/common/importer_type.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace koan::importer {

namespace {

using user_data_importer::ImportedBookmarkEntry;
using user_data_importer::ImporterURLRow;
using user_data_importer::SourceProfile;

// sql/ wants a known tag; this is the importers' (Koan reports no metrics).
inline constexpr sql::Database::Tag kDatabaseTag{"FirefoxImporter"};

constexpr char kBookmarksFile[] = "Bookmarks";
constexpr char kHistoryFile[] = "History";
constexpr char kLocalStateFile[] = "Local State";
constexpr char kDefaultProfileDir[] = "Default";
constexpr size_t kMaxLocalStateSize = 16 * 1024 * 1024;
constexpr size_t kMaxBookmarksSize = 64 * 1024 * 1024;
// Years of use make a History file of hundreds of MB; past this it is broken
// or not a browser's. Its journal or WAL has the same cap.
constexpr uint64_t kMaxHistorySize = uint64_t{2} * 1024 * 1024 * 1024;
// Folders deeper than this are cut (a broken or hostile file).
constexpr int kMaxDepth = 32;
// The History copy's folder in `temp_parent` (ReadHistory()). A folder with
// this prefix there is a copy an import left when Koan was killed or crashed
// during it; ReadChromiumProfile() deletes those.
constexpr base::FilePath::CharType kCopyDirPrefix[] =
    FILE_PATH_LITERAL(".koan-import-");

#if BUILDFLAG(IS_MAC)
constexpr KnownChromiumBrowser kBrowsers[] = {
    {u"Google Chrome", "Library/Application Support/Google/Chrome"},
    {u"Chromium", "Library/Application Support/Chromium"},
    {u"Brave", "Library/Application Support/BraveSoftware/Brave-Browser"},
    {u"Helium", "Library/Application Support/net.imput.helium"},
    {u"Vivaldi", "Library/Application Support/Vivaldi"},
    {u"Microsoft Edge", "Library/Application Support/Microsoft Edge"},
};
#else
constexpr KnownChromiumBrowser kBrowsers[] = {
    {u"Google Chrome", ".config/google-chrome"},
    {u"Google Chrome", ".var/app/com.google.Chrome/config/google-chrome"},
    {u"Chromium", ".config/chromium"},
    {u"Chromium", ".var/app/org.chromium.Chromium/config/chromium"},
    {u"Brave", ".config/BraveSoftware/Brave-Browser"},
    {u"Brave", ".var/app/com.brave.Browser/config/BraveSoftware/Brave-Browser"},
    {u"Helium", ".config/net.imput.helium"},
    {u"Vivaldi", ".config/vivaldi"},
    {u"Vivaldi", ".var/app/com.vivaldi.Vivaldi/config/vivaldi"},
    {u"Microsoft Edge", ".config/microsoft-edge"},
    {u"Microsoft Edge", ".var/app/com.microsoft.Edge/config/microsoft-edge"},
};
#endif

// Logs that `file` is not read, once per file name and reason in a run: the
// base name only, never the path (it holds the user's home folder).
void LogRefusal(const base::FilePath& file, const char* reason) {
  static base::NoDestructor<base::Lock> lock;
  static base::NoDestructor<std::set<std::string>> logged;
  const std::string name = file.BaseName().AsUTF8Unsafe();
  {
    base::AutoLock hold(*lock);
    if (!logged->insert(name + '\n' + reason).second) {
      return;
    }
  }
  LOG(WARNING) << "Koan importer: not reading \"" << name << "\": " << reason;
}

// Another browser's folder may hold anything: a FIFO would block the read,
// and a symbolic link could point at any file of the user's. Only a regular
// file of at most `max_size` bytes, not a link (lstat), is read. A file that
// is there but refused is logged (LogRefusal()); a missing one is not.
bool IsRegularFile(const base::FilePath& path, uint64_t max_size) {
  base::stat_wrapper_t info;
  if (base::File::Lstat(path, &info) != 0) {
    return false;
  }
  if (S_ISLNK(info.st_mode)) {
    LogRefusal(path, "a symbolic link");
    return false;
  }
  if (!S_ISREG(info.st_mode)) {
    LogRefusal(path, "not a regular file");
    return false;
  }
  if (static_cast<uint64_t>(info.st_size) > max_size) {
    LogRefusal(path, "over the size limit");
    return false;
  }
  return true;
}

// Deletes the copies earlier imports left in `temp_parent` (Koan killed or
// crashed during one): folders whose name starts with kCopyDirPrefix, and
// nothing else (not a link with that name either). A copy an import running
// at the same time still reads stays readable: its open files outlive the
// deletion.
void DeleteLeftoverCopies(const base::FilePath& temp_parent) {
  base::FileEnumerator dirs(temp_parent, /*recursive=*/false,
                            base::FileEnumerator::DIRECTORIES);
  std::vector<base::FilePath> leftovers;
  for (base::FilePath dir = dirs.Next(); !dir.empty(); dir = dirs.Next()) {
    base::stat_wrapper_t info;
    if (base::StartsWith(dir.BaseName().value(), kCopyDirPrefix) &&
        base::File::Lstat(dir, &info) == 0 && S_ISDIR(info.st_mode)) {
      leftovers.push_back(dir);
    }
  }
  for (const base::FilePath& dir : leftovers) {
    base::DeletePathRecursively(dir);
  }
}

bool ReadRegularFile(const base::FilePath& path,
                     size_t max_size,
                     std::string& contents) {
  return IsRegularFile(path, max_size) &&
         base::ReadFileToStringWithMaxSize(path, &contents, max_size);
}

bool IsImportableUrl(const GURL& url) {
  return url.is_valid() &&
         (url.SchemeIsHTTPOrHTTPS() || url.SchemeIs(url::kFtpScheme) ||
          url.SchemeIsFile());
}

base::Time FromChromiumTime(std::string_view microseconds) {
  int64_t value = 0;
  if (!base::StringToInt64(microseconds, &value) || value <= 0) {
    return base::Time::Now();
  }
  return base::Time::FromDeltaSinceWindowsEpoch(base::Microseconds(value));
}

void AddBookmarkNode(const base::DictValue& node,
                     bool in_toolbar,
                     std::vector<std::u16string>& path,
                     int depth,
                     std::vector<ImportedBookmarkEntry>& entries) {
  const std::string* type = node.FindString("type");
  if (!type || depth > kMaxDepth) {
    return;
  }
  const std::string* name = node.FindString("name");
  const std::string* date_added = node.FindString("date_added");
  ImportedBookmarkEntry entry;
  entry.in_toolbar = in_toolbar;
  entry.path = path;
  entry.title = name ? base::UTF8ToUTF16(*name) : std::u16string();
  entry.creation_time =
      date_added ? FromChromiumTime(*date_added) : base::Time::Now();
  if (*type == "url") {
    const std::string* url = node.FindString("url");
    entry.url = url ? GURL(*url) : GURL();
    if (IsImportableUrl(entry.url)) {
      entries.push_back(std::move(entry));
    }
    return;
  }
  if (*type != "folder") {
    return;
  }
  const base::ListValue* children = node.FindList("children");
  if (!children || children->empty()) {
    entry.is_folder = true;
    entries.push_back(std::move(entry));
    return;
  }
  path.push_back(entry.title);
  for (const base::Value& child : *children) {
    if (child.is_dict()) {
      AddBookmarkNode(child.GetDict(), in_toolbar, path, depth + 1, entries);
    }
  }
  path.pop_back();
}

// Opens a copy of `file` (and its journal or WAL) in a temporary folder in
// `temp_parent`: the browser may be running and hold the file locked, and its
// files are never written. Not the system's temporary folder: on Linux that
// is often a tmpfs, so a large History would be copied into memory.
bool OpenCopy(const base::FilePath& file,
              const base::FilePath& temp_parent,
              base::ScopedTempDir& temp_dir,
              sql::Database& db) {
  if (!IsRegularFile(file, kMaxHistorySize) ||
      !temp_dir.CreateUniqueTempDirUnderPath(temp_parent, kCopyDirPrefix)) {
    return false;
  }
  const base::FilePath copy = temp_dir.GetPath().Append(file.BaseName());
  if (!base::CopyFile(file, copy)) {
    return false;
  }
  for (const char* suffix : {"-journal", "-wal"}) {
    const base::FilePath side(file.value() + suffix);
    if (IsRegularFile(side, kMaxHistorySize)) {
      base::CopyFile(side, base::FilePath(copy.value() + suffix));
    }
  }
  return db.Open(copy);
}

}  // namespace

base::span<const KnownChromiumBrowser> KnownChromiumBrowsers() {
  return kBrowsers;
}

std::vector<ChromiumProfileDir> ParseLocalState(std::string_view json) {
  std::vector<ChromiumProfileDir> result;
  std::optional<base::DictValue> state =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  const base::DictValue* profile = state ? state->FindDict("profile") : nullptr;
  const base::DictValue* cache =
      profile ? profile->FindDict("info_cache") : nullptr;
  if (!cache || cache->empty()) {
    result.push_back({kDefaultProfileDir, u""});
    return result;
  }
  std::vector<std::string> order;
  if (const std::string* last = profile->FindString("last_used")) {
    order.push_back(*last);
  }
  if (const base::ListValue* list = profile->FindList("profiles_order")) {
    for (const base::Value& dir : *list) {
      if (dir.is_string()) {
        order.push_back(dir.GetString());
      }
    }
  }
  for (const auto [dir, value] : *cache) {
    order.push_back(dir);  // DictValue iterates in key order.
  }
  std::set<std::string> seen;
  for (const std::string& dir : order) {
    const base::DictValue* info = cache->FindDict(dir);
    // A folder name from the file is used as a path: one plain component.
    if (!info || !seen.insert(dir).second || dir.empty() || dir == "." ||
        dir == ".." || dir.find('/') != std::string::npos) {
      continue;
    }
    const std::string* name = info->FindString("name");
    result.push_back({dir, name ? base::UTF8ToUTF16(*name) : u""});
  }
  return result;
}

std::vector<SourceProfile> DetectChromiumSources(const base::FilePath& home) {
  std::vector<SourceProfile> sources;
  for (const KnownChromiumBrowser& browser : KnownChromiumBrowsers()) {
    const base::FilePath user_data = home.Append(browser.data_dir);
    std::string local_state;
    if (!ReadRegularFile(user_data.Append(kLocalStateFile), kMaxLocalStateSize,
                         local_state) &&
        !base::DirectoryExists(user_data.Append(kDefaultProfileDir))) {
      continue;
    }
    std::vector<SourceProfile> found;
    for (const ChromiumProfileDir& dir : ParseLocalState(local_state)) {
      const base::FilePath path = user_data.Append(dir.dir);
      uint16_t items = 0;
      if (IsRegularFile(path.Append(kBookmarksFile), kMaxBookmarksSize)) {
        items |= user_data_importer::FAVORITES;
      }
      if (IsRegularFile(path.Append(kHistoryFile), kMaxHistorySize)) {
        items |= user_data_importer::HISTORY;
      }
      if (!items) {
        continue;
      }
      SourceProfile source;
      source.importer_name = std::u16string(browser.name);
      source.importer_type = user_data_importer::TYPE_UNKNOWN;
      source.source_path = path;
      source.services_supported = items;
      source.profile = dir.name;
      found.push_back(std::move(source));
    }
    if (found.size() == 1) {
      found[0].profile.clear();
    }
    const bool listed = std::ranges::any_of(sources, [&](const auto& source) {
      return source.importer_name == browser.name;
    });
    for (SourceProfile& source : found) {
      if (listed) {
        source.importer_name += u" (Flatpak)";
      }
      sources.push_back(std::move(source));
    }
  }
  return sources;
}

bool IsChromiumSource(const SourceProfile& source) {
  return source.importer_type == user_data_importer::TYPE_UNKNOWN &&
         !source.source_path.empty();
}

std::vector<ImportedBookmarkEntry> ParseBookmarksJson(std::string_view json) {
  std::vector<ImportedBookmarkEntry> entries;
  std::optional<base::DictValue> file =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  const base::DictValue* roots = file ? file->FindDict("roots") : nullptr;
  if (!roots) {
    return entries;
  }
  static constexpr struct {
    const char* key;
    const char16_t* folder;  // Null: no folder of its own.
    bool in_toolbar;
  } kRoots[] = {
      {"bookmark_bar", u"Bookmarks bar", true},
      {"other", nullptr, false},
      {"synced", u"Mobile bookmarks", false},
  };
  for (const auto& root : kRoots) {
    const base::DictValue* node = roots->FindDict(root.key);
    const base::ListValue* children =
        node ? node->FindList("children") : nullptr;
    if (!children) {
      continue;
    }
    std::vector<std::u16string> path;
    if (root.folder) {
      path.emplace_back(root.folder);
    }
    for (const base::Value& child : *children) {
      if (child.is_dict()) {
        AddBookmarkNode(child.GetDict(), root.in_toolbar, path, 1, entries);
      }
    }
  }
  return entries;
}

std::vector<ImporterURLRow> ReadHistory(const base::FilePath& history_file,
                                        const base::FilePath& temp_parent) {
  std::vector<ImporterURLRow> rows;
  base::ScopedTempDir temp_dir;
  sql::Database db(kDatabaseTag);
  static constexpr char kQuery[] =
      "SELECT url, title, visit_count, typed_count, last_visit_time, hidden "
      "FROM urls WHERE last_visit_time > 0";
  if (!OpenCopy(history_file, temp_parent, temp_dir, db) ||
      !db.IsSQLValid(kQuery)) {
    return rows;
  }
  sql::Statement s(db.GetUniqueStatement(kQuery));
  while (s.Step()) {
    GURL url(s.ColumnStringView(0));
    if (!IsImportableUrl(url)) {
      continue;
    }
    ImporterURLRow row(url);
    row.title = s.ColumnString16(1);
    row.visit_count = s.ColumnInt(2);
    row.typed_count = s.ColumnInt(3);
    row.last_visit = s.ColumnTime(4);
    row.hidden = s.ColumnBool(5);
    rows.push_back(std::move(row));
  }
  return rows;
}

ChromiumProfileData::ChromiumProfileData() = default;
ChromiumProfileData::ChromiumProfileData(ChromiumProfileData&&) = default;
ChromiumProfileData& ChromiumProfileData::operator=(ChromiumProfileData&&) =
    default;
ChromiumProfileData::~ChromiumProfileData() = default;

ChromiumProfileData ReadChromiumProfile(const base::FilePath& profile_dir,
                                        uint16_t items,
                                        const base::FilePath& temp_parent) {
  ChromiumProfileData data;
  DeleteLeftoverCopies(temp_parent);
  if (items & user_data_importer::HISTORY) {
    data.history = ReadHistory(profile_dir.Append(kHistoryFile), temp_parent);
  }
  std::string json;
  if ((items & user_data_importer::FAVORITES) &&
      ReadRegularFile(profile_dir.Append(kBookmarksFile), kMaxBookmarksSize,
                      json)) {
    data.bookmarks = ParseBookmarksJson(json);
  }
  return data;
}

}  // namespace koan::importer
