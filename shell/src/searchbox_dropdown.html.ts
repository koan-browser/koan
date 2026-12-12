// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// Upstream's searchbox_dropdown.html.ts, with Koan's rows in a keyed list
// (searchbox_dropdown.ts says why).

import {html, repeat} from '//resources/lit/v3_0/lit.rollup.js';

import type {KoanSearchboxDropdownElement} from './searchbox_dropdown.js';

export function getHtml(this: KoanSearchboxDropdownElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<div id="content" part="dropdown-content">
${this.sideTypes_().map(sideType => html`
  <div class="${this.sideTypeClass_(sideType)}">
    ${this.groupIdsForSideType_(sideType).map(groupId => html`
      ${this.hasHeaderForGroup_(groupId) ? html`
        <h3 class="header" data-id="${groupId}" tabindex="-1"
            id="hg_${groupId}"
            @mousedown="${this.onHeaderMousedown_}">
            <span class="text">${this.headerForGroup_(groupId)}</span>
        </h3>
      ` : ''}
      <div class="matches ${this.renderTypeClassForGroup_(groupId)}">
      ${repeat(this.matchesForGroup_(groupId), match => this.matchKey_(match),
          match => html`
        <koan-searchbox-match
            id="match-${this.matchIndex_(match)}"
            .selection="${this.selection}"
            .virtualFocusEnabled="${this.virtualFocusEnabled}"
            tabindex="${this.virtualFocusEnabled ? -1 : 0}"
            role="option"
            aria-describedby="${this.getAriaDescribedByForGroup_(groupId)}"
            .match="${match}" match-index="${this.matchIndex_(match)}"
            .resultSequenceId="${this.result!.sequenceId}"
            side-type="${sideType}"
            ?selected="${this.isSelected_(match)}"
            ?show-thumbnail="${this.showThumbnail}"
            ?duplicate-description="${this.hasDuplicateDescription_(match)}">
        </koan-searchbox-match>
      `)}
      </div>
    `)}
  </div>
`)}
</div>
<!--_html_template_end_-->`;
  // clang-format on
}
