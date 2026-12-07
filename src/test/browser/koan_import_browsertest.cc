// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Import from Zen, Arc, Chrome and Helium (#348; on Linux #493, without
// Arc; cookies and site data #644), end to end through Chromium's
// importer: Koan's sources in its ImporterList, then an import through
// ExternalProcessImporterHost and ProfileWriter, as the import dialog runs
// it. Zen goes through Chromium's Firefox importer (the utility process),
// Arc and Chrome through Koan's reader in the browser process; Arc's and
// Zen's Spaces and pinned tabs (#363) through Koan's Spaces. Fixture
// profiles only, under --koan-import-test-root: never the user's own.

#include <algorithm>
#include <array>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/auto_reset.h"
#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/containers/span.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/memory/scoped_refptr.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/strings/cstring_view.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_view_util.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "base/time/time.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/browser/autofill/personal_data_manager_factory.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/importer/external_process_importer_host.h"
#include "chrome/browser/importer/importer_list.h"
#include "chrome/browser/importer/importer_progress_observer.h"
#include "chrome/browser/importer/profile_writer.h"
#include "chrome/browser/password_manager/factories/profile_password_store_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/zoom/chrome_zoom_level_prefs.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/search_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/autofill/core/browser/data_manager/addresses/address_data_manager.h"
#include "components/autofill/core/browser/data_manager/payments/payments_data_manager.h"
#include "components/autofill/core/browser/data_manager/personal_data_manager.h"
#include "components/autofill/core/browser/data_model/addresses/autofill_profile.h"
#include "components/autofill/core/browser/data_model/payments/credit_card.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "components/bookmarks/test/bookmark_test_helpers.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/password_manager/core/browser/password_store/password_store_interface.h"
#include "components/password_manager/core/browser/password_store/password_store_results_observer.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_data.h"
#include "components/search_engines/template_url_data_util.h"
#include "components/search_engines/template_url_service.h"
#include "components/sessions/core/command_storage_backend.h"
#include "components/sessions/core/command_storage_manager.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/session_command.h"
#include "components/sessions/core/session_id.h"
#include "components/sessions/core/session_service_commands.h"
#include "components/sessions/core/session_types.h"
#include "components/tab_groups/tab_group_color.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "components/user_data_importer/common/importer_data_types.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/host_zoom_map.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/url_loader_interceptor.h"
#include "crypto/aes_cbc.h"
#include "crypto/hash.h"
#include "extensions/browser/api/storage/storage_area_namespace.h"
#include "extensions/browser/api/storage/storage_frontend.h"
#include "extensions/browser/extension_creator.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/permissions_manager.h"
#include "extensions/common/extension.h"
#include "extensions/common/permissions/permissions_data.h"
#include "extensions/common/switches.h"
#include "extensions/common/verifier_formats.h"
#include "koan/browser/containers/koan_container_extensions.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_history_profiles.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/importer/koan_chromium_profile_reader.h"
#include "koan/browser/importer/koan_chromium_settings_reader.h"
#include "koan/browser/importer/koan_import_items.h"
#include "koan/browser/importer/koan_import_sources.h"
#include "koan/browser/importer/koan_import_targets.h"
#include "koan/browser/importer/koan_imported_extensions.h"
#include "koan/browser/importer/koan_one_click_import.h"
#include "koan/browser/importer/koan_profile_replace.h"
#include "koan/browser/importer/koan_replace_import.h"
#include "koan/browser/importer/koan_site_storage_restart.h"
#include "koan/browser/importer/koan_site_storage_staging.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/koan_switches.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/ublock/koan_ublock_ids.h"
#include "koan/browser/ui/views/koan_bookmark_spaces.h"
#include "koan/browser/ui/views/koan_browser_view_controller.h"
#include "koan/browser/ui/views/koan_folder_controller.h"
#include "koan/browser/ui/views/koan_import_summary.h"
#include "koan/browser/ui/views/koan_pinned_tabs.h"
#include "koan/browser/ui/views/koan_session_data.h"
#include "koan/browser/ui/views/koan_space_history_index.h"
#include "koan/browser/ui/views/koan_space_routes.h"
#include "koan/browser/ui/views/koan_window_sync_client.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "net/cookies/canonical_cookie.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "third_party/leveldatabase/env_chromium.h"
#include "third_party/leveldatabase/src/include/leveldb/db.h"
#include "ui/gfx/range/range.h"
#include "url/gurl.h"

namespace koan {

namespace {

using user_data_importer::SourceProfile;

constexpr char kZenHistory[] = "https://zen-history.example/";
constexpr char kZenBookmark[] = "https://zen-bookmark.example/";
constexpr char kChromeHistory[] = "https://chrome-history.example/";
constexpr char kChromeBookmark[] = "https://chrome-bookmark.example/";
constexpr char kChromeLogin[] = "https://chrome-login.example/";
#if BUILDFLAG(IS_MAC)
constexpr char kArcPinned[] = "https://arc-pinned.example/";
constexpr char kArcFavorite[] = "https://arc-favorite.example/";
constexpr char kArcFolderTab[] = "https://arc-folder.example/";
constexpr char kArcWork[] = "https://arc-work.example/";
#endif
constexpr char kZenEssential[] = "https://zen-essential.example/";
constexpr char kZenPinned[] = "https://zen-pinned.example/";
constexpr char kZenFolderTab[] = "https://zen-folder.example/";
constexpr char kZenPlay[] = "https://zen-play.example/";
constexpr char kZenUnpinned[] = "https://zen-unpinned.example/";
// "hunter2" under the key of the Safe Storage secret "peanuts" (as in
// koan_chromium_profile_reader_unittest.cc): macOS's "v10", Linux's "v11"
// (the keyring's).
#if BUILDFLAG(IS_MAC)
constexpr char kPasswordPrefix[] = "v10";
constexpr char kHunter2[] = "7218b8ec8774bcaad0e8305f7a6cf965";
#else
constexpr char kPasswordPrefix[] = "v11";
constexpr char kHunter2[] = "58186cf88abd515a1cd36afe2d4d93ca";
#endif
// The browsers' folders under the search root, and Helium's Safe Storage
// item.
#if BUILDFLAG(IS_MAC)
constexpr char kZenDir[] = "zen";
constexpr char kChromeDir[] = "Google/Chrome";
constexpr char kHeliumDir[] = "net.imput.helium";
constexpr char kHeliumSafeStorage[] = "Helium Storage Key";
#else
constexpr char kZenDir[] = ".zen";
constexpr char kChromeDir[] = ".config/google-chrome";
constexpr char kHeliumDir[] = ".config/net.imput.helium";
constexpr char kHeliumSafeStorage[] = "Chromium Safe Storage";
#endif
// Helium's two profiles (#656).
constexpr char kPersonalBookmark[] = "https://personal-bookmark.example/";
constexpr char kPersonalHistory[] = "https://personal-history.example/";
constexpr char kPersonalLogin[] = "https://personal-login.example/";
constexpr char kWorkBookmark[] = "https://work-bookmark.example/";
constexpr char kWorkHistory[] = "https://work-history.example/";
constexpr char kWorkLogin[] = "https://work-login.example/";

class ImportWaiter : public ::importer::ImporterProgressObserver {
 public:
  explicit ImportWaiter(base::OnceClosure done) : done_(std::move(done)) {}

  std::vector<user_data_importer::ImportItem> items_ended;

 private:
  // ::importer::ImporterProgressObserver:
  void ImportStarted() override {}
  void ImportItemStarted(user_data_importer::ImportItem item) override {}
  void ImportItemEnded(user_data_importer::ImportItem item) override {
    items_ended.push_back(item);
  }
  void ImportEnded() override { std::move(done_).Run(); }

  base::OnceClosure done_;
};

void Write(const base::FilePath& file, std::string_view contents) {
  ASSERT_TRUE(base::CreateDirectory(file.DirName()));
  ASSERT_TRUE(base::WriteFile(file, contents));
}

void Exec(sql::Database& db, base::cstring_view statement) {
  ASSERT_TRUE(db.Execute(statement)) << statement.c_str();
}

// `json` as Firefox's mozLz4 (.jsonlz4): the magic, the size and an LZ4
// block of literals only, which any LZ4 decoder reads.
std::string MozLz4(std::string_view json) {
  std::string file("mozLz40\0", 8);
  const uint32_t size = static_cast<uint32_t>(json.size());
  for (int shift = 0; shift < 32; shift += 8) {
    file.push_back(static_cast<char>((size >> shift) & 0xff));
  }
  // The token: 15 literals or more, the rest in bytes of 255 and one less.
  file.push_back(static_cast<char>(0xf0));
  size_t rest = json.size() - 15;
  for (; rest >= 255; rest -= 255) {
    file.push_back(static_cast<char>(0xff));
  }
  file.push_back(static_cast<char>(rest));
  file += json;
  return file;
}

// Microseconds since 1970 (Firefox) and since 1601 (Chromium), now.
std::string FirefoxNow() {
  return base::NumberToString(
      (base::Time::Now() - base::Time::UnixEpoch()).InMicroseconds());
}
std::string ChromiumNow() {
  return base::NumberToString(
      base::Time::Now().ToDeltaSinceWindowsEpoch().InMicroseconds());
}

// A Chromium profile folder: a bookmark on its bar, a page in its history,
// and a saved password (`user`, "hunter2" under the Safe Storage secret
// "peanuts").
void WriteChromiumProfile(const base::FilePath& profile,
                          const char* bookmark,
                          const char* history,
                          const char* login,
                          const char* user) {
  Write(profile.AppendASCII("Bookmarks"),
        base::StrCat({R"({"roots": {"bookmark_bar": {"type": "folder",
            "name": "Bookmarks bar", "children": [{"type": "url",
            "name": "Bookmark", "url": ")",
                      bookmark, R"("}]}}, "version": 1})"}));
  {
    sql::Database db(sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(profile.AppendASCII("History")));
    Exec(db,
         "CREATE TABLE urls(id INTEGER PRIMARY KEY AUTOINCREMENT, url "
         "LONGVARCHAR, title LONGVARCHAR, visit_count INTEGER DEFAULT 0 "
         "NOT NULL, typed_count INTEGER DEFAULT 0 NOT NULL, "
         "last_visit_time INTEGER NOT NULL, hidden INTEGER DEFAULT 0 NOT "
         "NULL)");
    sql::Statement row(db.GetUniqueStatement(
        "INSERT INTO urls (url, title, visit_count, typed_count, "
        "last_visit_time) VALUES (?, 'History', 1, 0, ?)"));
    row.BindString(0, history);
    row.BindString(1, ChromiumNow());
    ASSERT_TRUE(row.Run());
  }
  sql::Database db(sql::Database::Tag("Test"));
  ASSERT_TRUE(db.Open(profile.AppendASCII("Login Data")));
  Exec(db,
       "CREATE TABLE logins (origin_url VARCHAR NOT NULL, action_url "
       "VARCHAR, username_element VARCHAR, username_value VARCHAR, "
       "password_element VARCHAR, password_value BLOB, signon_realm "
       "VARCHAR NOT NULL, blacklisted_by_user INTEGER NOT NULL, scheme "
       "INTEGER NOT NULL)");
  const std::string_view prefix = kPasswordPrefix;
  std::vector<uint8_t> password(prefix.begin(), prefix.end());
  std::vector<uint8_t> body;
  ASSERT_TRUE(base::HexStringToBytes(kHunter2, &body));
  password.insert(password.end(), body.begin(), body.end());
  sql::Statement row(db.GetUniqueStatement(
      "INSERT INTO logins VALUES (?, ?, 'user', ?, 'pass', ?, ?, 0, 0)"));
  row.BindString(0, login);
  row.BindString(1, login);
  row.BindString(2, user);
  row.BindBlob(3, password);
  row.BindString(4, login);
  ASSERT_TRUE(row.Run());
}

class KoanImportBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    ASSERT_TRUE(root_.CreateUniqueTempDir());
    command_line->AppendSwitchPath(switches::kImportTestRoot, root_.GetPath());
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    base::ScopedAllowBlockingForTesting allow_blocking;
    WriteZen();
    WriteChrome();
#if BUILDFLAG(IS_MAC)
    WriteArc();
#endif
  }

  // A Zen profile as Zen 1.24 writes one (its places.sqlite schema, the
  // tables Chromium's Firefox importer reads).
  void WriteZen() {
    const base::FilePath zen = root_.GetPath().AppendASCII(kZenDir);
    Write(zen.AppendASCII("profiles.ini"),
          "[Profile0]\nName=Default (release)\nIsRelative=1\n"
          "Path=Profiles/k0an.Default (release)\nDefault=1\n\n"
          "[Install6F193CCC56814779]\n"
          "Default=Profiles/k0an.Default (release)\nLocked=1\n");
    const base::FilePath profile =
        zen.AppendASCII("Profiles/k0an.Default (release)");
    ASSERT_TRUE(base::CreateDirectory(profile));
    sql::Database db(sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(profile.AppendASCII("places.sqlite")));
    Exec(db,
         "CREATE TABLE moz_places (id INTEGER PRIMARY KEY, url LONGVARCHAR, "
         "title LONGVARCHAR, rev_host LONGVARCHAR, visit_count INTEGER "
         "DEFAULT 0, hidden INTEGER DEFAULT 0 NOT NULL, typed INTEGER "
         "DEFAULT 0 NOT NULL, frecency INTEGER DEFAULT -1 NOT NULL, "
         "last_visit_date INTEGER, guid TEXT, foreign_count INTEGER DEFAULT "
         "0 NOT NULL, url_hash INTEGER DEFAULT 0 NOT NULL)");
    Exec(db,
         "CREATE TABLE moz_historyvisits (id INTEGER PRIMARY KEY, from_visit "
         "INTEGER, place_id INTEGER, visit_date INTEGER, visit_type INTEGER, "
         "session INTEGER, source INTEGER DEFAULT 0 NOT NULL, "
         "triggeringPlaceId INTEGER)");
    Exec(db,
         "CREATE TABLE moz_bookmarks (id INTEGER PRIMARY KEY, type INTEGER, "
         "fk INTEGER DEFAULT NULL, parent INTEGER, position INTEGER, title "
         "LONGVARCHAR, keyword_id INTEGER, folder_type TEXT, dateAdded "
         "INTEGER, lastModified INTEGER, guid TEXT, syncStatus INTEGER NOT "
         "NULL DEFAULT 0, syncChangeCounter INTEGER NOT NULL DEFAULT 1)");
    Exec(db,
         "CREATE TABLE moz_keywords (id INTEGER PRIMARY KEY AUTOINCREMENT, "
         "keyword TEXT UNIQUE, place_id INTEGER, post_data TEXT)");
    Exec(db,
         "CREATE TABLE moz_anno_attributes (id INTEGER PRIMARY KEY, name "
         "VARCHAR(32) UNIQUE NOT NULL)");
    Exec(db,
         "CREATE TABLE moz_items_annos (id INTEGER PRIMARY KEY, item_id "
         "INTEGER NOT NULL, anno_attribute_id INTEGER, content LONGVARCHAR, "
         "flags INTEGER DEFAULT 0, expiration INTEGER DEFAULT 0, type INTEGER "
         "DEFAULT 0, dateAdded INTEGER DEFAULT 0, lastModified INTEGER "
         "DEFAULT 0)");
    const std::string now = FirefoxNow();
    sql::Statement places(db.GetUniqueStatement(
        "INSERT INTO moz_places (id, url, title, visit_count, typed, guid) "
        "VALUES (1, ?, 'Zen history', 2, 1, 'p1'), "
        "(2, ?, 'Zen bookmark', 1, 0, 'p2')"));
    places.BindString(0, kZenHistory);
    places.BindString(1, kZenBookmark);
    ASSERT_TRUE(places.Run());
    sql::Statement visits(db.GetUniqueStatement(
        "INSERT INTO moz_historyvisits (place_id, visit_date, visit_type) "
        "VALUES (1, ?, 1), (2, ?, 1)"));
    visits.BindString(0, now);
    visits.BindString(1, now);
    ASSERT_TRUE(visits.Run());
    sql::Statement bookmarks(db.GetUniqueStatement(
        "INSERT INTO moz_bookmarks (id, type, fk, parent, position, title, "
        "dateAdded, guid) VALUES "
        "(1, 2, NULL, 0, 0, '', ?, 'root________'), "
        "(2, 2, NULL, 1, 0, 'menu', ?, 'menu________'), "
        "(3, 2, NULL, 1, 1, 'toolbar', ?, 'toolbar_____'), "
        "(5, 2, NULL, 1, 3, 'unfiled', ?, 'unfiled_____'), "
        "(10, 1, 2, 3, 0, 'Zen bookmark', ?, 'b10')"));
    for (int i = 0; i < 5; ++i) {
      bookmarks.BindString(i, now);
    }
    ASSERT_TRUE(bookmarks.Run());
    // Its Spaces, as Zen 1.24's session file has them (ZenSessionManager):
    // two Spaces, an Essential, a pinned tab with its own label, a folder
    // with a tab, and an unpinned tab.
    Write(profile.AppendASCII("zen-sessions.jsonlz4"),
          MozLz4(base::StrCat({R"({"spaces": [
            {"uuid": "{z1}", "name": "Zen Work", "icon": "\ud83e\uddd8",
             "theme": {"type": "gradient", "gradientColors": [{"c": [200, 100,
               50], "isCustom": false, "algorithm": "", "isPrimary": true,
               "lightness": 50, "type": "explicit-lightness"}],
               "opacity": 0.5, "texture": 0}},
            {"uuid": "{z2}", "name": "Zen Play"}],
          "folders": [{"id": "zf", "name": "Zen folder", "collapsed": false,
                       "parentId": null, "workspaceId": "{z1}"}],
          "tabs": [
            {"pinned": true, "zenEssential": true, "zenWorkspace": "{z1}",
             "entries": [{"url": ")",
                               kZenEssential, R"(",
                          "title": "Zen essential"}], "index": 1},
            {"pinned": true, "zenWorkspace": "{z1}", "zenStaticLabel": "Label",
             "entries": [{"url": ")",
                               kZenPinned, R"(", "title": "Zen pinned"}],
             "index": 1},
            {"pinned": true, "zenWorkspace": "{z1}", "groupId": "zf",
             "entries": [{"url": ")",
                               kZenFolderTab, R"(",
                          "title": "Zen folder tab"}], "index": 1},
            {"pinned": true, "zenWorkspace": "{z2}",
             "entries": [{"url": ")",
                               kZenPlay, R"("}], "index": 1},
            {"pinned": false, "zenWorkspace": "{z1}",
             "entries": [{"url": ")",
                               kZenUnpinned, R"("}], "index": 1}]})"})));
  }

  // A Chrome profile: Local State, Bookmarks, History and Login Data, its
  // Safe Storage secret in the test root's Keychain folder.
  void WriteChrome() {
    const base::FilePath chrome = root_.GetPath().AppendASCII(kChromeDir);
    Write(chrome.AppendASCII("Local State"),
          R"({"profile": {"last_used": "Default",
              "info_cache": {"Default": {"name": "Person 1"}}}})");
    const base::FilePath profile = chrome.AppendASCII("Default");
    Write(profile.AppendASCII("Bookmarks"),
          std::string(R"({"roots": {"bookmark_bar": {"type": "folder",
              "name": "Bookmarks bar", "children": [{"type": "url",
              "name": "Chrome bookmark", "url": ")") +
              kChromeBookmark + R"("}]}}, "version": 1})");
    {
      sql::Database db(sql::Database::Tag("Test"));
      ASSERT_TRUE(db.Open(profile.AppendASCII("History")));
      Exec(db,
           "CREATE TABLE urls(id INTEGER PRIMARY KEY AUTOINCREMENT, url "
           "LONGVARCHAR, title LONGVARCHAR, visit_count INTEGER DEFAULT 0 "
           "NOT NULL, typed_count INTEGER DEFAULT 0 NOT NULL, "
           "last_visit_time INTEGER NOT NULL, hidden INTEGER DEFAULT 0 NOT "
           "NULL)");
      sql::Statement row(db.GetUniqueStatement(
          "INSERT INTO urls (url, title, visit_count, typed_count, "
          "last_visit_time) VALUES (?, 'Chrome history', 3, 1, ?)"));
      row.BindString(0, kChromeHistory);
      row.BindString(1, ChromiumNow());
      ASSERT_TRUE(row.Run());
    }
    {
      sql::Database db(sql::Database::Tag("Test"));
      ASSERT_TRUE(db.Open(profile.AppendASCII("Login Data")));
      Exec(db,
           "CREATE TABLE logins (origin_url VARCHAR NOT NULL, action_url "
           "VARCHAR, username_element VARCHAR, username_value VARCHAR, "
           "password_element VARCHAR, password_value BLOB, signon_realm "
           "VARCHAR NOT NULL, blacklisted_by_user INTEGER NOT NULL, scheme "
           "INTEGER NOT NULL)");
      const std::string_view prefix = kPasswordPrefix;
      std::vector<uint8_t> password(prefix.begin(), prefix.end());
      std::vector<uint8_t> body;
      ASSERT_TRUE(base::HexStringToBytes(kHunter2, &body));
      password.insert(password.end(), body.begin(), body.end());
      sql::Statement row(db.GetUniqueStatement(
          "INSERT INTO logins VALUES (?, ?, 'user', 'ana', 'pass', ?, ?, 0, "
          "0)"));
      row.BindString(0, kChromeLogin);
      row.BindString(1, kChromeLogin);
      row.BindBlob(2, password);
      row.BindString(3, kChromeLogin);
      ASSERT_TRUE(row.Run());
    }
    Write(root_.GetPath().AppendASCII("Keychain/Chrome Safe Storage"),
          "peanuts\n");
  }

  // Chrome's settings (#647): in Preferences a custom default search engine,
  // a camera exception, a zoom level and the browser's own site engagement;
  // a third-party cookie block (primary "*"); in Web Data an address, an
  // IBAN and a card (a test number, encrypted with the
  // Safe Storage secret of WriteChrome()).
  void WriteChromeSettings() {
    const base::FilePath profile =
        root_.GetPath().AppendASCII(kChromeDir).AppendASCII("Default");
    Write(profile.AppendASCII("Preferences"), R"({
      "default_search_provider_data": {"template_url_data": {
        "short_name": "Kagi", "keyword": "kagi",
        "url": "https://kagi.example/search?q={searchTerms}",
        "prepopulate_id": 0}},
      "profile": {"content_settings": {"exceptions": {
        "media_stream_camera": {"https://meet.example:443,*": {
          "setting": 1}},
        "cookies": {"*,[*.]chat.example": {"setting": 2}},
        "site_engagement": {"https://meet.example:443,*": {
          "setting": {"rawScore": 3.0}}}}}},
      "partition": {"per_host_zoom_levels": {"x": {
        "docs.example": {"zoom_level": 2.0}}}}})");
    sql::Database db(sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(profile.AppendASCII("Web Data")));
    Exec(db,
         "CREATE TABLE addresses (guid VARCHAR PRIMARY KEY, record_type "
         "INTEGER, use_count INTEGER NOT NULL DEFAULT 0, use_date INTEGER "
         "NOT NULL DEFAULT 0, date_modified INTEGER NOT NULL DEFAULT 0, "
         "language_code VARCHAR, label VARCHAR)");
    Exec(db,
         "CREATE TABLE address_type_tokens (guid VARCHAR, type INTEGER, "
         "value VARCHAR, verification_status INTEGER DEFAULT 0, "
         "observations BLOB, PRIMARY KEY (guid, type))");
    Exec(db,
         "INSERT INTO addresses (guid, record_type, language_code) VALUES "
         "('6f2b3d1c-0a4e-4c7b-9d3e-2a1b0c9d8e7f', 0, 'en')");
    // NAME_FULL, ADDRESS_HOME_CITY, ADDRESS_HOME_COUNTRY.
    Exec(db,
         "INSERT INTO address_type_tokens (guid, type, value, "
         "verification_status) VALUES "
         "('6f2b3d1c-0a4e-4c7b-9d3e-2a1b0c9d8e7f', 7, 'Ana Example', 4), "
         "('6f2b3d1c-0a4e-4c7b-9d3e-2a1b0c9d8e7f', 33, 'Berlin', 4), "
         "('6f2b3d1c-0a4e-4c7b-9d3e-2a1b0c9d8e7f', 36, 'DE', 4)");
    Exec(db,
         "CREATE TABLE credit_cards (guid VARCHAR PRIMARY KEY, name_on_card "
         "VARCHAR, expiration_month INTEGER, expiration_year INTEGER, "
         "card_number_encrypted BLOB, date_modified INTEGER NOT NULL DEFAULT "
         "0, origin VARCHAR DEFAULT '', use_count INTEGER NOT NULL DEFAULT "
         "0, use_date INTEGER NOT NULL DEFAULT 0, billing_address_id "
         "VARCHAR, nickname VARCHAR)");
