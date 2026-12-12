// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// Upstream's searchbox_match.html.ts, with the text as Lit bindings instead of
// innerHTML (searchbox_match.ts says why).

import {resolveSchemeRelativeUrl} from '//resources/js/icon.js';
import {html} from '//resources/lit/v3_0/lit.rollup.js';
import {KeywordType} from '//resources/mojo/components/omnibox/browser/searchbox.mojom-webui.js';

import type {KoanSearchboxMatchElement} from './searchbox_match.js';

export function getHtml(this: KoanSearchboxMatchElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<div class="container">
  <div class="aria-hidden-container" aria-hidden="true">
    <div id="focusIndicator" class="${this.getFocusIndicatorCssClass_()}"></div>
    <div id="iconWrap">
      ${this.hasImage && !this.entityImageLoaded_ ? html`
        <span id="entityFallbackIcon" aria-hidden="true"></span>` : ''}
      <cr-searchbox-icon id="icon" .match="${this.match}"></cr-searchbox-icon>
    </div>
    <div id="text-container">
      <span id="tail-suggest-prefix" ?hidden="${!this.tailSuggestPrefix_}">
        <span id="prefix">${this.tailSuggestPrefix_}</span>
        <span id="ellipsis">...&nbsp;</span>
      </span>
      <span id="ellipsis" ?hidden="${!this.showEllipsis}">...&nbsp;</span>
      <span id="suggestion">
        <span id="primaryText">${this.primaryText_.map(run => html`<span
            class="${run.classes}">${run.text}</span>`)}</span>
        <span id="separator"
            class="suggest-hint-text">${this.separatorText_}</span>
        <span id="secondaryText"
            ?has-icon="${!!this.match.descriptionIconPath}"
            style="--description-icon: url(${
                resolveSchemeRelativeUrl(this.match.descriptionIconPath)})"
            >${this.secondaryText_.map(run => html`<span
            class="${run.classes}">${run.text}</span>`)}</span>
      </span>
    </div>
  </div>

  ${this.match.keywordModel?.type === KeywordType.kChip ? html`
    <div id="actions-focus-border">
      <cr-searchbox-action id="keyword"
          class="${this.getKeywordCssClass_()}"
          hint="${this.match.keywordModel.chipHint}"
          icon-path="//resources/images/icon_search.svg"
          aria-label="${this.match.keywordModel.chipA11y}"
          @execute-action="${this.onKeywordExecuteAction_}"
          tabindex="${this.virtualFocusEnabled ? -1 : 1}">
      </cr-searchbox-action>
    </div>
  ` : ''}
  <div id="actions-container" class="actions container">
    ${this.match.actions.map((item, index) => html`
      <div id="actions-focus-border">
        <cr-searchbox-action id="action"
            class="${this.getActionCssClass_(index)}"
            hint="${item.hint}"
            suggestion-contents="${item.suggestionContents}"
            icon-path="${item.iconPath}"
            aria-label="${item.a11yLabel}"
            action-index="${index}"
            @execute-action="${this.onExecuteAction_}"
            tabindex="${this.virtualFocusEnabled ? -1 : 2}">
        </cr-searchbox-action>
      </div>
    `)}
  </div>
  <cr-icon-button id="remove"
      class="action-icon icon-clear ${this.getRemoveCssClass_()}"
      tabindex="${this.virtualFocusEnabled ? -1 : 3}"
      aria-label="${this.removeButtonAriaLabel_}"
      title="${this.removeButtonTitle_}"
      ?hidden="${!this.match.supportsDeletion}"
      @click="${this.onRemoveButtonClick_}"
      @mousedown="${this.onRemoveButtonMousedown_}">
  </cr-icon-button>
  ${this.getActionIconClass_() ? html`
    <div id="actionIcon" class="${this.getActionIconClass_()}"
        aria-hidden="true"></div>
  ` : ''}
</div>
<!--_html_template_end_-->`;
  // clang-format on
}
