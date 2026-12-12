# Mac keys that clash with macOS or Chrome take Aside's, Arc's or Chrome's own

> Date: 2026-12-06 · Status: accepted · Decided by: owner ("fix. see what aside does"); keys picked by agent

Zen's Mac keys took three keys a Mac user expects elsewhere: ⌥⌘H (split stacked) is macOS's Hide Others, ⌥⌘L
(Inspect) Chrome's Downloads, ⌥⌘U (unsplit) Chrome's View Source. On the Mac now:

| Action | Was (Zen) | Now | From |
| --- | --- | --- | --- |
| Split side by side | ⌥⌘V | `⇧⌘\` | Aside "Split tab" |
| Split stacked | ⌥⌘H | ⇧⌘- | Aside "Split tab alternate" |
| Unsplit | ⌥⌘U | ⌃⇧- | Arc "Close Split View"; Aside documents none |
| Inspect element | ⌥⌘L | ⌥⌘C | Chrome's own Mac key (Arc and Aside keep it; both put Copy URL on ⇧⌘C as Koan does) |

- **Sources** (read 2026-12-06): Aside's keys from `docs.aside.com/help/browser-basics` (`Cmd/Ctrl+Shift+\` split tab,
  Cmd/Ctrl+Shift+- split tab alternate, Cmd/Ctrl+Shift+C copy URL, Cmd/Ctrl+S sidebar); Arc's from public shortcut
  lists (⌃⇧= add split, ⌃⇧- close split, ⌘⇧C copy URL); Zen's from its keyset (⌥⌘V/H/U).
- **Assumed:** Aside's "alternate" is the stacked direction (its docs don't say; `-` draws a horizontal divider as `\`
  a vertical one). If it is only a second key for the same split, Koan's stacked key is still free of clashes.
- **Clash check** at the pin: none of `⇧⌘\`, ⇧⌘-, ⌃⇧- is in `accelerators_cocoa.mm`, `main_menu_builder.mm` or
  `global_keyboard_shortcuts_mac.mm` (Chrome's ⌘- zoom out has no Shift form on the Mac; ⌘⇧= is zoom in, so Arc's
  ⌃⇧= and ⌥⌘= add-split keys were not used), nor a macOS system key (⌥⌘- / ⌥⌘= are Accessibility zoom, avoided).
- ⌥⌘H, ⌥⌘L and ⌥⌘U go back to macOS and Chrome, so View page source shows ⌥⌘U again in the URL bar's commands, and
  the menu bar's Inspect Elements ⌥⌘C is true.
- **Linux unchanged** (Ctrl+Alt+V/H/U, Ctrl+Shift+L). For the owner: Aside's keys on Linux would be `Ctrl+Shift+\`
  (free) and Ctrl+Shift+- (Chrome's second zoom-out key there), so Linux can't take both without losing a Chrome key;
  the two platforms now differ for split and Inspect.
- Unbuilt on Mac: check the keys on the first Mac build (UK/German layouts too: `\` needs ⌥ on a German Mac
  keyboard, so `⇧⌘\` may be unreachable there; the URL bar's commands still work).

Consequence / code: `src/browser/koan_accelerators.cc` (`kKoanKeys`, Mac branch), `shell/src/omnibox_commands.ts`,
`docs/USAGE.md` (shortcuts table, macOS column), [shortcuts](../features/shortcuts.md),
[split-view](../features/split-view.md), [Aside research](../research/aside-browser.md).
