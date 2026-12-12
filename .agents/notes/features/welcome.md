# Welcome

> Status: new base: no Koan welcome; Chromium's quiet first run · Platforms: Linux verified · Updated: 2026-12-06
> Code: none of Koan's
> Related: [decision: import and first run](../decisions/2026-12-06-import-and-first-run.md) (agent decision, owner to
> review), [finding](../findings/import-first-run-2026-12-06.md), [importer](importer.md), [url-bar](url-bar.md),
> [upstream audit (Chromium 158, old build)](../upstream/welcome.md)

What someone sees the first minutes after installing Koan. The first minutes decide whether a switcher stays, so
they should be calm and lead to their own data fast.

## Now (new base)

- **First run**: one window, one empty tab, the sidebar and URL bar. No welcome page, no what's-new, no sign-in
  intro, no default-browser question; the search-engine choice screen only where the law asks for it (upstream; not checked from a choice region).
  Brave Search is the default and Zen's keys are the defaults, so there is nothing to set up.
- **Import**: not offered by itself. The URL bar command **Import browser data** and Settings lead to Chrome's dialog
  ([importer](importer.md)). No first-run hint yet: Chrome's dialog doesn't list Chromium browsers, so offering it
  unasked would show most switchers a list without their browser.
- **Default browser**: never asked. Chrome's startup infobar can't show in the Webium window. Settings > Default
  browser > Make default is the way.

## Next

The import dialog now lists Chrome, Brave, Helium and the other Chromium-based browsers ([importer](importer.md)), so
a one-time quiet way to import on first run (a hint or the dialog itself) is the next candidate. Owner to decide.

## Before the rethink

The old build (on `develop`) had `chrome://koan-welcome`, a shadcn-styled setup over the first window: welcome,
shortcut set (Mac), one-click import with "Quit <browser> to continue", default browser after an import, Zen's colours
step, search engine (Brave or the choice screen), done; plus "Run setup again" and "Replace with <browser>'s data"
modes from Settings. About 15 files and 3 hook patches (`chrome_web_ui_configs.cc`, the search-engine choice dialog
service, `browser_view.cc` hit testing). Its note, with every decision and issue:
`git show develop:.agents/notes/features/welcome.md`. Not ported: each step either sets what is now the default or
waits on the importer.
