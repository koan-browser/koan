# Agent screenshots are small by default, without costing accuracy

> Date: 2026-11-20 · Status: accepted · Decided by: owner

`koan screenshot` takes `--size micro|mini|normal|full` (long edge 320, 640, CSS pixels up to 1568, device pixels up to 2576; never enlarged), and the default is normal at 1x. `--clip @ref|loc:…|x,y,w,h` crops one element or rectangle at device pixels unless `--size` is given. The browser draws at the target scale, never a full capture shrunk in the CLI. `act --screenshot` returns one in the same answer. PNG only. The guide tells agents to read and act from the text snapshot, use micro or mini only to check state, `--clip` for detail, normal before anything positional, and never guess from an unclear small image.

Why: models pay for images by area (about w×h/784 tokens), and device-pixel captures on a Retina Mac cost about 4,800 tokens each. JPEG or WebP save bytes, not tokens.

Consequence / code: `src/browser/agent/koan_agent_capture.cc`, `src/cli/koan_cli_skill.cc`. Capture path: [One capture path for every tab](2026-11-20-one-capture-path.md). Related: https://github.com/koan-browser/koan/pull/409, [koan-cli](../features/koan-cli.md).