#if BUILDFLAG(IS_MAC)
    const std::vector<importer::PasswordKey> keys =
        importer::MacPasswordKeys("peanuts");
#else
    const std::vector<importer::PasswordKey> keys =
        importer::LinuxPasswordKeys("peanuts");
#endif
    const importer::PasswordKey& key = keys.back();
    static constexpr std::array<uint8_t, 16> kIv = {
        ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ',
        ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '};
    const auto encrypt = [&](std::string_view text) {
      std::vector<uint8_t> value(key.prefix.begin(), key.prefix.end());
      const std::vector<uint8_t> body =
          crypto::aes_cbc::Encrypt(key.key, kIv, base::as_byte_span(text));
      value.insert(value.end(), body.begin(), body.end());
      return value;
    };
    sql::Statement card(db.GetUniqueStatement(
        "INSERT INTO credit_cards (guid, name_on_card, expiration_month, "
        "expiration_year, card_number_encrypted) VALUES "
        "('c1', 'Ana Example', 12, 2031, ?)"));
    card.BindBlob(0, encrypt("4111111111111111"));
    ASSERT_TRUE(card.Run());
    Exec(db,
         "CREATE TABLE local_ibans (guid VARCHAR PRIMARY KEY, use_count "
         "INTEGER NOT NULL DEFAULT 0, use_date INTEGER NOT NULL DEFAULT 0, "
         "value_encrypted VARCHAR, nickname VARCHAR)");
    sql::Statement iban(db.GetUniqueStatement(
        "INSERT INTO local_ibans (guid, value_encrypted, nickname) VALUES "
        "('i1', ?, 'Rent')"));
    iban.BindBlob(0, encrypt("DE91100000000123456789"));
    ASSERT_TRUE(iban.Run());
  }

#if BUILDFLAG(IS_MAC)
  // Arc: a profile with a History; its Spaces, pinned tabs (one in a
  // folder) and Favorites in StorableSidebar.json.
  void WriteArc() {
    const base::FilePath arc = root_.GetPath().AppendASCII("Arc");
    Write(arc.AppendASCII("User Data/Default/Bookmarks"),
          R"({"roots": {}, "version": 1})");
    Write(arc.AppendASCII("StorableSidebar.json"),
          base::StrCat({R"({"sidebar": {"containers": [{"global": {}}, {
            "topAppsContainerIDs": [{"default": true}, "top"],
            "spaces": [
              "s", {"id": "s", "title": "Reading",
                    "profile": {"default": true},
                    "containerIDs": ["pinned", "p"],
                    "customInfo": {"iconType": {"emoji_v2": "\ud83d\udcda"}}},
              "s2", {"id": "s2", "title": "Work",
                     "containerIDs": ["pinned", "p2"]}],
            "items": [
              "top", {"id": "top", "childrenIds": ["fav"]},
              "fav", {"id": "fav", "title": "Favorite", "data": {"tab": {
                      "savedURL": ")",
                        kArcFavorite, R"("}}},
              "p", {"id": "p", "childrenIds": ["t", "f"]},
              "t", {"id": "t", "title": "Pinned", "data": {"tab": {
                    "savedURL": ")",
                        kArcPinned, R"("}}},
              "f", {"id": "f", "title": "Arc folder", "data": {"list": {}},
                    "childrenIds": ["ft"]},
              "ft", {"id": "ft", "data": {"tab": {
                     "savedURL": ")",
                        kArcFolderTab, R"(",
                     "savedTitle": "In a folder"}}},
              "p2", {"id": "p2", "childrenIds": ["w"]},
              "w", {"id": "w", "data": {"tab": {
                    "savedURL": ")",
                        kArcWork, R"("}}}]}]}})"}));
  }
#endif  // BUILDFLAG(IS_MAC)

  std::vector<SourceProfile> Detect() {
    ImporterList list;
    base::RunLoop run_loop;
    list.DetectSourceProfiles("en-US", /*include_interactive_profiles=*/true,
                              run_loop.QuitClosure());
    run_loop.Run();
    std::vector<SourceProfile> sources;
    for (size_t i = 0; i < list.count(); ++i) {
      sources.push_back(list.GetSourceProfileAt(i));
    }
    return sources;
  }

  SourceProfile Find(std::u16string_view name) {
    std::vector<SourceProfile> sources = Detect();
    const auto it =
        std::ranges::find(sources, name, &SourceProfile::importer_name);
    EXPECT_NE(it, sources.end()) << name;
    return it == sources.end() ? SourceProfile() : *it;
  }

  // Imports `items` from `source` as the import dialog does
  // (ImportDataHandler::StartImport), and waits for the end.
  // As Settings > Import starts it (ImportDataHandler::StartImport()), from
  // a settings page of `profile`: the window's unless given.
  std::vector<user_data_importer::ImportItem> Import(
      const SourceProfile& source,
      uint16_t items,
      Profile* profile = nullptr) {
    if (!profile) {
      profile = browser()->GetProfile();
    }
    bookmarks::test::WaitForBookmarkModelToLoad(
        BookmarkModelFactory::GetForBrowserContext(profile));
    base::RunLoop run_loop;
    ImportWaiter waiter(run_loop.QuitClosure());
    // Deletes itself at the end.
    auto* host = new ExternalProcessImporterHost();
    host->set_headless();
    host->set_observer(&waiter);
    host->StartImportSettings(source, profile, items,
                              new ProfileWriter(profile));
    run_loop.Run();
    return waiter.items_ended;
  }

  bool IsBookmarked(const char* url) {
    return BookmarkModelFactory::GetForBrowserContext(browser()->GetProfile())
        ->IsBookmarked(GURL(url));
  }

  KoanBrowserViewController* Controller() {
    return KoanBrowserViewController::From(
        BrowserView::GetBrowserViewForBrowser(browser()));
  }

  // The window's tab pinned on `url` (an Essential or a Space's pinned
  // tab), or null.
  tabs::TabInterface* PinnedTab(const char* url) {
    TabStripModel* model = browser()->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      tabs::TabInterface* tab = model->GetTabAtIndex(i);
      if (const KoanTabState* state = GetTabState(tab);
          state && state->pinned_url == GURL(url)) {
        return tab;
      }
    }
    return nullptr;
  }

  std::optional<tab_groups::TabGroupId> SpaceOf(tabs::TabInterface* tab) {
    return tab ? tab->GetGroup() : std::nullopt;
  }

  // Whether `url` is a tab of the window, pinned or not.
  bool HasTab(const char* url) {
    TabStripModel* model = browser()->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      if (model->GetWebContentsAt(i)->GetVisibleURL() == GURL(url)) {
        return true;
      }
    }
    return false;
  }

  // The URLs of the tabs in the entries of the list pref `pref`, each
  // entry's under `key` (koan.workspaces.list's "pinned", koan.folders.list's
  // "tabs").
  std::set<std::string> StoredUrls(const char* pref, const char* key) {
    std::set<std::string> urls;
    for (const base::Value& entry :
         browser()->GetProfile()->GetPrefs()->GetList(pref)) {
      const base::ListValue* tabs =
          entry.is_dict() ? entry.GetDict().FindList(key) : nullptr;
      if (!tabs) {
        continue;
      }
      for (const base::Value& tab : *tabs) {
        if (const std::string* url =
                tab.is_dict() ? tab.GetDict().FindString("url") : nullptr) {
          urls.insert(*url);
        }
      }
    }
    return urls;
  }

  bool InHistory(const char* url) {
    ui_test_utils::HistoryEnumerator history(browser()->GetProfile());
    return std::ranges::contains(history.urls(), GURL(url));
  }

  base::ScopedTempDir root_;
};

}  // namespace

// Koan's browsers come first in Chromium's list (the import dialog's and the
// welcome's), before upstream's; the bookmarks file stays last.
IN_PROC_BROWSER_TEST_F(KoanImportBrowserTest, ListsZenArcAndChrome) {
#if BUILDFLAG(IS_MAC)
  const std::vector<std::u16string> koan = {u"Arc", u"Google Chrome", u"Zen"};
#else
  const std::vector<std::u16string> koan = {u"Google Chrome", u"Zen"};
#endif
  const std::vector<SourceProfile> sources = Detect();
  ASSERT_GE(sources.size(), koan.size() + 1);
  std::vector<std::u16string> first;
  for (size_t i = 0; i < koan.size(); ++i) {
    first.push_back(sources[i].importer_name);
  }
  std::ranges::sort(first);
  EXPECT_EQ(koan, first);
  EXPECT_EQ(user_data_importer::TYPE_BOOKMARKS_FILE,
            sources.back().importer_type);
  for (size_t i = 0; i < koan.size(); ++i) {
    // Each profile is the only one of its browser: no profile name.
    EXPECT_TRUE(sources[i].profile.empty()) << sources[i].importer_name;
    EXPECT_TRUE(root_.GetPath().IsParent(sources[i].source_path));
  }
}

// The welcome's pick is listed first, so the import dialog opens on it.
IN_PROC_BROWSER_TEST_F(KoanImportBrowserTest, WelcomePickFirst) {
  importer::SetPreferredSource(Find(u"Google Chrome"));
  EXPECT_EQ(u"Google Chrome", Detect()[0].importer_name);
  importer::SetPreferredSource(Find(u"Zen"));
  EXPECT_EQ(u"Zen", Detect()[0].importer_name);
}

// Zen through Chromium's Firefox importer, given Zen's profile folder.
IN_PROC_BROWSER_TEST_F(KoanImportBrowserTest, ImportsZen) {
  const SourceProfile zen = Find(u"Zen");
  EXPECT_EQ(user_data_importer::TYPE_FIREFOX, zen.importer_type);
  // Passwords through NSS on Linux, as upstream offers Firefox's; never on
  // macOS.
  EXPECT_EQ(!BUILDFLAG(IS_MAC),
            !!(zen.services_supported & user_data_importer::PASSWORDS));
  const std::vector<user_data_importer::ImportItem> ended =
      Import(zen, user_data_importer::HISTORY | user_data_importer::FAVORITES);
  EXPECT_TRUE(std::ranges::contains(ended, user_data_importer::HISTORY));
  EXPECT_TRUE(std::ranges::contains(ended, user_data_importer::FAVORITES));
  EXPECT_TRUE(IsBookmarked(kZenBookmark));
  EXPECT_TRUE(InHistory(kZenHistory));
  // Without "Spaces and pinned tabs", no Space changes.
  EXPECT_THAT(SpaceNames(browser()), testing::ElementsAre(u"Space"));
  EXPECT_FALSE(PinnedTab(kZenPinned));
}

// Chrome: bookmarks, history and the saved password (its key from the test
// root, never the keychain).
IN_PROC_BROWSER_TEST_F(KoanImportBrowserTest, ImportsChrome) {
  const SourceProfile chrome = Find(u"Google Chrome");
  EXPECT_TRUE(importer::IsChromiumProfileSource(chrome));
  ASSERT_TRUE(chrome.services_supported & user_data_importer::PASSWORDS);
  const std::vector<user_data_importer::ImportItem> ended = Import(
      chrome, user_data_importer::HISTORY | user_data_importer::FAVORITES |
                  user_data_importer::PASSWORDS);
  EXPECT_EQ((std::vector<user_data_importer::ImportItem>{
                user_data_importer::HISTORY, user_data_importer::FAVORITES,
                user_data_importer::PASSWORDS}),
            ended);
  EXPECT_TRUE(IsBookmarked(kChromeBookmark));
  EXPECT_TRUE(InHistory(kChromeHistory));

  password_manager::PasswordStoreInterface* store =
      ProfilePasswordStoreFactory::GetForProfile(
          browser()->GetProfile(), ServiceAccessType::EXPLICIT_ACCESS)
          .get();
  ASSERT_TRUE(store);
  password_manager::PasswordStoreResultsObserver results;
  store->GetAutofillableLogins(results.GetWeakPtr());
  const auto logins = results.WaitForResults();
  ASSERT_EQ(1u, logins.size());
  EXPECT_EQ(kChromeLogin, logins[0].signon_realm);
  EXPECT_EQ(u"ana", logins[0].username_value);
}

