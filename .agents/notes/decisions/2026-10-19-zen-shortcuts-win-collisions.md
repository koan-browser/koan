# Zen's shortcuts win where they collide with Chrome's

> Date: 2026-10-19 · Status: accepted · Decided by: agent (reviewed)

Koan follows Zen's default shortcuts (`ZenKeyboardShortcuts.mjs`, shortcuts version 21) from one table, handled by `KoanShortcutController`, which is registered after BrowserView's accelerators so it wins. Contextual shortcuts fall through to Chrome.

Why: Koan copies Zen's UX, and keyboard habits are the core of it.

Consequence / code: `src/browser/koan_shortcut_table.cc`, `src/browser/ui/views/koan_shortcuts.h`. Related: https://github.com/koan-browser/koan/pull/11, [shortcuts](../features/shortcuts.md).
