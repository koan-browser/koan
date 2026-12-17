// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {TabGroupElement} from './tab_group.js';

export function getHtml(this: TabGroupElement) {
  return html`<!--_html_template_start_-->
<div class="row">
  <button id="header" type="button" @click="${this.onClick_}"
      tabindex="${this.focusable ? 0 : -1}"
      aria-expanded="${!this.groupData.isCollapsed}">
    <cr-icon id="chevron" icon="cr:chevron-right"></cr-icon>
    <span id="dot"></span>
    <span id="title">${this.groupData.title || 'Group'}</span>
    <span id="agentDot" title="An agent is using a tab here"
        ?hidden="${!this.agent}"></span>
    <span id="count">${this.tabCount}</span>
  </button>
  <button id="more" type="button" tabindex="-1" title="Edit group"
      aria-label="Edit group" aria-haspopup="dialog"
      @click="${this.onMoreClick_}"
      @mousedown="${this.onMoreMousedown_}">
    <cr-icon icon="cr:more-vert"></cr-icon>
  </button>
</div>
<!--_html_template_end_-->`;
}
