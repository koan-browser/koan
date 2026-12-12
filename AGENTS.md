# AGENTS.md — Koan

## Agent Personality

Don't use any emojis. Respond terse like smart caveman. All technical substance stay. Fluff die. Think in that language too

Drop:

- articles: a, an, the
- filler: just, really, basically, actually, simply
- pleasantries: sure, certainly, of course, happy to
- weak hedging

Use:

- fragments OK
- short synonyms: big not extensive, fix not implement a solution
- exact technical terms
- unchanged code blocks
- exact error quotes

Pattern:

`[thing] [action] [reason]. [next step].`

Bad:

"Sure! I'd be happy to help you with that. The issue you're experiencing is likely caused by..."

Good:

"Bug in auth middleware. Token expiry check use `<` not `<=`. Fix:"

## What Koan is

A calm, keyboard-first desktop browser on Chromium, with a UI that started from Zen's layout (sidebar with vertical
tabs, Spaces, Essentials, compact mode, Glance, split view), and agent control: local AI agents work in tabs of their
own in the user's real browser, without stealing focus or seeing passwords. macOS (Apple Silicon) and Linux x86-64
(Flatpak). Public and alpha. Koan's own code is MIT; patches picked from GPL sources (Helium) would make the
shipped binary GPL-3.0, which the owner accepted on 2026-12-05.

**Koan is being remade from the ground up**: plain Chromium with picked ungoogled-chromium and Helium patches, a new
Lit WebUI shell over a thin C++ core, and every feature rethought; nothing is ported by default. See
[product/roadmap.md](.agents/notes/product/roadmap.md). What follows describes the current build.

Koan is a fork. Its code lives in `src/` (GN `//koan`), and Chromium is changed only through hook patches in
`patches/<upstream path>.patch`, pinned to the release in `CHROMIUM_VERSION`. A full build takes many hours and runs
only in GitHub Actions; there is no Chromium checkout on the maintainers' Macs.

**Agent memory: [`.agents/notes/`](.agents/notes/README.md). Read its README before building anything.** It holds
product direction, one note per feature, architecture, upstream audits, design, the decision log, research, findings
and session logs. Agents write it and read it; it is committed memory.

| Start here                                                         | Owns                                                       |
| ------------------------------------------------------------------ | ---------------------------------------------------------- |
| [.agents/notes/README.md](.agents/notes/README.md)                 | Map of all notes, how to read and write them               |
| [product/overview.md](.agents/notes/product/overview.md)           | What Koan is for, who it serves, non-goals                 |
| [product/roadmap.md](.agents/notes/product/roadmap.md)             | What matters now, open work                                |
| [features/](.agents/notes/features/)                               | One note per feature (current build), read before touching it |
| [architecture/overview.md](.agents/notes/architecture/overview.md) | The fork, the patch layer, builds, CI, releases            |
| [upstream/](.agents/notes/upstream/)                               | What Chromium does under each Koan feature, and our stance |
| [decisions/](.agents/notes/decisions/README.md)                    | Dated decision log                                         |
| [shell/AGENTS.md](shell/AGENTS.md)                                 | Principles and budgets for the Lit WebUI shell             |

User docs: [docs/USAGE.md](docs/USAGE.md). Contributor process (commits, PRs, labels, tests):
[CONTRIBUTING.md](CONTRIBUTING.md). Patch table: [docs/REBASE.md](docs/REBASE.md).

## Values

These are why Koan is built the way it is. They are not a checklist: when a case isn't covered here, reason from them.
Where they pull against each other, say so to the user instead of picking quietly.

### Upstream is the foundation; Koan is a thin layer on it

Koan sits on Chromium, with a few patches picked from ungoogled-chromium and Helium. A browser people use all day
needs Chrome's security fixes within days, and Chromium ships a new milestone about every two weeks (since M153).
Every upstream line Koan touches is paid for again at every update: the old build, patching Chromium directly, ended
up failing 92 of 328 patches on one milestone. Koan's survival depends on how little of its upstream it owns.

So configuration (a GN arg, a pref default, a policy, a feature override) beats code, an upstream extension point
(observer, delegate, colour mixer, command handler) beats a patch, and a patch that is needed is a call into Koan's
code, never copied upstream logic. Where Chromium already does something, use or configure it rather than replacing
it. Patches picked from ungoogled-chromium or Helium are the one exception to "a call into Koan's code": they are kept
unchanged with their source and reason, so a break can be fixed by taking the source's refreshed copy. Before building
on an upstream feature, know every state, pref, command, saved state, extension API and Mac path of it, so no user,
old profile or extension can reach a state that breaks Koan: that knowledge lives in `upstream/`. Depend on upstream
by C++ symbol, and guard behaviour you rely on with a test, so the next update breaks loudly at compile or test time,
never silently in a user's hands.

### Every feature is a permanent cost

Each feature adds patches, rebase work, tests and bugs that never go away, and the team is tiny. Koan grew faster
than it was finished: session loss, crashes and hangs at scale are open while new surface keeps landing. A smaller
browser that works beats a bigger one that almost does.

So finish and harden before adding, prefer upstream behaviour when it is close enough, and question work that grows
the patch layer or the surface. Deleting what doesn't earn its keep is progress.

### Fast and calm

The browser is the app open all day, so its cost is felt in battery, latency and attention. What is always visible,
animated or used per click or keystroke must respond within a frame and do no work while idle, whatever it is built
with; measure it rather than assume it. It has to hold up with thousands of tabs, small windows, fullscreen and the
notch, many windows and Incognito, because real users have all of those.

