// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {TabElement} from './tab.js';

// A row is built every time it scrolls into view, so it is plain elements:
// native buttons with inline icons (cr:close, webui-browser:chrome-minimize,
// cr:arrow-back), not cr-icon-button and cr-icon, which are elements with
// shadow roots of their own and cost a few times the row itself.
export function getHtml(this: TabElement) {
  return html`<!--_html_template_start_-->
<div class="tab" title="${this.tooltip_()}">
  <div id="chip"></div>
  <div id="faviconContainer">
    <div id="favicon"></div>
    <span id="agentDot" title="An agent is using this tab"
        ?hidden="${!this.agent}"></span>
    ${this.away ? html`
    <button class="reset" tabindex="-1" title="Back to pinned page"
        aria-label="Back to pinned page" @click="${this.onResetClick_}">
      <svg viewBox="0 0 24 24" aria-hidden="true"><path d="m8.25 12.898 4.406 4.407c.18.18.27.39.27.633a.913.913 0 0 1-.278.648.893.893 0 0 1-.636.266.855.855 0 0 1-.633-.274l-5.945-5.95a.894.894 0 0 1-.196-.292.891.891 0 0 1-.062-.34c0-.121.02-.234.062-.34.04-.105.102-.199.188-.281l5.949-5.95a.883.883 0 0 1 .64-.277c.247 0 .458.094.633.278a.847.847 0 0 1 .278.633c0 .246-.09.457-.274.636L8.25 11.102H18.3a.872.872 0 0 1 .898.895.878.878 0 0 1-.257.64.86.86 0 0 1-.64.261Z"></path></svg>
    </button>` : nothing}
  </div>
  <span id="slash" aria-hidden="true">/</span>
  <span id="title">${this.title_()}</span>
  <button class="close" tabindex="-1"
      title="${this.pinned ? 'Unload tab (stays pinned)' : 'Close tab'}"
      aria-label="${this.pinned ? 'Unload tab (stays pinned)' : 'Close tab'}"
      @click="${this.onCloseClick}">
    ${this.pinned ? html`
    <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M5.75 12.75c-.21 0-.39-.07-.535-.215A.713.713 0 0 1 5 12c0-.211.07-.39.215-.535a.73.73 0 0 1 .535-.215h12.5c.21 0 .39.07.535.215.145.14.215.32.215.535 0 .211-.07.39-.215.535a.73.73 0 0 1-.535.215Z"></path></svg>` : html`
    <svg viewBox="0 0 24 24" aria-hidden="true"><path d="m12 13.273-4.102 4.102a.816.816 0 0 1-.625.262.91.91 0 0 1-.625-.285.879.879 0 0 1 0-1.278L10.727 12 6.625 7.898a.83.83 0 0 1-.262-.636.914.914 0 0 1 .285-.637.879.879 0 0 1 1.278 0L12 10.727l4.102-4.102a.87.87 0 0 1 .636-.273.87.87 0 0 1 .637.273.87.87 0 0 1 .273.637.87.87 0 0 1-.273.636L13.273 12l4.102 4.102c.184.183.273.39.273.625 0 .23-.09.441-.273.625a.87.87 0 0 1-.637.273.87.87 0 0 1-.636-.273Z"></path></svg>`}
  </button>
</div>
<!--_html_template_end_-->`;
}
