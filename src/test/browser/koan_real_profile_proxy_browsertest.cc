// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// A proxy per real profile (#795, tracker #742,
// .agent/notes/upstream/real-profiles.md "A proxy per profile"): with
// features::kKoanRealProfiles on, everything a Koan profile loads goes
// through its proxy with a container's rules (#445): its tabs, its service
// workers, its extensions' requests and its prefetches, with host names
// resolved by the proxy, never direct. Disconnected and a proxy that is gone
// fail closed. An SSH tunnel's port, known only once ssh is up, is picked up
// when it connects. Off, nothing changes.

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/synchronization/lock.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/thread_annotations.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "extensions/common/extension.h"
#include "extensions/test/test_extension_dir.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_container_proxies.h"
#include "koan/browser/containers/koan_container_proxy.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_profile_proxy.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/remote/koan_ssh_test_fakes.h"
#include "koan/browser/ui/views/koan_space_profiles.h"
#include "koan/browser/ui/views/koan_space_tunnels.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "koan/test/browser/koan_browser_test_utils.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "net/base/net_errors.h"
#include "net/base/network_anonymization_key.h"
#include "net/proxy_resolution/proxy_info.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "services/network/public/mojom/proxy_lookup_client.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace koan {

namespace {

using containers::ProxySetting;
using containers::RuntimeProxy;
using real_profiles::ProfileProxy;

Profile* ProfileOf(content::WebContents* contents) {
  return contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
                  : nullptr;
}

// What a request for `url` goes through in `partition`: a PAC string
// ("DIRECT", "PROXY 127.0.0.1:8080", "SOCKS5 127.0.0.1:1080"), "" for
// nothing at all, or "error".
class ProxyLookup : public network::mojom::ProxyLookupClient {
 public:
  static std::string Run(content::StoragePartition* partition,
                         const GURL& url) {
    ProxyLookup lookup;
    partition->GetNetworkContext()->LookUpProxyForURL(
        url, net::NetworkAnonymizationKey(),
        lookup.receiver_.BindNewPipeAndPassRemote());
    return lookup.result_.Get();
  }

  // network::mojom::ProxyLookupClient:
  void OnProxyLookupComplete(
      int32_t net_error,
      const std::optional<net::ProxyInfo>& proxy_info) override {
    result_.SetValue(net_error != net::OK || !proxy_info
                         ? "error"
                         : proxy_info->proxy_list().ToPacString());
  }

 private:
  mojo::Receiver<network::mojom::ProxyLookupClient> receiver_{this};
  base::test::TestFuture<std::string> result_;
};

// A page that registers the service worker below and waits until it is
// active.
constexpr char kServiceWorkerPage[] = R"(<!doctype html>
<script>
async function registerAndWait() {
  await navigator.serviceWorker.register('/sw.js');
  await navigator.serviceWorker.ready;
  return 'ready';
}
</script>)";

// A service worker that fetches as it installs.
constexpr char kServiceWorker[] = R"(
self.addEventListener('install', event => {
  event.waitUntil(fetch('/from-service-worker'));
});)";

// A page that prefetches: a resource hint, and speculation rules (which
// upstream doesn't start while a proxy is set, PrefetchService's
// kExistingProxy; either way never direct).
constexpr char kPrefetchPage[] = R"(<!doctype html>
<link rel="prefetch" href="/prefetched">
<script type="speculationrules">
{"prefetch": [{"source": "list", "urls": ["/speculated"]}]}
</script>)";

