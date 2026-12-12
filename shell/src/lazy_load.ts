// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// What the shell loads only when it is first needed (shell/AGENTS.md, "Small
// to load"): app.ts import()s this file. Chromium's WebUI lint rule
// (web-component-missing-deps) looks for lazily loaded elements here.

import './remote/connect_dialog.js';
import './remote/ssh_prompt_dialog.js';