// Chrome's settings (#647), alone: the default search engine, the camera
// exception (not the site engagement), the zoom level, the address and the
// card, reported as the search engines' item.
IN_PROC_BROWSER_TEST_F(KoanImportBrowserTest, ImportsChromeSettings) {
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    WriteChromeSettings();
  }
  Profile* profile = browser()->GetProfile();
  TemplateURLService* search =
      TemplateURLServiceFactory::GetForProfile(profile);
  search_test_utils::WaitForTemplateURLServiceToLoad(search);
  const SourceProfile chrome = Find(u"Google Chrome");
  ASSERT_TRUE(chrome.services_supported & importer::kSettingsImportItem);
  EXPECT_EQ(
      std::vector<user_data_importer::ImportItem>{
          user_data_importer::SEARCH_ENGINES},
      Import(chrome, importer::kSettingsImportItem));

  const TemplateURL* engine = search->GetDefaultSearchProvider();
  ASSERT_TRUE(engine);
  EXPECT_EQ(u"kagi", engine->keyword());
  EXPECT_EQ("https://kagi.example/search?q={searchTerms}", engine->url());

  HostContentSettingsMap* settings =
      HostContentSettingsMapFactory::GetForProfile(profile);
  const GURL meet("https://meet.example/");
  EXPECT_EQ(CONTENT_SETTING_ALLOW,
            settings->GetContentSetting(
                meet, meet, ContentSettingsType::MEDIASTREAM_CAMERA));
  EXPECT_EQ(CONTENT_SETTING_ASK,
            settings->GetContentSetting(meet, meet,
                                        ContentSettingsType::MEDIASTREAM_MIC));
  // Cookies of any site, embedded in chat.example: blocked.
  EXPECT_EQ(CONTENT_SETTING_BLOCK,
            settings->GetContentSetting(GURL("https://cdn.example/"),
                                        GURL("https://chat.example/"),
                                        ContentSettingsType::COOKIES));

  EXPECT_EQ(2.0, content::HostZoomMap::GetDefaultForBrowserContext(profile)
                     ->GetZoomLevelForHostAndScheme("https", "docs.example"));

  autofill::PersonalDataManager* data =
      autofill::PersonalDataManagerFactory::GetForBrowserContext(profile);
  ASSERT_TRUE(data);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !data->address_data_manager().GetProfiles().empty() &&
           !data->payments_data_manager().GetLocalCreditCards().empty() &&
           !data->payments_data_manager().GetLocalIbans().empty();
  }));
  const autofill::AutofillProfile* address =
      data->address_data_manager().GetProfiles()[0];
  EXPECT_EQ(u"Ana Example", address->GetRawInfo(autofill::NAME_FULL));
  EXPECT_EQ(u"Berlin", address->GetRawInfo(autofill::ADDRESS_HOME_CITY));
  // The card, as Settings shows it (masked).
  const autofill::CreditCard* card =
      data->payments_data_manager().GetLocalCreditCards()[0];
  EXPECT_EQ(u"1111", card->LastFourDigits());
  EXPECT_EQ(u"Ana Example", card->GetRawInfo(autofill::CREDIT_CARD_NAME_FULL));
  EXPECT_EQ(2031, card->expiration_year());
  EXPECT_EQ(u"Rent",
            data->payments_data_manager().GetLocalIbans()[0]->nickname());

  // Imported again: nothing twice.
  Import(chrome, importer::kSettingsImportItem);
  EXPECT_EQ(1u, data->address_data_manager().GetProfiles().size());
  EXPECT_EQ(1u, data->payments_data_manager().GetLocalCreditCards().size());
  EXPECT_EQ(1u, data->payments_data_manager().GetLocalIbans().size());
}

// The Preferences names the reader assumes are upstream's: the default
// partition's zoom key, and the default search engine's dictionary as
// DefaultSearchManager writes it.
IN_PROC_BROWSER_TEST_F(KoanImportBrowserTest, SettingsReaderMatchesUpstream) {
  EXPECT_EQ("x",
            ChromeZoomLevelPrefs::GetPartitionKeyForTesting(base::FilePath()));
  TemplateURLData data;
  data.SetShortName(u"Kagi");
  data.SetKeyword(u"kagi");
  data.SetURL("https://kagi.example/search?q={searchTerms}");
  data.prepopulate_id = 0;
  const std::optional<std::string> json = base::WriteJson(base::DictValue().Set(
      "default_search_provider_data",
      base::DictValue().Set("template_url_data",
                            TemplateURLDataToDictionary(data))));
  ASSERT_TRUE(json);
  const importer::PreferencesSettings settings =
      importer::ParsePreferences(*json);
  ASSERT_TRUE(settings.default_search);
  EXPECT_EQ(u"Kagi", settings.default_search->short_name);
  EXPECT_EQ(u"kagi", settings.default_search->keyword);
  EXPECT_EQ(data.url(), settings.default_search->url);
}

#if BUILDFLAG(IS_MAC)
// Arc without "Spaces and pinned tabs": its pinned tabs arrive as
// bookmarks, in a folder named after the Space, and no Space changes.
IN_PROC_BROWSER_TEST_F(KoanImportBrowserTest, ImportsArcPinnedTabs) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  Import(Find(u"Arc"), user_data_importer::FAVORITES);
  EXPECT_TRUE(IsBookmarked(kArcPinned));
  EXPECT_TRUE(IsBookmarked(kArcFavorite));
  EXPECT_THAT(SpaceNames(browser()), testing::ElementsAre(u"Space"));
  EXPECT_FALSE(PinnedTab(kArcPinned));
}

// Zen and Arc offer their Spaces (a session file, a sidebar); Chrome doesn't.
IN_PROC_BROWSER_TEST_F(KoanImportBrowserTest, OffersSpaces) {
  EXPECT_TRUE(Find(u"Zen").services_supported & importer::kSpacesImportItem);
  EXPECT_TRUE(Find(u"Arc").services_supported & importer::kSpacesImportItem);
  EXPECT_FALSE(Find(u"Google Chrome").services_supported &
               importer::kSpacesImportItem);
}
#endif  // BUILDFLAG(IS_MAC)

#if BUILDFLAG(IS_MAC)
// Arc's Spaces as Koan's: the first takes the window's untouched Space, the
// others come after it; their pinned tabs and folders, unloaded at their
// pinned URL; the Favorites as Essentials. The window stays on its tab.
IN_PROC_BROWSER_TEST_F(KoanImportBrowserTest, ImportsArcSpaces) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  KoanWorkspaceController* spaces = GetSpaces(browser());
  ASSERT_TRUE(spaces);
  tabs::TabInterface* active = browser()->GetTabStripModel()->GetActiveTab();
  // Reported as the bookmarks' item: the import dialog counts an import that
  // ended no item as failed.
  EXPECT_EQ(
      std::vector<user_data_importer::ImportItem>{
          user_data_importer::FAVORITES},
      Import(Find(u"Arc"), importer::kSpacesImportItem));
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  EXPECT_THAT(SpaceNames(browser()), testing::ElementsAre(u"Reading", u"Work"));
  const std::vector<KoanWorkspaceController::SpaceInfo> infos =
      spaces->GetSpaces();
  EXPECT_EQ(u"\U0001F4DA", infos[0].icon);
  EXPECT_TRUE(infos[0].active);
  EXPECT_EQ(active, browser()->GetTabStripModel()->GetActiveTab());

  tabs::TabInterface* favorite = PinnedTab(kArcFavorite);
  ASSERT_TRUE(favorite);
  EXPECT_TRUE(favorite->IsPinned());
  EXPECT_TRUE(IsPendingTab(favorite));

  tabs::TabInterface* pinned = PinnedTab(kArcPinned);
  ASSERT_TRUE(pinned);
  EXPECT_TRUE(IsPinnedInSpace(pinned));
  EXPECT_EQ(infos[0].id, SpaceOf(pinned));
  EXPECT_EQ(u"Pinned", pinned->GetContents()->GetTitle());
  EXPECT_TRUE(IsPendingTab(pinned));
  EXPECT_EQ(infos[1].id, SpaceOf(PinnedTab(kArcWork)));

  KoanFolderController* folders = Controller()->folders();
  ASSERT_TRUE(folders && folders->IsEnabled());
  const std::vector<KoanFolderController::Entry> entries =
      folders->GetFolders(infos[0].id);
  ASSERT_EQ(1u, entries.size());
  const KoanFolder* folder = folders->GetFolder(entries[0].id);
  ASSERT_TRUE(folder);
  EXPECT_EQ(u"Arc folder", folder->name);
  // Zen's import shows Arc's folders collapsed.
  EXPECT_TRUE(folder->collapsed);
  tabs::TabInterface* in_folder = PinnedTab(kArcFolderTab);
  ASSERT_TRUE(in_folder);
  EXPECT_EQ(entries[0].id, folders->GetFolderOf(in_folder));
  EXPECT_EQ(u"In a folder", in_folder->GetContents()->GetTitle());

  // Not as bookmarks too.
  EXPECT_FALSE(IsBookmarked(kArcPinned));

  // Kept for a start that restores no session, though they never loaded:
  // the Space's pinned tab with its Space, the folder's with its folder.
  EXPECT_TRUE(base::test::RunUntil([&] {
    return StoredUrls(prefs::kWorkspaceList, "pinned").contains(kArcPinned) &&
           StoredUrls(prefs::kFolderList, "tabs").contains(kArcFolderTab);
  }));
}
#endif  // BUILDFLAG(IS_MAC)

// Zen's Spaces alone (no utility process): its Spaces, Essentials, pinned
// tabs with their labels and folders; never its unpinned tabs.
IN_PROC_BROWSER_TEST_F(KoanImportBrowserTest, ImportsZenSpaces) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  KoanWorkspaceController* spaces = GetSpaces(browser());
  ASSERT_TRUE(spaces);
  EXPECT_EQ(
      std::vector<user_data_importer::ImportItem>{
          user_data_importer::FAVORITES},
      Import(Find(u"Zen"), importer::kSpacesImportItem));
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  EXPECT_THAT(SpaceNames(browser()),
              testing::ElementsAre(u"Zen Work", u"Zen Play"));
  const std::vector<KoanWorkspaceController::SpaceInfo> infos =
      spaces->GetSpaces();
  EXPECT_EQ(u"\U0001F9D8", infos[0].icon);
  // Zen's theme.
  EXPECT_FALSE(infos[0].theme.is_default());
  EXPECT_TRUE(infos[1].theme.is_default());

  tabs::TabInterface* essential = PinnedTab(kZenEssential);
  ASSERT_TRUE(essential);
  EXPECT_TRUE(essential->IsPinned());
  tabs::TabInterface* pinned = PinnedTab(kZenPinned);
  ASSERT_TRUE(pinned);
  EXPECT_TRUE(IsPinnedInSpace(pinned));
  EXPECT_EQ(infos[0].id, SpaceOf(pinned));
  EXPECT_EQ(u"Label", GetTabState(pinned)->custom_title);
  EXPECT_EQ(infos[1].id, SpaceOf(PinnedTab(kZenPlay)));

  KoanFolderController* folders = Controller()->folders();
  ASSERT_TRUE(folders);
  const std::vector<KoanFolderController::Entry> entries =
      folders->GetFolders(infos[0].id);
  ASSERT_EQ(1u, entries.size());
  EXPECT_EQ(u"Zen folder", folders->GetFolder(entries[0].id)->name);
  EXPECT_FALSE(folders->GetFolder(entries[0].id)->collapsed);
  EXPECT_EQ(entries[0].id, folders->GetFolderOf(PinnedTab(kZenFolderTab)));

  EXPECT_FALSE(HasTab(kZenUnpinned));
}

// Zen's Spaces next to its bookmarks (Chromium's Firefox importer brings
// those, Koan the Spaces).
IN_PROC_BROWSER_TEST_F(KoanImportBrowserTest, ImportsZenSpacesAndBookmarks) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const std::vector<user_data_importer::ImportItem> ended =
      Import(Find(u"Zen"),
             user_data_importer::FAVORITES | importer::kSpacesImportItem);
  EXPECT_TRUE(std::ranges::contains(ended, user_data_importer::FAVORITES));
  EXPECT_TRUE(IsBookmarked(kZenBookmark));
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  EXPECT_THAT(SpaceNames(browser()),
              testing::ElementsAre(u"Zen Work", u"Zen Play"));
  EXPECT_TRUE(base::test::RunUntil([&] { return !!PinnedTab(kZenPinned); }));
}

// Only what was asked for.
IN_PROC_BROWSER_TEST_F(KoanImportBrowserTest, ImportsOnlyTheItemsAsked) {
  Import(Find(u"Google Chrome"), user_data_importer::FAVORITES);
  EXPECT_TRUE(IsBookmarked(kChromeBookmark));
  EXPECT_FALSE(InHistory(kChromeHistory));
}

// Chrome's open windows and tabs (#646), from the session file Chrome wrote
// when it last quit (written here with upstream's own writer): two windows,
// a pinned tab, a tab group and a tab with back history.
class KoanOpenTabsImportBrowserTest : public KoanImportBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    KoanImportBrowserTest::SetUpOnMainThread();
    base::ScopedAllowBlockingForTesting allow_blocking;
    // "Person 1" as Chrome names a profile: not a name the user gave.
    Write(root_.GetPath().AppendASCII(kChromeDir).AppendASCII("Local State"),
          R"({"profile": {"last_used": "Default", "info_cache": {"Default":
              {"name": "Person 1", "is_using_default_name": true}}}})");
    std::vector<std::unique_ptr<sessions::SessionCommand>> commands;
    // A tab on `urls`, the last one current and titled `title` in the
    // session (none: as Chromium often saves a navigation, #698).
    const auto tab = [&](SessionID window, int index,
                         std::vector<const char*> urls,
                         std::u16string title = std::u16string()) {
      const SessionID id = SessionID::NewUnique();
      commands.push_back(sessions::CreateSetTabWindowCommand(window, id));
      commands.push_back(sessions::CreateSetTabIndexInWindowCommand(id, index));
      for (size_t i = 0; i < urls.size(); ++i) {
        sessions::SerializedNavigationEntry navigation;
        navigation.set_index(static_cast<int>(i));
        navigation.set_virtual_url(GURL(urls[i]));
        if (i + 1 == urls.size()) {
          navigation.set_title(title);
        }
        commands.push_back(
            sessions::CreateUpdateTabNavigationCommand(id, navigation));
      }
      commands.push_back(sessions::CreateSetSelectedNavigationIndexCommand(
          id, static_cast<int>(urls.size()) - 1));
      return id;
    };
    const SessionID main = SessionID::NewUnique();
    commands.push_back(sessions::CreateSetWindowTypeCommand(
        main, sessions::SessionWindow::TYPE_NORMAL));
    commands.push_back(sessions::CreatePinnedStateCommand(
        tab(main, 0, {kOpenPinned}, kOpenPinnedTitle), true));
    tab(main, 1, {kOpenBack, kOpenHistory});
    const tab_groups::TabGroupId group = tab_groups::TabGroupId::GenerateNew();
    commands.push_back(
        sessions::CreateTabGroupCommand(tab(main, 2, {kOpenGrouped}), group));
    const tab_groups::TabGroupVisualData visual_data(
        u"Reading", tab_groups::TabGroupColorId::kBlue);
    commands.push_back(
        sessions::CreateTabGroupMetadataUpdateCommand(group, &visual_data));
    tab(main, 3, {kOpenSelected});
    commands.push_back(sessions::CreateSetSelectedTabInWindowCommand(main, 3));
    const SessionID other = SessionID::NewUnique();
    commands.push_back(sessions::CreateSetWindowTypeCommand(
        other, sessions::SessionWindow::TYPE_NORMAL));
    tab(other, 0, {kOpenOther});
    commands.push_back(sessions::CreateSetActiveWindowCommand(main));
    auto backend = base::MakeRefCounted<sessions::CommandStorageBackend>(
        base::SequencedTaskRunner::GetCurrentDefault(),
        root_.GetPath().AppendASCII(kChromeDir).AppendASCII("Default"),
        sessions::CommandStorageManager::SessionType::kSessionRestore,
        /*encryptor=*/nullptr);
    backend->AppendCommands(std::move(commands), /*truncate=*/true,
                            base::DoNothing());
  }

  static constexpr char kOpenPinned[] = "https://open-pinned.example/";
  static constexpr char16_t kOpenPinnedTitle[] = u"Pinned, from the session";
  static constexpr char kOpenBack[] = "https://open-back.example/";
  static constexpr char kOpenHistory[] = "https://open-history.example/";
  // Untitled in the session; Chrome's History has its title ("Chrome
  // history").
  static constexpr char kOpenGrouped[] = "https://chrome-history.example/";
  static constexpr char kOpenSelected[] = "https://open-selected.example/";
  static constexpr char kOpenOther[] = "https://open-other.example/";
};

// The one profile's tabs in the window's own Space, which keeps its name
// (Chrome's "Person 1" isn't the user's): the pinned tab pinned, the group as
// a folder, then every window's other tabs in order as ordinary tabs,
// unloaded but the selected one.
IN_PROC_BROWSER_TEST_F(KoanOpenTabsImportBrowserTest, ImportsOpenTabs) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const SourceProfile chrome = Find(u"Google Chrome");
  ASSERT_TRUE(chrome.services_supported & importer::kOpenTabsImportItem);
  Import(chrome, importer::kOpenTabsImportItem);
  EXPECT_THAT(SpaceNames(browser()), testing::ElementsAre(u"Space"));
  KoanWorkspaceController* spaces = GetSpaces(browser());
  ASSERT_TRUE(spaces);
  const tab_groups::TabGroupId space = spaces->GetSpaces()[0].id;

  TabStripModel* model = browser()->GetTabStripModel();
  std::vector<std::string> urls;
  const gfx::Range range = model->group_model()->GetTabGroup(space)->ListTabs();
  for (size_t i = range.start(); i < range.end(); ++i) {
    urls.push_back(
        model->GetWebContentsAt(static_cast<int>(i))->GetVisibleURL().spec());
  }
  // The window's own tab stays after them.
  ASSERT_GE(urls.size(), 5u);
  urls.resize(5);
  EXPECT_EQ(urls,
            (std::vector<std::string>{kOpenPinned, kOpenGrouped, kOpenHistory,
                                      kOpenSelected, kOpenOther}));

  tabs::TabInterface* pinned = PinnedTab(kOpenPinned);
  ASSERT_TRUE(pinned);
  EXPECT_TRUE(IsPinnedInSpace(pinned));
  EXPECT_EQ(space, SpaceOf(pinned));
  KoanFolderController* folders = Controller()->folders();
  ASSERT_TRUE(folders);
  const std::vector<KoanFolderController::Entry> entries =
      folders->GetFolders(space);
  ASSERT_EQ(1u, entries.size());
  EXPECT_EQ(u"Reading", folders->GetFolder(entries[0].id)->name);
  EXPECT_EQ(entries[0].id, folders->GetFolderOf(PinnedTab(kOpenGrouped)));
  // The other window's tab is an ordinary tab.
  EXPECT_FALSE(PinnedTab(kOpenOther));

  // The open tab keeps its back history and isn't pinned.
  tabs::TabInterface* history_tab =
      model->GetTabAtIndex(static_cast<int>(range.start()) + 2);
  EXPECT_FALSE(IsPinnedInSpace(history_tab));
  EXPECT_EQ(2, history_tab->GetContents()->GetController().GetEntryCount());
  // The selected tab is the window's now.
  EXPECT_EQ(GURL(kOpenSelected),
            model->GetActiveWebContents()->GetVisibleURL());
}

// Imported pinned tabs show their titles before they load (#698): the
// session's, else the one the profile's history has for the page.
IN_PROC_BROWSER_TEST_F(KoanOpenTabsImportBrowserTest, PinnedTitlesBeforeLoad) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  Import(Find(u"Google Chrome"), importer::kOpenTabsImportItem);
  tabs::TabInterface* pinned = PinnedTab(kOpenPinned);
  ASSERT_TRUE(pinned);
  EXPECT_TRUE(pinned->GetContents()->GetController().NeedsReload());
  EXPECT_EQ(kOpenPinnedTitle, pinned->GetContents()->GetTitle());
  tabs::TabInterface* grouped = PinnedTab(kOpenGrouped);
  ASSERT_TRUE(grouped);
  EXPECT_TRUE(grouped->GetContents()->GetController().NeedsReload());
  EXPECT_EQ(u"Chrome history", grouped->GetContents()->GetTitle());
}

