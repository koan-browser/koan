// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {TabElement} from './tab.js';

export function getHtml(this: TabElement) {
  return html`<!--_html_template_start_-->
<div class="tab" title="${this.tooltip_()}">
  <div id="faviconContainer">
    <div id="favicon"></div>
    <span id="agentDot" title="An agent is using this tab"
        ?hidden="${!this.agent}"></span>
    <button class="reset" title="Back to pinned page"
        aria-label="Back to pinned page" ?hidden="${!this.away}"
        @click="${this.onResetClick_}">
      <cr-icon icon="cr:arrow-back"></cr-icon>
    </button>
  </div>
  <span id="slash" aria-hidden="true">/</span>
  <span id="title">${this.title_()}</span>
  <cr-icon-button class="close"
      iron-icon="${this.pinned ? 'webui-browser:chrome-minimize' : 'cr:close'}"
      title="${this.pinned ? 'Unload tab (stays pinned)' : 'Close tab'}"
      @click="${this.onCloseClick}">
  </cr-icon-button>
  <div id="bottomCorners" ?hidden="${!this.tabData.isActive}">
    <div id="leftCorner" class="corner"></div>
    <div id="rightCorner" class="corner"></div>
  </div>
</div>
<!--_html_template_end_-->`;
}
