// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// Manifest V2 extensions and the built-in uBlock Origin (#643,
// koan/browser/ublock/koan_ublock_installer.h): an MV2 extension loads
// unpacked with no deprecation warning, installs packed, runs its persistent
// background page and blocks requests with webRequestBlocking, and stays on
// across a restart; one upstream's deprecation had turned off comes back on.
// With kKoanManifestV2Extensions off, upstream blocks it again (the guard
// that the hook is where upstream decides). uBlock Origin is installed and on
// in a new profile, blocks an ad server from EasyList, and a user's "off" or
// removal survives a restart.

#include <optional>
#include <string>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/memory/scoped_refptr.h"
#include "base/run_loop.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/time/time.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/extensions/extension_safety_check_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/common/extensions/api/developer_private.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/browser/blocklist_state.h"
#include "extensions/browser/cws_info_service.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_registry_observer.h"
#include "extensions/browser/manifest_v2_handler.h"
#include "extensions/browser/uninstall_reason.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_builder.h"
#include "extensions/common/mojom/manifest.mojom-shared.h"
#include "extensions/test/extension_background_page_waiter.h"
#include "extensions/test/test_extension_dir.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/ublock/koan_ublock_ids.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "url/gurl.h"

namespace koan {

namespace {

using extensions::Extension;
using extensions::ExtensionRegistry;

// An MV2 extension built the way uBlock Origin is: a persistent background
// page and a blocking webRequest listener, which cancels "koan-ad" requests.
constexpr char kName[] = "Koan MV2 test";
constexpr char kManifest[] = R"({
  "name": "Koan MV2 test",
  "version": "1",
  "manifest_version": 2,
  "permissions": ["webRequest", "webRequestBlocking", "<all_urls>"],
  "background": {"scripts": ["background.js"], "persistent": true}
})";
constexpr char kBackground[] = R"(
chrome.webRequest.onBeforeRequest.addListener(
    () => ({cancel: true}), {urls: ["*://*/koan-ad*"]}, ["blocking"]);
)";

// Whether a fetch of `url` from the active tab gets through.
bool Fetches(BrowserWindowInterface* browser, const GURL& url) {
  return content::EvalJs(browser->GetTabStripModel()->GetActiveWebContents(),
                         content::JsReplace(R"(
      fetch($1, {mode: 'no-cors', cache: 'no-store'})
          .then(() => true, () => false))",
                                            url))
      .ExtractBool();
}

const Extension* FindByName(Profile* profile, const std::string& name) {
  for (const auto& extension :
       ExtensionRegistry::Get(profile)->GenerateInstalledExtensionsSet()) {
    if (extension->name() == name) {
      return extension.get();
    }
  }
  return nullptr;
}

class KoanManifestV2BrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_test_server()->Start());
  }

 protected:
  scoped_refptr<const Extension> Load(bool packed, bool should_fail = false) {
    dir_.WriteManifest(kManifest);
    dir_.WriteFile(FILE_PATH_LITERAL("background.js"), kBackground);
    extensions::ChromeTestExtensionLoader loader(browser()->GetProfile());
    loader.set_pack_extension(packed);
    loader.set_should_fail(should_fail);
    return loader.LoadExtension(dir_.UnpackedPath());
  }

  bool IsAffected(const Extension& extension) {
    return extensions::ManifestV2Handler::Get(browser()->GetProfile())
        ->IsExtensionAffected(extension);
  }

  // The extension's persistent background page runs and its blocking
  // listener cancels "koan-ad" requests, and only those.
  void ExpectRunsAndBlocks(const Extension& extension) {
    // Until background.js has run: the listener is in place then.
    extensions::ExtensionBackgroundPageWaiter(browser()->GetProfile(),
                                              extension)
        .WaitForBackgroundInitialized();
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), embedded_test_server()->GetURL("/empty.html")));
    EXPECT_FALSE(
        Fetches(browser(), embedded_test_server()->GetURL("/koan-ad.js")));
    EXPECT_TRUE(
        Fetches(browser(), embedded_test_server()->GetURL("/empty.html")));
  }

  extensions::TestExtensionDir dir_;
};

