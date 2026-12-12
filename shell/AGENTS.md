# AGENTS.md — Koan shell

The shell is the browser's chrome around web content: sidebar, tabs, Spaces, URL bar dropdown, command palette,
Glance and split chrome, compact mode, settings, welcome, library, agent indicator. It is one Lit/TypeScript WebUI
document per window, served as `chrome://`, talking to a thin C++ core over Mojo, with tab content embedded through
Chromium's SurfaceEmbed. Model: Chromium's experimental Webium (`chrome/browser/ui/webui_browser/`,
`components/browser_apis/`, `components/surface_embed/`). Where an upstream WebUI API fits (`browser_apis`, the
searchbox's mojom), use it, as with any upstream extension point; where it doesn't, or is too experimental to lean
on, Koan defines its own, and the shell's TypeScript interface hides which is which.

Status: not built. The target is the whole window as one WebUI; a spike measures it first, and if the numbers are
bad the fallback is a native frame with WebUI panels
([decision](../.agents/notes/decisions/2026-12-05-shell-lit-webui-webium.md),
[research](../.agents/notes/research/shell-architecture.md)). Designing features for the shell doesn't wait for the
spike; the budgets below are proposals until it reports. The root [AGENTS.md](../AGENTS.md) values apply here;
this file says what follows from them for the shell. Where a case isn't covered, reason from the principles.

## Principles

### The shell is a view; the core owns the truth

Tabs, Spaces, pins, folders and settings live in Chromium's models and Koan's core, where session restore,
extensions, agents and every window see the same state. The shell's renderer can crash and be restarted, and a window
must come back exactly as it was.

So the shell keeps only state that may be lost: hover, focus, an open menu, a drag in progress, and commands sent
but not yet confirmed. Everything else is derived from the core: one snapshot when the shell connects (or restarts),
then events. Every change is a command to the core. There is no second store and nothing of the product in
`localStorage`, so a shell restart shows exactly what was there before.

### Input never waits on a round trip

Every click and keystroke in the shell crosses from its renderer to the browser process and back. A control that
waits for the core's reply before it reacts feels broken, however fast the reply is.

So feedback paints in the same frame as the input (pressed state, the selection moving, a closed row gone): the
shell shows the command's expected result as pending, the core's event confirms it, and a rejection or timeout rolls
it back. Mojo calls from the shell are never synchronous. Keys that must always work (new tab, close tab, quit,
switch Space, focus the URL bar) are handled by the core first, so a busy or crashed shell can't swallow them; they
cost one hop to the shell, so the shell answers them with nothing slower than a paint.

### Work follows what changed, not what exists

People keep thousands of tabs. The old build hung creating a Space or switching tabs at 1000+ tabs
([#674](https://github.com/koan-browser/koan/issues/674)) because its work grew with the tab count.

So after the first snapshot the core sends deltas (a tab added, changed, moved, removed), batched per frame, and the
shell updates only what they touch: keyed lists (`repeat`), fine-grained properties, immutable updates so Lit's change
check works, one listener per list rather than per row. Lists that can grow without bound (tabs, history,
downloads) are virtualized, so only rows on screen exist in the DOM; `content-visibility` alone still builds every
row. Typing in the URL bar or palette costs the same with a small profile or a huge one: results are capped, and
scoring runs neither on the shell's main thread nor on the browser's UI thread, which everything else waits on. Scale
is about data, not only tabs, so fixtures cover 5000 tabs, deep folders and large histories, and are part of normal
testing.

### Idle means idle

The browser is open all day, so anything it does while nobody touches it is paid in battery. The old build idled at
11% CPU against Arc's 1.9% ([architecture/mac.md](../.agents/notes/architecture/mac.md)).

So nothing polls: no intervals, no `requestAnimationFrame` loops outside an animation, no animation running where
nobody sees it (a spinner in a collapsed sidebar, a hidden window). Changes arrive as events; layout changes come from
`ResizeObserver` and `IntersectionObserver`. An idle window repaints nothing, and that is checked, not assumed.

### Motion runs on the compositor

JavaScript on the shell's main thread will sometimes be busy; an animation that needs it will stutter then.

So animations move `transform` and `opacity` (CSS transitions or Web Animations), never width, height or position;
a sidebar opens by sliding or clipping, not by relayout each frame. `will-change` is set only while something moves.
Code reads layout before it writes and never interleaves the two, so no frame forces a synchronous layout. Motion
values come from one set of tokens, and `prefers-reduced-motion` is honoured everywhere.

### Small to load, painted in the first frame

A WebUI renderer can take over 500 ms to start, and a window must never show blank chrome. Chrome cut its WebUI
toolbar's eager bundle from 950 KB to 599 KB to win about 9 ms of first paint.

So what the first frame needs is small and loads eagerly; everything else (settings, library, welcome, palette,
import) arrives by `import()` when first used. Lit is the only framework, and every dependency justifies its bytes.
Styles live in `static styles`, parsed once and shared by every instance. Fonts and icons ship in the binary; the
shell never touches the network. The core keeps a warm renderer and holds the window's first paint until the shell
has painted, as Chrome does for its WebUI toolbar.

### Use the platform before writing code

Every line of shell code is a line to keep working. The web platform already solves most UI problems, accessibly.

So native elements come first (`<button>`, `<dialog>`, `popover`, `<input>`), then CSS (container queries, `:has`,
anchor positioning, view transitions), then JavaScript. Every control is reachable and usable by keyboard, with roles
and focus order right, because Koan is keyboard-first.

Colour is part of the platform too. The browser's theme, not the OS's, decides light or dark and every colour, and
Chrome already resolves it into a `--color-*` variable per colour id (`chrome://theme/colors.css`). So shell colours
are those variables or tints of them; a hardcoded value or a `prefers-color-scheme` switch is wrong the moment the
browser's theme and the OS's disagree ([findings](../.agents/notes/findings/shell-colours-2026-12-05.md)).

### Safe by construction

The shell is `chrome://` with privileged Mojo interfaces: an injection there is a browser compromise. Page titles,
URLs and favicons are written by websites.

So everything renders through Lit templates, which escape; no `unsafeHTML`, `innerHTML` or `eval`. Strings from pages
are data, never markup or URLs to load without checking. The CSP and Trusted Types WebUI enforces stay on. Shell code
comes from the binary unless Koan is started with the dev switch, which every build has
([decision](../.agents/notes/decisions/2026-12-05-shell-dev-switch-every-build.md)): it stays a command-line flag,
never a pref or a setting, so nothing a page or extension can change turns it on. Agents never reach the shell: the
agent policy refuses WebUI frames, and that stays true.

### Keep the loop fast

The shell exists so that UI work takes seconds, not a Chromium build.

So the shell codes against its own TypeScript interface to the core, with two implementations: the Mojo one, and a
mock. (An ordinary `http://` page can never get WebUI Mojo bindings, so code that imports Mojo remotes directly can't
run outside the browser.) Components run in an ordinary browser tab against the mock, with fixtures for 0, 10 and
5000 tabs, large histories, several windows, and agents connected, paused and taking over; most work is done and
tested there. The real browser,
running the shell from the dev switch, is for integration. A change to the Mojo API is the expensive kind, because it
needs a core build: design it deliberately, batch such changes, and keep the shell's declared core version in step.
TypeScript is strict.

## Performance budgets

Proposed starting points; the spike measures the real numbers and the owner sets them.

| What | Budget |
| --- | --- |
| Input to visible feedback in the shell | Same frame (8.3 ms at 120 Hz) |
| Main-thread work per interaction | Under 4 ms; no long task (over 50 ms) at 5000 tabs |
| Idle | Shell renderer repaints nothing; whole browser no worse than Arc (1.9% CPU idle) |
| Cold start | Chrome painted in the window's first frame |
| Memory | Shell renderer under 40 MB (Chrome's WebUI toolbar renderer: about 35-40 MB) |
| Scale | Tab switch, new Space, restore and quit flat from 10 to 5000 tabs |

## Measuring

- The shell's DevTools (enabled with the dev switch): Performance panel, paint flashing, layer borders.
- Perfetto traces (`chrome://tracing`) for paths that cross processes: input, shell, core, paint.
- Lit's dev mode in development, for its warnings.
- Repeatable benchmarks for start-up, idle CPU over a minute, and the tab-count fixtures, so a regression shows up
  as a number.

## Working here

The shell starts as a copy of Chromium 159's Webium frontend (`chrome/browser/resources/webui_browser`, BSD) in
`src/`, laid out as Chromium's `build_webui()` serves it: each `.ts` becomes a `.js` module and each `.css` a
`.css.js` module (`tools/css_to_wrapper.py`, vendored from Chromium). Imports of `//resources/...` and of generated
`*.mojom-webui.js` files are served by the browser; the HTML document stays the binary's.

- `pnpm dev` builds `src/` into `out/` and rebuilds a file when it changes.
- The binary's copy is built by `src/BUILD.gn` (`build_webui`, label `//koan/shell` through the `src/shell` symlink),
  which replaces upstream Webium's frontend under the same resource names. It type-checks strictly and runs Chromium's
  WebUI ESLint and Stylelint rules. A new file goes into its lists (`scripts/tests/test_shell_build_gn.py` checks).
- `pnpm build` and `pnpm dev` don't run Chromium's WebUI lint; only the full build does (`//koan/shell:lint_ts` and
  `:lint_css`), hours in, and one error there stops the whole build. So run `tools/webui_lint.sh` (about 20 seconds,
  no Chromium checkout; also `KOAN_SHELL_PLATFORM=mac`) before pushing any shell change; CI's "Shell builds" job
  runs it too. Without Chromium's generated declarations it turns off the type-aware rules, which the full build
  still checks: with a local Chromium build, `KOAN_WEBUI_LINT_GEN=<out dir>/gen tools/webui_lint.sh` runs them all.
- Koan started with `--koan-shell-source=<absolute path to out/>` serves those files instead of its own
  (`src/browser/koan_shell_source.cc`), and every window shows an amber "Shell loaded from" badge. The folder must be
  yours (or root's) and not writable by its group or others (`pnpm build` writes 0755/0644 whatever the umask), and
  Koan must not run as root; otherwise a red "Shell folder refused" badge says why and how to fix it, and the built-in
  shell is served until the next reload
  ([decision](../.agents/notes/decisions/2026-12-05-shell-dev-switch-every-build.md)). Reload the shell (Ctrl+R in its DevTools, or CDP
  `Page.reload` on the `browser_ui` target) to see a change; tabs and the page come back. A crashed shell renderer
  reloads itself (`src/browser/koan_shell_recovery.cc`).
- Day to day, Koan builds and runs on a native Linux machine
  ([linux-native-dev](../.agents/notes/architecture/linux-native-dev.md)). On a Mac it can build and run in a
  container instead: `scripts/linux-dev/koan-dev.sh up | fetch | build | run`, viewed at http://localhost:3000
  (Selkies). Only C++ or patch changes need a build.