class KoanRealProfileProxyBrowserTest : public InProcessBrowserTest {
 public:
  KoanRealProfileProxyBrowserTest() {
    features_.InitAndEnableFeature(features::kKoanRealProfiles);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    // The "site": whatever reaches it went around the proxy.
    embedded_test_server()->RegisterRequestMonitor(
        base::BindRepeating(&KoanRealProfileProxyBrowserTest::OnDirectRequest,
                            base::Unretained(this)));
    ASSERT_TRUE(embedded_test_server()->Start());
    // The proxy: an HTTP proxy that answers every request itself, and
    // records its path.
    proxy_.RegisterRequestHandler(
        base::BindRepeating(&KoanRealProfileProxyBrowserTest::OnProxyRequest,
                            base::Unretained(this)));
    ASSERT_TRUE(proxy_.Start());

    ASSERT_TRUE(WaitForSpaceCount(browser(), 1));
    spaces_ = GetSpaces(browser());
    ASSERT_TRUE(spaces_);
    const std::optional<std::string> dir = CreateSpaceProfile(host(), u"Work");
    ASSERT_TRUE(dir);
    work_dir_ = *dir;
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return real_profiles::GetLoadedProfile(work_dir_) != nullptr; }));
    work_ = real_profiles::GetLoadedProfile(work_dir_);
    spaces_->CreateSpace(u"Office", u"", {}, std::string(), work_dir_);
    ASSERT_TRUE(WaitForSpaceCount(browser(), 2));
    office_ = *spaces_->GetActiveSpace();
  }

 protected:
  Profile* host() { return browser()->GetProfile(); }
  Profile* work() { return work_; }

  // The proxy's server, as the setting has it.
  std::string ProxyServer() {
    return base::StrCat(
        {"http://127.0.0.1:", base::NumberToString(proxy_.port())});
  }

  GURL Site(std::string_view path) {
    return embedded_test_server()->GetURL(path);
  }

  bool SetWorkProxy(std::optional<ProxySetting> setting) {
    if (!ProfileProxy::SetProxySetting(work_dir_, setting)) {
      return false;
    }
    Flush();
    return true;
  }

  // Waits until Work's network contexts have its proxy.
  void Flush() {
    if (ProfileProxy* proxy = ProfileProxy::Find(work())) {
      proxy->FlushForTesting();
    }
  }

  std::string LookUpInWork(const GURL& url) {
    Flush();
    return ProxyLookup::Run(work()->GetDefaultStoragePartition(), url);
  }

  // Opens `url` in a new tab of the shown Space, as the URL bar does.
  content::WebContents* OpenTab(const GURL& url) {
    NavigateParams params(browser(), url, ui::PAGE_TRANSITION_TYPED);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    ui_test_utils::NavigateToURL(&params);
    return params.navigated_or_inserted_contents;
  }

  // The net error of loading `url` in `contents`.
  int Load(content::WebContents* contents, const GURL& url) {
    Flush();
    content::TestNavigationObserver observer(contents);
    contents->GetController().LoadURL(url, content::Referrer(),
                                      ui::PAGE_TRANSITION_TYPED, std::string());
    observer.Wait();
    return observer.last_net_error_code();
  }

  bool ProxySaw(std::string_view path) {
    base::AutoLock lock(lock_);
    return std::ranges::contains(proxied_, path);
  }

  bool WaitUntilProxySaw(std::string_view path) {
    return base::test::RunUntil([&] { return ProxySaw(path); });
  }

  std::vector<std::string> DirectRequests() {
    base::AutoLock lock(lock_);
    return direct_;
  }

  net::EmbeddedTestServer proxy_;
  // Outlives the browser's teardown, which ends the tunnel that uses it.
  remote::FakeSshTunnelPlatform ssh_platform_;
  raw_ptr<KoanWorkspaceController> spaces_ = nullptr;
  tab_groups::TabGroupId office_ = tab_groups::TabGroupId::CreateEmpty();
  std::string work_dir_;
  raw_ptr<Profile> work_ = nullptr;

 private:
  void OnDirectRequest(const net::test_server::HttpRequest& request) {
    base::AutoLock lock(lock_);
    direct_.emplace_back(request.GetURL().path());
  }

  std::unique_ptr<net::test_server::HttpResponse> OnProxyRequest(
      const net::test_server::HttpRequest& request) {
    // A proxied request names its host: its Host header, its absolute URL.
    const std::string path(request.GetURL().path());
    {
      base::AutoLock lock(lock_);
      proxied_.push_back(path);
    }
    auto response = std::make_unique<net::test_server::BasicHttpResponse>();
    if (path == "/sw.js") {
      response->set_content_type("text/javascript");
      response->set_content(kServiceWorker);
    } else if (path == "/sw.html") {
      response->set_content_type("text/html");
      response->set_content(kServiceWorkerPage);
    } else if (path == "/prefetch.html") {
      response->set_content_type("text/html");
      response->set_content(kPrefetchPage);
    } else {
      // The path it was asked for, as the hands-on test's page shows it.
      response->set_content_type("text/html");
      response->set_content(
          base::StrCat({"<!doctype html><title>Proxied ", path, "</title>"}));
    }
    return response;
  }

  base::Lock lock_;
  std::vector<std::string> proxied_ GUARDED_BY(lock_);
  std::vector<std::string> direct_ GUARDED_BY(lock_);
  base::test::ScopedFeatureList features_;
};

