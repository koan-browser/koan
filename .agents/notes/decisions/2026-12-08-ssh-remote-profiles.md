# SSH remote profiles: a profile's own proxy pref carries the tunnel

> Date: 2026-12-08, amended 2026-12-09 · Status: accepted (the owner's decisions); slice 1's, slice 2's and slice
> 3's implementation choices: agent decision, owner to review; the review's two decisions and the run-time test's: orchestrator · Decided by:
> owner (#445), agent (slice 1 and the hook of 2026-12-09), orchestrator (after the review and the run-time test of
> #826)

## The owner's decisions (#445, "Decisions")

- **A profile is remote, not a Space.** A remote profile is a window of its own; it is not shared with other
  profiles.
- **The profile's own proxy pref, not a network hook.** Koan writes the profile's `proxy` pref (SOCKS5 on the
  tunnel's port, bypass `<-loopback>`) and a closed port while the tunnel is down. The old tunnel manager
  (`src/browser/remote/`) is reused. (How the pref is closed while the tunnel is down changed after the review: see
  the last section.)
- **One extension-side patch is accepted:** an extension can't override a remote profile's proxy.
- **Linux is in scope**, the Flatpak included (#445 section 5, slice 3).
- **A policy or a command-line proxy flag can only be detected**, shown as `Overridden`. Accepted as the limit of the
  pref approach.
- **While the tunnel is down, the first version shows Chromium's own proxy error page.**
- **One more line in an existing patch is acceptable** for rewriting DOWN at startup if no existing hook runs early
  enough.
- **Koan owns `webrtc.ip_handling_policy` while a profile is remote** and restores it when the setting goes.

Why: the request (the box's `localhost` from a laptop over ssh) has wide demand, no extension can do it per profile
in Chromium, and the pref approach drops the old build's network hook at the cost of one small extension-side patch
and a detected-only `Overridden` state. Detail and source checks: #445.

## Slice 1's implementation choices (agent, owner to review)

- **The extension rule is a replaced registration, not an edit of `proxy_pref_transformer.{h,cc}`.** The issue named
  those files. A subclass of `ProxyPrefTransformer` in `//koan`, registered in its place in `RegisterTransformers()`
  (`chrome_extensions_browser_client.cc`), gives the same `IsExtensionModifiable()` rule with no `//extensions` to
  `//koan` dependency (which would not link in binaries without `//chrome`), and lets the WebRTC transformer be
  registered in the same place, so its order against upstream's registrations is fixed. One new patch file, 9 lines.
- **The DOWN-at-load hook is the PrefService's first init observer**, added in `CreateProfilePrefService()` (the
  existing `pref_service_builder_utils.cc` patch, 3 more lines). No observer upstream runs between the prefs loading
  and the profile's first network context: `OnProfileAdded()` comes after `DoFinalInit()` has made the default
  storage partition.
- **The previous values are saved in a second pref, `koan.remote_saved`**, written once before Koan's first write and
  removed on restore; a value of Koan's own is never saved as the user's. The issue fixed only `koan.remote`'s shape.
- **`Overridden` also covers the WebRTC policy** (a store above the user's holding anything but
  `disable_non_proxied_udp`) and each off-the-record profile's own extension store.
- **A user-store write by anyone else is rewritten**, not reported.
- **Failed tabs are not reloaded while overridden**: they could load directly.
- **The dev switch** is `--koan-remote-profile=<destination>`: it marks the profile Koan starts with (`--profile-directory`,
  else the last used) and the mark persists. It only sets: an empty or missing value, or one that isn't UTF-8, is
  logged and changes nothing. A separate switch, `--koan-clear-remote-profile`, removes the mark and restores the
  previous proxy and WebRTC values at once, with no controller needed; if both are given, the clear switch wins and
  that is logged. Why a second switch: `base::CommandLine` stores `--koan-remote-profile=` and `--koan-remote-profile`
  alike (an empty value adds no `=` to argv), so an explicit empty value cannot be detected (changed after the
  re-check of #826).
- **The slice's prompt delegate refuses everything**, posted: a secret is cancelled (the tunnel kills ssh, so ssh
  never sends an empty answer), a host key or question gets "no".
- **Inside the Flatpak there is no tunnel yet** (`/.flatpak-info`, as the old build): the profile stays DOWN with
  `available` false until slice 3. (Superseded by slice 3, below: only a sandbox without the agent socket keeps it.)
- **The controller exists only while the profile is remote**; its destructor writes DOWN if the profile is still
  remote and restores the previous values if it isn't.

## After the review of #826 (orchestrator, 2026-12-08)

- **DOWN is not a port.** While a remote profile's tunnel is not proved, the `proxy` pref is `fixed_servers` with the
  server `koan-tunnel-down://no-tunnel` (non-empty, an unknown scheme, so it parses as no proxy) and the bypass list
  `<-loopback>`. At 159 that is a `PROXY_LIST` with an empty list, so every request fails with
  `ERR_NO_SUPPORTED_PROXIES` and no connection is attempted. `kDownPort` (1) is gone. Why: port 1 was closed only
  while nothing could listen there, and on macOS, or on a Linux with a lowered `ip_unprivileged_port_start`, a local
  program might; whatever listened would have received every request of the remote profile. A browser test must pin
  the behaviour once a build exists; if it fails, the fallback is a dead listener Koan holds itself (bind
  `127.0.0.1:0`, never serve, write that port for the process's lifetime, DOWN at rest still rewritten at load).
- **Failing closed wins over an extension's setting.** When an extension already controls `proxy`,
  `webrtc.ip_handling_policy` or `proxy_override_rules` in a profile that is or becomes remote, Koan removes that
  extension's control for the profile (regular and Incognito scopes) through
  `ExtensionPrefsHelper::RemoveExtensionControlledPref()`, what `chrome.*.settings.clear()` calls, when the profile
  becomes remote, when a remote profile loads, and whenever an extension takes control again. It records the extension
  (id and name) in the controller's state for slice 2 to show. If the control cannot be removed, the tunnel is not
  run, the state is `Overridden`, and the profile never reports connected. Policy and command-line overrides stay
  detect-only. Why: the transformer only stops new `set()` calls; a proxy switcher left on "direct" before the
  profile became remote would otherwise have sent every request of the profile from the laptop.

## After the run-time test of #826 (2026-12-09)

- **While overridden, no tunnel runs** (orchestrator). When a policy, a proxy command-line switch, override rules or
  an extension Koan could not remove holds a remote profile's proxy, the state is `Overridden`: the tunnel is
  stopped and not started, the pref stays DOWN, the profile is never reported or logged connected, and failed tabs
  aren't reloaded. When the override goes (a policy can), the tunnel starts again. Why: the test saw the tunnel run
  and log "connected" under `--proxy-server` while every request went to the switch's proxy; nothing would use the
  tunnel, and "connected" was false.
- **No extension's proxy value is ever in effect in a remote profile** (orchestrator: the requirement; agent: the
  hook). Koan's subclass of `ExtensionPrefStore`, returned by `Profile::CreateExtensionPrefStore()` (one more patch,
  `chrome/browser/profiles/profile.cc`, and a dep in `chrome/browser/profiles/BUILD.gn`), holds no value of `proxy`,
  `webrtc.ip_handling_policy` or `proxy_override_rules` while the original profile is remote, for the profile and its
  off-the-record profiles. The removal of the extension's control and its record stay; the removal now also finds an
  extension the registry doesn't have yet. Why: the test saw a remote profile's first request go to an extension's
  proxy before the removal. Alternatives not taken: an `EarlyExtensionPrefsObserver` from
  `ChromeExtensionsBrowserClient` that deletes the stored values before `ExtensionPrefs::InitPrefStore()` (covers only
  the start-up, not an extension enabled later, a value set through `proxyOverrideRulesPrivate`, or a profile that
  becomes remote while running); a hook in `PrefProxyConfigTrackerImpl::ReadPrefConfig()` (a //components to //koan
  dependency, and it leaves the WebRTC policy and the override rules to other readers); a hook in
  `ExtensionPrefValueMap` or `ExtensionPrefs` (//extensions must not depend on //koan, and neither has an embedder
  interface for this). The store's call site is in //chrome and the store needs only //content, //extensions/browser
  and Koan's `:prefs`, so it links wherever `profile.cc` does.
- **`Reconnect()` resets the retry backoff** (orchestrator). The backoff stays the old build's (it resets on its own
  only after 30 s connected); the controller's public `Reconnect()` resets it, for slice 2's button.
- **Recorded, not fixed** (orchestrator): chrome://net-internals shows DOWN as "Use DIRECT connections.", and
  `chrome.proxy.settings.get()` shows the live port to the profile's extensions.

## After the second re-check of #826 (2026-12-09)

- **The dev switch is applied when the profile's prefs load** (orchestrator: the requirement; agent: how). The
  load hook in `CreateProfilePrefService()` now gets the profile's path and Local State
  (`ApplyRemotePrefsWhenLoaded(prefs, profile_path, g_browser_process->local_state())`, one more line in the
  existing patch) and decides the target there: `--profile-directory`'s folder, else Local State's
  `profile.last_used` ("Default" when empty or the system profile), never the guest or system profile; the same
  rule as before and as upstream's start-up choice at 159. It then sets or clears the mark before Koan's DOWN
  rewrite, as the first init observer, so before `ProfileImpl::OnPrefsLoaded()`, the extensions' stored values and
  the first network context. The later path at `OnProfileAdded()` stays only for a PrefService made without Local
  State; one process-wide claim keeps the switch to one profile, one write and one log line. Why: the switch's run
  was unprotected until `OnProfileAdded()`.
- **An override keeps a failed tunnel failed** (orchestrator). A tunnel that failed for a reason only the user can
  fix is not stopped when an override appears, keeps its failure and detail, and starts again only through
  `Reconnect()`; a running or retrying one is stopped and may start again when the override goes.
- **A restart after an override uses the tunnel's backoff** (orchestrator: rate-limited; agent: the rule). The
  first restart is at once (a policy removed once is the common case, and the test of a policy going expects it);
  one less than `SshTunnel::kStableConnection` after the previous restart waits `kFirstRetryDelay`, doubling, at
  most `kMaxRetryDelay`, counted by the controller because `SshTunnel::Stop()` resets the tunnel's own counter. A
  tab opened during the wait doesn't skip it; `Reconnect()` does.
- **Extension names** (orchestrator). The registry's name is localized; an install record's `__MSG_...__` name is
  dropped, the log names the id alone, and `ProfileEntry::OnExtensionLoaded()` gives the controller the name
  (`SetRemovedExtensionName()`, a new public method that only fills an empty name).
- **The store re-reads hidden values when the prefs finish loading** (orchestrator). No unit test for the store
  class: the unit target has no //content test support (feature note, open questions).
- **An extension Koan cannot remove** (agent): only the log changed (the ERROR says the profile stays DOWN; no
  "overridden" WARNING for a hidden value); the state stays `kExtension` and the tunnel stays off, for slice 2.

## Slice 2's choices (agent, owner to review, 2026-12-09)

Neither #445 nor the brief settled these; each is easy to change in the shell.

- **Where Connect over SSH sits**: a URL bar command ("Connect over SSH", keywords ssh, remote, tunnel, proxy,
  localhost, server; hidden in Incognito) and the profile button. The profile button now opens a small Koan menu
  (Profiles…, which opens Chromium's profile menu, and Connect over SSH… or, while remote, Connect to another
  host…), because Chromium's own menu can't take an item without an upstream patch and opens off the screen anyway
  (feature note, open questions). Incognito's chip still opens Chromium's Incognito menu.
- **Incognito can't connect**: the command is hidden and the core refuses `koanRemoteConnect` from an Incognito
  window, since it would change the regular profile for good. Reconnect and Stop using work there.
- **The dialog closes at once on Connect** (input never waits on a round trip); the shell checks only what ssh can
  never take (empty, too long, spaces, a leading dash) and, if the core refuses the host anyway, opens the dialog
  again with the reason. The core answers with a code (`empty`, `too-long`, `option`, `invalid`, `incognito`,
  `unavailable`, `overridden`) and the shell writes the sentence. Connecting to the host the profile already uses
  reconnects; while something else holds the profile's proxy that would do nothing, so the core refuses it with
  `overridden` and the dialog says what holds the proxy (review of #827, 2026-12-09).
- **The failure words live in the shell**: the core sends a failure name (`host-key-not-verified`), the shell the
  sentence (the old build's wording), so wording changes need no core build.
- **Dot colours** are the theme's tab group colours (green, yellow, red, grey), not fixed values. Waiting for an
  answer is yellow. Nothing pulses: a reconnect can wait a minute, and an animation would run all that time.
- **Compact mode**: a 3 px line of the dot's colour along the window's left edge while the sidebar is away.
- **Prompts**: shown in every window of the profile, Incognito's included; the first answer wins and the others
  close. With real ssh there is one at a time: the tunnel (slice 1's `SshTunnel::OnPrompt()`, unchanged) cancels an
  unanswered prompt when a new one comes, so a newer question replaces an older one. The shell's queue line ("N
  more questions after this one") stays for the development stand-in and the delegate's own order, and is
  harmless (real-input test of #827, 2026-12-09). A notice's Hide hides it
  in that window only. A host key and a yes/no question focus the refusing button, so Enter refuses. The secret
  field is read when sent and emptied; the shell keeps no copy. The kind "code" covers every keyboard-interactive
  question that doesn't say password; its field says "Answer". Prompt ids are unique in the browser process, so a
  reply in flight across Stop using and a new connection can't name a new prompt.
- **A refused answer comes back** (review of #827, 2026-12-09): `koanSshReply` is a promise. If the core refuses
  the answer (`too-long`, `invalid`, or `gone` while the prompt is still listed), the prompt shows again with one
  line saying why, following the shell's rule that a rejected command rolls back. An answer over ssh's 1023 bytes
  is refused in the dialog at once and stays in the field to fix; the field has no `maxlength`, since cutting a
  pasted password short would send a wrong one.
- **Escape cancels the prompt shown, once**: the dialog handles Escape itself (a held key doesn't walk the queue);
  if the browser closes the dialog anyway while a prompt waits, it opens again at once, focused, and focus doesn't
  go back to the page.
- **The host-key dialog** (owner, 2026-12-09): the heading is neutral, "Trust this host key?", because with a
  `ProxyJump` the key may be the jump host's; the line under it says what the profile connects to (the destination
  as typed); the lead says ssh doesn't know the key yet and to trust it only if the fingerprint matches the key of
  the host ssh names. Don't Trust is the primary-styled, focused, default button and sits on the right, where
  Continue and Connect sit, so a double click carried over from them lands on it; Trust is the plain one on its
  left. Trust and the Yes of a yes/no question ignore clicks for 600 ms after the prompt (or the next queued one)
  shows.
- **The list is sent only when it changed**, and the dialog keeps the prompt it shows (its typed text and focus)
  when another prompt is added or goes behind it.
- **Attention** (owner, 2026-12-09): when a new question arrives and none of the profile's windows is active, each
  window of the profile asks for attention through its widget's `FlashFrame()`, the call Chromium's own
  `BrowserView::FlashFrame()` makes, and stops when no question is left. At 159 only X11 implements it (the
  urgency hint, cleared when the window is activated); on Wayland and the Mac upstream does nothing, and Koan adds
  no patch for it.
- **After the real-input test of #827** (agent, owner to review, 2026-12-09), all in the shell, no new build:
  - *A wrong secret*: "That didn't work. Try again." shows when a new secret prompt has the same kind, host and
    text as the one this window just answered, within 30 s and with no other prompt in between. ssh doesn't say
    why it asks again, so the line doesn't guess; only the window that answered shows it.
  - *Closing the window*: the modal dialog made the shell's caption buttons inert, so the close click was
    swallowed (the cause is the shell, not the core). Clicks and hover on the scrim are passed to the window, which
    hit-tests its caption buttons and runs minimize, maximize or close. The dialog stays modal (focus trap,
    Escape, the inert page) rather than becoming a non-modal one with a hand-made trap. A click elsewhere on the
    scrim puts focus back in the dialog. The Connect dialog was left as it is: Escape and Cancel close it.
  - *A small window*: at most 560 px high the card starts at 48 px, under the caption row, so it never covers the
    close button; only ssh's text shrinks (to two lines for a host key or a question) and scrolls.
- **Kept as they are** (owner, 2026-12-09): "Stop using <host>" has no confirmation, since connecting again undoes
  it; the extra click on the profile button stays; prompts still show in Incognito windows.
- **No shell for 15 s** refuses the waiting prompts (a secret cancelled, so ssh is killed). With a shell present a
  prompt waits as long as ssh does: the server's `LoginGraceTime` (2 min by default) ends it.
- **Event names**: `koan-ssh-prompts` carries the list of waiting prompts rather than one prompt per event, so a
  reloaded shell, a cancel and the queue are one message.
- **A development stand-in** for the core (`shell/src/remote/remote_mock.ts`) loads only in a binary without the
  core and behind a localStorage flag set from DevTools, so the UI can be looked at without a build.

## Slice 3: the Linux Flatpak (2026-12-09)

The owner's decisions (2026-12-08, the brief of slice 3):

- **SSH profiles work in the Flatpak**, which is how Koan ships on Linux.
- **The sandbox gets the SSH agent socket and read-only `~/.ssh/config` and `~/.ssh/known_hosts`, nothing more of
  `~/.ssh`.** Private key files stay unreadable to the browser, so a key that isn't in the agent can't be used, and
  the UI must say so when that is why a connection fails. Whether to grant all of `~/.ssh` read-only later is the
  owner's open question: it is one manifest line, and what it would fix is listed in the feature note ("Flatpak").
- `flatpak-spawn --host` stays ruled out (`org.freedesktop.Flatpak` removes the sandbox).

The agent's choices (owner to review):

- **The trust rule inside the Flatpak.** The runtime's `/usr/bin/ssh` is owned by the installing user for a `--user`
  install, so "owned by root" can't hold. Accepted instead, only when `/.flatpak-info` is a regular file: a regular
  file, owner-executable, writable by neither group nor others, on a read-only mount (`statvfs()` `ST_RDONLY`, links
  followed), owned by root, by Koan's own user, or by the kernel's overflow uid (amended after the review of #828,
  below). The anchor is the read-only mount, not the owner: `/usr` in the sandbox is a read-only bind mount of the
  installed runtime; no process in the sandbox can write, remount or cover it (no mount rights; Flatpak refuses to
  export anything over `/usr`); the only writers are the user's own processes on the host, or root, which can change
  Koan's own binary in `/app` just as well. `/bin` is a link on the sandbox's writable root, which only the app's own
  processes can change; the check follows it (`stat()` and `statvfs()` both follow links, so the file checked is the
  one exec runs) and the target must be on the read-only mount. `/.flatpak-info` itself can be faked by any user
  with a user namespace (`bwrap`, `unshare`), but that gains nothing: whoever does it already runs code as the user
  and can run any ssh they like. On the host the root-only rule holds, and on the Mac the new branch is compiled out.
  The same rule covers `/bin/sh` and `/usr/bin/ssh-keygen`.
- **Koan's own known_hosts** is `<user data dir>/KoanSsh/known_hosts`
  (`~/.var/app/dev.koan.Koan/config/koan/KoanSsh/known_hosts`), one file for all profiles like the user's, not the
  app's `data` folder: it follows `--user-data-dir`, so a test run never touches the real one. Its folder is made
  0700.
- **The user's known_hosts decides for every host it lists.** ssh accepts a host key if any file it reads lists it
  (`check_key_in_hostkeys()`; seen in the runtime: a changed key in the user's file and the presented key in Koan's
  file connected). So Koan's file is not read for a host the user's files list: before each launch
  `ssh-keygen -F <name> -f <file>` (hashed and wildcard entries included) on each of the user's
  `UserKnownHostsFile` (from `ssh -G`) decides. Listed: `UserKnownHostsFile=<user's files>` only. Not listed:
  `UserKnownHostsFile=<Koan's file> <user's files>`, so a trusted key is written to Koan's file. A changed key in
  either file fails closed. If Koan can't tell (no host name, no trusted ssh-keygen, no folder, or ssh-keygen
  failing on a file: amended after the review of #828), only the user's files are given: a trusted key then isn't
  saved, and nothing is accepted that their file contradicts. Outside the Flatpak nothing changes (ssh writes the
  user's own file).
- **Failures the sandbox explains are named by the core**, not guessed by the shell: an SSH agent probe
  (`SSH2_AGENTC_REQUEST_IDENTITIES`, the count only) before each launch, of the agent ssh will use (the config's
  `IdentityAgent`, else `SSH_AUTH_SOCK`), turns a refused sign-in that allowed public keys into `no-ssh-agent`,
  `ssh-agent-empty` or `ssh-agent-keys-refused`, and ssh's `no such identity:` line just before it into
  `key-file-unreadable`. None is retried. (The first version also relabelled a config or host-key failure as
  `ssh-files-replaced` and classified any "not found" line as `proxy-command-not-found`; both changed after the
  review of #828, below.)
- **"Not available" stays for a sandbox without the agent socket**, read from `/.flatpak-info`'s `[Context]`
  `sockets` (the manifest, or `flatpak override --nosocket=ssh-auth`). The shell then names the missing permission
  and the override command. No `SSH_AUTH_SOCK` with the permission present is not "not available": a password-only
  host still works, and a key sign-in fails with `no-ssh-agent`.
- **File bind mounts, not the folder.** A file bind mount pins the inode: an editor's save or `ssh-keygen -R`
  (a new file renamed over the old) leaves the sandbox the old copy until Koan restarts, while an append (ssh adding
  a host on the host) is seen at once; a file missing when Koan starts is skipped by Flatpak and stays missing until
  the next start (all seen in the runtime). Binding `~/.ssh` would follow renames but expose the keys, which the
  owner ruled out, so the files stay and the stale case is detected and named.
- **The host list in the Connect dialog** is offered in the Flatpak too (the config is readable there).

### After the review of #828 (2026-12-10)

The owner decided, from the review's findings:

- **A system-installed runtime is trusted.** In the sandbox's user namespace only the user's uid is mapped, so a
  runtime installed system-wide (root's on the host) shows its files as owned by the overflow uid (65534). The rule
  accepts that owner too, read from `/proc/sys/kernel/overflowuid` (not hard-coded). Outside a sandbox and on the Mac
  nothing changes.
- **A key Koan saved can be forgotten.** When a connection fails because the host's key changed and the stored key
  is in Koan's own known_hosts, the dot's menu offers "Forget the saved key for <host>": `ssh-keygen -R <name> -f
  <Koan's file>`, never the user's file, then a new connection, which asks about the new key in the usual dialog.
  When the stored key is in one of the user's files, the message names that file and Koan doesn't change it.
- **Options the tunnel never needs are off on every platform**: `ForwardAgent=no`, `ForwardX11=no`, `Tunnel=no`,
  `KnownHostsCommand=none`. `ProxyCommand`, `ProxyJump`, `PKCS11Provider` and `Match exec` stay (people rely on
  them); the docs say that `~/.ssh/config` can run programs, in the Flatpak as outside it.
- **A replaced `~/.ssh/config` or `known_hosts` fails closed**: no ssh starts (not even `ssh -G`) until Koan
  restarts, and a host-key failure is always reported as itself.
- **Jump hosts: no change in this version.** The jump's ssh is checked by the user's own configuration; its
  questions still reach Koan's dialog through askpass. Passing Koan's options to the jump through an explicit
  `ProxyCommand` is recorded under the feature note's Open questions.
- **The `ssh-keygen -F` pre-check fails closed**: only exit 1 means "not listed"; anything else (a launch failure, a
  timeout, 255 for a file it can't read) counts as listed, so Koan's file isn't read first, and the reason is logged.
- **"ProxyCommand program not found"** is given only when the shell's own "not found" line names the ProxyCommand's
  program, and it is retried outside the Flatpak like any other connection failure.

The agent's choices within that (owner to review):

- **`PermitLocalCommand` stays `yes`.** Koan's ready line is its own `LocalCommand`, which the tunnel needs to know
  that its `-D` listener is ssh's. A config's `LocalCommand` never runs anyway: ssh takes an option's first value, and
  Koan's command line comes before the config.
- **`ClearAllForwardings` stays `no`.** `ClearAllForwardings=yes` clears Koan's own `-D` too (seen with `ssh -G`,
  OpenSSH 10.4: no `dynamicforward` line), and the command line has no way to clear only the config's `LocalForward`
  and `RemoteForward` (`-o RemoteForward=none` is "Bad forwarding specification"). They stay, as before, and the docs
  say so.
- **Every forced option exists in OpenSSH 8.7**, the oldest ssh Koan takes (`ForkAfterAuthentication`, already
  passed, came in 8.7; `KnownHostsCommand` in 8.5; the others are much older, and none depends on a build option), so
  the Mac's ssh (OpenSSH 9.x and later on macOS 15) and the runtime's accept them. `KnownHostsCommand=none` clears a
  config's command (seen with `ssh -G`).
- **`UserKnownHostsFile none` or `/dev/null`** (only `/dev/null` files): Koan adds no file of its own and passes no
  known_hosts option. The user said "keep no host keys"; the plainest safe reading is to keep none either, which is
  also what ssh does outside the Flatpak. The Trust dialog then comes on every connection, reconnects included, and
  a rebuilt host never meets an old key. A Koan file in that case would keep a key the user didn't want kept.
- **The pre-check also reads the `GlobalKnownHostsFile` list** (from `ssh -G`): ssh reads those files too and
  accepts a key they list. A missing file counts as not listed without running ssh-keygen (ssh doesn't read it
  either); otherwise ssh-keygen's 255 for a missing `known_hosts2` would keep every key from being saved.
- **Which file holds the stored key** comes from the same pre-check, not from ssh's output: the first of the user's
  files (and the global ones) that lists the host's name, else Koan's file if it lists it (one more `ssh-keygen -F`
  run before each launch). ssh's "Offending key in <file>" line shares stderr with the server's text, so Koan doesn't
  read it.
- **Forgetting** deletes the `known_hosts.old` copy that `ssh-keygen -R` leaves (it still holds the key), then
  reconnects at once. The shell names no host or file: the core uses the name from its own last attempt, and does
  nothing unless that attempt failed with a changed key held in Koan's file. A failure to forget is logged; the dot
  stays as it was.
- **The words**: "none is reachable" for `no-ssh-agent` (it is also given when the agent died after Koan started);
  "Restart Koan so it reads your current ssh files" for `ssh-files-replaced`. `QuoteSshConfigPath()` also refuses
  `${` (ssh expands environment variables in these paths).
- **Not done, recorded** (the feature note's Open questions): the dialog doesn't say when a trusted key can't be
  saved because the user's file already names the host (an `@revoked` or `@cert-authority` line, or another key
  type, counts as listed); a re-pointed `~/.ssh/config` symlink isn't detected as replaced.

Consequence / code: `src/browser/remote/`, `docs/REBASE.md` (the "SSH remote profiles" row), feature note
[remote-profiles](../features/remote-profiles.md), issue #445.