// "Load unpacked": no "Manifest version 2 is deprecated" warning (the
// loader fails on any install warning) and no deprecation flag.
IN_PROC_BROWSER_TEST_F(KoanManifestV2BrowserTest, LoadsUnpackedAndRuns) {
  scoped_refptr<const Extension> extension = Load(/*packed=*/false);
  ASSERT_TRUE(extension);
  EXPECT_EQ(2, extension->manifest_version());
  EXPECT_TRUE(extension->install_warnings().empty());
  EXPECT_FALSE(IsAffected(*extension));
  ExpectRunsAndBlocks(*extension);
}

// A packed install, as from the store or an import, stays on after a restart:
// the deprecation's startup check doesn't turn it off.
IN_PROC_BROWSER_TEST_F(KoanManifestV2BrowserTest, PRE_StaysOnAfterRestart) {
  scoped_refptr<const Extension> extension = Load(/*packed=*/true);
  ASSERT_TRUE(extension);
  EXPECT_EQ(extensions::mojom::ManifestLocation::kInternal,
            extension->location());
  EXPECT_TRUE(ExtensionRegistry::Get(browser()->GetProfile())
                  ->enabled_extensions()
                  .Contains(extension->id()));
}

IN_PROC_BROWSER_TEST_F(KoanManifestV2BrowserTest, StaysOnAfterRestart) {
  const Extension* extension = FindByName(browser()->GetProfile(), kName);
  ASSERT_TRUE(extension);
  EXPECT_TRUE(ExtensionRegistry::Get(browser()->GetProfile())
                  ->enabled_extensions()
                  .Contains(extension->id()));
  EXPECT_TRUE(extensions::ExtensionPrefs::Get(browser()->GetProfile())
                  ->GetDisableReasons(extension->id())
                  .empty());
  ExpectRunsAndBlocks(*extension);
}

// One that upstream's deprecation turned off (a profile from Chrome, say)
// comes back on at the next start.
IN_PROC_BROWSER_TEST_F(KoanManifestV2BrowserTest,
                       PRE_TurnsOnOneTheDeprecationTurnedOff) {
  scoped_refptr<const Extension> extension = Load(/*packed=*/true);
  ASSERT_TRUE(extension);
  extensions::ExtensionRegistrar::Get(browser()->GetProfile())
      ->DisableExtension(
          extension->id(),
          {extensions::disable_reason::DISABLE_UNSUPPORTED_MANIFEST_VERSION});
  EXPECT_TRUE(ExtensionRegistry::Get(browser()->GetProfile())
                  ->disabled_extensions()
                  .Contains(extension->id()));
}

IN_PROC_BROWSER_TEST_F(KoanManifestV2BrowserTest,
                       TurnsOnOneTheDeprecationTurnedOff) {
  const Extension* extension = FindByName(browser()->GetProfile(), kName);
  ASSERT_TRUE(extension);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return ExtensionRegistry::Get(browser()->GetProfile())
        ->enabled_extensions()
        .Contains(extension->id());
  }));
}

// What the Chrome Web Store says about an extension, as Safety Hub reads it.
class FakeCWSInfo : public extensions::CWSInfoServiceInterface {
 public:
  std::optional<bool> IsLiveInCWS(const Extension&) const override {
    return info ? std::optional<bool>(info->is_live) : std::nullopt;
  }
  std::optional<CWSInfo> GetCWSInfo(const Extension&) const override {
    return info;
  }
  void CheckAndMaybeFetchInfo() override {}
  void AddObserver(Observer*) override {}
  void RemoveObserver(Observer*) override {}

  std::optional<CWSInfo> info;
};

