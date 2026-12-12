# uBlock Origin on the new base: Koan's installer from existing hooks, upstream's Safety Check acknowledgement

> Date: 2026-12-06 · Status: agent decision, owner to review · Decided by: agent, on the owner's roadmap item 2
> ("uBlock Origin bundled into each profile on the new base")

- **Same model as the old build:** gorhill's release zip, unmodified, pinned by SHA-256, fetched at build time, never
  committed; installed into each profile as an ordinary `kInternal` extension with Koan's own key and ID
  (`koancjiblbkecmacjenahiifpijdapjl`) and the same profile pref (`koan.ublock_origin.installed`), so old profiles keep
  their copy, settings and off/removed state. The product rules in [ublock](../features/ublock.md) are unchanged.
- **No new patch site.** Entry through a `ProfileManagerObserver` and `ExtensionSystem::ready()`, started from the
  existing pinned-tabs line in `PreMainMessageLoopRunImpl()`; the pref through the existing `RegisterProfilePrefs`
  hook. Not the old `ExtensionService::Init()` patch. Why: both hook files were already patched; the upstream points
  used are public observer APIs.
- **Safety Check: upstream's acknowledgement, not a patch.** Koan writes `ack_safety_check_warning_reason = OFFSTORE`
  for its own uBO, what the user's "Keep" would write. Why: the off-store warning always fires for an extension with
  no store update URL; the acknowledgement silences only that level, so malware and policy verdicts still show.
- **Mac packaging without a `chrome/BUILD.gn` patch:** the `bundle_data` hangs off `//koan/browser/ublock`, so the
  framework bundle collects it (`Resources/koan_ublock`). Unbuilt on Mac. Superseded by
  [framework only](2026-12-06-ublock-mac-framework-only.md): it reached every bundle.
- **Dropped:** the two kill-switch features, the browser tests (no test target on the new base), the importer IDs.

Why not an upstream mechanism: see the [upstream audit](../upstream/manifest-v2-ublock.md), "M159 options".

Open for the owner: the extension updater's request to Google for Koan's ID at every start and every ~5 h (OS,
hardware, versions; answered `unknownApplication`). Accept, or stop it with a small `ExtensionUpdater` patch.

Consequence / code: `src/browser/ublock/`, `src/third_party/ublock/`, `patches/chrome/browser/chrome_browser_main.cc.patch`,
`patches/chrome/browser/profiles/pref_service_builder_utils.cc.patch`, BUILD.gn patches, `docs/REBASE.md` row
"uBlock Origin in every profile", [ublock](../features/ublock.md).