// Helium with two profiles (#656): "Personal" (Default, the main one) and
// "Work" (Profile 1, the last used), each with a bookmark, a page of history
// and a saved password.
class KoanHeliumProfilesImportBrowserTest : public KoanImportBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    // Not the other browsers' fixtures: this Helium only.
    InProcessBrowserTest::SetUpOnMainThread();
    base::ScopedAllowBlockingForTesting allow_blocking;
    const base::FilePath helium = root_.GetPath().AppendASCII(kHeliumDir);
    Write(helium.AppendASCII("Local State"),
          R"({"profile": {"last_used": "Profile 1",
              "profiles_order": ["Default", "Profile 1"],
              "info_cache": {"Default": {"name": "Personal"},
                             "Profile 1": {"name": "Work"}}}})");
    WriteChromiumProfile(helium.AppendASCII("Default"), kPersonalBookmark,
                         kPersonalHistory, kPersonalLogin, "ana");
    WriteChromiumProfile(helium.AppendASCII("Profile 1"), kWorkBookmark,
                         kWorkHistory, kWorkLogin, "bo");
    Write(
        root_.GetPath().AppendASCII("Keychain").AppendASCII(kHeliumSafeStorage),
        "peanuts\n");
  }

  SourceProfile AllProfiles() {
    for (const SourceProfile& source : Detect()) {
      if (source.importer_name == u"Helium" &&
          source.profile == importer::kAllProfilesName) {
        return source;
      }
    }
    ADD_FAILURE() << "no Helium \"All profiles\"";
    return SourceProfile();
  }

  Profile* profile() { return browser()->GetProfile(); }

  // The user container named `name`, Serialize()d, or empty.
  std::string ContainerNamed(std::u16string_view name) {
    const std::optional<containers::ContainerId> id =
        containers::FindUserContainer(
            profile()->GetPrefs()->GetList(prefs::kUserContainers), name);
    return id ? containers::Serialize(*id) : std::string();
  }

  // The pages with a visit tagged `app_id` (empty: Koan's Default's).
  std::set<GURL> Pages(const std::string& app_id) {
    history::QueryOptions options;
    options.duplicate_policy = history::QueryOptions::KEEP_ALL_DUPLICATES;
    options.app_id = app_id;
    base::test::TestFuture<history::QueryResults> results;
    base::CancelableTaskTracker tracker;
    HistoryServiceFactory::GetForProfile(profile(),
                                         ServiceAccessType::EXPLICIT_ACCESS)
        ->QueryHistory(u"", options, results.GetCallback(), &tracker);
    std::set<GURL> pages;
    for (const history::URLResult& result : results.Take()) {
      pages.insert(result.url());
    }
    return pages;
  }

  // Waits for window sync's id of `space`.
  std::string SyncIdOf(const tab_groups::TabGroupId& space) {
    KoanWindowSyncClient* client = Controller()->window_sync();
    EXPECT_TRUE(base::test::RunUntil(
        [&] { return client && !client->GetSpaceSyncId(space).empty(); }));
    return client ? client->GetSpaceSyncId(space) : std::string();
  }

  const bookmarks::BookmarkNode* Bookmark(const char* url) {
    return BookmarkModelFactory::GetForBrowserContext(profile())
        ->GetMostRecentlyAddedUserNodeForURL(GURL(url));
  }

  std::set<std::string> SavedLoginRealms() {
    password_manager::PasswordStoreInterface* store =
        ProfilePasswordStoreFactory::GetForProfile(
            profile(), ServiceAccessType::EXPLICIT_ACCESS)
            .get();
    password_manager::PasswordStoreResultsObserver results;
    store->GetAutofillableLogins(results.GetWeakPtr());
    std::set<std::string> realms;
    for (const auto& login : results.WaitForResults()) {
      realms.insert(login.signon_realm);
    }
    return realms;
  }
};

// "All profiles" with the Spaces: each source profile's history in the Koan
// profile of its Space, so that Space's URL bar suggests it and the other's
// doesn't; its bookmarks in its Space; the shared items (passwords) in the
// one store. Each Koan profile is made for it, filled by the pre-open hook
// before it is listed.
IN_PROC_BROWSER_TEST_F(KoanHeliumProfilesImportBrowserTest,
                       EachProfileIntoItsKoanProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  KoanWorkspaceController* spaces = GetSpaces(browser());
  ASSERT_TRUE(spaces);
  SyncIdOf(*spaces->GetActiveSpace());
  const base::FilePath helium = root_.GetPath().AppendASCII(kHeliumDir);
  struct PreOpen {
    base::FilePath source;
    base::FilePath storage;
    bool storage_existed = false;
  };
  std::vector<PreOpen> pre_open;
  // Whether the user's list had any profile at each step (UI thread only).
  std::vector<bool> listed;
  PrefService* prefs = profile()->GetPrefs();
  importer::SetPreOpenObserverForTesting(base::BindLambdaForTesting(
      [&](const base::FilePath& source, const base::FilePath& storage) {
        // On the thread pool, as an item's step would: leaves a file.
        pre_open.push_back({.source = source,
                            .storage = storage,
                            .storage_existed = base::PathExists(storage)});
        ASSERT_TRUE(base::CreateDirectory(storage));
        ASSERT_TRUE(base::WriteFile(storage.AppendASCII("koan-pre-open"), ""));
        // Whether the user's list has a profile yet, read on the UI thread
        // before the import's reply to these steps (which lists them).
        content::GetUIThreadTaskRunner({})->PostTask(
            FROM_HERE, base::BindLambdaForTesting([&] {
              listed.push_back(!containers::ParseUserContainers(
                                    prefs->GetList(prefs::kUserContainers))
                                    .empty());
            }));
      }));
  const std::vector<user_data_importer::ImportItem> ended =
      Import(AllProfiles(),
             user_data_importer::HISTORY | user_data_importer::FAVORITES |
                 user_data_importer::PASSWORDS | importer::kSpacesImportItem);
  importer::SetPreOpenObserverForTesting({});
  // One import, each item once for every profile.
  EXPECT_EQ((std::vector<user_data_importer::ImportItem>{
                user_data_importer::HISTORY, user_data_importer::FAVORITES,
                user_data_importer::PASSWORDS}),
            ended);

  // A Koan profile and Space each, the main profile's too, in Local State's
  // order (Work, the last used, took the window's untouched Space).
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  EXPECT_THAT(SpaceNames(browser()),
              testing::ElementsAre(u"Work", u"Personal"));
  EXPECT_EQ(2u, containers::ParseUserContainers(
                    prefs->GetList(prefs::kUserContainers))
                    .size());
  const std::string work = ContainerNamed(u"Work");
  const std::string personal = ContainerNamed(u"Personal");
  ASSERT_FALSE(work.empty());
  ASSERT_FALSE(personal.empty());
  const std::vector<KoanWorkspaceController::SpaceInfo> infos =
      spaces->GetSpaces();
  ASSERT_EQ(2u, infos.size());
  EXPECT_EQ(work, infos[0].container);
  EXPECT_EQ(personal, infos[1].container);

  // The pre-open hook: once per new Koan profile, before it was listed or
  // its storage existed, at the folder its storage partition then opened in.
  ASSERT_EQ(2u, pre_open.size());
  EXPECT_EQ(helium.AppendASCII("Profile 1"), pre_open[0].source);
  EXPECT_EQ(helium.AppendASCII("Default"), pre_open[1].source);
  for (const PreOpen& step : pre_open) {
    EXPECT_FALSE(step.storage_existed);
  }
  EXPECT_EQ((std::vector<bool>{false, false}), listed);
  const base::FilePath work_storage =
      profile()
          ->GetStoragePartition(importer::PartitionConfigOf(
              profile(), importer::ImportTarget{.container = work}))
          ->GetPath();
  EXPECT_EQ(work_storage, pre_open[0].storage);
  EXPECT_EQ(work_storage, importer::StorageDirOf(profile(), work));
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    EXPECT_TRUE(base::PathExists(work_storage.AppendASCII("koan-pre-open")));
  }

  // History: each page is its own Koan profile's; the URL bar of Work's
  // Space suggests Work's page and not Personal's, and the reverse.
  const std::set<GURL> in_work =
      Pages(containers::HistoryAppIdForProfile(work));
  const std::set<GURL> in_personal =
      Pages(containers::HistoryAppIdForProfile(personal));
  EXPECT_TRUE(in_work.contains(GURL(kWorkHistory)));
  EXPECT_FALSE(in_work.contains(GURL(kPersonalHistory)));
  EXPECT_TRUE(in_personal.contains(GURL(kPersonalHistory)));
  EXPECT_FALSE(in_personal.contains(GURL(kWorkHistory)));
  EXPECT_FALSE(Pages("").contains(GURL(kWorkHistory)));
  SpaceHistoryIndex* index = SpaceHistoryIndex::For(profile());
  ASSERT_TRUE(index);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return index->loaded() && index->ShowsPage(GURL(kWorkHistory), work) &&
           index->ShowsPage(GURL(kPersonalHistory), personal);
  }));
  EXPECT_FALSE(index->ShowsPage(GURL(kWorkHistory), personal));
  EXPECT_FALSE(index->ShowsPage(GURL(kPersonalHistory), work));
  EXPECT_FALSE(index->ShowsPage(GURL(kWorkHistory), ""));

  // Bookmarks (shared): each on the bar, no folder per profile, shown in its
  // own profile's Space only (bookmarks per Space).
  const bookmarks::BookmarkNode* bar =
      BookmarkModelFactory::GetForBrowserContext(profile())
          ->bookmark_bar_node();
  const bookmarks::BookmarkNode* personal_bookmark =
      Bookmark(kPersonalBookmark);
  const bookmarks::BookmarkNode* work_bookmark = Bookmark(kWorkBookmark);
  ASSERT_TRUE(personal_bookmark);
  ASSERT_TRUE(work_bookmark);
  EXPECT_EQ(bar, personal_bookmark->parent());
  EXPECT_EQ(bar, work_bookmark->parent());
  EXPECT_EQ(std::vector<std::string>{SyncIdOf(infos[0].id)},
            KoanBookmarkSpaces::GetSpaces(work_bookmark));
  EXPECT_EQ(std::vector<std::string>{SyncIdOf(infos[1].id)},
            KoanBookmarkSpaces::GetSpaces(personal_bookmark));

  // Passwords are the Chromium profile's, which every Koan profile shares:
  // both profiles' in the one store, asked for one key.
  EXPECT_EQ((std::set<std::string>{kPersonalLogin, kWorkLogin}),
            SavedLoginRealms());
}

// Without the Spaces, history still goes to each profile's Koan profile
// (made for it); the bookmarks, with no Space to show them in, come in a
// folder per profile.
IN_PROC_BROWSER_TEST_F(KoanHeliumProfilesImportBrowserTest,
                       HistoryWithoutSpaces) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  Import(AllProfiles(),
         user_data_importer::HISTORY | user_data_importer::FAVORITES);
  EXPECT_THAT(SpaceNames(browser()), testing::ElementsAre(u"Space"));
  const std::string work = ContainerNamed(u"Work");
  ASSERT_FALSE(work.empty());
  EXPECT_TRUE(Pages(containers::HistoryAppIdForProfile(work))
                  .contains(GURL(kWorkHistory)));
  EXPECT_FALSE(Pages("").contains(GURL(kWorkHistory)));
  ASSERT_TRUE(Bookmark(kPersonalBookmark));
  ASSERT_TRUE(Bookmark(kWorkBookmark));
  EXPECT_EQ(u"Personal", Bookmark(kPersonalBookmark)->parent()->GetTitle());
  EXPECT_EQ(u"Work", Bookmark(kWorkBookmark)->parent()->GetTitle());
  EXPECT_TRUE(KoanBookmarkSpaces::GetSpaces(Bookmark(kWorkBookmark)).empty());
}

// Only shared items: no Koan profile is made, everything in the one profile.
IN_PROC_BROWSER_TEST_F(KoanHeliumProfilesImportBrowserTest,
                       SharedItemsMakeNoProfile) {
  Import(AllProfiles(),
         user_data_importer::FAVORITES | user_data_importer::PASSWORDS);
  EXPECT_TRUE(containers::ParseUserContainers(
                  profile()->GetPrefs()->GetList(prefs::kUserContainers))
                  .empty());
  EXPECT_TRUE(Bookmark(kWorkBookmark));
  EXPECT_EQ((std::set<std::string>{kPersonalLogin, kWorkLogin}),
            SavedLoginRealms());
}

#if BUILDFLAG(IS_MAC)
// Arc (macOS only: none on Linux) with two profiles (#481), from the fixture
// folder src/test/data/arc_import (README.md there): "Personal" (Default) and
// "Work" (Profile 1), Spaces in both, link rules.
class KoanArcProfilesImportBrowserTest : public KoanImportBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    // Not the other browsers' fixtures: this Arc only.
    InProcessBrowserTest::SetUpOnMainThread();
    base::ScopedAllowBlockingForTesting allow_blocking;
    base::FilePath source_root;
    ASSERT_TRUE(
        base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &source_root));
    ASSERT_TRUE(base::CopyDirectory(
        source_root.AppendASCII("koan/test/data/arc_import/Arc"),
        root_.GetPath(), /*recursive=*/true));
  }

  SourceProfile FindProfile(std::u16string_view profile) {
    for (const SourceProfile& source : Detect()) {
      if (source.importer_name == u"Arc" && source.profile == profile) {
        return source;
      }
    }
    ADD_FAILURE() << "no such Arc profile";
    return SourceProfile();
  }

  PrefService* prefs() { return browser()->GetProfile()->GetPrefs(); }

  std::vector<containers::UserContainer> UserContainers() {
    return containers::ParseUserContainers(
        prefs()->GetList(prefs::kUserContainers));
  }

  // The user container named `name`, Serialize()d, or empty.
  std::string ContainerNamed(std::string_view name) {
    for (const containers::UserContainer& container : UserContainers()) {
      if (container.name == name) {
        return containers::Serialize(container.id);
      }
    }
    return std::string();
  }

  // The container a pinned tab restores into once it loads.
  std::string TabContainer(const char* url) {
    tabs::TabInterface* tab = PinnedTab(url);
    return tab ? GetTabSessionData(tab->GetContents(),
                                   containers::kContainerSessionKey)
               : "no tab";
  }

  std::u16string BookmarkFolderOf(const char* url) {
    const bookmarks::BookmarkNode* node =
        BookmarkModelFactory::GetForBrowserContext(browser()->GetProfile())
            ->GetMostRecentlyAddedUserNodeForURL(GURL(url));
    return node && node->parent() ? node->parent()->GetTitle()
                                  : u"not bookmarked";
  }
};

// "All profiles" first, then each profile by its name; every Arc entry
// offers the Spaces and says they have their own profiles.
IN_PROC_BROWSER_TEST_F(KoanArcProfilesImportBrowserTest, ListsAllProfiles) {
  const std::vector<SourceProfile> sources = Detect();
  ASSERT_GE(sources.size(), 3u);
  EXPECT_EQ(importer::kAllProfilesName, sources[0].profile);
  EXPECT_EQ(root_.GetPath().AppendASCII("Arc/User Data"),
            sources[0].source_path);
  // Local State's last used profile first.
  EXPECT_EQ(u"Work", sources[1].profile);
  EXPECT_EQ(u"Personal", sources[2].profile);
  for (size_t i = 0; i < 3; ++i) {
    EXPECT_TRUE(sources[i].services_supported & importer::kSpacesImportItem);
    EXPECT_TRUE(sources[i].services_supported & importer::kSpaceProfilesNote);
  }
}

// One run brings every profile: the Work profile made (Personal is the
// Default), each Space and Favorite in its own, Arc's link rules as routes
// and its default for links from other apps, and both profiles' bookmarks
// in a folder each.
IN_PROC_BROWSER_TEST_F(KoanArcProfilesImportBrowserTest, ImportsEveryProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  EXPECT_TRUE(UserContainers().empty());
  const std::vector<user_data_importer::ImportItem> ended =
      Import(FindProfile(importer::kAllProfilesName),
             user_data_importer::FAVORITES | importer::kSpacesImportItem);
  EXPECT_TRUE(std::ranges::contains(ended, user_data_importer::FAVORITES));
  ASSERT_TRUE(WaitForSpaceCount(browser(), 3));
  EXPECT_THAT(SpaceNames(browser()),
              testing::ElementsAre(u"Home", u"Projects", u"Clients"));

  // One profile made, for Work.
  const std::vector<containers::UserContainer> made = UserContainers();
  ASSERT_EQ(1u, made.size());
  EXPECT_EQ("Work", made[0].name);
  const std::string work = ContainerNamed("Work");

  const std::vector<KoanWorkspaceController::SpaceInfo> infos =
      GetSpaces(browser())->GetSpaces();
  ASSERT_EQ(3u, infos.size());
  EXPECT_EQ("", infos[0].container);
  EXPECT_EQ(work, infos[1].container);
  EXPECT_EQ(work, infos[2].container);
  // The tabs load in their Space's profile; so do the Favorites.
  EXPECT_EQ("", TabContainer("https://home-pinned.example/"));
  EXPECT_EQ(work, TabContainer("https://projects-pinned.example/"));
  EXPECT_EQ(work, TabContainer("https://spec.example/"));
  EXPECT_EQ(work, TabContainer("https://clients-pinned.example/"));
  EXPECT_EQ("", TabContainer("https://personal-favorite.example/"));
  EXPECT_EQ(work, TabContainer("https://work-favorite.example/"));
  EXPECT_TRUE(PinnedTab("https://work-favorite.example/")->IsPinned());
  EXPECT_FALSE(HasTab("https://unpinned.example/"));

  // The routes Koan can take, to the Spaces by name.
  EXPECT_EQ((std::vector<SpaceRoute>{{.reference = "git.example",
                                      .match = SpaceRouteMatch::kContains,
                                      .space = u"Projects"},
                                     {.reference = "mail.example/inbox",
                                      .match = SpaceRouteMatch::kEqualTo,
                                      .space = u"Home"}}),
            ParseSpaceRoutes(prefs()->GetList(prefs::kSpaceRoutes)));
  EXPECT_EQ("Home", prefs()->GetString(prefs::kSpaceRoutingExternalDefault));

  // Bookmarks of both profiles on the bar, each in its profile's Spaces
  // (#656): Home's, and Projects' and Clients'.
  bookmarks::BookmarkModel* model =
      BookmarkModelFactory::GetForBrowserContext(browser()->GetProfile());
  const bookmarks::BookmarkNode* personal =
      model->GetMostRecentlyAddedUserNodeForURL(
          GURL("https://personal-bookmark.example/"));
  const bookmarks::BookmarkNode* work_bookmark =
      model->GetMostRecentlyAddedUserNodeForURL(
          GURL("https://work-bookmark.example/"));
  ASSERT_TRUE(personal);
  ASSERT_TRUE(work_bookmark);
  EXPECT_EQ(model->bookmark_bar_node(), personal->parent());
  EXPECT_EQ(model->bookmark_bar_node(), work_bookmark->parent());
  KoanWindowSyncClient* client = Controller()->window_sync();
  ASSERT_TRUE(client);
  EXPECT_EQ(std::vector<std::string>{client->GetSpaceSyncId(infos[0].id)},
            KoanBookmarkSpaces::GetSpaces(personal));
  EXPECT_EQ((std::vector<std::string>{client->GetSpaceSyncId(infos[1].id),
                                      client->GetSpaceSyncId(infos[2].id)}),
            KoanBookmarkSpaces::GetSpaces(work_bookmark));
}