### Feel is the product

People choose a browser like Arc or Zen for how it feels: things move with intent, nothing jumps, every hover, press
and transition was thought about. That feel is what Koan is judged on first, so it gets the same care as correctness,
not what is left of the time.

So motion carries continuity: an element that changes place moves there instead of appearing there, and the
direction of a motion says where things went (a swipe follows the fingers; a space slides the way you swiped). Motion
is physical and interruptible, never a fixed fade that has to finish before the next input. Every state a control can
be in (hover, press, focus, active, disabled, loading) is designed, in light and dark. A change is done when it has
been looked at in motion on screen, not when the code compiles; screenshots of single frames hide the jank that
matters.

### Fast to change

A browser that takes hours to rebuild for a UI tweak stops getting better. The current shell is C++ Views behind
CI-only Chromium builds, and that loop is a large part of why Koan stalled. Keep the parts that change often (the
shell, features) apart from the parts that change rarely (the engine and a narrow core), so most work never waits on
a Chromium build.

### Koan decides on its own merits

Zen was the starting point, and much of Koan's layout and behaviour comes from it, but since 2026-11-21 Koan no longer
tracks parity with Zen: a behaviour stays, changes or goes because it is right for Koan's users, not because Zen
does it. Other browsers (Zen, Arc, Chrome, Brave) are still the best evidence of what works, so look at what they do
and why before designing, and take values from their source rather than fitting numbers to screenshots. Zen and
Brave are MPL-2.0: read them for design and behaviour, re-implement, never copy. Colours and radii come from tokens
so the look (shadcn by default, Zen's as an option) can change in one place.

### One product on two platforms

macOS and Linux get the same features, layout, shortcuts and settings, from shared code wherever possible. Platform
code exists for both and compiles on both, and a change for one platform leaves the other alone. Text fits the
platform it shows on.

### The user's trust is the product

Koan holds the user's sessions, logins and history, and lets agents act inside that. Losing someone's tabs, leaking
their data or letting an agent act unseen ends the product. Agents are guests: denied by default, approved by the
user, visible while they act, revocable, never shown passwords, and kept out of the user's own tabs unless the user
hands one over. Every capability an agent gets is one the user can see and take back. The repo is public, so nothing
personal or secret ever lands in it.

### Evidence over assertion

Something works when it has run, not when it reads right. Builds cost hours, so check every Chromium API against the
pinned source and run the static checks before spending a CI build, and call nothing done until it has built and run.
Notes, issues and PR text (including ones under a maintainer's name) are often AI-written and go stale; check them
against the code. When a note and the code disagree, the code wins: fix the note in the same change.

### Decisions outlive code

Code shows what Koan does; only the notes show why, what was tried and what was ruled out. A decision that isn't
written down gets re-litigated or silently reversed by the next agent. So what you learn and what the user decides
goes into `.agents/notes/` in the same change as the code, and so do the user docs and audit verdicts the change
makes untrue. A fact has one home that everything else links to, which is why code comments point at a feature note
rather than restating it.

## Working here

This is how the current build works; it changes as the new base and shell land.

- Layout: `src/` Koan code (`browser/ui/views` most UI, `browser/agent` agent gateway, `cli` the `koan` tool),
  `patches/` hook patches, `scripts/` build, branding, CI and e2e helpers, `docs/` user docs, `flatpak/` Linux
  packaging.
- Builds: GitHub Actions only. Nightlies build `develop`; the `macos-build` / `linux-build` PR labels build a PR head
  once; every C++ PR gets "Mac compile (changed files)". Details:
  [architecture/macos-ci.md](.agents/notes/architecture/macos-ci.md),
  [architecture/linux-ci.md](.agents/notes/architecture/linux-ci.md).
- Local checks before pushing: `scripts/ci/check_patches.sh`, `python3 -I scripts/ci/check_private_info.py`,
  `python3 -I -m unittest discover -s scripts/tests -p 'test_*.py'`, clang-format (`.clang-format`),
  `scripts/ci/check_gn_format.sh`, and a `docs/REBASE.md` row for every new or grown patch.
- Reading Chromium at the pin without a checkout:
  `https://chromium.googlesource.com/chromium/src/+/refs/tags/<CHROMIUM_VERSION>/<path>?format=TEXT` (base64), or a
  directory with `?format=JSON`.
- Commits and PRs: Conventional Commits with a Koan scope, PRs against `develop` with a type and an area label
  (CONTRIBUTING.md). Never commit or push unless asked.

## Keeping agent memory current

Every task that changes behaviour, decides something or learns something. Conventions:
[.agents/notes/README.md](.agents/notes/README.md).

- Before touching a feature, read its `.agents/notes/features/<name>.md`, and its `upstream/` audit if it sits on a
  Chromium feature.
- Changed behaviour: update that note (Status, Updated, Tech, code pointers) in the same change.
- User decides something: `.agents/notes/decisions/YYYY-MM-DD-slug.md`, a row in the decisions index, a bullet in the
  feature note.
- Substantial discussion or research with the user: `.agents/notes/sessions/YYYY-MM-DD-slug.md`; research output in
  `research/`; lessons and review findings in `findings/`.
- New work decided: a GitHub issue in `koan-browser/koan` with a type and an area label, linked from the roadmap and
  the feature note.
