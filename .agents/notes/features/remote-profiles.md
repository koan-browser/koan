# SSH remote profiles

> Status: partial (slice 1 of 3, the core, built and run once on Linux at ec64f8a03, 2026-12-09, 11 of 12 items held,
> the fixes for what that run found unbuilt; slice 2, the shell, built and run unpacked on the host; slice 3, the
> Linux Flatpak, written and not built) · Platforms: macOS, Linux (in the Flatpak with SSH agent keys only) ·
> Updated: 2026-12-09
> Code: `src/browser/remote/` (`koan_remote_prefs.*` the setting and the pref writer, `koan_remote_profile_controller.*`
> one profile's tunnel, `koan_remote_profiles.*` the profiles, tabs, dev switch and extension transformers,
> `koan_remote_extension_pref_store.*` the extension pref store that hides extensions' proxy values from a remote
> profile, `koan_remote_shell.*` what the shell sees and the prompt delegate it answers,
> `koan_remote_profile_shell.h` a window's link, `koan_ssh_*` the tunnel manager brought over from the old build),
> `src/browser/koan_shell_events.cc` (the WebUI messages), `shell/src/remote/` (the dialog, the dot, the prompt
> dialog), `koan_ssh_flatpak.*` (slice 3: the sandbox's permission and the known_hosts arguments),
> `flatpak/dev.koan.Koan.yml` (the agent socket and two ssh files), `scripts/e2e/remote_ssh_shell.mjs`,
> `:koan_remote_unittests`;
> patches `chrome/browser/profiles/pref_service_builder_utils.cc`, `chrome/browser/profiles/profile.cc`,
> `chrome/browser/chrome_browser_main.cc`, `chrome/browser/extensions/chrome_extensions_browser_client.cc`
> (+ `BUILD.gn` deps)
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
- An extension can't change a remote profile's proxy or WebRTC policy, and an extension's value of the proxy, the
  WebRTC policy or the proxy override rules is never in effect in a remote profile or its Incognito, not even for a
  moment at start-up. An extension that already controlled one of them loses that control when the profile becomes
  remote, when a remote profile loads, and whenever it takes control again; Koan records which extension it was. If
  Koan can't remove the control, the tunnel doesn't run and the profile is never called connected. A policy, a proxy
  command-line flag or proxy override rules from a policy can't be stopped: the profile is then `Overridden`, Koan
  runs no tunnel for it (nothing would use it), never calls it connected, and connects once the override goes.
- Koan never answers one of ssh's questions for the user and never sends ssh an empty secret.

## Flow

Slice 2 (the shell, #445 section 4; user docs: [USAGE](../../../docs/USAGE.md), "Connect a profile over SSH"):

- **Connect over SSH**: the URL bar's command "Connect over SSH" (not in Incognito), or the profile button's menu
  (Profiles…, Connect over SSH… or, while remote, Connect to another host…). A dialog: one host field with the
  `Host` aliases of `~/.ssh/config` (or of the `--koan-ssh-config` file) offered as you type (prefix matches
  first, at most 6, Up and Down to highlight, Enter connects the highlighted alias or what is typed), the line
  "Every page in this profile will load through <host>. localhost will be <host>'s.", a note that nothing loads
  while the tunnel is down, Connect and Cancel. Escape cancels; focus goes back to the profile button, or to the
  page when it came from the URL bar. The dialog closes at once on Connect; if the core refuses the host the
  dialog comes back with the reason (empty, too long, a leading dash, not a destination ssh takes, an Incognito
  window, a Flatpak without the agent socket, or the profile's own host while something else holds its proxy). In a
  Flatpak without the agent socket it says SSH isn't available, names the missing `ssh-auth` permission and the
  `flatpak override` that adds it, with only Close. Inside the Flatpak the note under the field says ssh uses the
  config and the keys the SSH agent holds, and can't read key files. Connecting to the host the profile already
  uses is a Reconnect.
- **The dot**: next to the profile button while the profile is remote, hidden otherwise. Green connected, yellow
  connecting (also while ssh waits for an answer) or reconnecting, red failed or overridden, grey stopped or
  unavailable; the colours are the theme's tab group colours. Tooltip "SSH: <host> — <state and reason>". A click
  opens a menu above it: the host and the state line, ssh's last line (failed or reconnecting), a line for an
  override, a line naming the extensions whose proxy control Koan removed, Reconnect (off while overridden,
  unavailable or connecting) and "Stop using <host>". Up and Down move through it, Escape closes it.
- **Compact mode**: the dot hides with the sidebar, so a 3 px line of its colour runs along the window's left edge
  (inside the page gutter) while the sidebar is away; it fades out while the sidebar peeks.
- **ssh's prompts**: a modal dialog in every window of the profile (Incognito's included), one prompt at a time:
  `SshTunnel::OnPrompt()` cancels an unanswered prompt when ssh asks something new, so a newer question replaces an
  older one and the core's list never holds two with real ssh. The dialog's "N more questions after this one" line
  is kept for the development stand-in only. When ssh asks again for a secret right after this window answered it,
  the dialog shows "That didn't work. Try again." (the rule: a new prompt id with the same kind, host and text as the
  secret prompt answered in this window, within 30 s of the answer, with no other prompt in between; ssh doesn't
  say why, so the line doesn't either, and other windows of the profile don't show it). On a short window (at most
  560 px high) the card starts under the caption buttons; nothing in it shrinks except ssh's text, which keeps two
  lines for a host key or a question and scrolls, so the fingerprint, field and buttons stay whole. The modal
  dialog makes the window's own caption buttons inert, so a click on the scrim over one of them is passed to the
  window (`ssh-backdrop-pointer`, `onSshBackdropPointer_()` in `app.ts`), which minimizes, maximizes or closes it
  and shows the button's hover; closing the window then cancels the prompt as before. Secrets (password, key passphrase, one-time code or any other
  keyboard-interactive answer) have one masked field and Cancel / Continue; Enter continues. A host key: the
  heading "Trust this host key?", a line saying what the profile connects to (the destination as typed), a lead
  saying ssh doesn't know the key yet, its fingerprint in full (selectable) and ssh's text, with Trust and Don't
  Trust (the primary-styled default on the right, focused, so Enter refuses). A yes/no question from ssh: No
  (focused) and Yes. Trust and Yes ignore clicks for 600 ms after a prompt shows. A notice ("touch your security
  key"): Hide, which only hides it in that window. Escape is Cancel (No for a question, Hide for a notice), once
  per press. On the Mac a passphrase prompt says macOS saves it in the login Keychain. The dialog moves on at once;
  if the core refuses the answer (one longer than ssh's 1023 bytes, which the dialog also refuses before sending)
  the prompt comes back with a line saying why. A new question while none of the profile's windows is active
  flashes the windows' frames where the platform supports it (X11 at 159; not Wayland or the Mac).
- While the tunnel is down, tabs show Chromium's own proxy error page (owner, #445).

Slice 1's dev switch stays for testing. To try it, start Koan with `--koan-remote-profile=<destination>`: the profile Koan starts with
(the one `--profile-directory` names, else the last used) becomes remote and stays remote. The mark is written when
that profile's prefs have loaded, before its extensions' stored values and its first network context, so the run
that sets it is protected from its first request;
`--koan-clear-remote-profile` makes it direct again at once (and wins if both switches are given). An empty or missing
value of `--koan-remote-profile`, or one that isn't UTF-8, is logged and changes nothing: `base::CommandLine` can't
tell `--koan-remote-profile=` from the switch without `=`. The state and any override are in the log (`--enable-logging=stderr`, `--v=1`
for every state change).

Slice 3 (the Linux Flatpak; user docs: USAGE, "In the Linux Flatpak"):

- The same dialog, dot and prompts. ssh is the runtime's (OpenSSH 10.6p2 in `org.freedesktop.Platform` 25.08), with
  the user's SSH agent, `~/.ssh/config` and `~/.ssh/known_hosts` (read-only), and nothing else of `~/.ssh`.
- A host key the user trusts is saved in Koan's own known_hosts; for a host the user's own file lists, only that
  file counts. When a host's key changed and the old key is in Koan's file, the dot's menu offers "Forget the saved
  key for <host>"; when it is in the user's file, the dot names that file.
- When the sandbox is why a sign-in failed, the dot says so: no agent reachable (restart Koan), an agent with no
  keys, the agent's keys refused (add the right one with `ssh-add`), a key file the config names that the Flatpak
  can't read, a Host in an included file, a ProxyCommand program the runtime lacks. None of them retries by itself.
- `~/.ssh/config` or `known_hosts` replaced since Koan started: no connection starts until Koan restarts.
- Everywhere (not only the Flatpak): the tunnel's ssh runs with `ForwardAgent=no`, `ForwardX11=no`, `Tunnel=no` and
  `KnownHostsCommand=none`.
- A Flatpak whose sandbox lacks the `ssh-auth` socket (an override took it away) keeps the old "not available"
  state, now saying what is missing.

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
- **Overrides** (`FindProxyOverride()`): on every `Update()` and every change of `proxy`,
  `webrtc.ip_handling_policy` or `proxy_override_rules` (of the profile and of each off-the-record profile), Koan
  looks for a store above the user's (managed or custodian: policy; extension; else the command line), a non-empty
  `proxy_override_rules`, and the switches `--proxy-server`, `--no-proxy-server`, `--proxy-pac-url`,
  `--proxy-auto-detect` (`--proxy-bypass-list` alone is not one: upstream reads it only with `--proxy-server`). Any
  of them is `RemoteProfileStatus::overridden_by` (the state `Overridden`, `overridden()`): the tunnel is stopped and
  not started again while it lasts (a tab or `Reconnect()` doesn't start it), the pref stays DOWN, the profile is
  never `connected()` and no "connected" line is logged, and failed tabs aren't reloaded. When it goes (a policy can
  go), the tunnel starts again if the profile has a tab, through `RestartAfterOverride()`: a tunnel that had failed
  (a changed or unknown host key, a cancelled or failed sign-in) is not stopped by the override and keeps its
  failure and detail until `Reconnect()`; a stopped one starts at once the first time, and a restart less than
  `SshTunnel::kStableConnection` (30 s) after the previous one waits the tunnel's backoff (1 s, doubling, at most
  60 s), during which neither a tab nor the override going again starts ssh (only `Reconnect()` does). The override
  is logged once when it starts (WARNING) and once when it ends (`--v=1`); an extension Koan could not remove whose
  value is hidden has only the ERROR about it, not the override WARNING (its traffic is DOWN, not on the
  extension's proxy). A user-store write by anyone else is rewritten.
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
  extension's value is still kept out of the prefs by the store below. `proxyOverrideRulesPrivate`'s own transformer
  is not wrapped: a value it sets is hidden at once and removed by the same path.
- **Extension pref store** (patch, `Profile::CreateExtensionPrefStore()`, `koan_remote_extension_pref_store.*`):
  every profile's and off-the-record profile's extension pref store is Koan's subclass of upstream's
  `ExtensionPrefStore`. While the original profile is remote (`HidesExtensionProxyValues()` in `:prefs`: also while
  its prefs are loading or unknown, failing closed) it holds no value of `proxy`, `webrtc.ip_handling_policy` or
  `proxy_override_rules`, so the profile's `PrefService` reads Koan's user-store value from the first read. Why this
  is before the first read, at 159: `ProfileImpl::LoadPrefsForNormalStartup()` builds the profile's `PrefService` with
  `CreateExtensionPrefStore(this, false)`, and the off-the-record profiles' with `CreateExtensionPrefStore(profile_,
  true)`; an extension's value reaches a `PrefService` only through that store's `OnPrefValueChanged()`, which
  `ExtensionPrefValueMap` calls for every change (`SetExtensionPref()` from `ExtensionPrefs::InitPrefStore()` →
  `InitExtensionControlledPrefs()` → `LoadExtensionControlledPrefs()` at start-up, `SetExtensionState()` when an
  extension is enabled, `RemoveExtensionPref()`, and `AddObserver()`'s replay); the stored values load only once the
  profile's prefs have loaded (`ExtensionPrefs` is built from `UserPrefs::Get()`), when `koan.remote` is readable;
  and `ProfileNetworkContextService`'s `ProxyConfigMonitor` → `PrefProxyConfigTrackerImpl::ReadPrefConfig()` and the
  WebRTC policy read only the `PrefService`. So whichever comes first, the network context or `ExtensionPrefs`, the
  context never sees an extension's value. `AddObserver()`'s replay runs inside `ExtensionPrefStore`'s constructor,
  where the subclass's override isn't called yet, so the subclass reads the three keys again in its own constructor,
  before the store reaches a `PrefService` (Incognito made while extensions hold values). When a running profile
  becomes remote, `ProfileEntry::OnSettingChanged()` writes DOWN to the user store first (silent while an extension's
  value is effective), then `UpdateExtensionPrefStores()` makes the stores drop the extension values (the next value
  read is DOWN, never the user's old one), then the controller removes and records the extension. When it stops
  being remote, the user's values come back first, then the stores show any extension value that is left. A value
  hidden while the original profile's prefs were still loading (fail closed: the setting can't be read yet) is read
  again when the load ends (the store's own `PrefService` init observer, after Koan's load hook), so a profile that
  turns out not to be remote gets it back and its pref observers hear of it. An
  extension installed later can't set the values (the transformer); one enabled later has its values hidden at once
  and removed by the posted recheck below.
- **The controller** (`RemoteProfileController`, no Views, no Profile): exists while the profile is remote; owns the
  `SshTunnel` (keyed by the profile: one per profile folder), its `SshTunnelSystemEvents`, the prompt delegate and
  the 30 s stop timer; a new host is a new tunnel, DOWN until it is proved. An extension's hidden value is seen
  through `Params::extension_control` (the profile's `ExtensionPrefValueMap`), since the prefs no longer show it. Each
  removed extension is logged once per removal, and the "could not remove" ERROR only when the removal really failed.
  `Reconnect()`, public for slice 2's button, starts an attempt at once and resets the retry backoff (the tunnel's
  `Start()` and `Reconnect()` do): the backoff itself is the old build's and resets on its own only after a
  connection that lasted `SshTunnel::kStableConnection` (30 s), so a drop soon after a reconnect can wait up to 60 s. Prompt delegate for now:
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
  ready and, posted, on every `ExtensionRegistryObserver::OnExtensionLoaded()` and on every change of one of the
  three keys in the profile's `ExtensionPrefValueMap` (`ExtensionPrefValueMap::Observer`; the store hides those
  changes from the prefs, so the controller's pref watch can't see them). The removal (`RemoveExtensionControl()`)
  takes its candidates from `ExtensionPrefs::GetInstalledExtensionsInfo()` as well as the registry: at start-up the
  stored values are in the map before the registry has the extension, which made the first run log a false "could
  not remove" ERROR. Each extension is returned once with its name (the registry's, which is localized, else the
  install record's manifest; none for an unpacked extension that isn't loaded yet, and none for a raw
  `__MSG_...__` manifest name, which is logged and recorded as the id alone and named by
  `SetRemovedExtensionName()` when `OnExtensionLoaded()` fires); tab count over `GlobalBrowserCollection` (any window of the
  profile or its Incognito with a tab; posted, coalesced); failed tabs (`PAGE_TYPE_ERROR`) reloaded after connect;
  off-the-record profiles' prefs added to the controller; inside a Flatpak whose sandbox lacks the agent socket
  (`TunnelsAvailable()`, "Flatpak" below) no platform, so the profile stays DOWN with `available` false.
- **The shell** (slice 2): `ShellEventsHandler` (`koan_shell_events.cc`) holds a `RemoteProfileShell` link
  (`koan_remote_profile_shell.h`, from `ConnectRemoteProfileShell()` in `koan_remote_profiles.cc`) while its
  shell listens, made on `koanShellReady` and dropped on `OnJavascriptDisallowed()`. Events: `koan-remote`
  (`RemoteShellValue()`: `{remote, available, canConnect}` and, while remote, `{host, state, waiting, valid,
  failure, detail, overriddenBy, removedExtensions}`; the state from `RemoteShellStateOf()`, the failure as a name
  the shell turns into words; sent in full to a new shell, then only when it changes) and `koan-ssh-prompts`
  (`[{id, kind, host, text, fingerprint}]`, every waiting prompt, sent when it changed). Commands:
  `koanRemoteConnect [callbackId, destination] -> "" or a refusal` (`ParseRemoteConnectArgs()`: a string of at most
  1024 bytes, not starting with `-`, that `ParseSshDestination()` accepts; refused from Incognito, in a Flatpak
  without the agent socket, and for the profile's own host while overridden; `RemoteConnectRefusalName()`), `koanRemoteDisconnect`
  (`ClearRemote()`; the entry's `OnSettingChanged()` destroys the controller and restores the saved values at once),
  `koanRemoteReconnect`, `koanSshReply [callbackId, id, action, answer?] -> "" or a refusal`
  (`ParseShellSshReply()`: an integer id, one of answer / cancel / yes / no, an answer that `IsValidSshSecret()`
  accepts; the delegate also checks that the action fits the prompt's kind; `SshReplyRefusalName()`: `invalid`,
  `too-long`, `gone`) and `koanSshHosts [callbackId] -> [alias]` (`ListSshConfigHosts()`, read on the thread pool,
  at most 500, none in a Flatpak without the agent socket; one read at a time, shared by every caller, and a result that comes after
  the shell reloaded is dropped; the reader reads only regular files of at most 1 MiB, `ReadSshConfigText()`). `koanCommandStates` says whether `connect-ssh` shows (not in
  Incognito). The load-time value `koanRemoteCore` tells the shell this core exists. Every string from ssh or an
  extension is sanitized again in `RemoteShellValue()` / `Prompts()` (`SanitizeSshText()`) and rendered as Lit text.
- **The prompt delegate** (`ShellSshPromptDelegate`, `koan_remote_shell.h`) replaces `CancellingSshPromptDelegate`
  (kept for its tests). One per controller; the entry (`ProfileEntry`) tells it how many shells of the profile
  listen. Prompts wait in the core in ssh's order, each with an id unique in the browser process; a shell that connects gets
  them all again. With no shell listening for `kNoShellTimeout` (15 s), every prompt that needs an answer is
  refused: a secret cancelled (the tunnel kills ssh, which never sends an empty answer), a question answered no;
  notices stay until ssh moves on. While a shell listens a prompt waits as long as ssh does (the server's
  `LoginGraceTime` ends it). A reply leaves the queue before ssh hears it. The secret is copied once from the
  WebUI message into an `SshSecret` (wiped when it goes); the message's own copy is upstream's and can't be wiped.
  Nothing logs it.
- **The shell's side** (`shell/src/remote/`): `remote_core.ts` (the messages behind an interface, the words for
  states and failures), `remote_dot.ts`, `connect_dialog.ts`, `ssh_prompt_dialog.ts` (the dialogs load on first use
  through `lazy_load.ts`), `ssh_dialog_shared.css`. `remote_mock.ts` is a development stand-in for the core, loaded
  only in a binary without `koanRemoteCore` and with `localStorage["koan-dev-remote-mock"] = "1"` set from the
  shell's DevTools; it was used to look at the UI on slice 1's binary.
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
  limit, a cancelled password kills ssh; after the run-time test: a switch keeps the tunnel off, a policy stops it and
  it connects when the policy goes, a hidden extension value is removed with one log line and no ERROR, one Koan can't
  remove logs one ERROR, `Reconnect()` resets the backoff after a short connection dropped);
  `koan_remote_shell_unittest.cc` (slice 2: the state of every tunnel state, overrides and unavailable win, the
  `koan-remote` value direct and failed with sanitized text, a name for every failure, prompt kinds, the checks of
  the connect and reply arguments, the delegate: an answer reaches ssh, a host key is never answered with a
  secret, the queue's order, no shell refuses after 15 s and never sends a secret, a shell that comes back keeps
  the prompt, ids are never reused by a new delegate; with the controller: a password from the shell reaches ssh,
  no shell kills ssh with no answer); `koan_ssh_text_unittest.cc` (the sanitizer: control, bidi, zero-width and tag
  characters, U+2028 and U+2029 removed); `koan_ssh_config_unittest.cc` also checks that a FIFO, a directory and a
  file over 1 MiB that an Include names are skipped;
  slice 3: `koan_ssh_flatpak_unittest.cc` (the `/.flatpak-info` permission, the user's and global known_hosts files,
  `none` and `/dev/null`, ssh-keygen's exit codes, name and IdentityAgent from `ssh -G` output, quoting and `${`,
  the known_hosts option for a host the user's files list and one they don't), `koan_ssh_failure_unittest.cc` (a
  missing ProxyCommand program in bash, dash and zsh wording only when the line names the program, a socket that
  isn't there yet is still unreachable; the agent and key-file refinements; a replaced file fails the launch and no
  failure is relabelled), `koan_ssh_command_unittest.cc` (the forced options, the ProxyCommand's program),
  `koan_ssh_tunnel_platform_posix_unittest.cc` (the trust rule inside and outside a Flatpak and on the Mac, the
  overflow uid, forgetting a host in Koan's file with the real ssh-keygen, the agent's answer, the probe with no or a
  dead socket), `koan_remote_shell_unittest.cc` (`savedKey` and `savedKeyFile` only for a changed key);
  `koan_remote_prefs_unittest.cc` also covers the store's rule (`HidesExtensionProxyValues()`, also while the prefs
  load) and `IsExtensionBlockedRemotePref()`. Not unit tested, because the unit target has no `Profile`
  and no extension system: the glue in `koan_remote_profiles.cc` (`ProfileEntry`, tab counting, `ReloadFailedTabs`,
  `ApplySwitch`, `RemoveExtensionControl()` against the real `ExtensionPrefValueMap`), the two transformer classes
  and the extension pref store class itself (`koan_remote_extension_pref_store.cc`), and the shell link in
  `koan_remote_profiles.cc` and its WebUI glue. No browser test yet (#445 section 7). E2E:
  `scripts/e2e/remote_ssh_shell.mjs` (slice 2), unrun until a build with the core exists.
- **The browser test DOWN needs** (once a build exists): with a remote profile on DOWN, a page load fails with
  `ERR_NO_SUPPORTED_PROXIES`, and a listener on `127.0.0.1` sees no connection. If that test fails, the fallback is a
  dead listener Koan holds itself: bind `127.0.0.1:0`, never serve, write that port as DOWN for the process's
  lifetime, and keep rewriting DOWN at rest at load.

## Flatpak (slice 3)

Linux ships only as a Flatpak (`flatpak/dev.koan.Koan.yml`). The decisions and why:
[decision](../decisions/2026-12-08-ssh-remote-profiles.md), "Slice 3". Facts below were checked on 2026-12-09 in
`org.freedesktop.Platform//25.08` (Flatpak 1.18.0) with throwaway files, a throwaway agent and a throwaway sshd,
never with a built Koan (none existed).

### The sandbox

- **Permissions** (manifest): `--socket=ssh-auth`, `--filesystem=~/.ssh/config:ro`,
  `--filesystem=~/.ssh/known_hosts:ro`. Granting all of `~/.ssh` is one line (`--filesystem=~/.ssh:ro` in place of
  the two); `scripts/tests/test_flatpak_import_paths.py` pins the exact set and refuses `~/.ssh`, `home`, `host`
  and `org.freedesktop.Flatpak`.
- **The agent**: with `ssh-auth`, Flatpak binds the socket the launching process's `SSH_AUTH_SOCK` names at
  `/run/flatpak/ssh-auth` and sets `SSH_AUTH_SOCK` to it; if the variable is unset or names nothing, it is unset in
  the sandbox. Read once when Koan starts: an agent started later, or one that re-creates its socket, needs a
  restart. Any agent the session exports works the same way: OpenSSH's `ssh-agent`, GNOME's `gcr-ssh-agent` (which
  offers the keys in `~/.ssh` that have a `.pub` file, so on GNOME most key files work through it), KDE's
  `ssh-agent` (keys added with `ssh-add`, often from an autostart script), gpg-agent's ssh support. An
  `IdentityAgent` socket of the config outside the sandbox (1Password's `~/.1password/agent.sock`) isn't visible:
  ssh says nothing at its normal level and the sign-in fails.
- **Files**: a missing file is skipped silently (the app starts; the sandbox has no such path). A file bind mount
  pins the inode: replacing the file on the host (an editor's save, `ssh-keygen -R`, both write a new file and
  rename it) leaves the sandbox the old copy, link count 0, `//deleted` in `/proc/self/mountinfo`; appending (ssh
  adding a host on the host, `>>`) is seen at once. The parent `~/.ssh` in the sandbox is a directory Flatpak makes
  on its tmpfs home, with the real folder's mode; files the app writes there vanish when it quits. There is no safer
  shape without the keys: only a folder bind follows renames. Koan detects the stale case (below).
- **ssh**: `/usr/bin/ssh` is OpenSSH_10.6p2 (OpenSSL 3.5.9), owned by the installing user (uid 1000 for a `--user`
  install; for a system install root on the host, which the sandbox's user namespace, mapping only the user's uid,
  shows as the overflow uid 65534: seen with `bwrap --unshare-user` and a root-owned `/opt` in the runtime by #828's
  review, and `/proc/sys/kernel/overflowuid` is 65534 in the runtime, 2026-12-10), `-rwxr-xr-x`, on the read-only
  bind mount of the runtime at `/usr`. `ssh -G` with every option Koan
  passes (BuildSshTunnelArgv(), StrictHostKeyChecking, a quoted two-file UserKnownHostsFile) succeeds: nothing is
  "too old". `/bin` is a link (`usr/bin`) on the sandbox's root, a tmpfs the app can write; `/bin/sh` is bash.
  The runtime has `ssh-add`, `ssh-keygen`, `ssh-keyscan`, `ssh-pkcs11-helper` and `python3`, no `ssh-sk-helper`
  (FIDO keys only through an agent) and no zsh or fish. `SHELL` is `/bin/sh` in the sandbox, so ssh's LocalCommand
  (Koan's ready line) and ProxyCommand run under bash. `/etc/passwd` is synthesized with the real home, which is
  where ssh looks for `~/.ssh` (not `$HOME`).
- **The askpass helper**: the sandbox's `/tmp` is a private tmpfs, mode 0700, `nosuid,nodev` but not `noexec`, so
  the 0700 folder, the helper script (`#!/bin/sh`, `mkfifo`, `head`, all in the runtime) and its FIFOs work there:
  a host-key prompt went through a copy of the helper and an answering loop and ssh wrote the key. The helper path
  is under `/tmp`, not `/app`.
- **zypak and cobalt** (read at zypak v2025.09, the manifest's tag): zypak's host preload (`LD_PRELOAD` into the
  browser) clears `LD_PRELOAD` from the browser's environment at start (both strategies' `initialize.cc`), so ssh
  and its children don't load it. It overrides `kill()` and `waitpid()` but passes a pid it didn't spawn, and every
  process group (`pid <= 0`), to libc; for a group it logs "Warning: kill override ignores groups" to stderr, once
  per call (harmless noise in Koan's log). Its `execvp()` override touches only the sandbox binary and Koan's own
  executable, not `/bin/sh`. cobalt only reads `cobalt.ini` and the flags file and runs zypak. So the supervisor,
  the process group kill and the reaping work as on the host. Unverified until a build runs.

### The trust rule

`IsTrustedSystemExecutableInfo()` (`koan_ssh_tunnel_platform_posix.h`): outside a Flatpak, as before (root's, not
group- or other-writable, executable). Inside one (`IsInFlatpakSandbox()`: `/.flatpak-info` is a regular file;
Linux only), a file on a read-only mount (`statvfs()` `ST_RDONLY` for the path with links followed) owned by root,
Koan's own user (a `--user` runtime) or the kernel's overflow uid (`KernelOverflowUid()`, read from
`/proc/sys/kernel/overflowuid`: a system runtime). The read-only mount is the anchor; `/.flatpak-info` can be faked
with a user namespace, which gains nothing (the decision file says why). It covers `/usr/bin/ssh`, `/bin/sh` and
`/usr/bin/ssh-keygen`.

### Koan's known_hosts

- `SandboxKnownHostsFile()` in `koan_remote_profiles.cc`: `<user data dir>/KoanSsh/known_hosts`, passed to
  `SshTunnelPlatformPosix` only inside the Flatpak; its folder is created 0700 at each launch.
- Before each launch (`AddSandboxKnownHosts()`), from the same `ssh -G`: the user's `UserKnownHostsFile` and
  `GlobalKnownHostsFile` lists (`KnownHostsFilesFromDump()`; ssh prints them tilde- and token-expanded,
  space-separated, so a path with a space is rejoined), the known-hosts name (`KnownHostsNameFromDump()`:
  HostKeyAlias, else `[host]:port` or the host), and `ssh-keygen -F <name> -f <file>` on each
  (`KnownHostsLookupFromKeygenExit()`: 0 listed, 1 not listed, anything else, 255 for an unreadable file or no exit
  status at all, unknown; a missing file is not listed without running ssh-keygen). Listed or unknown stops the
  check: the user's files only (unknown is logged). Then `SandboxKnownHostsOption()`: the user's files only if one
  lists the host, else Koan's file first. Every path quoted, `%` doubled (ssh expands tokens there), refused with
  `"`, `\`, a control character or `${`.
- A `UserKnownHostsFile` of `none` or only `/dev/null` (`KeepsNoKnownHosts()`): Koan passes no known_hosts option at
  all, so nothing is saved, as outside the Flatpak; the Trust dialog comes on every connection.
- **The saved key** (`SshSavedHostKey`, `SshTunnelStatus::saved_key`, for `host-key-changed` only): the first of the
  checked files that lists the name (`kUserFile`, with its path), else Koan's file if `ssh-keygen -F` finds the name
  there (`kKoanFile`, with the name). `koan-remote` carries it as `savedKey` (`koan`, `user` or empty) and
  `savedKeyFile`. With `koan` the dot's menu has "Forget the saved key for <host>" (`koanRemoteForgetHostKey`, no
  arguments): `ProfileEntry::ForgetHostKey()` checks that the tunnel failed with a changed key held in Koan's file,
  runs `ssh-keygen -R <name> -f <Koan's file>` and deletes the `known_hosts.old` it leaves
  (`SshTunnelPlatformPosix::ForgetSavedHostKey()`, `ForgetKnownHost()`), then reconnects; the new key then goes
  through the Trust dialog. With `user` the text names the file and says to remove the old key in a terminal.
- Why not always both: ssh accepts a key that any of its files lists. Seen in the runtime: the user's file with
  another key for `[127.0.0.1]:42722` and Koan's file with the real one connected, with no warning. With the rule,
  a changed key in either file fails closed (seen: Koan's file with a wrong key gave the warning box, "Host key for
  [127.0.0.1]:42722 has changed and you have requested strict checking." and "Host key verification failed.").
  Trusting an unknown key wrote it to the first file (Koan's), the user's stayed empty.
- ProxyJump: the jump ssh gets `-F` but none of the `-o` options (ssh.c builds its command: "exec ssh -l <user> -p
  <port> -F <config> -W '[host]:22' <jump>", seen by #828's review), so its host key is checked by the user's own
  `StrictHostKeyChecking` for the jump and against the user's own files only. With `ask` an unknown key is asked
  through the same askpass helper (the jump's ssh inherits `SSH_ASKPASS` and `SSH_ASKPASS_REQUIRE=force` from
  `BuildSshEnvironment()`; seen on 2026-12-10 with OpenSSH 10.4 and a throwaway sshd: the helper got "The
  authenticity of host '[127.0.0.1]:22299 ...' can't be established."), but not saved (ssh writes to a read-only or
  tmpfs path), so it asks again after each start. With `accept-new` or `no` for the jump host it is taken without a
  question and, in the Flatpak, never recorded. Decided for this version: no change; the docs say so.

### What ssh does with the user's config there, and what the user sees

| Config | ssh 10.6p2 in the sandbox (seen) | Koan says |
| --- | --- | --- |
| `Include` of a file it can't see | Skipped silently (debug1 "matched no files") | `host-not-found` in the Flatpak adds that ssh sees `~/.ssh/config` but not the files it Includes (a hint: Koan can't tell) |
| `IdentityFile` it can't read | Silent unless ssh gets to that file; with `IdentitiesOnly yes` "no such identity: <path>: No such file or directory" then "Permission denied (publickey)." | `key-file-unreadable` |
| Default key files (`~/.ssh/<key>`) | debug only ("no pubkey loaded") | through the agent probe below |
| `ProxyCommand` program not in the runtime | "/bin/sh: line 1: exec: cloudflared: not found" (or "...: No such file or directory"), "kex_exchange_identification: Connection closed by remote host", "Connection closed by UNKNOWN port 65535" | `proxy-command-not-found` when that line names the ProxyCommand's first word (`ProxyCommandProgramFromDump()`, `RefineProxyCommandFailure()`; also on the host, with dash and zsh wordings, where it is retried like `host-unreachable`) |
| `ProxyJump` | Works (the runtime's ssh) | as any host |
| `ControlPath` / `ControlMaster` | Not used: Koan passes `ControlMaster=no`, `ControlPath=none` | nothing |
| `Match exec` of a missing command | The test fails: `Match exec` doesn't match, `Match !exec` does | nothing (can't be told) |
| `IdentityAgent` elsewhere | Silent, sign-in fails | the agent probe probes that socket: `no-ssh-agent` |

The config is code. `ProxyCommand`, `Match exec` (also run by Koan's own `ssh -G`), `PKCS11Provider` and
`IdentityAgent` act with Koan's permissions, so whoever can write `~/.ssh/config` can run code as Koan. On the host
that writer is already the user; in the Flatpak it is a step up (the sandbox holds the agent socket, Koan's data and
the secrets bus), for example for another Flatpak app granted `--filesystem=~/.ssh`. Koan forces off on every
platform what the tunnel never needs (`BuildSshTunnelArgv()`): `ForwardAgent=no` (with `ForwardAgent yes` ssh
accepts a server-initiated agent channel even under `-N`), `ForwardX11=no`, `Tunnel=no`, `KnownHostsCommand=none`;
its own `LocalCommand` (the ready line) comes first, so a config's never runs. `ProxyCommand`, `ProxyJump`,
`PKCS11Provider` and `Match exec` stay, because people rely on them; the user docs say the config can run programs.

The agent probe (`ProbeSshAgent()`, before each launch inside the Flatpak, of the config's `IdentityAgent` (a path,
`$VAR`, `SSH_AUTH_SOCK` or `none`), else `SSH_AUTH_SOCK`): `SSH2_AGENTC_REQUEST_IDENTITIES`, the count only, 1 s
timeout. `RefineSandboxedSshFailure()` (through `SshTunnelPlatform::Process::RefineFailure()`, which the tunnel
calls in `OnExit()`) turns `auth-failed` whose "Permission denied (...)" lists `publickey` (or "Too many
authentication failures") into `key-file-unreadable` (the line before is "no such identity: "), else
`no-ssh-agent` (no socket or nothing answers), `ssh-agent-empty`, `ssh-agent-keys-refused`; an unknown agent answer
keeps `auth-failed`, worded for the Flatpak. A server that allows only passwords keeps `auth-failed`. Nothing else
is relabelled: a changed host key is always `host-key-changed`. If `IsReplacedBindMountedFile()` sees
`~/.ssh/config` or `~/.ssh/known_hosts` with link count 0 at launch, Koan starts no ssh at all, not even `ssh -G`
(`kSshExitFilesReplaced`, `ssh-files-replaced`, "...was replaced after Koan started... Restart Koan so it reads your
current ssh files"): the old copy could trust a key the user removed with `ssh-keygen -R`. None of the new failures
is retried. A user without an agent who connects to a key host sees the dot red with "Can't connect: Koan in the
Flatpak can only use keys your SSH agent holds, and none is reachable. Start your agent, add your key with ssh-add,
then restart Koan"; the Connect dialog's note says so beforehand.

### "Not available"

`TunnelsAvailable()`: outside a Flatpak always; inside only when `FlatpakAllowsSshAgent()` finds `ssh-auth` in
`/.flatpak-info`'s `[Context]` `sockets` (the effective permissions: manifest, overrides and `flatpak run`
options; the app can't change the file). Read once with plain system calls (the UI thread) and cached. Otherwise the
old state: no platform, DOWN, `available` false; `koan-remote` carries `sandboxed` so the shell names the missing
permission.

### What doesn't work with agent-only keys (for the owner's open question)

Fixed by granting `~/.ssh:ro`:

- A key that no agent holds: a plain key file in `~/.ssh` (the default ones too) where the agent doesn't
  load it (not GNOME's), and a key's passphrase asked through Koan's dialog (ssh never reads the file; with the
  grant, Koan's prompt would ask, as on the host).
- `IdentitiesOnly yes` with an `IdentityFile`: ssh offers only the agent keys that match the named files, and can't
  read the file or its `.pub`, so even the agent's copy isn't offered. Workaround: drop `IdentitiesOnly`.
- `CertificateFile` and `id_*-cert.pub` next to a key (unless the agent was given the certificate).
- `Include` of files in `~/.ssh` (`config.d/*`), `known_hosts2`, and a `UserKnownHostsFile` elsewhere in `~/.ssh`.
- `AddKeysToAgent` from Koan's ssh (it has no file to add).
- The stale copy after a file is replaced (a folder bind follows renames).

Not fixed by it: `ProxyCommand` programs the runtime lacks (`cloudflared`, `tailscale nc`, `aws ssm`), `Match exec`
commands, an `IdentityAgent` socket outside `~/.ssh`, FIDO key files (no `ssh-sk-helper` in the runtime), saving a
ProxyJump host's key.

### Test plan for the first build (a tester, on a machine with Koan's Flatpak installed)

It never touches the user's `dev.koan.Koan`, `~/.ssh` or agent: the CI bundle is re-exported as
`dev.koan.KoanTest` (its own `~/.var/app/dev.koan.KoanTest`, its own instance), the run removes the two ssh files
from its sandbox and gives it a throwaway agent, and ssh reads a throwaway config through Koan's existing
`--koan-ssh-config` (`ssh -F`). Needs `ostree`, `flatpak` 1.14+, node, unprivileged user namespaces (the box), and
the repo checkout for `scripts/e2e/lib/`.

1. **Re-export and install** (the bundle is the PR's `linux-build` artifact `Koan-<version>-<sha>-x86_64.flatpak`;
   the steps were tried on a dummy bundle, 2026-12-09):

   ```sh
   B=~/Downloads/Koan-<version>-<sha>-x86_64.flatpak
   W=$(mktemp -d)                      # scratch, deleted at the end
   ostree --repo="$W/repo" init --mode=archive-z2
   flatpak build-import-bundle "$W/repo" "$B"
   ostree --repo="$W/repo" checkout -U "$(ostree --repo="$W/repo" refs | grep '^app/dev\.koan\.Koan/')" "$W/app"
   sed -i 's/^name=dev\.koan\.Koan$/name=dev.koan.KoanTest/; /^\[Extension dev\.koan\.Koan\.Debug\]/,/^$/d' "$W/app/metadata"
   rm -rf "$W/app/export" && mkdir "$W/app/export"   # its .desktop and icons carry the old id; no menu entry
   flatpak build-export "$W/repo" "$W/app" test
   flatpak build-bundle --runtime-repo=https://dl.flathub.org/repo/flathub.flatpakrepo \
     "$W/repo" "$W/KoanTest.flatpak" dev.koan.KoanTest test
   flatpak info dev.koan.Koan | grep Commit > "$W/real-before"
   flatpak install --user -y --bundle "$W/KoanTest.flatpak"
   flatpak info --show-permissions dev.koan.KoanTest   # ssh-auth; ~/.ssh/config:ro; ~/.ssh/known_hosts:ro
   ```

   The finish-args are the bundle's own (the metadata's `[Context]` is kept; only the name changes).

2. **The throwaway box, keys, agent and config**, all inside the test app's own folder, which its sandbox sees at
   the same path:

   ```sh
   LAB=~/.var/app/dev.koan.KoanTest/lab; mkdir -p "$LAB" && chmod 700 "$LAB"
   R=<repo checkout>; cp "$R/scripts/e2e/lib/ssh_proxy.py" "$LAB/"
   # The e2e box (an sshd in its own network namespace, a page on its own 127.0.0.1:3000), kept running:
   node -e "import('$R/scripts/e2e/lib/sshd.mjs').then(async m => { const b = await m.startBox({dir: '$LAB/box', pagePort: 3000, passwordPort: 2299}); console.log('ready'); setInterval(() => {}, 1 << 30); })" &
   ssh-keygen -q -t ed25519 -N '' -C other -f "$LAB/other"        # a key the box doesn't know
   ssh-keygen -q -t ed25519 -N '' -C wronghost -f "$LAB/wronghost" # a wrong host key
   eval "$(ssh-agent -a "$XDG_RUNTIME_DIR/koan-test-agent.sock")"  # sets SSH_AUTH_SOCK, SSH_AGENT_PID for this shell only
   ssh-add "$LAB/box/id_box"
   : > "$LAB/user_known_hosts"; chmod 600 "$LAB/user_known_hosts"
   P="/usr/bin/python3 $LAB/ssh_proxy.py relay $LAB/box box.sock"
   cat > "$LAB/ssh_config" <<CONF
   Host flatbox-idonly
     IdentityFile $LAB/missing-key
     IdentitiesOnly yes
   Host flatbox-cf
     ProxyCommand cloudflared access ssh --hostname %h
   Host flatbox-pw
     HostName 127.0.0.1
     Port 2299
     ProxyCommand none
     PubkeyAuthentication no
     PreferredAuthentications password
   Host flatbox-nokeep
     UserKnownHostsFile /dev/null
   Host *
     User $(id -un)
     HostKeyAlias testbox
     UserKnownHostsFile $LAB/user_known_hosts
     GlobalKnownHostsFile /dev/null
     UpdateHostKeys no
     ProxyCommand $P
   CONF
   chmod 600 "$LAB/ssh_config"
   ```

3. **Run** (from the same shell, so `SSH_AUTH_SOCK` is the throwaway agent's; the two `--nofilesystem` remove the
   real ssh files from this run's sandbox, checked with the runtime on 2026-12-09). Before each `run`, `echo
   "$SSH_AUTH_SOCK"` must print the throwaway socket (`$XDG_RUNTIME_DIR/koan-test-agent.sock`), never the real
   agent's:

   ```sh
   run() { flatpak run --nofilesystem=~/.ssh/config --nofilesystem=~/.ssh/known_hosts "$@" dev.koan.KoanTest \
             --koan-ssh-config="$LAB/ssh_config" --enable-logging=stderr --v=1 2>&1 | tee -a "$LAB/koan.log"; }
   echo "$SSH_AUTH_SOCK"; run
   ```

4. **Checks** (record the dot's text, the log lines and `ps -o args= -C ssh` for each):
   1. Connect over SSH to `flatbox`: a "Trust this host key?" dialog; Trust; the dot turns green;
      `localhost:3000` shows "Served by the box"; the same URL in another profile doesn't. `ps` shows the runtime's
      `/usr/bin/ssh` with `-o UserKnownHostsFile="<home>/.var/app/dev.koan.KoanTest/config/koan/KoanSsh/known_hosts"
      "$LAB/user_known_hosts"`; that file now lists `testbox`, `$LAB/user_known_hosts` is still empty; the
      `KoanSsh` folder is 0700. Reconnect: no dialog. `ps` also shows `-o ForwardAgent=no -o ForwardX11=no -o
      Tunnel=no -o KnownHostsCommand=none`.
   2. The user's file wins: `echo "testbox $(cut -d' ' -f1,2 "$LAB/wronghost.pub")" >> "$LAB/user_known_hosts"`,
      Reconnect: red, "The host's key has changed... The old key is in your file <$LAB/user_known_hosts>, which Koan
      doesn't change"; the dot's menu has no "Forget" item; `ps`/log show the option without Koan's file. Empty the
      file again (`: > "$LAB/user_known_hosts"`).
   3. Koan's file fails closed too, and its key can be forgotten: replace the `testbox` line in
      `KoanSsh/known_hosts` with the wrong key, Reconnect: "The host's key has changed... The old key is the one you
      trusted in Koan..."; the dot's menu has "Forget the saved key for flatbox". Click it: the Trust dialog shows the
      box's real fingerprint; Trust: green. `KoanSsh/known_hosts` lists `testbox` with the real key only, there is
      no `KoanSsh/known_hosts.old`, and `$LAB/user_known_hosts` is still empty.
   3a. The pre-check fails closed: `chmod 000 "$LAB/user_known_hosts"`, Reconnect: the log has "ssh-keygen couldn't
      check one of your known_hosts files", and `ps` shows the option without Koan's file (then ssh can't read the
      file either and asks, or fails). `chmod 600` it again.
   3b. No saving where the user keeps none: connect to `flatbox-nokeep` (in another profile): the Trust dialog on
      every connect and every Reconnect; `ps` shows no `UserKnownHostsFile` option; `KoanSsh/known_hosts` is
      unchanged.
   4. Agent empty: `ssh-add -D`, Reconnect: "…and it holds none: add yours with ssh-add, then reconnect". Wrong key:
      `ssh-add "$LAB/other"`, Reconnect: "The host refused the keys your SSH agent holds…". `ssh-add -D;
      ssh-add "$LAB/box/id_box"`, Reconnect: green.
   5. Key file: connect to `flatbox-idonly`: "Your ssh config names a key file the Flatpak can't read…".
   6. ProxyCommand: `flatbox-cf`: "Your ssh config's ProxyCommand runs a program that Koan's Flatpak doesn't have".
   7. Password: `flatbox-pw`: the password dialog shows; Cancel: "Sign-in cancelled"; `$LAB/box/sshd-1.log` shows
      no failed password (the box's password sshd can't sign anyone in).
   8. Down: `kill -USR1 <box pid>` (`pgrep -f ssh_box.py`): pages fail with the proxy error page, never load
      directly; `kill -USR2`: green again, failed tabs reload.
   9. No agent: quit Koan, `(unset SSH_AUTH_SOCK; run)`, connect `flatbox`:
      "…and none was running when Koan started…".
   10. No permission: quit, `run --nosocket=ssh-auth`: the dot grey, the Connect dialog "SSH isn't available: this
       Flatpak can't reach your SSH agent…", no ssh process, the log "no SSH tunnels here (a Flatpak without the
       ssh-auth socket)".
   11. The log: no "isn't a trusted" refusal of `/usr/bin/ssh` (a refusal shows as "ssh isn't installed" /
       "Koan can't use the Flatpak runtime's ssh"); zypak's "kill override ignores groups" lines are expected. Record
       the owners: `flatpak run --command=stat dev.koan.KoanTest -c '%u %U %n' /usr/bin/ssh /bin/sh
       /usr/bin/ssh-keygen` (the user's uid for a `--user` runtime, 65534 for a system one).
   12. The launch chain keeps ssh inside the sandbox (only a real build can show it): with the tunnel up, `S=$(pgrep
       -u "$(id -u)" -x ssh -n)`; `ls -l /proc/$S/exe` is `/usr/bin/ssh`; `readlink /proc/$S/ns/mnt` equals that of
       the browser process (the supervisor's parent: `B=$(ps -o ppid= -p "$(ps -o ppid= -p "$S")")`); `test -f /proc/$S/root/.flatpak-info`; `awk '$5 == "/usr"' /proc/$S/mountinfo` shows
       `ro`; `ps -o pid,ppid,args` walks from ssh to `/bin/sh -c ... koan-ssh-tunnel` to the browser, with no
       `flatpak-spawn`. Do it once more after a reconnect.
   13. Web content can't reach the agent (only a real build can show it): for one renderer, the GPU process and each
       utility process (`ps -o pid,args -u "$(id -u)" | grep -E -- '--type=(renderer|gpu-process|utility)'`), print
       `ls -la /proc/<pid>/root/run/flatpak/ 2>&1` and `grep Seccomp: /proc/<pid>/status`. Expected: no `ssh-auth`
       in a renderer's or the GPU process's view (zypak starts sandboxed types through the portal with its sandbox
       flag) and `Seccomp: 2` for renderers. Record which process types do see `ssh-auth` (the browser process and
       any unsandboxed utility, such as the network service if it runs unsandboxed); a renderer that sees it is a
       finding.
   14. A system-installed runtime (finding 1 of #828's review), only if the tester can: it needs
       `org.freedesktop.Platform//25.08` installed with `flatpak install --system`, which needs an administrator, so
       probably not on the tester's machine. On a machine that has it and no `--user` copy, repeat step 1 and check
       4.1 and 4.11 (owner 65534, still green). If it can't be done, say so in the report.
   15. Nothing real touched: `flatpak info dev.koan.Koan | grep Commit` equals `$W/real-before`;
       `ls -la --time-style=full-iso ~/.ssh` unchanged; every `run` was started with `SSH_AUTH_SOCK` on the
       throwaway socket (step 3).
   16. Not covered here (needs the real `~/.ssh` files bound): a Host in `~/.ssh/config` itself, and
       `ssh-files-replaced`. Do them only on a throwaway Linux account with its own `~/.ssh`: run Koan there with the
       plain `run` minus `--nofilesystem` and `--koan-ssh-config`, connect, then `cp ~/.ssh/known_hosts k && mv k
       ~/.ssh/known_hosts`; Reconnect: red, "…was replaced after Koan started… Restart Koan so it reads your current
       ssh files", and no ssh process starts (`pgrep -x ssh` empty) until Koan is restarted.

5. **Clean up**: quit Koan; `kill %1` (the box) and `ssh-agent -k`, then close that shell (it still holds the dead
   agent's `SSH_AUTH_SOCK`); `flatpak uninstall --user -y --delete-data dev.koan.KoanTest`; remove the bundle's origin remote that `flatpak remotes --user` lists for it
   (`flatpak remote-delete --user <name>`); `rm -rf "$W"`.

## The run-time test (2026-12-09)

The first build of #826 (ec64f8a03, Linux, outside the Flatpak) was tested on a private desktop with an ssh box in
its own network namespace and a sniffer on the laptop side; the report is on #826
(https://github.com/koan-browser/koan/pull/826#issuecomment-7542420557) and in `.cache/ssh-test/report.md`. Connect, tunnel down (sshd stopped, ssh killed, a frozen
connection), at rest and after a crash, Incognito, WebRTC, the proxy switch (detect-only as designed then), host key
and passphrase failures, lifetime, clearing, a second profile and crashes all held. What it found, and what was done:

- **An extension's proxy was used at start-up (medium to high).** An extension set a fixed HTTP proxy in a direct
  profile; the profile was then started with `--koan-remote-profile`. Twice out of two tries the profile's first
  request (`CONNECT redirector.gvt1.com:443`) went to the extension's proxy 12 to 15 ms before Koan logged the
  removal: the extension's stored value was in the profile's prefs from `ExtensionPrefs::InitPrefStore()`, and the
  removal ran later. Fixed by the extension pref store (Tech), which keeps every extension's value of the three prefs
  out of a remote profile's prefs from the first read, and by writing DOWN before the stores drop the values when a
  running profile becomes remote. The removal and its record stay.
- **A false ERROR and a doubled line (low).** At that start-up the log said "an extension controls its proxy or
  WebRTC policy and Koan could not remove it" 30 ms before the removal succeeded (the registry didn't have the
  extension yet), and "removed extension" came twice (one line per pref). The removal now finds the extension in
  `ExtensionPrefs`, the glue returns each extension once and the controller logs each once.
- **Overridden still ran the tunnel.** With `--proxy-server` the tunnel ran and the log said "connected", with one
  WARNING as the only sign. Decided (orchestrator): while overridden the state is `Overridden`, the tunnel is not run
  and "connected" is never reported or logged; when the override goes (a policy can), it connects.
- **Backoff after a short connection.** A drop soon after a reconnect waited 60 s (the backoff resets only after
  30 s connected). The algorithm stays (the old build's); `RemoteProfileController::Reconnect()` resets it, with a
  test, for slice 2's button.
- Not fixed, recorded: chrome://net-internals/#proxy shows the DOWN value as "Use DIRECT connections." while every
  request fails (upstream's display of a proxy list with nothing in it; someone debugging a remote profile could be
  misled), and `chrome.proxy.settings.get()` shows the live tunnel port to any extension in the profile (the value is
  `not_controllable`; the port is a local SOCKS5 listener reachable only from the laptop).
- Also seen: closing a remote profile's last window unloads the profile, so the tunnel stops at once, not after
  30 s (safe). The dev switch then marked the profile at `OnProfileAdded()`, after its network context existed, so
  on the run that set the mark the profile was direct (or on an extension's proxy) until that moment. Since the
  second re-check of #826 (finding 1) the switch is applied in the load hook instead
  (`ApplyRemotePrefsWhenLoaded(prefs, profile_path, local_state)` from `CreateProfilePrefService()`): the target is
  decided there by path, `--profile-directory`'s folder or else Local State's `profile.last_used` ("Default" when
  empty or the system profile), the same rule as upstream's `GetStartupProfilePath()` and
  `profiles::GetLastUsedProfileBaseName()` at 159 and as the earlier check; Local State is loaded before any
  profile. So the mark is in the prefs before `ProfileImpl::OnPrefsLoaded()`, before `ExtensionPrefs` loads the
  stored values and before the first network context. Every start-up is covered, the profile picker included: the
  target there is still the last used profile (the picker updates `profile.last_used` only once a browser for the
  picked profile is active), whenever it loads, as before. The later path in `RemoteProfiles::ApplySwitch()` stays
  for a PrefService made without Local State (tests) and does nothing once the hook applied the switch: both claim
  it through `ClaimRemoteProfileSwitch()`, so it applies to one profile, once, and logs once.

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

Slice 2 (the shell) did not take these up; they stay open for the slice that hardens the profile.

## Decisions

- 2026-12-08: a profile is remote, not a Space; the profile's own proxy pref replaces the old network hook; one
  extension-side patch; Linux in scope (Flatpak in slice 3); a policy or flag is only detected; Chromium's proxy
  error page while down; Koan owns the WebRTC policy while remote
  ([decision](../decisions/2026-12-08-ssh-remote-profiles.md), owner, #445).
- 2026-12-08: slice 1's implementation choices, listed in the same decision file (agent, owner to review).
- 2026-12-08, after the review of #826 (orchestrator): DOWN is a server that parses as no proxy, not a port; an
  extension's control of a remote profile's proxy is removed, and if it can't be, the tunnel doesn't run. Same
  decision file.
- 2026-12-09, slice 2's choices (agent, owner to review): where Connect over SSH sits, the profile button's menu,
  the compact-mode edge line, the prompt queue and the 15 s no-shell rule, wording. Same decision file, "Slice 2".
- 2026-12-09, after the review of #827 (owner and agent): a refused answer or Connect says why, Escape cancels once,
  the host-key dialog's wording and default button, the 600 ms delay on Trust and Yes, attention through
  `FlashFrame()`, unique prompt ids. Same decision file, "Slice 2".
- 2026-12-09, after the real-input test of #827 (agent, owner to review): the host-key dialog on a small window,
  "That didn't work. Try again." and its rule, the close button through the prompt's scrim, one prompt at a time.
  Same decision file, "Slice 2".
- 2026-12-09, after the run-time test of #826: while overridden no tunnel runs and the profile is never connected
  (orchestrator); an extension's value of the three prefs is kept out of a remote profile's prefs by Koan's extension
  pref store, one more patch (agent: the hook). Same decision file.
- 2026-12-08 (owner) and 2026-12-09 (agent, owner to review), slice 3: the Flatpak gets the agent socket and
  read-only `~/.ssh/config` and `~/.ssh/known_hosts` only; the trust rule inside the sandbox; Koan's known_hosts and
  the rule that the user's file decides for hosts it lists; the failures the core names there; "not available" from
  `/.flatpak-info`. Same decision file, "Slice 3".
- 2026-12-10, after the review of #828 (owner): a system runtime's files (overflow uid) are trusted; a changed key
  saved in Koan's file can be forgotten from the dot, one in the user's file is named; `ForwardAgent`, `ForwardX11`,
  `Tunnel` and `KnownHostsCommand` are off everywhere; a replaced ssh file fails closed; jump hosts unchanged; the
  pre-check fails closed; "ProxyCommand program not found" only for the program's own line, retried on the host.
  The agent's choices within that (`PermitLocalCommand` and `ClearAllForwardings` stay, `none` and `/dev/null`,
  global files, where the saved key is read from, the `.old` copy, wording). Same decision file, "After the review
  of #828".
- 2026-12-09, after the second re-check of #826 (agent, within the orchestrator's brief): the dev switch is applied
  in the load hook; an override keeps a failed tunnel failed and its going restarts ssh through the backoff;
  placeholder extension names are recorded as the id until the extension loads; the store re-reads hidden values
  when the prefs finish loading. Same decision file.

## Open questions

- **Slice 3, recorded after #828's review.** A jump host gets none of Koan's ssh options (its key is checked by the
  user's `StrictHostKeyChecking` and files only): Koan could pass them by replacing `-J` with an explicit
  `ProxyCommand` that runs the runtime's ssh with Koan's `-o` options (and Koan's known_hosts rule) for the jump.
  Also open: a jump host-key refusal ends with "Connection closed by UNKNOWN port 65535", so it is classified as
  `host-unreachable` and retried (seen 2026-12-10); the Trust dialog doesn't say when a trusted key can't be saved
  because the user's file already names the host (`ssh-keygen -F` also counts `@revoked`, `@cert-authority` and
  another key type, so the dialog comes back on every connect); a re-pointed `~/.ssh/config` symlink (dotfile
  managers) is not detected as replaced, since the bind follows the old target; the agent probe and the
  `ssh-keygen -F` runs add up to a few seconds before a reconnect in the worst case.
- DOWN failed every request with `ERR_NO_SUPPORTED_PROXIES` and no connection in the run-time test (page loads, a
  box-only name, Incognito, a restart onto a port a listener had taken); the browser test above should still pin it.
  Any consumer of a resolved `ProxyInfo` other than the two read at 159 that calls `proxy_chain()` on an empty list
  would CHECK; none did in that run.
- A failed tunnel (a cancelled sign-in, a changed host key) waits for Reconnect, now the dot's menu. Whether the
  backoff should be shorter after a short connection is still open.
- The profile button's own menu (Chromium's `ProfileMenuViewBase`, opened through Profiles… in Koan's menu) opens
  below the sidebar footer, off the screen (the run-time test of the new base). Cause, at 159: the bubble's arrow
  is always `TOP_RIGHT` (below the anchor), `GetMaxHeight()` counts only the space below the anchor except on
  Windows, and the anchor is the shell's tracked `#avatarButton` at the window's bottom, so the bubble gets the
  minimum height and is placed below it; on Wayland a bubble can't be flipped by screen position either. A fix
  needs an upstream patch (the arrow and `GetMaxHeight()` in `profile_menu_view_base.cc`), or Koan's own list of
  profiles in the shell. Not done in slice 2; "Add new profile" is in the app menu.
- Slice 2 is unbuilt: its C++ was checked only by a syntax-only compile against the local Chromium 158 tree and by
  reading 159's source, and its shell by a type check and Chromium's ESLint and Stylelint rules against 158's
  generated declarations, plus a look at it in slice 1's binary with the stand-in core.
- That ESLint run did not cover the later fix that bound one handler, `onDialogPointer_`, to both `click` and
  `pointermove` on the prompt dialog: `@webui-eslint/lit-element-template-structure` (present at 158 and 159)
  wants one listener per event named after it, and the first full build of #828 stopped on it at
  `//koan/shell:lint_ts` after about seven hours. The dialog now has `onDialogClick_` and `onDialogPointermove_`
  sharing one body, and `shell/tools/webui_lint.sh` runs Chromium's WebUI ESLint and Stylelint on the whole shell
  in the "Shell builds" CI job (type-aware rules off there; see the script).
- The link path of `koan::CreateProxyPrefTransformer()` and `CreateWebRtcPrefTransformer()`: they are defined in
  `:profiles`, which only `webui_browser:impl` pulls in; check that every binary linking
  `chrome_extensions_browser_client` links them in the first build.
- The remote setting lives only in the profile's Preferences file, the file it protects: a damaged or reset file makes
  the profile direct with no warning. A Local State list of remote profile folders would catch it.
- The extension pref store is unbuilt: its constructor's re-read after `AddObserver()`'s replay, the
  `UserPrefs::IsInitialized()` check on the original profile, and the link of `:extension_pref_store` into every
  binary that links `chrome/browser/profiles:profile` are confirmed only against the 159 source. A browser test should
  check that a remote profile's `PrefService` never reports `IsExtensionControlled()` for the three prefs, also in
  Incognito made while an extension holds a value.
- The removal of an extension's value no longer runs inside `ExtensionPrefValueMap`'s change notification for a
  remote profile: the store hides the change from the prefs, and the value-map observer posts the recheck.
- Removing an extension's control is permanent: `RemoveExtensionControlledPref()` deletes the stored value, as
  `chrome.*.settings.clear()` does, and making the profile local again does not put it back. Slice 2 names the
  extension in the dot's menu after the fact; it does not ask first or keep the values to restore them.
- Level-of-control events stay stale: Koan's transformers do not override `CreateModifiabilityObserver()`, so open
  `chrome.proxy.settings.onChange` and `chrome.privacy` listeners keep the old `levelOfControl` when a profile becomes
  remote or local, until the next change of the value. `set()` is refused correctly either way. Slice 2.
- chrome://net-internals/#proxy shows DOWN as "Use DIRECT connections." (upstream's display of an empty proxy list)
  and `chrome.proxy.settings.get()` shows the live port to the profile's extensions: recorded, not fixed (the
  run-time test above). The dot now says when the profile is down.
- The real removal function, `RemoveExtensionControl(Profile*)` in `koan_remote_profiles.cc` (its loop, the scopes,
  the next extension taking over), has no test: the unit target has no extension system, and the controller tests use
  a stand-in over `TestingPrefServiceSimple` that removes in one call. A test needs a real `ExtensionPrefValueMap` and
  `ExtensionPrefsHelper` (a `chrome/browser/extensions` unit test) or the loop moved behind a small interface.
- `webrtc.ip_handling_url` (a per-URL WebRTC policy that a user value, a policy or `chrome.privacy`'s
  `webRTCIPHandlingUrl` can set) overrides the WebRTC policy for matching URLs; Koan doesn't watch it yet.
- Whether WebRTC with `disable_non_proxied_udp` behind a SOCKS5 proxy gathers only TCP candidates, and whether
  Webium's tab WebContents get the profile's renderer preferences (#445 A8).
- Open connections made through a previous port live until they close (#445 section 2).
- Connections already open through an extension's proxy when a running profile becomes remote (UNVERIFIED, the
  second re-check's finding 9): "The in-process order is right (DOWN into the user store, then the stores hide, in
  one callback). I did not verify what the network service does with sockets and HTTP/2 sessions already
  established through the extension's proxy when the proxy config changes. Those are not new requests, but they
  would carry traffic until closed." Idea: when `koan.remote` changes, close the profile's connections (the
  profile network context's close-connections call, read at 159 first) right after the stores hide the values.
- An extension Koan cannot remove still marks the profile "overridden by extension" and keeps the tunnel off,
  although its value is hidden (the second re-check's finding 7: "With the store hiding the value, traffic fails
  closed (DOWN is effective), yet the log says 'its traffic may not go through a tunnel' and no tunnel runs. In
  practice removal always works for an id in the map ... so this is reachable only when removal fails, which I
  could not construct. Message accuracy only."). The log is fixed (the ERROR says the profile stays DOWN; no
  override WARNING for a hidden value). Still open: `overridden_by` stays `kExtension` for slice 2's state dot, and
  whether the tunnel could run then (the value stays hidden while the profile is remote) is for slice 2 to decide.
- The removal path calls `ExtensionPrefs::GetInstalledExtensionsInfo(true)` at run time (the second re-check's
  finding 8): "At 159 it logs 'Missing manifest for extension' for non-unpacked extensions with no manifest and has
  a `NOTREACHED()` for a location other than internal, component, unpacked or external. Start-up
  (`InitPrefStore()`) already makes the same call with the same data, so a crash here implies the same crash
  there. It runs only when an extension holds a value. No action needed beyond knowing it."
- The extension pref store class has no unit test (the second re-check's finding 4). `koan_remote_unittests` is a
  //base test launcher without //content or //extensions: the store needs a `content::BrowserContext` (its weak
  pointer and `UserPrefs`), and a `content::TestBrowserContext` needs content's test suite and a
  `BrowserTaskEnvironment`, which a wrong setup would show only after a 10-hour build. Its load-end re-read and
  notifications are confirmed only against the 159 source; a small `content` unit target (the re-check's sketch: a
  bare `ExtensionPrefValueMap`, `UserPrefs::Set()` with a `PrefServiceFactory` service, a `PrefChangeRegistrar`)
  should come with the first build that can run it.
- For the owner: grant all of `~/.ssh` read-only in the Flatpak? One manifest line; what it fixes and what it
  doesn't: "What doesn't work with agent-only keys" above. It would also let the browser process read private keys.
- Slice 3 is unbuilt: its C++ was checked by a syntax-only compile against the local Chromium 158 tree and by
  reading 159's source, its shell by a strict type check against 158's generated declarations; the sandbox facts by
  the runtime alone. Unverified until the test plan runs: the zypak and cobalt chain with ssh's process group, the
  `statvfs()` flag on the real `/app` sandbox's `/usr`, and the agent probe against GNOME's and KDE's agents.
- Whether Direct Sockets (Isolated Web Apps) are on in the Flatpak build was not checked in slice 3.
- How a second profile is made and opened on the new base (#445 open questions).