// Without the Spaces, both profiles' bookmarks come in a folder each, as
// before (on the empty bar).
IN_PROC_BROWSER_TEST_F(KoanArcProfilesImportBrowserTest,
                       BookmarksWithoutSpaces) {
  Import(FindProfile(importer::kAllProfilesName),
         user_data_importer::FAVORITES);
  EXPECT_EQ(u"Personal",
            BookmarkFolderOf("https://personal-bookmark.example/"));
  EXPECT_EQ(u"Work", BookmarkFolderOf("https://work-bookmark.example/"));
}

// Again: the Work profile is reused and no route is added twice; the
// user's own default for links from other apps stays.
IN_PROC_BROWSER_TEST_F(KoanArcProfilesImportBrowserTest, ReimportReuses) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  prefs()->SetString(prefs::kSpaceRoutingExternalDefault, "Mine");
  const SourceProfile all = FindProfile(importer::kAllProfilesName);
  Import(all, importer::kSpacesImportItem);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 3));
  Import(all, importer::kSpacesImportItem);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 6));
  EXPECT_EQ(1u, UserContainers().size());
  EXPECT_EQ(2u, ParseSpaceRoutes(prefs()->GetList(prefs::kSpaceRoutes)).size());
  EXPECT_EQ("Mine", prefs()->GetString(prefs::kSpaceRoutingExternalDefault));
}

// One profile: its Spaces in its profile, only the routes to them.
IN_PROC_BROWSER_TEST_F(KoanArcProfilesImportBrowserTest, ImportsOneProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  Import(FindProfile(u"Work"), importer::kSpacesImportItem);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  EXPECT_THAT(SpaceNames(browser()),
              testing::ElementsAre(u"Projects", u"Clients"));
  const std::string work = ContainerNamed("Work");
  ASSERT_FALSE(work.empty());
  // The window's untouched Space took the first, and its profile.
  EXPECT_EQ(work, GetSpaces(browser())->GetSpaces()[0].container);
  EXPECT_EQ((std::vector<SpaceRoute>{{.reference = "git.example",
                                      .match = SpaceRouteMatch::kContains,
                                      .space = u"Projects"}}),
            ParseSpaceRoutes(prefs()->GetList(prefs::kSpaceRoutes)));
  EXPECT_EQ("", prefs()->GetString(prefs::kSpaceRoutingExternalDefault));
  EXPECT_FALSE(PinnedTab("https://home-pinned.example/"));
}

// A Space the user gave a profile of its own keeps it: the first imported
// Space, of another profile, is made new.
IN_PROC_BROWSER_TEST_F(KoanArcProfilesImportBrowserTest,
                       KeepsTheActiveSpacesOwnProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  std::optional<containers::UserContainer> mine;
  {
    ScopedListPrefUpdate update(prefs(), prefs::kUserContainers);
    mine = containers::AddUserContainer(update.Get(), u"Mine");
  }
  ASSERT_TRUE(mine);
  const std::string own = containers::Serialize(mine->id);
  KoanWorkspaceController* spaces = GetSpaces(browser());
  const tab_groups::TabGroupId active = *spaces->GetActiveSpace();
  spaces->SetSpaceContainer(active, own);
  const std::u16string name = spaces->GetSpace(active)->name;

  Import(FindProfile(u"Work"), importer::kSpacesImportItem);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 3));
  EXPECT_THAT(SpaceNames(browser()),
              testing::ElementsAre(name, u"Projects", u"Clients"));
  EXPECT_EQ(own, spaces->GetSpaceContainer(active));
  EXPECT_EQ(ContainerNamed("Work"), spaces->GetSpaces()[1].container);
}

#endif  // BUILDFLAG(IS_MAC)

// Cookies and site data (#644): Helium with two profiles, "Personal"
// (Default) and "Work" (Profile 1), each with a cookie database encrypted
// with its test key (the hash-prefixed values of database version 24), and
// both with the Local Storage and IndexedDB a real Helium wrote for
// http://koan-import.test (src/test/data/chromium_site_data, README.md
// there). Pages on that origin come from a URLLoaderInterceptor.
class KoanSiteDataImportBrowserTest : public KoanImportBrowserTest {
 protected:
  static constexpr char kOrigin[] = "http://koan-import.test/";

  void SetUpOnMainThread() override {
    // Not the other browsers' fixtures: this Helium only.
    InProcessBrowserTest::SetUpOnMainThread();
    interceptor_.emplace(base::BindRepeating(
        [](content::URLLoaderInterceptor::RequestParams* params) {
          // http only: an HTTPS upgrade fails and falls back to it.
          const GURL& url = params->url_request.url;
          if (url.host() != "koan-import.test" || !url.SchemeIs("http")) {
            return false;
          }
          content::URLLoaderInterceptor::WriteResponse(
              "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
              "<!doctype html><title>Koan import</title>",
              params->client.get());
          return true;
        }));
    base::ScopedAllowBlockingForTesting allow_blocking;
    WriteHelium();
  }

  void TearDownOnMainThread() override {
    interceptor_.reset();
    KoanImportBrowserTest::TearDownOnMainThread();
  }

  void WriteHelium() {
#if BUILDFLAG(IS_MAC)
    const base::FilePath helium =
        root_.GetPath().AppendASCII("net.imput.helium");
    const char* key_item = "Helium Storage Key";
#else
    const base::FilePath helium =
        root_.GetPath().AppendASCII(".config/net.imput.helium");
    const char* key_item = "Chromium Safe Storage";
#endif
    Write(root_.GetPath().AppendASCII("Keychain").AppendASCII(key_item),
          "koan test secret\n");
    Write(helium.AppendASCII("Local State"),
          R"({"profile": {"last_used": "Default", "info_cache": {
              "Default": {"name": "Personal"},
              "Profile 1": {"name": "Work"}}}})");
    // The same Chromium as Koan's: every storage folder comes along.
    Write(helium.AppendASCII("Last Version"), "158.0.8127.88");
    const base::FilePath personal = helium.AppendASCII("Default");
    const base::FilePath work = helium.AppendASCII("Profile 1");
    for (const base::FilePath& profile : {personal, work}) {
      Write(profile.AppendASCII("Bookmarks"), R"({"roots": {}, "version": 1})");
    }
    WriteCookies(personal.AppendASCII("Network").AppendASCII("Cookies"),
                 {{"koan-import.test", "sid", "fixture-sid", true},
                  {"koan-import.test", "pref", "fixture-pref", false}});
    WriteCookies(work.AppendASCII("Network").AppendASCII("Cookies"),
                 {{".work.example", "wsid", "fixture-wsid", true}});
    base::FilePath source_root;
    ASSERT_TRUE(
        base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &source_root));
    // Both profiles' storage, so that the second Koan profile made is
    // checked too (each is added to the user's list after its copy).
    const base::FilePath storage =
        source_root.AppendASCII("koan/test/data/chromium_site_data/Default");
    for (const base::FilePath& profile : {personal, work}) {
      for (const char* folder : {"Local Storage", "IndexedDB"}) {
        ASSERT_TRUE(base::CopyDirectory(storage.AppendASCII(folder), profile,
                                        /*recursive=*/true));
      }
    }
  }

  struct FixtureCookie {
    const char* host;
    const char* name;
    const char* value;
    bool httponly;
  };

  // A version 24 cookie database (sqlite_persistent_cookie_store.cc), each
  // value encrypted as the browser does: SHA-256 of the host key, then the
  // value, under the Safe Storage key ("v10" on macOS, the keyring's "v11"
  // on Linux).
  void WriteCookies(const base::FilePath& file,
                    std::vector<FixtureCookie> cookies) {
    ASSERT_TRUE(base::CreateDirectory(file.DirName()));
    sql::Database db(sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(file));
    Exec(db,
         "CREATE TABLE meta(key LONGVARCHAR NOT NULL UNIQUE PRIMARY KEY, "
         "value LONGVARCHAR)");
    Exec(db,
         "INSERT INTO meta VALUES ('version', '24'), "
         "('last_compatible_version', '24')");
    Exec(db,
         "CREATE TABLE cookies(creation_utc INTEGER NOT NULL, host_key TEXT "
         "NOT NULL, top_frame_site_key TEXT NOT NULL, name TEXT NOT NULL, "
         "value TEXT NOT NULL, encrypted_value BLOB NOT NULL, path TEXT NOT "
         "NULL, expires_utc INTEGER NOT NULL, is_secure INTEGER NOT NULL, "
         "is_httponly INTEGER NOT NULL, last_access_utc INTEGER NOT NULL, "
         "has_expires INTEGER NOT NULL, is_persistent INTEGER NOT NULL, "
         "priority INTEGER NOT NULL, samesite INTEGER NOT NULL, "
         "source_scheme INTEGER NOT NULL, source_port INTEGER NOT NULL, "
         "last_update_utc INTEGER NOT NULL, source_type INTEGER NOT NULL, "
         "has_cross_site_ancestor INTEGER NOT NULL)");
#if BUILDFLAG(IS_MAC)
    const std::string_view prefix = "v10";
    const importer::SafeStorageKey key =
        importer::DeriveSafeStorageKey("koan test secret");
#else
    const std::string_view prefix = "v11";
    const importer::SafeStorageKey key =
        importer::DeriveLinuxSafeStorageKey("koan test secret");
#endif
    static constexpr std::array<uint8_t, 16> kIv = {
        ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ',
        ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '};
    const base::Time now = base::Time::Now();
    for (const FixtureCookie& cookie : cookies) {
      const auto hash = crypto::hash::Sha256(cookie.host);
      std::string plain(base::as_string_view(hash));
      plain += cookie.value;
      std::vector<uint8_t> encrypted(prefix.begin(), prefix.end());
      std::ranges::copy(
          crypto::aes_cbc::Encrypt(key, kIv, base::as_byte_span(plain)),
          std::back_inserter(encrypted));
      sql::Statement row(db.GetUniqueStatement(
          "INSERT INTO cookies VALUES (?, ?, '', ?, '', ?, '/', ?, 0, ?, ?, "
          "1, 1, 1, 1, 1, 80, ?, 1, 0)"));
      row.BindTime(0, now - base::Days(1));
      row.BindString(1, cookie.host);
      row.BindString(2, cookie.name);
      row.BindBlob(3, encrypted);
      row.BindTime(4, now + base::Days(30));
      row.BindBool(5, cookie.httponly);
      row.BindTime(6, now - base::Hours(1));
      row.BindTime(7, now - base::Days(1));
      ASSERT_TRUE(row.Run());
    }
  }

  SourceProfile FindHelium(std::u16string_view profile) {
    for (const SourceProfile& source : Detect()) {
      if (source.importer_name == u"Helium" && source.profile == profile) {
        return source;
      }
    }
    ADD_FAILURE() << "no such Helium profile";
    return SourceProfile();
  }

  Profile* profile() { return browser()->GetProfile(); }

  // The user container named `name`, or nullopt.
  std::optional<containers::ContainerId> ContainerNamed(std::string_view name) {
    for (const containers::UserContainer& container :
         containers::ParseUserContainers(
             profile()->GetPrefs()->GetList(prefs::kUserContainers))) {
      if (container.name == name) {
        return container.id;
      }
    }
    return std::nullopt;
  }

  content::StoragePartition* PartitionOf(
      const std::optional<containers::ContainerId>& container) {
    return container
               ? profile()->GetStoragePartition(
                     containers::PartitionConfigFor(profile(), *container))
               : profile()->GetDefaultStoragePartition();
  }

  // The names and values of the cookies in `container`'s partition (Koan's
  // own for nullopt), by CookieManager::GetAllCookies().
  std::map<std::string, std::string> Cookies(
      const std::optional<containers::ContainerId>& container) {
    base::test::TestFuture<const std::vector<net::CanonicalCookie>&> future;
    PartitionOf(container)->GetCookieManagerForBrowserProcess()->GetAllCookies(
        future.GetCallback());
    std::map<std::string, std::string> cookies;
    for (const net::CanonicalCookie& cookie : future.Get()) {
      cookies[cookie.Name()] = cookie.Value();
    }
    return cookies;
  }

  // A page on the fixture's origin in `container`: what it reads.
  std::unique_ptr<content::WebContents> OpenPage(
      const containers::ContainerId& container) {
    const GURL url(kOrigin);
    content::WebContents::CreateParams params(
        profile(), containers::CreateSiteInstance(profile(), container, url));
    std::unique_ptr<content::WebContents> contents =
        content::WebContents::Create(params);
    EXPECT_TRUE(content::NavigateToURL(contents.get(), url));
    return contents;
  }

  static constexpr char kReadIndexedDb[] = R"(
      new Promise(resolve => {
        const open = indexedDB.open('koan-import');
        open.onsuccess = () => {
          const db = open.result;
          if (!db.objectStoreNames.contains('store')) {
            resolve(null);
            return;
          }
          const get = db.transaction('store').objectStore('store').get('key');
          get.onsuccess = () => resolve(get.result ?? null);
          get.onerror = () => resolve('error');
        };
        open.onerror = () => resolve('error');
      }))";

  std::optional<content::URLLoaderInterceptor> interceptor_;
};

// "All profiles": each profile becomes a Koan profile (made by the import)
// with its cookies, and its Local Storage and IndexedDB come along into it:
// a page on the fixture's origin reads them in both (the second one made
// too), and gets its cookie.
IN_PROC_BROWSER_TEST_F(KoanSiteDataImportBrowserTest,
                       ImportsSiteDataIntoNewProfiles) {
  const SourceProfile all = FindHelium(importer::kAllProfilesName);
  ASSERT_TRUE(all.services_supported & user_data_importer::COOKIES);
  const std::vector<user_data_importer::ImportItem> ended =
      Import(all, user_data_importer::COOKIES | importer::kSpacesImportItem);
  EXPECT_TRUE(std::ranges::contains(ended, user_data_importer::COOKIES));

  const std::optional<containers::ContainerId> personal =
      ContainerNamed("Personal");
  const std::optional<containers::ContainerId> work = ContainerNamed("Work");
  ASSERT_TRUE(personal);
  ASSERT_TRUE(work);
  EXPECT_EQ((std::map<std::string, std::string>{{"pref", "fixture-pref"},
                                                {"sid", "fixture-sid"}}),
            Cookies(personal));
  EXPECT_EQ((std::map<std::string, std::string>{{"wsid", "fixture-wsid"}}),
            Cookies(work));
  EXPECT_TRUE(Cookies(std::nullopt).empty());

  // content's layout of a container's partition, which the storage copy
  // writes into (StorageDirOf(), koan_import_targets.cc).
  EXPECT_EQ(
      profile()
          ->GetPath()
          .AppendASCII("Storage")
          .AppendASCII("ext")
          .AppendASCII(containers::PartitionConfigFor(profile(), *personal)
                           .partition_domain())
          .AppendASCII("def"),
      PartitionOf(personal)->GetPath());

  for (const containers::ContainerId& container : {*personal, *work}) {
    const std::unique_ptr<content::WebContents> page = OpenPage(container);
    EXPECT_EQ(
        "fixture-local",
        content::EvalJs(page.get(), "localStorage.getItem('koan-import')"));
    EXPECT_EQ("fixture-idb", content::EvalJs(page.get(), kReadIndexedDb));
  }
  // The HttpOnly one is sent, but not shown to the page.
  const std::unique_ptr<content::WebContents> page = OpenPage(*personal);
  EXPECT_EQ("pref=fixture-pref",
            content::EvalJs(page.get(), "document.cookie"));

  // The Spaces' import found the same profiles.
  EXPECT_EQ(2u, containers::ParseUserContainers(
                    profile()->GetPrefs()->GetList(prefs::kUserContainers))
                    .size());
}

// One profile: its cookies into Koan's own profile, no profile made, and
// none of its site storage (Koan's profile is open and has its own).
IN_PROC_BROWSER_TEST_F(KoanSiteDataImportBrowserTest, ImportsOneProfile) {
  Import(FindHelium(u"Personal"), user_data_importer::COOKIES);
  EXPECT_FALSE(ContainerNamed("Personal"));
  EXPECT_EQ((std::map<std::string, std::string>{{"pref", "fixture-pref"},
                                                {"sid", "fixture-sid"}}),
            Cookies(std::nullopt));
}

// A Koan profile that exists already gets the cookies only: its own site
// storage is left as it is.
IN_PROC_BROWSER_TEST_F(KoanSiteDataImportBrowserTest,
                       ExistingProfileGetsCookiesOnly) {
  std::optional<containers::UserContainer> mine;
  {
    ScopedListPrefUpdate update(profile()->GetPrefs(), prefs::kUserContainers);
    mine = containers::AddUserContainer(update.Get(), u"Personal");
  }
  ASSERT_TRUE(mine);
  Import(FindHelium(importer::kAllProfilesName), user_data_importer::COOKIES);
  EXPECT_EQ(mine->id, ContainerNamed("Personal"));
  EXPECT_EQ("fixture-sid", Cookies(mine->id)["sid"]);
  const std::unique_ptr<content::WebContents> page = OpenPage(mine->id);
  EXPECT_EQ(base::Value(),
            content::EvalJs(page.get(), "localStorage.getItem('koan-import')"));
  EXPECT_EQ(base::Value(), content::EvalJs(page.get(), kReadIndexedDb));
}

// Without the item, nothing of it.
IN_PROC_BROWSER_TEST_F(KoanSiteDataImportBrowserTest, OnlyWhenAsked) {
  Import(FindHelium(importer::kAllProfilesName), user_data_importer::FAVORITES);
  EXPECT_FALSE(ContainerNamed("Personal"));
  EXPECT_TRUE(Cookies(std::nullopt).empty());
}

// Chrome's extensions (#645), from a local store: the test CRX upstream's
// webstore installer tests use (an MV3 extension asking for every site),
// served as the store's download URL, installed with no prompt, with the
// same id; its chrome.storage.local, its pin, Incognito and site access as
// in Chrome. An unpacked one is named, not installed; uBlock Origin isn't
// installed but goes to Koan's built-in one (#643), or waits for it.
class KoanExtensionsImportBrowserTest : public KoanImportBrowserTest {
 protected:
  static constexpr char kExtensionId[] = "lpbboafeefjeccjhdhcfdibnjcecpmhd";
  static constexpr char kUnpackedId[] = "cccccccccccccccccccccccccccccccc";

