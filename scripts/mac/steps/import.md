# Mac steps: import from Helium, its profiles as Koan's, and "All profiles" (#607, #631)

These steps are for the Mac loop and the hands-on tester, in the 0.0.3 release re-test. Use a fresh Koan profile
(`--user-data-dir` under `/tmp`, so the welcome shows) and **throwaway** browser profiles only: install Helium
(<https://helium.computer>) and Chrome, make two profiles in each ("Personal", "Work"), and in each profile add one
bookmark, visit one page, save one made-up password (e.g. on `http://127.0.0.1:<port>/login.html`), add one search
engine (Settings > Search engines > Site search > Add, keyword `ps` / `ws`) and type a made-up email into a local form.
Never a real account. The suite's `scripts/e2e/import_sources.mjs` covers the same with fixture folders and a key file; these
steps cover the real keychain prompt and the real apps' folders.

Helium's values come from its source: data folder `~/Library/Application Support/net.imput.helium`
(helium-macos `change-product-dir-name.patch`), keychain item "Helium Storage Key", account "Helium"
(`change-keychain-name.patch`), bundle id `net.imput.helium` (helium `change-chromium-branding.patch`).

| # | Do | Expect |
|---|---|---|
| IM1 | Quit Helium and Chrome. Start Koan; go to the welcome's import step. | Helium is listed with its app icon (not an "H"). Helium and Google Chrome each show **All profiles** first, picked, then "Personal" and "Work". |
| IM2 | Pick Helium's **All profiles**, then "Personal". | "Spaces and pinned tabs" shows for All profiles (on), not for a single profile. |
| IM3 | Pick All profiles again, finish the welcome; in the import dialog (on Helium - All profiles) tick everything; Import. | macOS asks **once** for "Helium Storage Key"; Allow. The import succeeds; the last step says to sign in again in each profile. |
| IM3a | Look at the sidebar; right-click each new Space > Set Profile. | Spaces "Personal" (it took the window's own Space) and "Work", each in a Koan profile of its name, made by the import. |
| IM3b | Settings > Search engines; a local form's email field (↓). | Both added search engines; both made-up emails suggested. |
| IM4 | Open the Bookmarks manager. | On the bar (or under "Imported from Helium"): a "Personal" folder and a "Work" folder, each with its own bookmark, nothing twice. |
| IM5 | History (⌘Y) and Password Manager. | Both profiles' pages, and both made-up passwords. |
| IM6 | Settings > Import bookmarks and settings, pick Google Chrome - All profiles, passwords and Spaces. | One prompt for "Chrome Safe Storage"; both Chrome profiles' passwords arrive; its profiles reuse Koan's "Personal"/"Work" if the names match. |
| IM7 | Delete Chrome's "Work" profile (Chrome > Settings > Manage profiles), restart Koan, open the import dialog. | Google Chrome is listed once, without "All profiles". |
| IM8 | Deny the keychain prompt in a fresh run of IM3. | Bookmarks and history arrive; no passwords; no crash. |