IN_PROC_BROWSER_TEST_F(KoanRealProfileProxyBrowserTest,
                       EverythingInTheProfileGoesThroughItsProxy) {
  // Set while the profile's network context exists already (it loaded).
  ASSERT_TRUE(SetWorkProxy(ProxySetting{.server = ProxyServer()}));
  const std::string through =
      base::StrCat({"PROXY 127.0.0.1:", base::NumberToString(proxy_.port())});
  // Loopback too: there is no implicit bypass.
  EXPECT_EQ(through, LookUpInWork(Site("/")));
  EXPECT_EQ(through, LookUpInWork(GURL("http://localhost:3000/")));
  // The host and its other partitions stay direct.
  EXPECT_EQ("DIRECT",
            ProxyLookup::Run(host()->GetDefaultStoragePartition(), Site("/")));

  // A tab of the profile's Space.
  spaces_->SwitchTo(office_);
  content::WebContents* tab = OpenTab(Site("/page"));
  ASSERT_TRUE(tab);
  EXPECT_EQ(work(), ProfileOf(tab));
  EXPECT_EQ(u"Proxied /page", tab->GetTitle());
  EXPECT_TRUE(ProxySaw("/page"));

  // Names are resolved by the proxy, not here: this one has no address.
  EXPECT_EQ(net::OK, Load(tab, GURL("http://only-the-proxy-knows.test/dns")));
  EXPECT_EQ(u"Proxied /dns", tab->GetTitle());

  // A service worker: its script and its own fetch.
  EXPECT_EQ(net::OK, Load(tab, Site("/sw.html")));
  EXPECT_EQ("ready", content::EvalJs(tab, "registerAndWait()"));
  EXPECT_TRUE(ProxySaw("/sw.js"));
  EXPECT_TRUE(WaitUntilProxySaw("/from-service-worker"));

  // A prefetch.
  EXPECT_EQ(net::OK, Load(tab, Site("/prefetch.html")));
  EXPECT_TRUE(WaitUntilProxySaw("/prefetched"));

  // An extension of the profile, from its service worker.
  extensions::TestExtensionDir extension_dir;
  extension_dir.WriteManifest(R"({
    "name": "Proxy test",
    "version": "1",
    "manifest_version": 3,
    "background": {"service_worker": "sw.js"},
    "host_permissions": ["http://127.0.0.1/*"]
  })");
  extension_dir.WriteFile(
      FILE_PATH_LITERAL("sw.js"),
      base::StrCat({"fetch('", Site("/from-extension").spec(), "');"}));
  scoped_refptr<const extensions::Extension> extension =
      extensions::ChromeTestExtensionLoader(work()).LoadExtension(
          extension_dir.UnpackedPath());
  ASSERT_TRUE(extension);
  EXPECT_TRUE(WaitUntilProxySaw("/from-extension"));

  // None of it went direct.
  EXPECT_EQ(std::vector<std::string>(), DirectRequests());

  // (The site is there for a request that does go direct: a Default tab's.)
  spaces_->SwitchTo(spaces_->GetSpaces()[0].id);
  content::WebContents* host_tab = OpenTab(Site("/direct"));
  ASSERT_TRUE(host_tab);
  EXPECT_EQ(host(), ProfileOf(host_tab));
  EXPECT_TRUE(std::ranges::contains(DirectRequests(), "/direct"));
}