// Safety Hub's "can't verify where this extension comes from" warning skips
// only what Koan vouches for (koan_ublock_safety.h): Koan's uBlock Origin,
// and MV2 extensions installed from the store, which serves none now and says
// it doesn't know them. Through upstream's own decision
// (GetSafetyCheckWarningReasonHelper()), so this fails if the hook stops being
// where the off-store warning is decided.
IN_PROC_BROWSER_TEST_F(KoanManifestV2BrowserTest,
                       OffStoreWarningSkipsOnlyWhatKoanVouchesFor) {
  using extensions::api::developer_private::SafetyCheckWarningReason;
  using extensions::mojom::ManifestLocation;
  FakeCWSInfo cws;
  // The store doesn't know any of them.
  cws.info.emplace();
  auto reason = [&](const std::string& id, int manifest_version,
                    ManifestLocation location, bool from_store) {
    scoped_refptr<const Extension> extension =
        extensions::ExtensionBuilder("Off-store test")
            .SetID(id)
            .SetManifestVersion(manifest_version)
            .SetLocation(location)
            .SetManifestKey("update_url",
                            "https://clients2.google.com/service/update2/crx")
            .AddFlags(from_store ? Extension::FROM_WEBSTORE
                                 : Extension::NO_FLAGS)
            .Build();
    return extensions::ExtensionSafetyCheckUtils::
        GetSafetyCheckWarningReasonHelper(
            &cws, extensions::BitMapBlocklistState::NOT_BLOCKLISTED,
            browser()->GetProfile(), *extension);
  };
  const std::string other(32, 'c');
  constexpr auto kNone = SafetyCheckWarningReason::kNone;
  constexpr auto kOffstore = SafetyCheckWarningReason::kOffstore;

  // Koan's uBlock Origin: no warning.
  EXPECT_EQ(kNone, reason(kUBlockOriginId, 2, ManifestLocation::kInternal,
                          /*from_store=*/false));
  // Its ID copied into an unpacked extension (developer mode off): warned.
  EXPECT_EQ(kOffstore, reason(kUBlockOriginId, 2, ManifestLocation::kUnpacked,
                              /*from_store=*/false));
  // An MV2 extension from the store, which no longer has it: no warning.
  // (Upstream warns: it is the case the hook exists for.)
  EXPECT_EQ(kNone, reason(other, 2, ManifestLocation::kInternal,
                          /*from_store=*/true));
  // An MV2 extension that didn't come from the store: warned.
  EXPECT_EQ(kOffstore, reason(other, 2, ManifestLocation::kInternal,
                              /*from_store=*/false));
  // MV3, from the store or not: warned, as upstream.
  EXPECT_EQ(kOffstore, reason(other, 3, ManifestLocation::kInternal,
                              /*from_store=*/true));
  EXPECT_EQ(kOffstore, reason(other, 3, ManifestLocation::kInternal,
                              /*from_store=*/false));
}

// The guard: with Koan's feature off, upstream's deprecation blocks MV2 again,
// so the hook is where upstream decides. If upstream stops blocking MV2, or
// decides elsewhere, this fails: drop or move the patch then.
class KoanManifestV2OffBrowserTest : public KoanManifestV2BrowserTest {
 public:
  KoanManifestV2OffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanManifestV2Extensions);
  }

 private:
  base::test::ScopedFeatureList features_;
};

IN_PROC_BROWSER_TEST_F(KoanManifestV2OffBrowserTest, UpstreamBlocksMV2) {
  EXPECT_FALSE(Load(/*packed=*/true, /*should_fail=*/true));
  EXPECT_FALSE(FindByName(browser()->GetProfile(), kName));
}

// uBlock Origin, built in. Browser tests run with --disable-default-apps,
// which keeps it out of every other test; these turn it back on.
class KoanUBlockOriginBrowserTest : public KoanManifestV2BrowserTest {
 public:
  void SetUpDefaultCommandLine(base::CommandLine* command_line) override {
    KoanManifestV2BrowserTest::SetUpDefaultCommandLine(command_line);
    command_line->RemoveSwitch(::switches::kDisableDefaultApps);
  }

 protected:
  ExtensionRegistry* registry() {
    return ExtensionRegistry::Get(browser()->GetProfile());
  }

  bool IsOn() {
    return registry()->enabled_extensions().Contains(kUBlockOriginId);
  }

  bool WaitUntilOn() {
    return base::test::RunUntil([&] {
      return IsOn() && browser()->GetProfile()->GetPrefs()->GetBoolean(
                           prefs::kUBlockOriginInstalled);
    });
  }

