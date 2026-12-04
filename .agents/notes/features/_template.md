# <Feature name>

> Status: built | partial | planned · Platforms: macOS, Linux · Updated: YYYY-MM-DD
> Code: `src/browser/ui/views/koan_<x>.*`, `patches/<upstream path>.patch`
> Related: [other-feature](other-feature.md), [upstream audit](../upstream/<area>.md), [decision](../decisions/YYYY-MM-DD-slug.md)

One paragraph: what this feature is, and why Koan has it.

## Product

What it does and the rules it must never break. Product language only, no implementation. Where it follows Zen,
say so; where Koan deliberately differs, say how and why.

## Flow

What the user sees and does: surfaces, shortcuts (Mac / Linux), menus, settings rows, and the agent or CLI surface
if any. Platform differences go here.

## Tech

How it is built. Implementation language lives only here.

- Upstream Chromium it sits on, and the lock / override / redirect / reuse decisions (link the `upstream/` audit)
- Hook patches it owns, each with one line on what it hooks
- Koan classes, prefs, features, session data, mojo
- Tests that cover it (`koan_unittests`, `koan_browsertests`, e2e, Mac flows) and behaviour guards

## Decisions

- YYYY-MM-DD: decision, one line. Link the `../decisions/` file when one exists.

## Open questions

- Unresolved item, one line, with the issue link. Delete when resolved and record the outcome under Decisions.