IN_PROC_BROWSER_TEST_F(KoanRealProfileProxyBrowserTest, FailsClosed) {
  ASSERT_TRUE(SetWorkProxy(ProxySetting{.server = ProxyServer()}));
  spaces_->SwitchTo(office_);
  content::WebContents* tab = OpenTab(Site("/page"));
  ASSERT_TRUE(tab);
  ASSERT_EQ(work(), ProfileOf(tab));
  ASSERT_TRUE(ProxySaw("/page"));

  // Disconnected (as while a tunnel is down): nothing to connect through.
  ProfileProxy::Find(work())->SetRuntimeProxy(RuntimeProxy::Disconnected());
  EXPECT_EQ("", LookUpInWork(Site("/")));
  EXPECT_EQ(net::ERR_NO_SUPPORTED_PROXIES, Load(tab, Site("/disconnected")));
  EXPECT_FALSE(ProxySaw("/disconnected"));
  ProfileProxy::Find(work())->SetRuntimeProxy(std::nullopt);

  // The proxy is gone: the request fails rather than going direct.
  ASSERT_TRUE(proxy_.ShutdownAndWaitUntilComplete());
  EXPECT_EQ(net::ERR_PROXY_CONNECTION_FAILED, Load(tab, Site("/stopped")));
  EXPECT_EQ(std::vector<std::string>(), DirectRequests());

  // Direct again once the proxy is removed: the user's choice.
  ASSERT_TRUE(SetWorkProxy(std::nullopt));
  EXPECT_EQ("DIRECT", LookUpInWork(Site("/")));
  Load(tab, Site("/direct"));
  EXPECT_TRUE(std::ranges::contains(DirectRequests(), "/direct"));
}

// An SSH tunnel (#470) of a profile: the profile is disconnected until the
// tunnel is up, then goes through the tunnel's SOCKS port, known only then;
// down again, it is disconnected. The tunnel starts with the profile's
// first tab, which is in the host's window.
IN_PROC_BROWSER_TEST_F(KoanRealProfileProxyBrowserTest,
                       PicksUpTheTunnelsPortAtRuntime) {
  KoanSpaceTunnels* tunnels = KoanSpaceTunnels::For(host());
  ASSERT_TRUE(tunnels);
  // (The fixture's: the tunnel may retry until the profile goes, after the
  // test's body.)
  remote::FakeSshTunnelPlatform& platform = ssh_platform_;
  platform.set_socks_ready(true);
  tunnels->set_platform_for_testing(&platform);

  ASSERT_TRUE(SetWorkProxy(ProxySetting{.ssh = "box"}));
  EXPECT_EQ("", LookUpInWork(Site("/")));
  spaces_->SwitchTo(office_);
  content::WebContents* tab = OpenTab(Site("/before"));
  ASSERT_TRUE(tab);
  ASSERT_EQ(work(), ProfileOf(tab));
  EXPECT_EQ(net::ERR_NO_SUPPORTED_PROXIES, Load(tab, Site("/before")));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return platform.launched().size() == 1u; }));
  EXPECT_EQ("box", platform.launched()[0].destination.host);
  ASSERT_TRUE(tunnels->StatusFor(work_dir_));

  platform.EmitListening();
  const uint16_t port = platform.launched()[0].port;
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tunnels->StatusFor(work_dir_)->tunnel.state ==
           remote::SshTunnelState::kConnected;
  }));
  EXPECT_EQ(RuntimeProxy::LocalSocks5(port),
            ProfileProxy::Find(work())->Current());
  EXPECT_EQ(base::StrCat({"SOCKS5 127.0.0.1:", base::NumberToString(port)}),
            LookUpInWork(Site("/")));

  // ssh goes: disconnected, not the port another program could take.
  platform.Exit(255);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return ProfileProxy::Find(work())->Current() ==
           RuntimeProxy::Disconnected();
  }));
  EXPECT_EQ("", LookUpInWork(Site("/")));
  EXPECT_TRUE(DirectRequests().empty());
}

