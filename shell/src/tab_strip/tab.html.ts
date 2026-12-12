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
  ${this.capturing_() ? html`
  <span id="capture" role="img" title="${this.captureLabel_()}"
      aria-label="${this.captureLabel_()}">
    ${this.camera_() ? html`
    <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M17 10.5V7a1 1 0 0 0-1-1H4a1 1 0 0 0-1 1v10a1 1 0 0 0 1 1h12a1 1 0 0 0 1-1v-3.5l4 4v-11l-4 4Z"></path></svg>` : nothing}
    ${this.mic_() ? html`
    <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M12 14a3 3 0 0 0 3-3V5a3 3 0 0 0-6 0v6a3 3 0 0 0 3 3Zm5.3-3c0 3-2.54 5.1-5.3 5.1S6.7 14 6.7 11H5c0 3.41 2.72 6.23 6 6.72V21h2v-3.28c3.28-.48 6-3.3 6-6.72h-1.7Z"></path></svg>` : nothing}
    ${this.screen_() ? html`
    <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M21 3H3a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h18a2 2 0 0 0 2-2V5a2 2 0 0 0-2-2Zm0 16H3V5h18v14ZM10 12H8l4-4 4 4h-2v4h-4v-4Z"></path></svg>` : nothing}
  </span>` : nothing}
  ${this.audible_() ? html`
  <button class="mute" tabindex="-1" title="${this.muteLabel_()}"
      aria-label="${this.muteLabel_()}" aria-pressed="${this.muted_()}"
      @click="${this.onMuteClick_}">
    ${this.muted_() ? html`
    <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M16.5 12A4.5 4.5 0 0 0 14 7.97v2.21l2.45 2.45c.03-.2.05-.41.05-.63Zm2.5 0c0 .94-.2 1.82-.54 2.64l1.51 1.51A8.8 8.8 0 0 0 21 12c0-4.28-2.99-7.86-7-8.77v2.06c2.89.86 5 3.54 5 6.71ZM4.27 3 3 4.27 7.73 9H3v6h4l5 5v-6.73l4.25 4.25c-.67.52-1.42.93-2.25 1.18v2.06a8.99 8.99 0 0 0 3.69-1.81L19.73 21 21 19.73l-9-9L4.27 3ZM12 4 9.91 6.09 12 8.18V4Z"></path></svg>` : html`
    <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M3 9v6h4l5 5V4L7 9H3Zm13.5 3A4.5 4.5 0 0 0 14 7.97v8.05c1.48-.73 2.5-2.25 2.5-4.02ZM14 3.23v2.06c2.89.86 5 3.54 5 6.71s-2.11 5.85-5 6.71v2.06c4.01-.91 7-4.49 7-8.77s-2.99-7.86-7-8.77Z"></path></svg>`}
  </button>` : nothing}
  <button class="close" tabindex="-1"
      title="${this.pinned ? 'Unload tab (stays pinned)' : 'Close tab'}"
      aria-label="${this.pinned ? 'Unload tab (stays pinned)' : 'Close tab'}"
      @click="${this.onCloseClick}">
    ${this.pinned ? html`
    <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M5.75 12.75c-.21 0-.39-.07-.535-.215A.713.713 0 0 1 5 12c0-.211.07-.39.215-.535a.73.73 0 0 1 .535-.215h12.5c.21 0 .39.07.535.215.145.14.215.32.215.535 0 .211-.07.39-.215.535a.73.73 0 0 1-.535.215Z"></path></svg>` : html`
    <svg viewBox="0 0 24 24" aria-hidden="true"><path d="m12 13.273-4.102 4.102a.816.816 0 0 1-.625.262.91.91 0 0 1-.625-.285.879.879 0 0 1 0-1.278L10.727 12 6.625 7.898a.83.83 0 0 1-.262-.636.914.914 0 0 1 .285-.637.879.879 0 0 1 1.278 0L12 10.727l4.102-4.102a.87.87 0 0 1 .636-.273.87.87 0 0 1 .637.273.87.87 0 0 1 .273.637.87.87 0 0 1-.273.636L13.273 12l4.102 4.102c.184.183.273.39.273.625 0 .23-.09.441-.273.625a.87.87 0 0 1-.637.273.87.87 0 0 1-.636-.273Z"></path></svg>`}
  </button>
  ${this.tile && this.away ? html`
  <span id="awayDot" aria-hidden="true"></span>` : nothing}
</div>
<!--_html_template_end_-->`;
}