  void SetUpCommandLine(base::CommandLine* command_line) override {
    KoanImportBrowserTest::SetUpCommandLine(command_line);
    // The store's CRXs, "<id>.crx": upstream's test one to start with.
    {
      base::ScopedAllowBlockingForTesting allow_blocking;
      ASSERT_TRUE(store_.CreateUniqueTempDir());
      ASSERT_TRUE(base::CopyFile(
          TestStoreDir().AppendASCII("extension_with_host_permissions.crx"),
          CrxOf(kExtensionId)));
    }
    embedded_test_server()->ServeFilesFromDirectory(store_.GetPath());
    ASSERT_TRUE(embedded_test_server()->InitializeAndListen());
    // A test store, as upstream's webstore installer tests have it. Its CRXs
    // carry no store publisher proof: the installer's check of it is off
    // here (`publisher_check_off_`); the real store's CRXs pass it.
    command_line->AppendSwitchASCII(extensions::switches::kAppsGalleryURL,
                                    embedded_test_server()->GetURL("/").spec());
    command_line->AppendSwitchASCII(
        extensions::switches::kAppsGalleryDownloadURL,
        embedded_test_server()->GetURL("/%s.crx").spec());
  }

  // Upstream's test-store folder: its CRXs and the key they're signed with.
  static base::FilePath TestStoreDir() {
    base::FilePath source_root;
    CHECK(base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &source_root));
    return source_root.AppendASCII(
        "chrome/test/data/extensions/api_test/webstore_inline_install");
  }

  base::FilePath CrxOf(std::string_view id) {
    return store_.GetPath().AppendASCII(base::StrCat({id, ".crx"}));
  }

  // Helium with "Personal" (Default) and "Work" (Profile 1), with the
  // extensions.settings `personal` and `work` (JSON).
  void WriteHelium(std::string_view personal, std::string_view work) {
    base::ScopedAllowBlockingForTesting allow_blocking;
    const base::FilePath helium = root_.GetPath().AppendASCII(kHeliumDir);
    Write(helium.AppendASCII("Local State"),
          R"({"profile": {"last_used": "Default",
              "info_cache": {"Default": {"name": "Personal"},
                             "Profile 1": {"name": "Work"}}}})");
    for (const char* dir : {"Default", "Profile 1"}) {
      Write(helium.AppendASCII(dir).AppendASCII("Bookmarks"),
            R"({"roots": {}, "version": 1})");
    }
    Write(helium.AppendASCII("Default/Preferences"),
          base::StrCat({R"({"extensions": {"settings": )", personal, "}}"}));
    Write(helium.AppendASCII("Profile 1/Preferences"),
          base::StrCat({R"({"extensions": {"settings": )", work, "}}"}));
  }

  SourceProfile HeliumAllProfiles() {
    for (const SourceProfile& source : Detect()) {
      if (source.importer_name == u"Helium" &&
          source.profile == importer::kAllProfilesName) {
        return source;
      }
    }
    ADD_FAILURE() << "no Helium \"All profiles\"";
    return SourceProfile();
  }

  // The store entry of the extension `kExtensionId`.
  static std::string StoreEntry() {
    return base::StrCat({R"({")", kExtensionId,
                         R"(": {"location": 1, "from_webstore": true}})"});
  }

  base::ScopedTempDir store_;

  void SetUpOnMainThread() override {
    KoanImportBrowserTest::SetUpOnMainThread();
    embedded_test_server()->StartAcceptingConnections();
    base::ScopedAllowBlockingForTesting allow_blocking;
    const base::FilePath profile =
        root_.GetPath().AppendASCII(kChromeDir).AppendASCII("Default");
    Write(profile.AppendASCII("Preferences"),
          base::StrCat({R"({"extensions": {
              "pinned_extensions": [")",
                        kExtensionId, R"("],
              "settings": {")",
                        kExtensionId, R"(": {"location": 1,
                  "from_webstore": true, "incognito": true,
                  "withholding_permissions": true,
                  "runtime_granted_permissions": {
                    "explicit_host": ["https://granted.example/*"]},
                  "manifest": {"name": "Inline Install Test Extension"}},
                ")",
                        kUnpackedId, R"(": {"location": 4,
                  "path": "/nowhere", "manifest": {"name": "My own"}},
                ")",
                        importer::kStoreUBlockOriginId, R"(": {"location": 1,
                  "from_webstore": true,
                  "manifest": {"name": "uBlock Origin"}}}}})"}));
    WriteStorage(profile.AppendASCII("Local Extension Settings")
                     .AppendASCII(kExtensionId),
                 R"({"fixture": "kept"})");
    WriteStorage(profile.AppendASCII("Local Extension Settings")
                     .AppendASCII(importer::kStoreUBlockOriginId),
                 R"({"user-filters": "example.com##.ad",
                     "selectedFilterLists": ["user-filters", "easylist"]})");
  }

  // chrome.storage's LevelDB, as Chromium's value store writes it.
  static void WriteStorage(const base::FilePath& dir, std::string_view json) {
    ASSERT_TRUE(base::CreateDirectory(dir.DirName()));
    leveldb_env::Options options;
    options.create_if_missing = true;
    std::unique_ptr<leveldb::DB> db;
    ASSERT_TRUE(leveldb_env::OpenDB(options, dir.AsUTF8Unsafe(), &db).ok());
    for (const auto [key, value] :
         *base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC)) {
      ASSERT_TRUE(db->Put(leveldb::WriteOptions(), key,
                          base::WriteJson(value).value_or(""))
                      .ok());
    }
  }

  base::DictValue LocalStorageOf(const extensions::Extension* extension) {
    base::test::TestFuture<extensions::StorageFrontend::GetResult> result;
    extensions::StorageFrontend::Get(browser()->GetProfile())
        ->GetValues(extension, extensions::StorageAreaNamespace::kLocal,
                    std::nullopt, result.GetCallback());
    std::optional<base::DictValue> data = result.Take().data;
    return data ? std::move(*data) : base::DictValue();
  }

  base::AutoReset<bool> publisher_check_off_ =
      extensions::DisablePublisherKeyVerificationForTests();
};

IN_PROC_BROWSER_TEST_F(KoanExtensionsImportBrowserTest, ImportsExtensions) {
  const SourceProfile chrome = Find(u"Google Chrome");
  ASSERT_TRUE(chrome.services_supported & importer::kExtensionsImportItem);
  // Asked for alone, reported as the bookmarks' item (the dialog counts an
  // import that ended none as failed).
  EXPECT_EQ(
      std::vector<user_data_importer::ImportItem>{
          user_data_importer::FAVORITES},
      Import(chrome, importer::kExtensionsImportItem));

  Profile* profile = browser()->GetProfile();
  extensions::ExtensionRegistry* registry =
      extensions::ExtensionRegistry::Get(profile);
  const extensions::Extension* extension =
      registry->enabled_extensions().GetByID(kExtensionId);
  ASSERT_TRUE(extension);
  EXPECT_TRUE(extension->from_webstore());
  extensions::ExtensionPrefs* extension_prefs =
      extensions::ExtensionPrefs::Get(profile);
  EXPECT_TRUE(std::ranges::contains(extension_prefs->GetPinnedExtensions(),
                                    kExtensionId));
  EXPECT_TRUE(extension_prefs->IsIncognitoEnabled(kExtensionId));
  // Site access on click, with the site granted in Chrome.
  EXPECT_TRUE(
      extensions::PermissionsManager::Get(profile)->HasWithheldHostPermissions(
          *extension));
  EXPECT_TRUE(extension->permissions_data()->HasHostPermission(
      GURL("https://granted.example/")));
  EXPECT_FALSE(extension->permissions_data()->HasHostPermission(
      GURL("https://other.example/")));
  // Its chrome.storage.local came along.
  EXPECT_EQ("kept", *LocalStorageOf(extension).FindString("fixture"));

  // Not from the store: not installed.
  EXPECT_FALSE(registry->GetInstalledExtension(kUnpackedId));
  // uBlock Origin: never installed from the store.
  EXPECT_FALSE(registry->GetInstalledExtension(importer::kStoreUBlockOriginId));
  // Koan's own isn't installed yet here (browser tests run with
  // --disable-default-apps, which keeps it out; KoanUBlockImportBrowserTest
  // has it): its settings are kept for when it is.
  ASSERT_FALSE(registry->GetInstalledExtension(kUBlockOriginId));
  const base::ListValue& pending =
      profile->GetPrefs()->GetList(prefs::kImportPendingExtensions);
  ASSERT_EQ(1u, pending.size());
  EXPECT_EQ(importer::kStoreUBlockOriginId,
            *pending[0].GetDict().FindString("id"));
  // uBO's backup keeps the user filters as lines.
  const base::ListValue* filters =
      pending[0].GetDict().FindListByDottedPath("ublock_backup.userFilters");
  ASSERT_TRUE(filters);
  ASSERT_EQ(1u, filters->size());
  EXPECT_EQ("example.com##.ad", (*filters)[0].GetString());
}

// With Koan's built-in uBlock Origin (#643) in the profile: the store uBO's
// settings are restored into it, nothing is kept for later, and the store's
// uBO isn't installed.
class KoanUBlockImportBrowserTest : public KoanExtensionsImportBrowserTest {
 protected:
  void SetUpDefaultCommandLine(base::CommandLine* command_line) override {
    KoanExtensionsImportBrowserTest::SetUpDefaultCommandLine(command_line);
    command_line->RemoveSwitch(::switches::kDisableDefaultApps);
  }
};

IN_PROC_BROWSER_TEST_F(KoanUBlockImportBrowserTest, RestoresIntoKoansOwn) {
  Profile* profile = browser()->GetProfile();
  extensions::ExtensionRegistry* registry =
      extensions::ExtensionRegistry::Get(profile);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return registry->enabled_extensions().Contains(kUBlockOriginId) &&
           profile->GetPrefs()->GetBoolean(prefs::kUBlockOriginInstalled);
  }));

  Import(Find(u"Google Chrome"), importer::kExtensionsImportItem);

  EXPECT_FALSE(registry->GetInstalledExtension(importer::kStoreUBlockOriginId));
  EXPECT_TRUE(
      profile->GetPrefs()->GetList(prefs::kImportPendingExtensions).empty());
  // Restored while stopped, then on again with the user's filters.
  std::string filters;
  for (int i = 0; i < 100 && filters != "example.com##.ad"; ++i) {
    base::RunLoop wait;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, wait.QuitClosure(), base::Milliseconds(100));
    wait.Run();
    if (const extensions::Extension* ublock =
            registry->enabled_extensions().GetByID(kUBlockOriginId)) {
      const base::DictValue storage = LocalStorageOf(ublock);
      if (const std::string* value = storage.FindString("user-filters")) {
        filters = *value;
      }
    }
  }
  EXPECT_EQ("example.com##.ad", filters);
}

// One already in Koan is left as the user has it.
IN_PROC_BROWSER_TEST_F(KoanExtensionsImportBrowserTest, KeepsInstalledOnes) {
  const SourceProfile chrome = Find(u"Google Chrome");
  Import(chrome, importer::kExtensionsImportItem);
  Profile* profile = browser()->GetProfile();
  extensions::ExtensionPrefs::Get(profile)->SetIsIncognitoEnabled(kExtensionId,
                                                                  false);
  Import(chrome, importer::kExtensionsImportItem);
  EXPECT_TRUE(
      extensions::ExtensionRegistry::Get(profile)->enabled_extensions().GetByID(
          kExtensionId));
  EXPECT_FALSE(extensions::ExtensionPrefs::Get(profile)->IsIncognitoEnabled(
      kExtensionId));
}

// "All profiles" of a Helium with two profiles (#656 with #645): the
// extension only "Work" had is installed once (Koan's profiles share
// extensions) and is off in the Koan profile of "Personal", which didn't
// have it, and on in "Work"'s.
IN_PROC_BROWSER_TEST_F(KoanExtensionsImportBrowserTest,
                       OffInTheProfilesThatHadNone) {
  WriteHelium("{}", StoreEntry());
  Import(HeliumAllProfiles(), importer::kExtensionsImportItem);

  Profile* profile = browser()->GetProfile();
  ASSERT_TRUE(
      extensions::ExtensionRegistry::Get(profile)->enabled_extensions().GetByID(
          kExtensionId));
  const base::ListValue& list =
      profile->GetPrefs()->GetList(prefs::kUserContainers);
  const std::optional<containers::ContainerId> personal =
      containers::FindUserContainer(list, u"Personal");
  const std::optional<containers::ContainerId> work =
      containers::FindUserContainer(list, u"Work");
  ASSERT_TRUE(personal);
  ASSERT_TRUE(work);
  EXPECT_TRUE(containers::IsExtensionOffIn(list, *personal, kExtensionId));
  EXPECT_FALSE(containers::IsExtensionOffIn(list, *work, kExtensionId));
}

// Site storage into Koan's own, open profile (#661): staged by the import's
// caller, swapped in at the next start before the profile loads, the
// profile's own kept until the start after a good one.
class KoanStagedSiteStorageBrowserTest : public KoanSiteDataImportBrowserTest {
 protected:
  // What a page on the fixture's origin in Koan's own profile reads.
  std::string ReadInOwnProfile(const char* script) {
    EXPECT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL(kOrigin)));
    const content::EvalJsResult result = content::EvalJs(
        browser()->tab_strip_model()->GetActiveWebContents(), script);
    return result == base::Value() ? "null" : result.ExtractString();
  }

  // The profile's own Local Storage, kept beside the swapped-in one.
  std::vector<base::FilePath> ReplacedLocalStorage() {
    base::ScopedAllowBlockingForTesting allow_blocking;
    std::vector<base::FilePath> found;
    base::FileEnumerator replaced(
        profile()->GetPath(), /*recursive=*/false,
        base::FileEnumerator::DIRECTORIES,
        FILE_PATH_LITERAL("Local Storage.replaced-*"));
    for (base::FilePath path = replaced.Next(); !path.empty();
         path = replaced.Next()) {
      found.push_back(path);
    }
    return found;
  }
};

// One Helium profile's storage is staged for Koan's own profile; until the
// restart, the page doesn't see it.
IN_PROC_BROWSER_TEST_F(KoanStagedSiteStorageBrowserTest,
                       PRE_PRE_SwapsInStagedStorage) {
  {
    // A mark in the profile's own Local Storage folder, to find it later.
    base::ScopedAllowBlockingForTesting allow_blocking;
    const base::FilePath own =
        profile()->GetPath().AppendASCII("Local Storage");
    ASSERT_TRUE(base::CreateDirectory(own));
    ASSERT_TRUE(base::WriteFile(own.AppendASCII("koan-test-own"), "own"));
  }
  EXPECT_FALSE(importer::HasStagedSiteStorage(profile()));
  base::test::TestFuture<bool> staged;
  importer::StageSiteStorageForRestart(profile(), FindHelium(u"Personal"),
                                       staged.GetCallback());
  EXPECT_TRUE(staged.Get());
  EXPECT_TRUE(importer::HasStagedSiteStorage(profile()));
  EXPECT_EQ("null", ReadInOwnProfile("localStorage.getItem('koan-import')"));
  // "All profiles" of a browser other than Arc stages nothing: each of its
  // profiles has a Koan profile of its own.
  base::test::TestFuture<bool> all;
  importer::StageSiteStorageForRestart(
      profile(), FindHelium(importer::kAllProfilesName), all.GetCallback());
  EXPECT_FALSE(all.Get());
}

// Restarted: the page in Koan's own profile reads the Helium profile's
// Local Storage and IndexedDB; the profile's own folder is kept beside them.
IN_PROC_BROWSER_TEST_F(KoanStagedSiteStorageBrowserTest,
                       PRE_SwapsInStagedStorage) {
  EXPECT_EQ("fixture-local",
            ReadInOwnProfile("localStorage.getItem('koan-import')"));
  EXPECT_EQ("fixture-idb", ReadInOwnProfile(kReadIndexedDb));
  EXPECT_FALSE(importer::HasStagedSiteStorage(profile()));
  const std::vector<base::FilePath> replaced = ReplacedLocalStorage();
  ASSERT_EQ(1u, replaced.size());
  base::ScopedAllowBlockingForTesting allow_blocking;
  EXPECT_TRUE(base::PathExists(replaced[0].AppendASCII("koan-test-own")));
  EXPECT_FALSE(base::PathExists(
      profile()->GetPath().AppendASCII(importer::kSiteStorageStagingDir)));
}

// After a good start, the replaced folder goes; the swapped-in storage stays.
IN_PROC_BROWSER_TEST_F(KoanStagedSiteStorageBrowserTest, SwapsInStagedStorage) {
  EXPECT_TRUE(
      base::test::RunUntil([&] { return ReplacedLocalStorage().empty(); }));
  EXPECT_EQ("fixture-local",
            ReadInOwnProfile("localStorage.getItem('koan-import')"));
}

// "All profiles" with an extension in both profiles: installed once, and the
// summary counts it once (#696).
IN_PROC_BROWSER_TEST_F(KoanExtensionsImportBrowserTest,
                       CountsEachExtensionOnce) {
  WriteHelium(StoreEntry(), StoreEntry());
  Import(HeliumAllProfiles(), importer::kExtensionsImportItem);
  ASSERT_TRUE(extensions::ExtensionRegistry::Get(browser()->GetProfile())
                  ->enabled_extensions()
                  .GetByID(kExtensionId));
  EXPECT_EQ(u"Brought 1 extension.", LastExtensionImportSummaryForTesting());
}

// An imported extension that opens a page on install (a welcome, onboarding
// or "please pay" page, #697): the tab is closed and the summary names it.
IN_PROC_BROWSER_TEST_F(KoanExtensionsImportBrowserTest,
                       ClosesTheTabsOpenedOnInstall) {
  // Signed with the test store's key: the same id as kExtensionId.
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    base::ScopedTempDir source;
    ASSERT_TRUE(source.CreateUniqueTempDir());
    Write(source.GetPath().AppendASCII("manifest.json"),
          R"({"name": "Welcome Test", "version": "1.0",
              "manifest_version": 3,
              "background": {"service_worker": "sw.js"}})");
    Write(source.GetPath().AppendASCII("welcome.html"), "Welcome!");
    Write(source.GetPath().AppendASCII("sw.js"),
          R"(chrome.runtime.onInstalled.addListener(details => {
               if (details.reason === 'install') {
                 chrome.tabs.create({url: 'welcome.html'});
               }
             });)");
    extensions::ExtensionCreator creator;
    ASSERT_TRUE(creator.Run(
        source.GetPath(), CrxOf(kExtensionId),
        TestStoreDir().AppendASCII("extension_with_host_permissions.pem"),
        base::FilePath(), extensions::ExtensionCreator::kOverwriteCRX))
        << creator.error_message();
  }
  WriteHelium("{}", base::StrCat({R"({")", kExtensionId,
                                  R"(": {"location": 1, "from_webstore": true,
                                    "manifest": {"name": "Welcome Test"}}})"}));
  ui_test_utils::AllBrowserTabAddedWaiter tab_added;
  Import(HeliumAllProfiles(), importer::kExtensionsImportItem);
  ASSERT_TRUE(extensions::ExtensionRegistry::Get(browser()->GetProfile())
                  ->enabled_extensions()
                  .GetByID(kExtensionId));

  // Its page opens once its service worker runs, and goes at once.
  content::WebContents* welcome = tab_added.Wait();
  ASSERT_TRUE(welcome);
  const GURL welcome_url(
      base::StrCat({"chrome-extension://", kExtensionId, "/welcome.html"}));
  EXPECT_TRUE(base::test::RunUntil([&] {
    TabStripModel* model = browser()->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      if (model->GetWebContentsAt(i)->GetVisibleURL() == welcome_url) {
        return false;
      }
    }
    return true;
  }));
  // The summary, shown again once it is closed, says so.
  EXPECT_TRUE(base::test::RunUntil([] {
    return LastExtensionImportSummaryForTesting().find(
               u"Closed the tabs Welcome Test opened on install.") !=
           std::u16string::npos;
  })) << LastExtensionImportSummaryForTesting();
}

