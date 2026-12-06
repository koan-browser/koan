# History and downloads on the new base: Chrome's pages, plus a footer downloads button from Chrome's bubble model

> Date: 2026-12-06 · Status: agent decision, owner to review · Decided by: agent, on roadmap stage 4 ("Library:
> history, downloads")

Checked first, in the Webium shell as it was: Ctrl+H (`chrome://history`, search works), Ctrl+J
(`chrome://downloads`, dangerous and unverified files listed with Keep / discard), Ctrl+Shift+Delete (Chrome's dialog)
and Save As (xdg portal) all worked. What didn't: a download showed nothing anywhere (Webium has no toolbar, so no
download bubble), and a window with a running download could not close (Webium's
`ConfirmBrowserCloseWithPendingDownloads()` never answers).

- **History and clearing data: Chrome's pages and keys, unchanged. No in-shell history panel.** Why: Chrome's page
  already searches, groups and deletes, respects policy, and costs Koan nothing at a rebase. The old build's Library
  (own history UI, per-Space filter, clear by range) was a big surface with open bugs; per-Space history waits for
  Spaces.
- **All downloads and every decision on a held-back file: `chrome://downloads` (Ctrl+J).** Why: it already handles
  dangerous, unverified and insecure files with Chrome's wording and safety rules; a second warning UI is a security
  surface to keep in step.
- **The shell adds one thing: a downloads button in the sidebar footer and a small list.** It shows only while there
  is a download from the last 24 hours, rings with progress while anything downloads, puts a dot on it when a
  download waits for a decision, and never opens by itself. The list offers exactly the actions Chrome's bubble
  would (pause, resume, cancel, retry, show in folder, open, Keep where the bubble offers it); a row that needs a
  decision shows Review, which opens `chrome://downloads`. Why: seeing a download start and finish is the one thing a
  daily browser can't lack that Webium lost; Arc, Zen and Aside all keep it in the sidebar.
- **Fed by Chrome's bubble model, not Koan's.** `DownloadBubbleUpdateService` picks the rows and
  `DownloadBubbleRowViewInfo` says what each offers; both are core, not Views. Why: the rules (which rows, which
  actions are safe when) are upstream's and update with it.
- **Never open-when-complete, never auto-open the list.** Kept from the old build: a verdict can arrive after the
  click, and a file kept from a warning would then open.
- **Closing with running downloads asks with Chrome's dialog** ("Download is in progress"), through a one-line hook
  in Webium's stub. Why: without it the window can't close at all; upstream's dialog is the smallest fix.
- **Not done:** the old Library's Spaces section (goes with Spaces), Zen's fly-to-button animation, previews, search
  and filters in the list (Chrome's page has them).

Open for the owner: whether the button should stay visible with no recent downloads (a fixed footer slot, so nothing
moves), and whether Ctrl+J should open the shell's list instead of the page. The known gap ("Exit" from the window's close button left a windowless
process) was fixed the same day ([note](../features/library.md)).
