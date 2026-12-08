# SSH remote profiles: a profile's own proxy pref carries the tunnel

> Date: 2026-12-08 · Status: accepted (the owner's decisions); slice 1's implementation choices: agent decision,
> owner to review · Decided by: owner (#445), agent (slice 1)

## The owner's decisions (#445, "Decisions")

- **A profile is remote, not a Space.** A remote profile is a window of its own; it is not shared with other
  profiles.
- **The profile's own proxy pref, not a network hook.** Koan writes the profile's `proxy` pref (SOCKS5 on the
  tunnel's port, bypass `<-loopback>`) and a closed port while the tunnel is down. The old tunnel manager
  (`src/browser/remote/`) is reused.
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
  else the last used) and the mark persists; an empty value removes it.
- **The slice's prompt delegate refuses everything**, posted: a secret is cancelled (the tunnel kills ssh, so ssh
  never sends an empty answer), a host key or question gets "no".
- **Inside the Flatpak there is no tunnel yet** (`/.flatpak-info`, as the old build): the profile stays DOWN with
  `available` false until slice 3.
- **The controller exists only while the profile is remote**; its destructor writes DOWN if the profile is still
  remote and restores the previous values if it isn't.

Consequence / code: `src/browser/remote/`, `docs/REBASE.md` (the "SSH remote profiles" row), feature note
[remote-profiles](../features/remote-profiles.md), issue #445.