// Settings' Proxy row (#795): what it saves is the profile's, validated, and
// SpaceProfileInfo shows it.
IN_PROC_BROWSER_TEST_F(KoanRealProfileProxyBrowserTest, SettingsSetsIt) {
  EXPECT_TRUE(SetSpaceProfileProxy(host(), work_dir_,
                                   SpaceProfileProxyKind::kServer,
                                   "SOCKS5://127.0.0.1:1080"));
  EXPECT_EQ(ProxySetting{.server = "socks5://127.0.0.1:1080"},
            ProfileProxy::ProxySettingOf(work_dir_));
  EXPECT_EQ("SOCKS5 127.0.0.1:1080", LookUpInWork(Site("/")));
  std::optional<SpaceProfileInfo> info;
  for (SpaceProfileInfo& candidate : GetSpaceProfiles(host())) {
    if (candidate.id == work_dir_) {
      info = std::move(candidate);
    }
  }
  ASSERT_TRUE(info);
  EXPECT_EQ("socks5://127.0.0.1:1080", info->proxy);
  EXPECT_FALSE(info->proxy_disconnected);

  // Refused: SOCKS4 resolves names here; not a host ssh takes; not a
  // profile; nothing changes.
  EXPECT_FALSE(SetSpaceProfileProxy(host(), work_dir_,
                                    SpaceProfileProxyKind::kServer,
                                    "socks4://127.0.0.1:1080"));
  EXPECT_FALSE(SetSpaceProfileProxy(
      host(), work_dir_, SpaceProfileProxyKind::kSsh, "-oProxyCommand=sh"));
  EXPECT_FALSE(SetSpaceProfileProxy(host(), kDefaultSpaceProfileId,
                                    SpaceProfileProxyKind::kServer,
                                    "socks5://127.0.0.1:1080"));
  EXPECT_EQ(ProxySetting{.server = "socks5://127.0.0.1:1080"},
            ProfileProxy::ProxySettingOf(work_dir_));

  EXPECT_TRUE(SetSpaceProfileProxy(host(), work_dir_,
                                   SpaceProfileProxyKind::kDirect, ""));
  EXPECT_FALSE(ProfileProxy::ProxySettingOf(work_dir_));
  EXPECT_EQ("DIRECT", LookUpInWork(Site("/")));
}

// With the flag off, no profile has a proxy of Koan's, and a container's
// works as before.
class KoanRealProfileProxyFlagOffBrowserTest : public InProcessBrowserTest {
 public:
  KoanRealProfileProxyFlagOffBrowserTest() {
    features_.InitAndDisableFeature(features::kKoanRealProfiles);
  }

 private:
  base::test::ScopedFeatureList features_;
};

IN_PROC_BROWSER_TEST_F(KoanRealProfileProxyFlagOffBrowserTest, NothingChanges) {
  Profile* host = browser()->GetProfile();
  EXPECT_FALSE(ProfileProxy::For(host));
  EXPECT_FALSE(ProfileProxy::SetProxySetting(
      "Profile 1", ProxySetting{.server = "socks5://127.0.0.1:1080"}));
  EXPECT_FALSE(SetSpaceProfileProxy(host, "Profile 1",
                                    SpaceProfileProxyKind::kServer,
                                    "socks5://127.0.0.1:1080"));
  EXPECT_EQ("DIRECT", ProxyLookup::Run(host->GetDefaultStoragePartition(),
                                       GURL("http://localhost:3000/")));

  // A container's proxy, as #445 made it.
  containers::ContainerId box;
  {
    ScopedListPrefUpdate update(host->GetPrefs(), prefs::kUserContainers);
    box = containers::AddUserContainer(update.Get(), u"Linux box")->id;
  }
  containers::ContainerProxies* proxies =
      containers::ContainerProxies::For(host);
  ASSERT_TRUE(proxies->SetProxySetting(
      box, ProxySetting{.server = "socks5://127.0.0.1:1080"}));
  content::StoragePartition* partition =
      host->GetStoragePartition(containers::PartitionConfigFor(host, box));
  proxies->FlushForTesting();
  EXPECT_EQ("SOCKS5 127.0.0.1:1080",
            ProxyLookup::Run(partition, GURL("http://localhost:3000/")));
}

}  // namespace

}  // namespace koan