// The closer's callback after a close runs on a posted task, only while the
// closer lives: one destroyed first (its grace ended, its profile went) never
// runs it, which owns what it would touch (#700's review).
IN_PROC_BROWSER_TEST_F(KoanExtensionsImportBrowserTest,
                       TabCloserCallbackNeedsTheCloser) {
  int runs = 0;
  const auto open_as = [&](std::string_view id) {
    containers::ScopedExtensionCall call(id);
    chrome::AddTabAt(browser(), GURL("about:blank#opened-on-install"), -1,
                     /*foreground=*/false);
  };
  const int tabs = browser()->GetTabStripModel()->count();

  // Alive: the tab goes, the callback runs.
  std::unique_ptr<ExtensionTabCloser> closer = CloseTabsOpenedOnInstall(
      browser()->GetProfile(), {{kExtensionId, "Test"}});
  closer->SetOnClosed(base::BindLambdaForTesting([&] { ++runs; }));
  open_as(kExtensionId);
  EXPECT_TRUE(base::test::RunUntil([&] { return runs == 1; }));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return browser()->GetTabStripModel()->count() == tabs; }));
  EXPECT_EQ(std::vector<std::string>{"Test"}, closer->closed());

  // Destroyed before its posted callback: it never runs.
  open_as(kExtensionId);
  closer.reset();
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(1, runs);

  // Another extension's tab is left alone.
  closer = CloseTabsOpenedOnInstall(browser()->GetProfile(),
                                    {{kExtensionId, "Test"}});
  open_as("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
  base::RunLoop().RunUntilIdle();
  EXPECT_TRUE(closer->closed().empty());
}

// "Replace with Helium's data" (#655): the whole profile folder is staged and
// swapped in at the next start; Koan's own settings stay, its data goes, the
// source's site storage comes with it, and the old folder is kept until the
// replace is done and Koan has started once more.
class KoanProfileReplaceBrowserTest : public KoanStagedSiteStorageBrowserTest {
 protected:
  bookmarks::BookmarkModel* Bookmarks() {
    bookmarks::BookmarkModel* model =
        BookmarkModelFactory::GetForBrowserContext(profile());
    bookmarks::test::WaitForBookmarkModelToLoad(model);
    return model;
  }

  // The profile folders the replace kept beside "User Data"'s profile.
  std::vector<base::FilePath> ReplacedProfiles() {
    base::ScopedAllowBlockingForTesting allow_blocking;
    std::vector<base::FilePath> found;
    base::FileEnumerator replaced(profile()->GetPath().DirName(),
                                  /*recursive=*/false,
                                  base::FileEnumerator::DIRECTORIES,
                                  profile()->GetPath().BaseName().value() +
                                      FILE_PATH_LITERAL(".replaced-*"));
    for (base::FilePath path = replaced.Next(); !path.empty();
         path = replaced.Next()) {
      found.push_back(path);
    }
    return found;
  }
};

// Koan's own: a bookmark and a setting. Then the replace is staged.
IN_PROC_BROWSER_TEST_F(KoanProfileReplaceBrowserTest,
                       PRE_PRE_ReplacesTheProfile) {
  Bookmarks()->AddURL(Bookmarks()->bookmark_bar_node(), 0, u"Koan only",
                      GURL("https://koan-only.example/"));
  profile()->GetPrefs()->SetString(prefs::kNewTabPage,
                                   prefs::kNewTabPageChromium);
  base::test::TestFuture<bool> staged;
  importer::StageProfileReplace(profile(), FindHelium(u"Personal"),
                                staged.GetCallback());
  EXPECT_TRUE(staged.Get());
  base::ScopedAllowBlockingForTesting allow_blocking;
  EXPECT_TRUE(
      importer::HasProfileReplaceManifest(profile()->GetPath().DirName()));
}

// Restarted on the fresh profile: Koan's data is gone, its setting kept, the
// source's site storage in, and the import pending; the old folder kept.
IN_PROC_BROWSER_TEST_F(KoanProfileReplaceBrowserTest, PRE_ReplacesTheProfile) {
  EXPECT_TRUE(
      Bookmarks()->GetNodesByURL(GURL("https://koan-only.example/")).empty());
  EXPECT_EQ(prefs::kNewTabPageChromium,
            profile()->GetPrefs()->GetString(prefs::kNewTabPage));
  EXPECT_TRUE(profile()->GetPrefs()->GetBoolean(prefs::kImportReplacePending));
  EXPECT_EQ("fixture-local",
            ReadInOwnProfile("localStorage.getItem('koan-import')"));
  const std::vector<base::FilePath> replaced = ReplacedProfiles();
  ASSERT_EQ(1u, replaced.size());
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    EXPECT_TRUE(base::PathExists(replaced[0].AppendASCII("Bookmarks")));
  }
  // (As the welcome's import does once it has succeeded.)
  importer::FinishProfileReplace(profile());
  EXPECT_FALSE(profile()->GetPrefs()->GetBoolean(prefs::kImportReplacePending));
}

// The replace done, the next start deletes the old folder.
IN_PROC_BROWSER_TEST_F(KoanProfileReplaceBrowserTest, ReplacesTheProfile) {
  EXPECT_TRUE(base::test::RunUntil([&] { return ReplacedProfiles().empty(); }));
  EXPECT_TRUE(
      Bookmarks()->GetNodesByURL(GURL("https://koan-only.example/")).empty());
}

// --- Koan's real profiles (#758, features::kKoanRealProfiles) ---
//
// Each source profile goes wholly into one Koan profile, a Chromium profile
// of its own: the main one into Default, each other one into the Koan
// profile of its name, made by the import (its folder filled before it
// first loads) or reused. Bookmarks, history, passwords, cookies and site
// storage, extensions and their storage, Spaces: each in its own profile and
// in no other. No user container is made.

namespace {

// The URLs of the tabs added to a tab strip, as they are added.
class AddedTabs : public TabStripModelObserver {
 public:
  explicit AddedTabs(TabStripModel* model) { model->AddObserver(this); }

  bool Saw(const GURL& url) const { return urls_.contains(url); }

 private:
  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override {
    if (change.type() != TabStripModelChange::kInserted) {
      return;
    }
    for (const TabStripModelChange::ContentsWithIndex& inserted :
         change.GetInsert()->contents) {
      urls_.insert(inserted.contents->GetVisibleURL());
    }
  }

  std::set<GURL> urls_;
};

// `Base`'s fixtures with real profiles on.
template <typename Base>
class WithRealProfiles : public Base {
 public:
  WithRealProfiles() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

 protected:
  // The listed Koan profile named `name`, once loaded, or null.
  Profile* RealProfileNamed(std::u16string_view name) {
    const std::optional<real_profiles::KoanProfile> listed =
        real_profiles::FindProfileNamed(name);
    if (!listed) {
      return nullptr;
    }
    EXPECT_TRUE(base::test::RunUntil([&] {
      return real_profiles::GetLoadedProfile(listed->dir) != nullptr;
    }));
    return real_profiles::GetLoadedProfile(listed->dir);
  }

  // Settings' New Profile, loaded.
  Profile* MakeRealProfile(std::u16string_view name) {
    const std::optional<std::string> dir = real_profiles::CreateProfile(name);
    EXPECT_TRUE(dir);
    if (!dir) {
      return nullptr;
    }
    EXPECT_TRUE(base::test::RunUntil(
        [&] { return real_profiles::GetLoadedProfile(*dir) != nullptr; }));
    return real_profiles::GetLoadedProfile(*dir);
  }

  static bookmarks::BookmarkModel* BookmarksOf(Profile* profile) {
    bookmarks::BookmarkModel* model =
        BookmarkModelFactory::GetForBrowserContext(profile);
    bookmarks::test::WaitForBookmarkModelToLoad(model);
    return model;
  }

  static bool InHistoryOf(Profile* profile, const char* url) {
    ui_test_utils::HistoryEnumerator history(profile);
    return std::ranges::contains(history.urls(), GURL(url));
  }

  static std::set<std::string> LoginRealmsOf(Profile* profile) {
    password_manager::PasswordStoreResultsObserver results;
    ProfilePasswordStoreFactory::GetForProfile(
        profile, ServiceAccessType::EXPLICIT_ACCESS)
        ->GetAutofillableLogins(results.GetWeakPtr());
    std::set<std::string> realms;
    for (const auto& login : results.WaitForResults()) {
      realms.insert(login.signon_realm);
    }
    return realms;
  }

  // No user container was made (the containers' import makes them).
  bool NoUserContainers() {
    return containers::ParseUserContainers(
               this->browser()->GetProfile()->GetPrefs()->GetList(
                   prefs::kUserContainers))
        .empty();
  }

 private:
  base::test::ScopedFeatureList features_;
};

class KoanHeliumRealProfilesImportBrowserTest
    : public WithRealProfiles<KoanHeliumProfilesImportBrowserTest> {};

}  // namespace

// "All profiles" of a Helium with "Personal" (Default, the main one) and
// "Work": Personal's everything into Koan's Default, Work's into a Koan
// profile made for it (filled before it first loaded), each in its own and
// not in the other; a Space each, in its profile.
IN_PROC_BROWSER_TEST_F(KoanHeliumRealProfilesImportBrowserTest,
                       EachProfileIntoItsOwnProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  const base::FilePath helium = root_.GetPath().AppendASCII(kHeliumDir);
  std::vector<std::pair<base::FilePath, base::FilePath>> pre_open;
  importer::SetPreOpenObserverForTesting(base::BindLambdaForTesting(
      [&](const base::FilePath& source, const base::FilePath& storage) {
        pre_open.emplace_back(source, storage);
      }));
  const std::vector<user_data_importer::ImportItem> ended =
      Import(AllProfiles(),
             user_data_importer::HISTORY | user_data_importer::FAVORITES |
                 user_data_importer::PASSWORDS | importer::kSpacesImportItem);
  importer::SetPreOpenObserverForTesting({});
  EXPECT_EQ((std::vector<user_data_importer::ImportItem>{
                user_data_importer::HISTORY, user_data_importer::FAVORITES,
                user_data_importer::PASSWORDS}),
            ended);

  // One Koan profile made, for Work; Personal went to Default. No container.
  const std::vector<real_profiles::KoanProfile> made =
      real_profiles::GetProfiles();
  ASSERT_EQ(1u, made.size());
  EXPECT_EQ("Work", made[0].name);
  Profile* work = real_profiles::GetLoadedProfile(made[0].dir);
  ASSERT_TRUE(work);
  ASSERT_NE(profile(), work);
  EXPECT_TRUE(NoUserContainers());
  // Its folder was filled once, before it was made.
  ASSERT_EQ(1u, pre_open.size());
  EXPECT_EQ(helium.AppendASCII("Profile 1"), pre_open[0].first);
  EXPECT_EQ(work->GetPath(), pre_open[0].second);

  // A Space each: Work's (the last used, in the window's untouched Space) in
  // its profile, Personal's in Default.
  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  EXPECT_THAT(SpaceNames(browser()),
              testing::ElementsAre(u"Work", u"Personal"));
  const std::vector<KoanWorkspaceController::SpaceInfo> infos =
      GetSpaces(browser())->GetSpaces();
  ASSERT_EQ(2u, infos.size());
  EXPECT_EQ(made[0].dir, infos[0].profile);
  EXPECT_EQ("", infos[1].profile);
  EXPECT_EQ("", infos[0].container);

  // History, bookmarks and passwords: each profile's own only.
  EXPECT_TRUE(InHistoryOf(work, kWorkHistory));
  EXPECT_FALSE(InHistoryOf(work, kPersonalHistory));
  EXPECT_TRUE(InHistoryOf(profile(), kPersonalHistory));
  EXPECT_FALSE(InHistoryOf(profile(), kWorkHistory));
  bookmarks::BookmarkModel* work_bookmarks = BookmarksOf(work);
  bookmarks::BookmarkModel* own_bookmarks = BookmarksOf(profile());
  EXPECT_FALSE(work_bookmarks->IsBookmarked(GURL(kPersonalBookmark)));
  EXPECT_FALSE(own_bookmarks->IsBookmarked(GURL(kWorkBookmark)));
  const bookmarks::BookmarkNode* work_bookmark =
      work_bookmarks->GetMostRecentlyAddedUserNodeForURL(GURL(kWorkBookmark));
  const bookmarks::BookmarkNode* personal_bookmark =
      own_bookmarks->GetMostRecentlyAddedUserNodeForURL(
          GURL(kPersonalBookmark));
  ASSERT_TRUE(work_bookmark);
  ASSERT_TRUE(personal_bookmark);
  // On each one's own (empty) bar, as Chromium's importer puts them; no
  // Spaces of its own (bookmarks per Space are a container's).
  EXPECT_EQ(work_bookmarks->bookmark_bar_node(), work_bookmark->parent());
  EXPECT_EQ(own_bookmarks->bookmark_bar_node(), personal_bookmark->parent());
  EXPECT_TRUE(KoanBookmarkSpaces::GetSpaces(work_bookmark).empty());
  EXPECT_EQ(std::set<std::string>{kWorkLogin}, LoginRealmsOf(work));
  EXPECT_EQ(std::set<std::string>{kPersonalLogin}, LoginRealmsOf(profile()));
}

// Again: the Koan profile is reused by its name, never made twice.
IN_PROC_BROWSER_TEST_F(KoanHeliumRealProfilesImportBrowserTest,
                       ReimportReusesTheProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  Import(AllProfiles(), user_data_importer::FAVORITES);
  ASSERT_EQ(1u, real_profiles::GetProfiles().size());
  const std::string dir = real_profiles::GetProfiles()[0].dir;
  Import(AllProfiles(), user_data_importer::FAVORITES);
  ASSERT_EQ(1u, real_profiles::GetProfiles().size());
  EXPECT_EQ(dir, real_profiles::GetProfiles()[0].dir);
  // Shared items alone also go to each profile's own (no folder per
  // profile in Default).
  EXPECT_FALSE(BookmarksOf(profile())->IsBookmarked(GURL(kWorkBookmark)));
  EXPECT_TRUE(BookmarksOf(RealProfileNamed(u"Work"))
                  ->IsBookmarked(GURL(kWorkBookmark)));
}

// One profile picked: everything into Koan's Default, no profile made.
IN_PROC_BROWSER_TEST_F(KoanHeliumRealProfilesImportBrowserTest,
                       OneProfileIntoDefault) {
  SourceProfile work;
  for (const SourceProfile& source : Detect()) {
    if (source.importer_name == u"Helium" && source.profile == u"Work") {
      work = source;
    }
  }
  ASSERT_FALSE(work.source_path.empty());
  Import(work, user_data_importer::FAVORITES | user_data_importer::HISTORY);
  EXPECT_TRUE(real_profiles::GetProfiles().empty());
  EXPECT_TRUE(BookmarksOf(profile())->IsBookmarked(GURL(kWorkBookmark)));
  EXPECT_TRUE(InHistoryOf(profile(), kWorkHistory));
}

// Started from the settings page of a Koan profile (#816): one profile
// picked goes into that profile, not Default, and none is made.
IN_PROC_BROWSER_TEST_F(KoanHeliumRealProfilesImportBrowserTest,
                       FromAProfilesSettingsIntoIt) {
  Profile* mine = MakeRealProfile(u"Mine");
  ASSERT_TRUE(mine);
  SourceProfile work;
  for (const SourceProfile& source : Detect()) {
    if (source.importer_name == u"Helium" && source.profile == u"Work") {
      work = source;
    }
  }
  ASSERT_FALSE(work.source_path.empty());
  Import(work, user_data_importer::FAVORITES | user_data_importer::HISTORY,
         mine);
  ASSERT_EQ(1u, real_profiles::GetProfiles().size());
  EXPECT_EQ(real_profiles::DirOf(mine), real_profiles::GetProfiles()[0].dir);
  EXPECT_TRUE(BookmarksOf(mine)->IsBookmarked(GURL(kWorkBookmark)));
  EXPECT_TRUE(InHistoryOf(mine, kWorkHistory));
  EXPECT_FALSE(BookmarksOf(profile())->IsBookmarked(GURL(kWorkBookmark)));
  EXPECT_FALSE(InHistoryOf(profile(), kWorkHistory));
}

// "All profiles" from it: the main profile (Personal) goes into it in
// Default's place, Work into the profile made for it, as #758 routes them.
// The Spaces are the host's window's, Personal's in that profile.
IN_PROC_BROWSER_TEST_F(KoanHeliumRealProfilesImportBrowserTest,
                       AllProfilesFromAProfilesSettings) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  Profile* mine = MakeRealProfile(u"Mine");
  ASSERT_TRUE(mine);
  Import(AllProfiles(),
         user_data_importer::HISTORY | user_data_importer::FAVORITES |
             importer::kSpacesImportItem,
         mine);
  ASSERT_EQ(2u, real_profiles::GetProfiles().size());
  Profile* work = RealProfileNamed(u"Work");
  ASSERT_TRUE(work);
  ASSERT_NE(mine, work);
  EXPECT_TRUE(InHistoryOf(mine, kPersonalHistory));
  EXPECT_FALSE(InHistoryOf(mine, kWorkHistory));
  EXPECT_TRUE(InHistoryOf(work, kWorkHistory));
  EXPECT_FALSE(InHistoryOf(profile(), kPersonalHistory));
  EXPECT_TRUE(BookmarksOf(mine)->IsBookmarked(GURL(kPersonalBookmark)));
  EXPECT_FALSE(BookmarksOf(profile())->IsBookmarked(GURL(kPersonalBookmark)));

  ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
  std::optional<std::string> personal_profile;
  for (const KoanWorkspaceController::SpaceInfo& info :
       GetSpaces(browser())->GetSpaces()) {
    if (info.name == u"Personal") {
      personal_profile = info.profile;
    }
  }
  EXPECT_EQ(real_profiles::DirOf(mine), personal_profile);
}