  // Whether uBlock Origin is installed, updated or turned on within `wait`
  // (an install or update takes about a second): the second start of a
  // PRE_ test must leave it alone.
  bool ChangesWithin(base::TimeDelta wait) {
    class Watch : public extensions::ExtensionRegistryObserver {
     public:
      void OnExtensionLoaded(content::BrowserContext*,
                             const Extension* extension) override {
        changed |= extension->id() == kUBlockOriginId;
      }
      void OnExtensionInstalled(content::BrowserContext*,
                                const Extension* extension,
                                bool) override {
        changed |= extension->id() == kUBlockOriginId;
      }
      bool changed = false;
    } watch;
    base::ScopedObservation<ExtensionRegistry,
                            extensions::ExtensionRegistryObserver>
        observation(&watch);
    observation.Observe(registry());
    base::RunLoop loop;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, loop.QuitClosure(), wait);
    loop.Run();
    return watch.changed;
  }
};

// On in a new profile, as an ordinary MV2 extension with Koan's ID, and it
// blocks an ad server from EasyList (`||adnxs.com^`) once its lists load.
IN_PROC_BROWSER_TEST_F(KoanUBlockOriginBrowserTest,
                       OnAndBlockingInANewProfile) {
  ASSERT_TRUE(WaitUntilOn());
  const Extension* ublock =
      registry()->enabled_extensions().GetByID(kUBlockOriginId);
  ASSERT_TRUE(ublock);
  EXPECT_EQ("uBlock Origin", ublock->name());
  EXPECT_EQ(2, ublock->manifest_version());
  EXPECT_EQ(extensions::mojom::ManifestLocation::kInternal, ublock->location());
  EXPECT_FALSE(IsAffected(*ublock));

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/empty.html")));
  const GURL ad = embedded_test_server()->GetURL("ib.adnxs.com", "/ad.js");
  EXPECT_TRUE(base::test::RunUntil([&] { return !Fetches(browser(), ad); }));
  EXPECT_TRUE(
      Fetches(browser(), embedded_test_server()->GetURL("/empty.html")));
}

// Turned off, it stays off: Koan's next start doesn't turn it back on.
IN_PROC_BROWSER_TEST_F(KoanUBlockOriginBrowserTest, PRE_OffStaysOff) {
  ASSERT_TRUE(WaitUntilOn());
  extensions::ExtensionRegistrar::Get(browser()->GetProfile())
      ->DisableExtension(kUBlockOriginId,
                         {extensions::disable_reason::DISABLE_USER_ACTION});
  EXPECT_FALSE(IsOn());
}

IN_PROC_BROWSER_TEST_F(KoanUBlockOriginBrowserTest, OffStaysOff) {
  EXPECT_FALSE(ChangesWithin(base::Seconds(5)));
  EXPECT_TRUE(registry()->disabled_extensions().Contains(kUBlockOriginId));
  EXPECT_FALSE(IsOn());
}

// Removed, it stays removed.
IN_PROC_BROWSER_TEST_F(KoanUBlockOriginBrowserTest, PRE_RemovedStaysRemoved) {
  ASSERT_TRUE(WaitUntilOn());
  std::u16string error;
  ASSERT_TRUE(extensions::ExtensionRegistrar::Get(browser()->GetProfile())
                  ->UninstallExtension(kUBlockOriginId,
                                       extensions::UNINSTALL_REASON_FOR_TESTING,
                                       &error))
      << error;
  EXPECT_FALSE(registry()->GetInstalledExtension(kUBlockOriginId));
}

IN_PROC_BROWSER_TEST_F(KoanUBlockOriginBrowserTest, RemovedStaysRemoved) {
  EXPECT_FALSE(ChangesWithin(base::Seconds(5)));
  EXPECT_FALSE(registry()->GetInstalledExtension(kUBlockOriginId));
  EXPECT_TRUE(browser()->GetProfile()->GetPrefs()->GetBoolean(
      prefs::kUBlockOriginInstalled));
}

}  // namespace

}  // namespace koan
