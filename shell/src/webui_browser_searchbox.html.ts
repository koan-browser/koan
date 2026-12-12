// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {WebuiBrowserSearchboxElement} from './webui_browser_searchbox.js';

export function getHtml(this: WebuiBrowserSearchboxElement) {
  return html`
<div id="inputWrapper" ?unbounded="${this.unboundedSupported_}"
    @focusout="${this.onInputWrapperFocusout_}"
    @keydown="${this.onInputWrapperKeydown_}"
    @keyup="${this.onInputWrapperKeyup_}"
    @beforetoggle="${this.onInputWrapperBeforetoggle_}"
    @toggle="${this.onInputWrapperToggle_}">
  <cr-searchbox-input id="input"
      exportparts="searchbox-input, icon: searchbox-icon"
      ?dropdown-is-visible="${this.dropdownIsVisible}"
      ?multi-line-enabled="${this.multiLineEnabled}"
      placeholder-text="${this.computePlaceholderText_()}"
      searchbox-aria-description="${this.searchboxAriaDescription}"
      searchbox-icon="${this.searchboxIcon_}"
      .selectedMatch="${this.selectedMatch}"
      .inputKeywordModel="${this.chipKeywordModel_()}"
      ?input-has-matches="${this.hasMatches()}"
      @focusin="${this.onInputFocusin_}"
      @mousedown="${this.onInputMousedown_}" @mouseup="${this.onInputMouseup_}"
      @searchbox-input-text-updated="${this.onSearchboxInputTextUpdated_}"
      @input-focus-changed="${this.onInputFocusChanged}">
    ${this.shouldShowVoiceLens_(this.searchboxVoiceSearchEnabled_) ? html`
      <div slot="action-buttons" class="searchbox-icon-button-container voice">
        <button id="voiceSearchButton" class="searchbox-icon-button"
            @click="${this.onVoiceSearchClick_}"
            title="${this.i18n('voiceSearchButtonLabel')}">
        </button>
      </div>
    ` : ''}
    ${this.shouldShowVoiceLens_(this.searchboxLensSearchEnabled_) ? html`
      <div slot="action-buttons" class="searchbox-icon-button-container lens">
        <button id="lensSearchButton" class="searchbox-icon-button"
            @click="${this.onLensSearchClick_}"
            title="${this.i18n('lensSearchButtonLabel')}">
        </button>
      </div>
    ` : ''}
  </cr-searchbox-input>
  <div id="learnedCommands" class="commands" role="listbox"
      aria-label="Commands" ?hidden="${!this.commandsAbove_}">
    ${this.commands_.slice(0, this.commandsAbove_).map((scored, index) => html`
      <div class="command" role="option" data-index="${index}"
          aria-selected="${index === this.commandIndex_}"
          ?selected="${index === this.commandIndex_}"
          @mousedown="${this.onCommandMousedown_}"
          @click="${this.onCommandClick_}">
        <cr-icon class="command-icon" icon="${scored.command.icon}"></cr-icon>
        <span class="command-label">${
          [...scored.command.label].map((ch, i) => html`${
              scored.matched.includes(i) ? html`<b>${ch}</b>` : html`${ch}`}`)}</span>
        <span class="command-shortcut">${this.commandShortcut_(scored)}</span>
      </div>
    `)}
  </div>
  <div class="dropdownContainer">
    <koan-searchbox-dropdown id="matches" part="searchbox-dropdown"
        exportparts="dropdown-content" role="listbox" .result="${this.result}"
        .selection="${this.selection}"
        @selection-changed="${this.onSelectionChanged}"
        selected-match-index="${this.selectedMatchIndex}"
        @selected-match-index-changed="${this.onSelectedMatchIndexChanged}"
        @match-focusin="${this.onMatchFocusin}"
        @match-click="${this.onMatchClick}"
        ?hidden="${!this.dropdownIsVisible}">
    </koan-searchbox-dropdown>
  </div>
  <div id="commands" class="commands" role="listbox" aria-label="Commands"
      ?hidden="${this.commands_.length === this.commandsAbove_}">
    ${this.commands_.slice(this.commandsAbove_).map((scored, index) => html`
      <div class="command" role="option"
          data-index="${index + this.commandsAbove_}"
          aria-selected="${index + this.commandsAbove_ === this.commandIndex_}"
          ?selected="${index + this.commandsAbove_ === this.commandIndex_}"
          @mousedown="${this.onCommandMousedown_}"
          @click="${this.onCommandClick_}">
        <cr-icon class="command-icon" icon="${scored.command.icon}"></cr-icon>
        <span class="command-label">${
          [...scored.command.label].map((ch, i) => html`${
              scored.matched.includes(i) ? html`<b>${ch}</b>` : html`${ch}`}`)}</span>
        <span class="command-shortcut">${this.commandShortcut_(scored)}</span>
      </div>
    `)}
  </div>
</div>`;
}