namespace {

class KoanRealProfilesChromeImportBrowserTest
    : public WithRealProfiles<KoanImportBrowserTest> {};

}  // namespace

// Chrome with one profile: into Koan's Default, as with containers.
IN_PROC_BROWSER_TEST_F(KoanRealProfilesChromeImportBrowserTest,
                       ImportsIntoDefault) {
  Import(Find(u"Google Chrome"),
         user_data_importer::FAVORITES | user_data_importer::HISTORY);
  EXPECT_TRUE(IsBookmarked(kChromeBookmark));
  EXPECT_TRUE(InHistory(kChromeHistory));
  EXPECT_TRUE(real_profiles::GetProfiles().empty());
  EXPECT_TRUE(NoUserContainers());
}

#if BUILDFLAG(IS_MAC)
namespace {

class KoanArcRealProfilesImportBrowserTest
    : public WithRealProfiles<KoanArcProfilesImportBrowserTest> {
 protected:
  // The Koan profile a pinned tab restores into once it loads.
  std::string TabProfile(const char* url) {
    tabs::TabInterface* tab = PinnedTab(url);
    return tab ? GetTabSessionData(tab->GetContents(), kTabProfileSessionKey)
               : "no tab";
  }
};

}  // namespace

// Arc's Spaces keep their profile: Personal's (Default) Space in Default,
// Work's two in the Koan profile made for Work, their tabs and Favorites
// too; each profile's bookmarks in its own.
IN_PROC_BROWSER_TEST_F(KoanArcRealProfilesImportBrowserTest,
                       EachProfileIntoItsOwnProfile) {
  ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
  Import(FindProfile(importer::kAllProfilesName),
         user_data_importer::FAVORITES | importer::kSpacesImportItem);
  ASSERT_TRUE(WaitForSpaceCount(browser(), 3));
  EXPECT_THAT(SpaceNames(browser()),
              testing::ElementsAre(u"Home", u"Projects", u"Clients"));
  const std::vector<real_profiles::KoanProfile> made =
      real_profiles::GetProfiles();
  ASSERT_EQ(1u, made.size());
  EXPECT_EQ("Work", made[0].name);
  const std::string work = made[0].dir;
  EXPECT_TRUE(UserContainers().empty());
  const std::vector<KoanWorkspaceController::SpaceInfo> infos =
      GetSpaces(browser())->GetSpaces();
  ASSERT_EQ(3u, infos.size());
  EXPECT_EQ("", infos[0].profile);
  EXPECT_EQ(work, infos[1].profile);
  EXPECT_EQ(work, infos[2].profile);
  EXPECT_EQ("", TabProfile("https://home-pinned.example/"));
  EXPECT_EQ(work, TabProfile("https://projects-pinned.example/"));
  EXPECT_EQ(work, TabProfile("https://clients-pinned.example/"));
  EXPECT_EQ("", TabProfile("https://personal-favorite.example/"));
  EXPECT_EQ(work, TabProfile("https://work-favorite.example/"));
  Profile* work_profile = RealProfileNamed(u"Work");
  ASSERT_TRUE(work_profile);
  EXPECT_TRUE(BookmarksOf(work_profile)
                  ->IsBookmarked(GURL("https://work-bookmark.example/")));
  EXPECT_FALSE(BookmarksOf(work_profile)
                   ->IsBookmarked(GURL("https://personal-bookmark.example/")));
  EXPECT_TRUE(BookmarksOf(browser()->GetProfile())
                  ->IsBookmarked(GURL("https://personal-bookmark.example/")));
  EXPECT_FALSE(BookmarksOf(browser()->GetProfile())
                   ->IsBookmarked(GURL("https://work-bookmark.example/")));
}
#endif  // BUILDFLAG(IS_MAC)

namespace {

class KoanRealProfileSiteDataImportBrowserTest
    : public WithRealProfiles<KoanSiteDataImportBrowserTest> {
 protected:
  // The names and values of the cookies of `profile`'s default partition.
  std::map<std::string, std::string> CookiesOf(Profile* profile) {
    base::test::TestFuture<const std::vector<net::CanonicalCookie>&> future;
    profile->GetDefaultStoragePartition()
        ->GetCookieManagerForBrowserProcess()
        ->GetAllCookies(future.GetCallback());
    std::map<std::string, std::string> cookies;
    for (const net::CanonicalCookie& cookie : future.Get()) {
      cookies[cookie.Name()] = cookie.Value();
    }
    return cookies;
  }

  // A page on the fixture's origin in `profile`.
  std::unique_ptr<content::WebContents> OpenPageIn(Profile* profile) {
    std::unique_ptr<content::WebContents> contents =
        content::WebContents::Create(
            content::WebContents::CreateParams(profile));
    EXPECT_TRUE(content::NavigateToURL(contents.get(), GURL(kOrigin)));
    return contents;
  }

  // What a page in `profile` reads from its Local Storage and IndexedDB.
  std::string ReadIn(Profile* profile) {
    const std::unique_ptr<content::WebContents> page = OpenPageIn(profile);
    const content::EvalJsResult local =
        content::EvalJs(page.get(), "localStorage.getItem('koan-import')");
    const content::EvalJsResult idb =
        content::EvalJs(page.get(), kReadIndexedDb);
    return base::StrCat(
        {local == base::Value() ? "null" : local.ExtractString(), ",",
         idb == base::Value() ? "null" : idb.ExtractString()});
  }
};

}  // namespace

// Each source profile's cookies into its own Koan profile's; Work's site
// storage came into its new profile's folder before it loaded. Koan's
// Default, open, gets Personal's cookies now, its storage at a restart.
IN_PROC_BROWSER_TEST_F(KoanRealProfileSiteDataImportBrowserTest,
                       ImportsSiteDataIntoEachProfile) {
  Import(FindHelium(importer::kAllProfilesName),
         user_data_importer::COOKIES | importer::kSpacesImportItem);
  Profile* work = RealProfileNamed(u"Work");
  ASSERT_TRUE(work);
  EXPECT_EQ(1u, real_profiles::GetProfiles().size());
  EXPECT_TRUE(NoUserContainers());
  EXPECT_EQ((std::map<std::string, std::string>{{"wsid", "fixture-wsid"}}),
            CookiesOf(work));
  EXPECT_EQ((std::map<std::string, std::string>{{"pref", "fixture-pref"},
                                                {"sid", "fixture-sid"}}),
            CookiesOf(profile()));
  EXPECT_EQ("fixture-local,fixture-idb", ReadIn(work));
  EXPECT_EQ("null,null", ReadIn(profile()));
}

// The one-click import of the welcome's first run (#648, #663) with real
// profiles: everything the source offers, then a restart to finish (Koan's
// Default's site storage).
IN_PROC_BROWSER_TEST_F(KoanRealProfileSiteDataImportBrowserTest,
                       OneClickImportNeedsTheRestart) {
  const SourceProfile all = FindHelium(importer::kAllProfilesName);
  base::RunLoop done;
  std::unique_ptr<importer::OneClickImport> one_click;
  one_click = std::make_unique<importer::OneClickImport>(
      profile(), all, importer::OneClickItemsOf(all), gfx::NativeWindow(),
      /*stage_site_storage=*/true, base::BindLambdaForTesting([&] {
        if (one_click->state() == importer::OneClickImport::State::kDone) {
          done.Quit();
        }
      }));
  one_click->Start();
  done.Run();
  EXPECT_TRUE(one_click->succeeded());
  EXPECT_TRUE(importer::NeedsRestartToFinishImport(profile()));
  Profile* work = RealProfileNamed(u"Work");
  ASSERT_TRUE(work);
  EXPECT_EQ("fixture-wsid", CookiesOf(work)["wsid"]);
  EXPECT_EQ("fixture-sid", CookiesOf(profile())["sid"]);
}

namespace {

class KoanRealProfileStagedSiteStorageBrowserTest
    : public KoanRealProfileSiteDataImportBrowserTest {};

}  // namespace

// A Koan profile named Work exists already (open, with storage of its own):
// the import reuses it and brings its cookies now; its site storage, and
// Default's, are staged for the restart, each into its own folder.
IN_PROC_BROWSER_TEST_F(KoanRealProfileStagedSiteStorageBrowserTest,
                       PRE_SwapsIntoEachOpenProfile) {
  Profile* work = MakeRealProfile(u"Work");
  ASSERT_TRUE(work);
  EXPECT_EQ("null,null", ReadIn(work));
  const SourceProfile all = FindHelium(importer::kAllProfilesName);
  Import(all, user_data_importer::COOKIES | importer::kSpacesImportItem);
  ASSERT_EQ(1u, real_profiles::GetProfiles().size());
  EXPECT_EQ(work, RealProfileNamed(u"Work"));
  EXPECT_EQ("fixture-wsid", CookiesOf(work)["wsid"]);
  EXPECT_EQ("null,null", ReadIn(work));
  base::test::TestFuture<bool> staged;
  importer::StageSiteStorageForRestart(profile(), all, staged.GetCallback());
  EXPECT_TRUE(staged.Get());
  EXPECT_TRUE(importer::HasStagedSiteStorage(profile()));
  base::ScopedAllowBlockingForTesting allow_blocking;
  EXPECT_TRUE(importer::HasStagingManifest(work->GetPath()));
  EXPECT_TRUE(importer::HasStagingManifest(profile()->GetPath()));
}

// Restarted: both read their source profile's storage.
IN_PROC_BROWSER_TEST_F(KoanRealProfileStagedSiteStorageBrowserTest,
                       SwapsIntoEachOpenProfile) {
  Profile* work = RealProfileNamed(u"Work");
  ASSERT_TRUE(work);
  EXPECT_EQ("fixture-local,fixture-idb", ReadIn(work));
  EXPECT_EQ("fixture-local,fixture-idb", ReadIn(profile()));
  EXPECT_FALSE(importer::HasStagedSiteStorage(profile()));
}

namespace {

class KoanRealProfileReplaceBrowserTest
    : public KoanRealProfileSiteDataImportBrowserTest {
 protected:
  static constexpr char kKoanOnly[] = "https://koan-only.example/";
  static constexpr char kWorkOnly[] = "https://work-only.example/";
};

}  // namespace

// Koan's own data: a bookmark in Default and one in the Koan profile Work.
// "Replace with Helium's data" is staged for both.
IN_PROC_BROWSER_TEST_F(KoanRealProfileReplaceBrowserTest,
                       PRE_PRE_ReplacesAndRestoresEveryProfile) {
  Profile* work = MakeRealProfile(u"Work");
  ASSERT_TRUE(work);
  BookmarksOf(profile())->AddURL(BookmarksOf(profile())->bookmark_bar_node(), 0,
                                 u"Koan only", GURL(kKoanOnly));
  BookmarksOf(work)->AddURL(BookmarksOf(work)->bookmark_bar_node(), 0,
                            u"Work only", GURL(kWorkOnly));
  base::test::TestFuture<bool> staged;
  importer::StageProfileReplace(
      profile(), FindHelium(importer::kAllProfilesName), staged.GetCallback());
  EXPECT_TRUE(staged.Get());
  base::ScopedAllowBlockingForTesting allow_blocking;
  EXPECT_TRUE(
      importer::HasProfileReplaceManifest(profile()->GetPath().DirName()));
}

// Restarted: both profiles are fresh, each with its source profile's site
// storage; the Koan profile is still listed under its name, for the import
// to fill again. Then "Restore my previous Koan data".
IN_PROC_BROWSER_TEST_F(KoanRealProfileReplaceBrowserTest,
                       PRE_ReplacesAndRestoresEveryProfile) {
  Profile* work = RealProfileNamed(u"Work");
  ASSERT_TRUE(work);
  EXPECT_EQ(1u, real_profiles::GetProfiles().size());
  EXPECT_FALSE(BookmarksOf(profile())->IsBookmarked(GURL(kKoanOnly)));
  EXPECT_FALSE(BookmarksOf(work)->IsBookmarked(GURL(kWorkOnly)));
  EXPECT_TRUE(profile()->GetPrefs()->GetBoolean(prefs::kImportReplacePending));
  EXPECT_EQ("fixture-local,fixture-idb", ReadIn(work));
  EXPECT_EQ("fixture-local,fixture-idb", ReadIn(profile()));
  // The import reuses the fresh profile.
  Import(FindHelium(importer::kAllProfilesName), user_data_importer::COOKIES);
  EXPECT_EQ(1u, real_profiles::GetProfiles().size());
  EXPECT_EQ("fixture-wsid", CookiesOf(work)["wsid"]);

  base::test::TestFuture<bool> staged;
  importer::StageProfileRestore(profile(), staged.GetCallback());
  EXPECT_TRUE(staged.Get());
}

// Restored: each profile's own data is back.
IN_PROC_BROWSER_TEST_F(KoanRealProfileReplaceBrowserTest,
                       ReplacesAndRestoresEveryProfile) {
  Profile* work = RealProfileNamed(u"Work");
  ASSERT_TRUE(work);
  EXPECT_TRUE(BookmarksOf(profile())->IsBookmarked(GURL(kKoanOnly)));
  EXPECT_TRUE(BookmarksOf(work)->IsBookmarked(GURL(kWorkOnly)));
}

namespace {

class KoanRealProfileExtensionsImportBrowserTest
    : public WithRealProfiles<KoanExtensionsImportBrowserTest> {
 protected:
  // Each Helium profile's chrome.storage.local for kExtensionId.
  void WriteHeliumStorage(std::string_view personal, std::string_view work) {
    base::ScopedAllowBlockingForTesting allow_blocking;
    const base::FilePath helium = root_.GetPath().AppendASCII(kHeliumDir);
    WriteStorage(helium.AppendASCII("Default")
                     .AppendASCII("Local Extension Settings")
                     .AppendASCII(kExtensionId),
                 personal);
    WriteStorage(helium.AppendASCII("Profile 1")
                     .AppendASCII("Local Extension Settings")
                     .AppendASCII(kExtensionId),
                 work);
  }

  // kExtensionId's chrome.storage.local "fixture" in `profile`, or why not.
  std::string FixtureIn(Profile* profile) {
    const extensions::Extension* extension =
        extensions::ExtensionRegistry::Get(profile)
            ->enabled_extensions()
            .GetByID(kExtensionId);
    if (!extension) {
      return "(not installed)";
    }
    base::test::TestFuture<extensions::StorageFrontend::GetResult> result;
    extensions::StorageFrontend::Get(profile)->GetValues(
        extension, extensions::StorageAreaNamespace::kLocal, std::nullopt,
        result.GetCallback());
    std::optional<base::DictValue> data = result.Take().data;
    const std::string* fixture = data ? data->FindString("fixture") : nullptr;
    return fixture ? *fixture : "(none)";
  }
};

}  // namespace

// The same extension in both Helium profiles: installed in each Koan
// profile, each with its own chrome.storage.
IN_PROC_BROWSER_TEST_F(KoanRealProfileExtensionsImportBrowserTest,
                       EachProfileItsOwnExtensions) {
  WriteHelium(StoreEntry(), StoreEntry());
  WriteHeliumStorage(R"({"fixture": "personal"})", R"({"fixture": "work"})");
  Import(HeliumAllProfiles(), importer::kExtensionsImportItem);
  Profile* work = RealProfileNamed(u"Work");
  ASSERT_TRUE(work);
  EXPECT_EQ("personal", FixtureIn(browser()->GetProfile()));
  EXPECT_EQ("work", FixtureIn(work));
  EXPECT_TRUE(NoUserContainers());
  // Counted once.
  EXPECT_EQ(u"Brought 1 extension.", LastExtensionImportSummaryForTesting());
}

// An extension only Work had: in Work's Koan profile only, not in Default.
IN_PROC_BROWSER_TEST_F(KoanRealProfileExtensionsImportBrowserTest,
                       OnlyInItsOwnProfile) {
  WriteHelium("{}", StoreEntry());
  Import(HeliumAllProfiles(), importer::kExtensionsImportItem);
  Profile* work = RealProfileNamed(u"Work");
  ASSERT_TRUE(work);
  EXPECT_TRUE(
      extensions::ExtensionRegistry::Get(work)->enabled_extensions().GetByID(
          kExtensionId));
  EXPECT_FALSE(extensions::ExtensionRegistry::Get(browser()->GetProfile())
                   ->GetInstalledExtension(kExtensionId));
}

// An extension that opens a page on install, in a Koan profile (its tabs are
// in Koan's window): the tab is closed (#697 for real profiles, #799).
IN_PROC_BROWSER_TEST_F(KoanRealProfileExtensionsImportBrowserTest,
                       ClosesTheTabsOpenedOnInstall) {
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    base::ScopedTempDir source;
    ASSERT_TRUE(source.CreateUniqueTempDir());
    Write(source.GetPath().AppendASCII("manifest.json"),
          R"({"name": "Welcome Test", "version": "1.0",
              "manifest_version": 3,
              "background": {"service_worker": "sw.js"}})");
    Write(source.GetPath().AppendASCII("welcome.html"), "Welcome!");
    Write(source.GetPath().AppendASCII("sw.js"),
          R"(chrome.runtime.onInstalled.addListener(details => {
               if (details.reason === 'install') {
                 chrome.tabs.create({url: 'welcome.html'});
               }
             });)");
    extensions::ExtensionCreator creator;
    ASSERT_TRUE(creator.Run(
        source.GetPath(), CrxOf(kExtensionId),
        TestStoreDir().AppendASCII("extension_with_host_permissions.pem"),
        base::FilePath(), extensions::ExtensionCreator::kOverwriteCRX))
        << creator.error_message();
  }
  WriteHelium("{}", base::StrCat({R"({")", kExtensionId,
                                  R"(": {"location": 1, "from_webstore": true,
                                    "manifest": {"name": "Welcome Test"}}})"}));
  // (Work's Space, which Work's tabs go in.)
  AddedTabs added(browser()->GetTabStripModel());
  Import(HeliumAllProfiles(),
         importer::kExtensionsImportItem | importer::kSpacesImportItem);
  Profile* work = RealProfileNamed(u"Work");
  ASSERT_TRUE(work);
  ASSERT_TRUE(
      extensions::ExtensionRegistry::Get(work)->enabled_extensions().GetByID(
          kExtensionId));

  // Its page opens in Work's Space once its service worker runs, and goes
  // at once.
  const GURL welcome_url(
      base::StrCat({"chrome-extension://", kExtensionId, "/welcome.html"}));
  ASSERT_TRUE(base::test::RunUntil([&] { return added.Saw(welcome_url); }));
  EXPECT_TRUE(base::test::RunUntil([&] {
    TabStripModel* model = browser()->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      if (model->GetWebContentsAt(i)->GetVisibleURL() == welcome_url) {
        return false;
      }
    }
    return true;
  }));
  EXPECT_TRUE(base::test::RunUntil([] {
    return LastExtensionImportSummaryForTesting().find(
               u"Closed the tabs Welcome Test opened on install.") !=
           std::u16string::npos;
  })) << LastExtensionImportSummaryForTesting();
}

}  // namespace koan
