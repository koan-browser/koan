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
- An extension can't change a remote profile's proxy or WebRTC policy. A policy, a proxy command-line flag or proxy
  override rules can't be stopped; Koan detects them and never calls such a profile connected.
- Koan never answers one of ssh's questions for the user and never sends ssh an empty secret.

## Flow

Slice 1 has no UI. To try it, start Koan with `--koan-remote-profile=<destination>`: the profile Koan starts with
(the one `--profile-directory` names, else the last used) becomes remote and stays remote;
`--koan-remote-profile=` (empty) makes it direct again. Until the shell's prompt dialog exists (slice 2), every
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
go direct, so Koan writes none of them.

- **The setting** (`koan_remote_prefs.h`): profile pref `koan.remote` = `{"ssh": "<destination as typed>"}`. Any
  non-empty dict is remote (fail closed: a value Koan can't parse holds the DOWN port and starts no tunnel).
- **The writer** (`WriteRemoteProxy()`): while remote, the user store holds `proxy` = `fixed_servers`,
  `socks5://127.0.0.1:<port>`, `bypass_list` `<-loopback>`, and `webrtc.ip_handling_policy` =
  `disable_non_proxied_udp`. `<port>` is the tunnel's only in `SshTunnelState::kConnected` (ssh printed the ready
  line with the attempt's token, and the port answers SOCKS5); every other state, and any doubt, is `kDownPort` (1).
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
  `--proxy-auto-detect`, `--proxy-bypass-list`. Any of them is `RemoteProfileStatus::overridden_by`; the profile is
  then not `connected()` and failed tabs aren't reloaded. A user-store write by anyone else is rewritten.
- **Extensions** (patch, `RegisterTransformers()`): the `proxy` pref's transformer is
  `koan::CreateProxyPrefTransformer()`, upstream's `ProxyPrefTransformer` with `IsExtensionModifiable()` false for a
  remote profile or its Incognito, so `chrome.proxy.settings.set` answers "not controllable"; WebRTC's policy gets
  an identity transformer with the same rule. A value an extension set before the profile became remote is not
  removed (only `SetFunction` asks the transformer at 159); it shows as an override.
- **The controller** (`RemoteProfileController`, no Views, no Profile): exists while the profile is remote; owns the
  `SshTunnel` (keyed by the profile: one per profile folder), its `SshTunnelSystemEvents`, the prompt delegate and
  the 30 s stop timer; a new host is a new tunnel, DOWN until it is proved. Prompt delegate for now:
  `CancellingSshPromptDelegate` (a secret is cancelled, which kills ssh; a question gets "no").
- **The profiles** (`koan_remote_profiles.cc`, started from `ChromeBrowserMainParts::PreMainMessageLoopRunImpl()`
  next to pinned tabs and uBlock): an entry per regular profile (not guest, system or Incognito) that makes and
  destroys the controller as `koan.remote` changes; tab count over `GlobalBrowserCollection` (any window of the
  profile or its Incognito with a tab; posted, coalesced); failed tabs (`PAGE_TYPE_ERROR`) reloaded after connect;
  off-the-record profiles' prefs added to the controller; inside the Flatpak (`/.flatpak-info`) no platform, so the
  profile stays DOWN with `available` false.
- **The tunnel manager** (`koan_ssh_*`): the old build's `src/browser/remote/` at `old-build-final`, unchanged but
  for comments (`.agents/notes` paths). Design, OpenSSH facts and threat model: [remote-spaces](../upstream/remote-spaces.md).
- **Tests**: `koan_remote_unittests` (`autoninja -C out/Koan koan/browser/remote:koan_remote_unittests`): the old
  tunnel, askpass, config, command, failure, platform and system-event tests; `koan_remote_prefs_unittest.cc` (the
  value's shape, `PrefConfigToNetConfig` sending localhost and every host to the SOCKS5 proxy, DOWN at load,
  save and restore, overrides); `koan_remote_profile_controller_unittest.cc` (DOWN until proved, live port, DOWN on
  every loss, reload once, 30 s stop, new host, removal restores, unusable host, no platform, overrides, Incognito,
  a cancelled password kills ssh). No browser test or e2e yet (#445 section 7).

## Decisions

- 2026-12-08: a profile is remote, not a Space; the profile's own proxy pref replaces the old network hook; one
  extension-side patch; Linux in scope (Flatpak in slice 3); a policy or flag is only detected; Chromium's proxy
  error page while down; Koan owns the WebRTC policy while remote
  ([decision](../decisions/2026-12-08-ssh-remote-profiles.md), owner, #445).
- 2026-12-08: slice 1's implementation choices, listed in the same decision file (agent, owner to review).

## Open questions

- Whether an unprivileged process can bind `127.0.0.1:1` on macOS (the DOWN port); a browser test should try it (#445
  rule 3).
- Whether WebRTC with `disable_non_proxied_udp` behind a SOCKS5 proxy gathers only TCP candidates, and whether
  Webium's tab WebContents get the profile's renderer preferences (#445 A8).
- Open connections made through a previous port live until they close (#445 section 2).
- Key files on disk in the Flatpak, and how a second profile is made and opened on the new base (#445 open
  questions).
