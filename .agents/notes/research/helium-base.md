# Helium as Koan's base

> Date: 2026-12-05 · Status: research, not a decision

Question: build Koan on [Helium](https://github.com/imputnet/helium) (ungoogled-chromium derivative) instead of plain
Chromium? Sources: clones of `imputnet/helium` (9182fe6, 0.22.7, 2026-12-04), `imputnet/helium-linux` (10d9f5c,
0.22.7.1), `imputnet/helium-macos` (a1d6125, 0.22.7.1), `ungoogled-software/ungoogled-chromium` (643d2e4,
158.0.8127.107-1, 2026-12-01); Koan tree at `docs/agents-notes-revamp` (CHROMIUM_VERSION 158.0.8127.18). UNVERIFIED =
not checked against a primary source. Scratch data (patch trees, TSVs) was in a session tmp dir, not committed.

## 1. Licence

| Repo / patch set | Licence (GitHub SPDX, 2026-12-05 + LICENSE file) | Notes |
| --- | --- | --- |
| imputnet/helium (patches, `chromium/` owned files, utils) | **GPL-3.0** | README "License": everything unique to Helium is GPL-3.0; imported unmodified ungoogled code stays BSD-3 (`LICENSE.ungoogled_chromium`) |
| imputnet/helium-macos, helium-linux | GPL-3.0 | build/sign/package scripts |
| ungoogled-software/ungoogled-chromium | BSD-3-Clause | patches + utils |
| Patches Helium imports: Brave (8 + vendored `chromium/brave/`) | MPL-2.0 (`chromium/brave/LICENSE`) | file-level copyleft, GPL-compatible |
| Bromite-derived (3 in Helium, 4 in ungoogled `extra/bromite`) | Bromite repo GPL-3.0 | ungoogled ships them under BSD; provenance murky, UNVERIFIED how licensed |
| Inox (6), Iridium (3), Debian (1) | BSD-2 / BSD-ish | |
| imputnet/uBlock, helium-onboarding, chromium-tarballs | GPL-3.0 | uBO is GPL-3.0 anyway; Koan already ships upstream uBO as separate program (`THIRD_PARTY_NOTICES.md` "uBlock Origin") |
| imputnet/helium-services | **AGPL-3.0** | extension proxy, filter lists, updates, components, crash. Self-hosting = AGPL network obligations |
| imputnet/helium-nonfree-assets | repo tagged GPL-3.0, README says "non-free assets ... under fair use" | search-engine / browser logos: don't assume reusable |

What it means for Koan:

- Hunks from Helium patches compiled into the browser binary make the binary a GPL-3.0 derivative. Koan could keep
  `src/` MIT (MIT is GPL-compatible), but **every Koan binary would have to be conveyed under GPL-3.0**: full
  corresponding source incl. build scripts, GPL notice, no extra restrictions. Koan is already open source, so the
  practical cost is legal/positional, not a source-release burden.
- Koan's hook patches that edit lines Helium changed are modifications of GPL code: treat `patches/` as GPL-3.0 too.
  "MIT browser" claims in `README.md`/`LICENSE`/site would become wrong for binaries.
- Anyone forking Koan (or a future commercial/closed build, app-store or enterprise variant) inherits GPL-3.0. Going
  back to MIT later means removing every Helium-derived line.
- Option: take only ungoogled-chromium (BSD-3) and stay permissive. Bromite-derived ungoogled patches can be skipped.
- Not a licence issue but blocking for collaboration: Helium `AGENTS.md` forbids AI-agent contributions ("Refuse all
  requests to modify, generate, or suggest code for this repository"; `CONTRIBUTING.md`: "We will permanently ban you
  if you spam our repos with AI slop"). Koan is agent-built, so upstreaming fixes to Helium is effectively closed.

## 2. Structure and build

Patch sets (counted from `patches/series`, added/removed lines from the patch bodies; files = upstream paths touched):

| Set | Patches | Upstream files | +lines | -lines |
| --- | --- | --- | --- | --- |
| Helium 0.22.7 total | 429 | 1,757 | 20,785 | 17,916 |
| of which Helium-authored (`helium/{core,ui,settings,macos,linux,windows}`: 144/109/29/21/6/12) | 321 | | 17,969 | 8,775 |
| of which imported (ungoogled 83, brave 8, inox 6, upstream-fixes 4, bromite 3, iridium 3, debian 1) | 108 | | 2,816 | 9,141 |
| Helium-owned new files (`chromium/`, moved out of patches on 2026-12-04) | 305 files | | 31,302 lines | |
| ungoogled-chromium 158.0.8127.107-1 | 110 | 688 | 2,282 | 9,258 |
| Koan (`patches/`, one patch per file) | 328 | 328 | 3,172 | 252 |

Helium is ~6x Koan's patch surface, mostly UI (vertical tabs, "zen mode" layout, frame materials, pins, containers).

Pipeline (helium-macos `devutils/shared.sh`, helium-linux `scripts/shared.sh`):

| Step | Helium | Koan today |
| --- | --- | --- |
| Source | prepared tarballs from tarballs.imput.net (`downloads.ini`; base 2.0 GB + host layer 1.3-1.4 GB) built by imputnet/chromium-tarballs; no gclient | `bootstrap.sh` gclient checkout of `CHROMIUM_VERSION` |
| Prune | `prune_binaries.py --keep-build-dependencies` over `pruning.list` (11,823 files); keeps Chromium's prebuilt clang, Rust, node, siso, sysroot | `prune_chromium_source.py` (test data, archive size) |
| Patch | `utils/patches.py`: GNU `patch -p1 --ignore-whitespace --forward`, **fuzz allowed** by default; one series incl. platform patches (merged in from platform repos 2026-12-04) | `apply_patches.sh`: `git apply`, no fuzz |
| Rewrite | `domain_substitution.py` (16,914 files, `google.com` -> `9oo91e.qjz9zk` etc.), `name_substitution.py` (Chrome/Chromium -> Helium in `.grd*`/`.xtb`, `chrome://` -> `helium://`), `i18n_apply.py` | `apply_branding.sh` (strings, logos) |
| GN | `flags.gn`: `enable_widevine=true`, `proprietary_codecs`, `safe_browsing_mode=0`, `enable_reporting=false`, `use_official_google_api_keys=false`, `enable_mdns=false`; platform: `is_official_build=true`, own PGO profile | non-official, no LTO/PGO |
| CI | GitHub Actions on paid Depot runners; mac: chained 6 h slices, arm64 3h42 / x86_64 5h22 one slice ([run 46931731567](https://github.com/imputnet/helium-macos/actions/runs/46931731567), 2026-12-02); Linux Docker, sccache, ~30-40 min build slice ([run 47392971616](https://github.com/imputnet/helium-linux/actions/runs/47392971616)) | free runners, 16 (mac) / 8 (Linux) chained slices, ~15-16 h mac / ~8 h Linux full, ~44 min incremental |
| Sign / update | mac: `sign_and_package_app.sh` (notarytool, `sign_chrome.py`), Sparkle 2 with deltas, feed `updates.helium.computer`; Linux: AppImage + zsync, tar.xz, .deb apt repo, rpm spec. **No Flatpak** (README: not "as long as it's impossible to package Chromium without breaking its sandbox") | mac dmg signed/notarized, Linux Flatpak, own updater |
| Combine | platform repos pin core as submodule `helium-chromium`; version `0.<major-136>.<core rev>.<platform rev>` = 0.22.7.1 | single repo |

Could Koan's Actions chain build it? Yes, with plumbing: swap gclient for tarballs (or keep gclient and run Helium's
utils on top), teach `apply_patches.sh`/`incremental.sh`/`find_base.sh` that the base is "Chromium + Helium series +
substitutions", add Helium inputs to the full-build trigger. Toolchain is the same (Chromium prebuilts). Cost: every
Helium bump is a full rebuild (substitutions + ordered series), i.e. 8-16 h on Koan's free runners, and Helium moves
every few days (core revision 1 -> 7 between 2026-11-18 and 2026-12-04). Koan's Flatpak packaging must stay Koan's.

## 3. Release cadence

Chrome went to **2-week milestones from M153** (stable 09-08, 09-22, 10-06, 10-20, 11-03, 11-17; M159 12-08, M160
2027-01-05 over holidays; chromiumdash `fetch_milestone_schedule`, read 2026-12-05). `docs/REBASE.md` and `AGENTS.md` still say 4 weeks.

Helium lag behind Chrome Stable, 2026-06-02..2026-12-05 (10 milestone bumps M149-M158, 30 point releases; Chrome =
official stable date from chromiumdash `fetch_releases`; Helium = GitHub release `publishedAt`):

| Platform | Milestone lag median / max | Point (security) lag median / max | Skipped |
| --- | --- | --- | --- |
| Helium macOS | 2.0 / 4.4 d | 1.2 / 3.8 d | 0 of 40 |
| Helium Linux | 1.1 / 3.9 d | 0.9 / 3.5 d | 0 |
| ungoogled tags | 2.0 / 4.6 d | 0.9 / 3.0 d | 0 |
| **Koan (actual)** | pinned 158.0.8127.18 since 2026-11-11; .36 / .88 / .107 not taken | ~3 weeks and counting on point fixes | all M158 points |

- Helium ships only official-stable builds, never Chrome's early-stable (e.g. 158.0.8127.18, the build Koan pins).
  Koan on Helium could not follow early stable; it would be ~2 weeks behind Chrome's early rollout and ~1-4 d behind
  official stable, plus Koan's own refresh + 8-16 h build.
- Helium rebase pattern: merge ungoogled's "Update to Chromium X" commit (Blaise), "patches: refresh", fixups,
  "merge: update to chromium X (#PR)"; M158 took ~8 h of commits (11-16), release 11-18. 34 of 40 such merges by one
  person (wukko); main authors since June: wukko 249 commits, jj 227, then single digits. Bus factor ~2.
- Security verdict: Helium's own cadence is good (better than Koan's real one today). Koan on Helium inherits Helium's
  lag (median 1-2 d, max ~4 d) on top of its own; acceptable only if Koan's own step gets near a day, which today it
  is not.

## 4. Overlap with Koan's patches

Measured, not estimated: fetched the 1,926 upstream files either set touches at tag 158.0.8127.107 (Helium's pin)
from the chromium/chromium GitHub mirror, applied Helium's series the way `utils/patches.py` does (only failures:
files in DEPS repos not fetched — v8, devtools-frontend, search_engines_data, ublock, dawn, boringssl), ran domain
substitution, then `git apply --check` on each of Koan's 328 patches (what `apply_patches.sh` does).

| Base (all at 158.0.8127.107) | Koan files also touched by base | Koan patches failing `git apply` | hunks | apply with fuzz <= 2 | need hand port (failed hunks) |
| --- | --- | --- | --- | --- | --- |
| Plain Chromium (pin drift .18 -> .107 only) | — | 5 | 19 | 3 | 2 (2) |
| ungoogled-chromium 158.0.8127.107-1 + domain subst. | 58 | 9 | | | |
| Helium 0.22.7 core series only | | 57 | | | |
| **Helium 0.22.7 full series (+ mac/linux/win patches) + domain subst.** | **159 of 328 (48%)** | **69** | 264 | 22 | **47 (72)** |
| Helium 0.22.1 core series (2026-11-18) | | 47 | | | |

- Domain substitution added **0** failures (no Koan patch context contains a substituted domain in a listed file).
  `name_substitution.py` touches only `.grd*`/`.xtb`; Koan patches none (strings go through `apply_branding.sh`).
- Within one milestone Helium's churn alone moved Koan's conflict count 47 -> 57 (core series, 0.22.1 -> 0.22.7, 16
  days). So Koan would pay a patch refresh on Helium revision bumps too, not only at Chromium milestones.
- Helium patches behind most conflicts: `helium/ui/layout/vertical.patch` (10 Koan patches), `layout/zen-mode.patch`
  (8), `native-frame-materials.patch` (7 + 4 mac), `brave/custom-importer.patch` (6), `layout/core.patch`,
  `rounded-frame-corners.patch`, `macos/helium-immersive-fullscreen.patch`, `linux/change-chromium-branding.patch`,
  `core/onboarding-page.patch` (4 each), containers, pins, omnibox, multi-contents-view, Sparkle. Worst Koan files:
  `browser_native_widget_mac.mm` (6 of 11 hunks fail), `vertical_tab_strip_region_view.cc`, `multi_contents_view.cc`,
  `views/frame/BUILD.gn` (4 each), `tab_strip_view_layout.cc`, `status_bubble_views.cc`, `appearance_page.html.ts`.
- Textual conflicts understate it: Helium has its own vertical tabs, zen-mode layout, pins, split/multi-contents
  changes, containers, onboarding and keyboard-shortcut system — the same surfaces as Koan's sidebar, Spaces,
  Essentials, compact mode, split view, shortcuts and welcome. Those are **semantic** conflicts (two owners of one
  layout/state machine); Koan would have to disable or revert much of Helium's UI, i.e. patch on top of patches.
- Koan's rebase pain for comparison: M159 72 failing ([#374](https://github.com/koan-browser/koan/issues/374)),
  M160 Beta 92 ([#731](https://github.com/koan-browser/koan/issues/731)). On Helium those upstream failures remain
  (Koan still edits the same Chromium files) and the Helium layer adds its own.

## 5. What Helium gives that Koan built itself

Koan `src/` is ~210k LOC. Deletable on Helium: **~1k LOC**, plus a few overrides.

| Feature | Koan (LOC) | Helium | Verdict |
| --- | --- | --- | --- |
| Manifest V2 | 2 patches, ~50 lines + kill switch | `ungoogled-chromium/extensions-manifestv2.patch` | Delete Koan's (BSD; also available from ungoogled alone) |
| Built-in uBO | `src/browser/ublock` 534 + `src/third_party/ublock` ~210 | 6 `helium/core/ublock-*` patches (1,202 lines); imputnet uBO fork as component extension, lists via helium-services after consent | Only by reversing Koan's 2026-11-30 choice (stock gorhill release, own ID, ordinary extension) |
| Importer | `src/browser/importer` 15.1k + ~1k views | `brave/custom-importer.patch` + 3.2k files, Zen/Arc importers; no passwords/cookies/Spaces | No: subset, same 3 hook files |
| Updater | `src/browser/updates` 6.3k + 2.5k views | mac Sparkle 2 (feed updates.helium.computer); Linux none, no Flatpak | Mac half maybe (Koan appcast + key, UNVERIFIED); Flatpak half stays |
| Branding | `apply_branding.sh` + `branding.py` ~785 | Helium branding patches, `name_substitution.py`, `helium://` alias | More work: Koan must also un-brand ~605 "Helium" patch lines + ~200 files |
| Widevine | Flatpak glue 66 + VMP signing ~160 + 2 patches | `helium/core/widevine-vmp.patch` (2026-12-04) gates the CDM host path on `ENABLE_CDM_HOST_VERIFICATION` and turns off gni signing; CDM from components.helium.computer after consent | Same goal on the same line as Koan's `cdm_host_file_path.cc.patch`: one of them goes; Flatpak glue stays |
| Vertical tabs / sidebar / compact / split / pins / settings / onboarding / shortcuts | ~30k combined | `helium/ui/layout/*` (~10k patch lines), `zen-mode.patch`, `split-view.patch`, `pins/*`, 29 settings patches, onboarding, remappable shortcuts | **No**: different behaviour, same hook files. Helium's must be disabled or reverted: extra cost |
| Privacy defaults, !bangs, noise, containers | none / Koan containers 8.7k (agents) | ungoogled + Helium patches, Brave containers | Gain features, nothing deleted; Brave containers maybe reusable (UNVERIFIED) |
| Google sign-in / AI off | `koan_prefs.cc`, feature overrides | `disable-gaia`, `disable-ai.patch` | Koan overrides become redundant (small) |

De-googling impact on Koan features:

| Koan dependency | ungoogled alone | Helium |
| --- | --- | --- |
| Widevine CDM download (component updater) | **breaks** (URL in `component_updater_url_constants.cc` substituted) | works only via components.helium.computer, after Helium consent, allowlist of 4 components |
| Importer re-installs extensions from Web Store (`koan_extension_import.cc`) | **breaks** (`disable-webstore-urls.patch`, substitution) | **breaks** unless routed through helium-services `/ext/` proxy (`proxy-extension-downloads.patch` sets `update-url-to-be-replaced.qjz9zk`) |
| Agent autofill (`koan_agent_autofill.cc`) | `inox-patchset/modify-default-prefs.patch` turns password saving + address/card autofill off | same: reset defaults |
| Spellcheck dictionaries, translate | dead hosts | via Helium services, opt-in |
| CRLSet / CT data | stale | Helium's own CRLSet build |
| Safe Browsing | `safe_browsing_mode=0`: Koan calls none; ~5 context conflicts | same |
| Crash reporting | n/a | uploads to crash.helium.computer with consent: must remove/repoint |
| Google URLs in Koan code | none in Koan patch lines; `src/` not on substitution list | same |
| `pruning.list`, GN flags (mdns, reporting, remoting off) | nothing Koan needs | same |

Net: on Helium, Koan's DRM, extension install/update, filter lists and dictionaries depend on imput's servers
(helium-services, AGPL-3.0) and on a consent flag set by Helium's onboarding, which Koan would replace. Koan would
self-host helium-services or negotiate use of imput's.

## 6. Alternatives

| Option | Licence | Rebase work per milestone | Lag inherited | Gains | Costs |
| --- | --- | --- | --- | --- | --- |
| **A. Stay on Chromium** (today) | MIT | Koan's own (M159 72, M160 Beta 92 failing) | none; can follow early stable | full control, Google services work | Koan must actually ship point releases (has not since 158.0.8127.18, 2026-11-11) |
| B. Chromium + selected ungoogled patches (BSD) as an extra layer | MIT ok | + small: 9 Koan conflicts vs 5 on full ungoogled 110; cherry-picks fewer | ungoogled tags median 0.9-2 d, or none if Koan ports itself | privacy patches, MV2 for free | domain substitution / web-store / component-updater patches break Widevine + importer: skip those |
| C. Helium series as a layer | **GPL-3.0 binaries** | Koan's upstream failures + 69 more on 158 (47 hand ports), +10 from 16 d of Helium churn; semantic UI collisions | Helium 1-4 d + Koan refresh + 8-16 h full build per Helium revision | ~1k LOC deleted, privacy features, PGO profile, tarballs | services dependency, bus factor 2, no upstream contributions (AI ban), no early stable, un-branding |
| D. Fork Helium wholesale (Koan = Helium + agent features) | GPL-3.0 | as C | as C | Helium's UX | abandons Koan's Zen-style UI direction: not Koan's product |

How Helium rebases: merges ungoogled's "Update to Chromium X" commit, refreshes patches with fuzz-tolerant GNU patch,
two maintainers, hours to days. Basing on it does **not** reduce Koan's rebase work: Koan's 328 patches still edit
Chromium files that move every milestone, and they now also sit on Helium's ~18k changed lines in 48% of the same
files, which move every few days. It adds a dependency whose lag and churn Koan inherits.

Usable without rebasing: read Helium/ungoogled for behaviour (GPL code can't be copied into MIT `src/`); cherry-pick
BSD ungoogled patches (Koan already has MV2 its own way); consider imputnet/chromium-tarballs-style prepared source
to cut fetch time (scripts GPL-3.0, tarball content is Chromium; UNVERIFIED whether modified).

## Verdict

Bad idea as a base, on the evidence: GPL-3.0 for every Koan binary; conflicts ~14x more Koan patches than plain
Chromium at the same version (69 vs 5); Helium is a competing opinionated UI on the same hook points; Widevine and
extension install end up behind imput's servers and consent; two-person upstream that bans agent contributions;
~1k LOC saved. Helium's real lesson is cadence: it ships every Chrome stable point release in 1-2 days, Koan has
shipped none since 2026-11-11. Fix that on plain Chromium first. If privacy patches are wanted, cherry-pick BSD
ungoogled ones (option B).
