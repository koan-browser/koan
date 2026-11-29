# Mac steps: import from Helium and "All profiles" (#607, #631)

These steps are for the Mac loop and the hands-on tester, in the 0.0.3 release re-test. Use a fresh Koan profile
(`--user-data-dir` under `/tmp`, so the welcome shows) and **throwaway** browser profiles only: install Helium
(<https://helium.computer>) and Chrome, make two profiles in each ("Personal", "Work"), and in each profile add one
bookmark, visit one page and save one made-up password (e.g. on `http://127.0.0.1:<port>/login.html`). Never a real
account. The suite's `scripts/e2e/import_sources.mjs` covers the same with fixture folders and a key file; these
steps cover the real keychain prompt and the real apps' folders.

Helium's values come from its source: data folder `~/Library/Application Support/net.imput.helium`
(helium-macos `change-product-dir-name.patch`), keychain item "Helium Storage Key", account "Helium"
(`change-keychain-name.patch`), bundle id `net.imput.helium` (helium `change-chromium-branding.patch`).

| # | Do | Expect |
|---|---|---|
| IM1 | Quit Helium and Chrome. Start Koan; go to the welcome's import step. | Helium is listed with its app icon (not an "H"). Helium and Google Chrome each show **All profiles** first, picked, then "Personal" and "Work". |
| IM2 | Pick Helium's **All profiles**. | No "Spaces and pinned tabs" option (Arc and Zen only). |
| IM3 | Finish the welcome; in the import dialog (on Helium - All profiles) tick bookmarks, history, passwords; Import. | macOS asks **once** for "Helium Storage Key"; Allow. The import succeeds. The last step has **no** "Sign in again in each profile" note (Arc only). |
| IM4 | Open the Bookmarks manager. | On the bar (or under "Imported from Helium"): a "Personal" folder and a "Work" folder, each with its own bookmark, nothing twice. |
| IM5 | History (⌘Y) and Password Manager. | Both profiles' pages, and both made-up passwords. |
| IM6 | Settings > Import bookmarks and settings, pick Google Chrome - All profiles, passwords only. | One prompt for "Chrome Safe Storage"; both Chrome profiles' passwords arrive. |
| IM7 | Delete Chrome's "Work" profile (Chrome > Settings > Manage profiles), restart Koan, open the import dialog. | Google Chrome is listed once, without "All profiles". |
| IM8 | Deny the keychain prompt in a fresh run of IM3. | Bookmarks and history arrive; no passwords; no crash. |
