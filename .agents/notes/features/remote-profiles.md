# SSH remote profiles

> Status: partial (slice 1 of 3, core only; unbuilt and unrun when written) · Platforms: macOS, Linux (not in the
> Flatpak yet) · Updated: 2026-12-08
> Code: `src/browser/remote/` (`koan_remote_prefs.*` the setting and the pref writer, `koan_remote_profile_controller.*`
> one profile's tunnel, `koan_remote_profiles.*` the profiles, tabs, dev switch and extension transformers,
> `koan_ssh_*` the tunnel manager brought over from the old build), `:koan_remote_unittests`;
> patches `chrome/browser/profiles/pref_service_builder_utils.cc`, `chrome/browser/chrome_browser_main.cc`,
> `chrome/browser/extensions/chrome_extensions_browser_client.cc` (+ `BUILD.gn` deps)
> Related: issue [#445](https://github.com/koan-browser/koan/issues/445) (the spec and its source checks),
> [decision](../decisions/2026-12-08-ssh-remote-profiles.md), OpenSSH facts and the tunnel's threat model:
> [upstream/remote-spaces.md](../upstream/remote-spaces.md), the old build's proxy audit:
> [upstream/space-proxy.md](../upstream/space-proxy.md)

Someone who develops on a Linux box and has only ssh to it wants one browser context in which `localhost:3000` is
the box's port 3000, and in which nothing silently goes to the laptop's own network. A remote profile is that
context: a Koan profile connected to an ssh host, whose every page goes through an SSH tunnel Koan runs itself.
The old build shipped it per Space, through a network hook patch; the new base does it per profile, through the
profile's own proxy pref.

## Product

- A profile is remote, not a Space. Its remote is an ssh destination typed as for `ssh` (`box`,
  `me@203.0.113.5:2222`, or a `Host` from `~/.ssh/config`).
- Everything the profile loads goes through the box, `localhost`, `*.localhost`, `127/8`, `[::1]` and link-local
  included, and names are resolved by the box.
- While the tunnel is down the profile's pages fail; they never load directly. Other profiles stay direct.
- The tunnel starts when the profile has a tab (a blank new tab counts), reconnects with a growing wait after a
  drop, a wake or a network change, stops 30 s after the last tab closes and when Koan quits. Tabs that failed
  while it connected reload once it is up.
- WebRTC in a remote profile never sends UDP outside the proxy (`disable_non_proxied_udp`).
- An extension can't change a remote profile's proxy or WebRTC policy. An extension that already controlled the proxy,
  the WebRTC policy or the proxy override rules loses that control when the profile becomes remote, when a remote
  profile loads, and whenever it takes control again; Koan records which extension it was. If Koan can't remove the
  control, the tunnel doesn't run and the profile is never called connected. A policy, a proxy command-line flag or
  proxy override rules from a policy can't be stopped; Koan detects them and never calls such a profile connected.
- Koan never answers one of ssh's questions for the user and never sends ssh an empty secret.

## Flow

Slice 1 has no UI. To try it, start Koan with `--koan-remote-profile=<destination>`: the profile Koan starts with
(the one `--profile-directory` names, else the last used) becomes remote and stays remote;
`--koan-clear-remote-profile` makes it direct again at once (and wins if both switches are given). An empty or missing
value of `--koan-remote-profile`, or one that isn't UTF-8, is logged and changes nothing: `base::CommandLine` can't
tell `--koan-remote-profile=` from the switch without `=`. Until the shell's prompt dialog exists (slice 2), every
question ssh asks is refused, so the host key must already be in `known_hosts` and the key must be usable without a
passphrase prompt (in the agent). The state and any override are in the log (`--enable-logging=stderr`, `--v=1`
for every state change).

Slice 2: "Connect over SSH..." with the `~/.ssh/config` hosts, a state dot next to the profile chip (green
connected, yellow connecting, red failed or overridden, grey stopped) with Reconnect, and ssh's prompts as a dialog
in the shell. Slice 3: the Linux Flatpak.

## Tech

Upstream audit: #445's first comment (Chromium 159.0.8154.59, file and line for every claim). The short version:
a user-store value of the profile's `proxy` pref precedes the system proxy and reaches every network context of the
profile and its Incognito live; `fixed_servers` with one `socks5://` server and the bypass list `<-loopback>` sends
loopback through the proxy and never falls back to direct; an empty server, PAC, per-scheme maps and bypass hits do
go direct, so Koan writes none of them. A non-empty server that parses as no proxy is a proxy list with nothing in it,
which fails every request (DOWN, below).

- **The setting** (`koan_remote_prefs.h`): profile pref `koan.remote` = `{"ssh": "<destination as typed>"}`. Any
  non-empty dict is remote (fail closed: a value Koan can't parse holds DOWN and starts no tunnel).
- **The writer** (`WriteRemoteProxy()`): while remote, the user store holds `proxy` = `fixed_servers`,
  `socks5://127.0.0.1:<port>`, `bypass_list` `<-loopback>`, and `webrtc.ip_handling_policy` =
  `disable_non_proxied_udp`. `<port>` is the tunnel's only in `SshTunnelState::kConnected` (ssh printed the ready
  line with the attempt's token, and the port answers SOCKS5). Every other state, and any doubt, is DOWN: the same
  value with the server `koan-tunnel-down://no-tunnel` (`kDownServer`). DOWN names no port, so no other program can
  listen where it points. At 159 its unknown scheme makes `ProxyList::AddProxyChain()` drop the only entry, so
  `ProxyRules::ParseFromString()` gives a `PROXY_LIST` with no proxy; those rules are not `empty()`, so `Apply()` hands
  every URL the empty list instead of going direct, and `HttpStreamFactory::JobController` (and
  `ProxyResolvingClientSocket`) fail the request with `ERR_NO_SUPPORTED_PROXIES` before any connection.
  `PrefConfigToNetConfig()` and the Mojo traits of `ProxyRules` pass that type and empty list through unchanged.
  The values the user store held before are saved once in `koan.remote_saved` (never a value of Koan's own) and put
  back, or cleared, when the setting goes.
- **At rest the pref never names a live port.** `ApplyRemotePrefsWhenLoaded()` runs from `CreateProfilePrefService()`
  (patch) as the PrefService's first init observer, so before `ProfileImpl::OnPrefsLoaded()` and the profile's
  `ProxyConfigMonitor`: a remote profile is rewritten to DOWN (a crash may have left a live port on disk), and a
  profile whose setting went while Koan owned its prefs gets them back. The controller's destructor writes DOWN
  again when the profile goes or Koan quits.
- **Overrides** (`FindProxyOverride()`): after every write and on every change of `proxy`,
  `webrtc.ip_handling_policy` or `proxy_override_rules` (of the profile and of each off-the-record profile), Koan
  looks for a store above the user's (managed or custodian: policy; extension; else the command line), a non-empty
  `proxy_override_rules`, and the switches `--proxy-server`, `--no-proxy-server`, `--proxy-pac-url`,
  `--proxy-auto-detect` (`--proxy-bypass-list` alone is not one: upstream reads it only with `--proxy-server`). Any
  of them is `RemoteProfileStatus::overridden_by`; the profile is then not `connected()` and failed tabs aren't
  reloaded. A user-store write by anyone else is rewritten.
- **Extensions** (patch, `RegisterTransformers()`): the `proxy` pref's transformer is
  `koan::CreateProxyPrefTransformer()`, upstream's `ProxyPrefTransformer` with `IsExtensionModifiable()` false for a
  remote profile or its Incognito, so `chrome.proxy.settings.set` answers "not controllable"; WebRTC's policy gets
  an identity transformer with the same rule (`ExtensionsMayChangeProxyPrefs()` in `:prefs`). The transformer only
  stops new `set()` calls (only `SetFunction` asks it at 159), so a value an extension set earlier, or one that comes
  back when an extension is enabled again, is removed: whenever an extension's value is the effective one for
  `proxy`, `webrtc.ip_handling_policy` or `proxy_override_rules` in the profile or its Incognito, the controller runs
  the profiles code's `RemoveExtensionControl()`, which calls `ExtensionPrefsHelper::RemoveExtensionControlledPref()`
  (what `chrome.*.settings.clear()` calls; it also drops the value from the Preferences file) in all four scopes for
  each installed extension that controls one of them, until none does. The extensions' ids and names are in
  `RemoteProfileStatus::removed_extensions` for the shell (slice 2). If the control is still there afterwards,
  `blocked_by_extension` is set: no tunnel runs, the pref stays DOWN, `overridden_by` is `kExtension`, and the
  extension's value is still the effective one until it goes. `proxyOverrideRulesPrivate`'s own transformer is not
  wrapped: a value it sets is removed at once by the same path.
- **The controller** (`RemoteProfileController`, no Views, no Profile): exists while the profile is remote; owns the
  `SshTunnel` (keyed by the profile: one per profile folder), its `SshTunnelSystemEvents`, the prompt delegate and
  the 30 s stop timer; a new host is a new tunnel, DOWN until it is proved. Prompt delegate for now:
  `CancellingSshPromptDelegate` (a secret is cancelled, which kills ssh; a question gets "no"). `Update()` never drops
  a call made while it runs (Koan's own write, an extension's control going, a status callback that reconnects or
  changes the host): it runs again before it returns, and `Reconnect()` and a host change write DOWN at once. One
  `Update()` runs at most `kMaxUpdatePasses` (16) passes; past that something changes the state on every pass (a
  status callback that always reconnects), so it writes DOWN, logs an error and returns, and the next event starts a
  fresh `Update()`. A host
  change stops the old tunnel and destroys it in a later task, because it can happen inside that tunnel's own
  notification. A status callback must not destroy the controller (or remove the setting, which makes the owner
  destroy it); it must post that.
- **The profiles** (`koan_remote_profiles.cc`, started from `ChromeBrowserMainParts::PreMainMessageLoopRunImpl()`
  next to pinned tabs and uBlock): an entry per regular profile (not guest, system or Incognito) that makes and
  destroys the controller as `koan.remote` changes, and restores the saved values itself when the setting goes
  while no controller exists (the dev switch at start); `Recheck()` of the controller when the extension system is
  ready and, posted, on every `ExtensionRegistryObserver::OnExtensionLoaded()` (loading or enabling an extension
  changes no pref, so an extension that was not in the registry when the controller was made would otherwise keep
  the profile blocked for good); tab count over `GlobalBrowserCollection` (any window of the
  profile or its Incognito with a tab; posted, coalesced); failed tabs (`PAGE_TYPE_ERROR`) reloaded after connect;
  off-the-record profiles' prefs added to the controller; inside the Flatpak (`/.flatpak-info`) no platform, so the
  profile stays DOWN with `available` false.
- **The tunnel manager** (`koan_ssh_*`): the old build's `src/browser/remote/` at `old-build-final`, unchanged but
  for comments (`.agents/notes` paths). Design, OpenSSH facts and threat model: [remote-spaces](../upstream/remote-spaces.md).
- **Tests**: `koan_remote_unittests` (`autoninja -C out/Koan koan/browser/remote:koan_remote_unittests`): the old
  tunnel, askpass, config, command, failure, platform and system-event tests; `koan_remote_prefs_unittest.cc` (the
  value's shape, `PrefConfigToNetConfig` sending localhost and every host to the SOCKS5 proxy, DOWN through the same
  net code as a `PROXY_LIST` with no proxy that is not `empty()` and gives every URL an empty `ProxyInfo`, DOWN at
  load, the init-observer branch with prefs that load asynchronously, a missing registration is a CHECK, save and
  restore, overrides, extension control found, the transformers' rule, the dev switch's reading);
  `koan_remote_profile_controller_unittest.cc` (DOWN until proved, live port, DOWN on every loss, reload once, 30 s
  stop, new host, removal restores, unusable host, no platform, overrides, an extension's earlier and later control
  removed and recorded, control Koan can't remove keeps the tunnel off, a late extension removed by `Recheck()`,
  Incognito, a status callback that reconnects or changes the host, one that always reconnects stops at the pass
  limit, a cancelled password kills ssh). Not unit tested, because the unit target has no `Profile`
  and no extension system: the glue in `koan_remote_profiles.cc` (`ProfileEntry`, tab counting, `ReloadFailedTabs`,
  `ApplySwitch`, `RemoveExtensionControl()` against the real `ExtensionPrefValueMap`) and the two transformer classes
  themselves. No browser test or e2e yet (#445 section 7).
- **The browser test DOWN needs** (once a build exists): with a remote profile on DOWN, a page load fails with
  `ERR_NO_SUPPORTED_PROXIES`, and a listener on `127.0.0.1` sees no connection. If that test fails, the fallback is a
  dead listener Koan holds itself: bind `127.0.0.1:0`, never serve, write that port as DOWN for the process's
  lifetime, and keep rewriting DOWN at rest at load.

## Not covered by the proxy

Upstream at 159 has consumers that never ask the profile's proxy, so neither DOWN nor the live tunnel port governs
them (the re-check of #826 read each). None of them is a defect of slice 1, but a remote profile is not a full
network sandbox until they are handled:

- **DNS over HTTPS.** `net/dns/dns_http_attempt.cc` sets `LOAD_BYPASS_PROXY`, so with secure DNS on, the laptop
  sends DoH queries directly to the resolver. Page loads are not affected (SOCKS5 through the tunnel resolves names on
  the box), but other lookups of the profile's network context can reveal names from the laptop. Slice 2 should check
  which lookups a remote profile still makes and, if any, turn secure DNS off for remote profiles or say so in
  Settings.
- **Cast DIAL.** The DIAL device-description fetcher (`dial_url_fetcher.cc`) bypasses the proxy and talks to the
  laptop's own LAN; Cast discovery is browser-wide, not per profile. A remote profile can therefore still see and
  reach Cast devices next to the laptop. Slice 2 should decide whether a remote profile hides the Cast entry points;
  it does not leak the box's traffic.
- **`chrome.sockets` (Chrome Apps).** Its TCP and UDP sockets connect directly from the laptop. Chrome Apps are
  deprecated on desktop, so slice 2 or 3 only needs to note it, or refuse such apps in a remote profile if one is ever
  seen in use.
- **Direct Sockets** (Isolated Web Apps). Raw TCP and UDP from the laptop, without the proxy. Only IWAs with the
  permission can use it; slice 2 should list it in the remote profile's help text and slice 3 should check whether
  the Flatpak build enables IWAs at all.
- WebRTC outside `disable_non_proxied_udp` (`webrtc.ip_handling_url`, below under "Open questions").

## Decisions

- 2026-12-08: a profile is remote, not a Space; the profile's own proxy pref replaces the old network hook; one
  extension-side patch; Linux in scope (Flatpak in slice 3); a policy or flag is only detected; Chromium's proxy
  error page while down; Koan owns the WebRTC policy while remote
  ([decision](../decisions/2026-12-08-ssh-remote-profiles.md), owner, #445).
- 2026-12-08: slice 1's implementation choices, listed in the same decision file (agent, owner to review).
- 2026-12-08, after the review of #826 (orchestrator): DOWN is a server that parses as no proxy, not a port; an
  extension's control of a remote profile's proxy is removed, and if it can't be, the tunnel doesn't run. Same
  decision file.

## Open questions

- Whether DOWN fails every request with no connection at run time (the browser test above; the fallback is the dead
  listener). Any consumer of a resolved `ProxyInfo` other than the two read at 159 that calls `proxy_chain()` on an
  empty list would CHECK.
- No retry after a failed tunnel in slice 1: a cancelled sign-in or a changed host key waits for `Reconnect()`, which
  nothing calls until slice 2 wires it to the shell.
- The link path of `koan::CreateProxyPrefTransformer()` and `CreateWebRtcPrefTransformer()`: they are defined in
  `:profiles`, which only `webui_browser:impl` pulls in; check that every binary linking
  `chrome_extensions_browser_client` links them in the first build.
- The remote setting lives only in the profile's Preferences file, the file it protects: a damaged or reset file makes
  the profile direct with no warning. A Local State list of remote profile folders would catch it.
- Removing an extension's value runs inside `ExtensionPrefValueMap`'s change notification (the controller reacts to
  the pref change synchronously); whether every upstream caller tolerates that is unconfirmed until a build runs it.
- An extension's stored value is in `ExtensionPrefValueMap` from the moment `ExtensionPrefs` is created, before the
  controller exists (`StartRemoteProfiles()` for the start-up profile, `OnProfileAdded()` for later ones), and at run
  time Chromium's own proxy observer may run before Koan's: in either window the profile's network context can be
  sent the extension's config before Koan removes it. No tab loads in that window, but non-tab traffic of the profile
  could (the re-check of #826, finding 2).
- Removing an extension's control is permanent: `RemoveExtensionControlledPref()` deletes the stored value, as
  `chrome.*.settings.clear()` does, and making the profile local again does not put it back. The user sees which
  extension lost it only from slice 2 (`removed_extensions`); until then a `LOG(WARNING)` is the only trace. Slice 2
  should tell the user before the first removal, or record the removed values so that they can be restored.
- Level-of-control events stay stale: Koan's transformers do not override `CreateModifiabilityObserver()`, so open
  `chrome.proxy.settings.onChange` and `chrome.privacy` listeners keep the old `levelOfControl` when a profile becomes
  remote or local, until the next change of the value. `set()` is refused correctly either way. Slice 2.
- The real removal function, `RemoveExtensionControl(Profile*)` in `koan_remote_profiles.cc` (its loop, the scopes,
  the next extension taking over), has no test: the unit target has no extension system, and the controller tests use
  a stand-in over `TestingPrefServiceSimple` that removes in one call. A test needs a real `ExtensionPrefValueMap` and
  `ExtensionPrefsHelper` (a `chrome/browser/extensions` unit test) or the loop moved behind a small interface.
- `webrtc.ip_handling_url` (a per-URL WebRTC policy that a user value, a policy or `chrome.privacy`'s
  `webRTCIPHandlingUrl` can set) overrides the WebRTC policy for matching URLs; Koan doesn't watch it yet.
- Whether WebRTC with `disable_non_proxied_udp` behind a SOCKS5 proxy gathers only TCP candidates, and whether
  Webium's tab WebContents get the profile's renderer preferences (#445 A8).
- Open connections made through a previous port live until they close (#445 section 2).
- Key files on disk in the Flatpak, and how a second profile is made and opened on the new base (#445 open
  questions).
