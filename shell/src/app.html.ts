// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {WebuiBrowserAppElement} from './app.js';

export function getHtml(this: WebuiBrowserAppElement) {
  return html`<!--_html_template_start_-->
<div id="rootContainer">
  <div id="hotZone" @mouseenter="${this.onHotZoneMouseenter_}"></div>
  <div id="sidebar" @mouseenter="${this.onSidebarMouseenter_}"
      @mouseleave="${this.onSidebarMouseleave_}">
    <div id="sidebarHeader"
        style="padding-left:${this.trafficLights_ ? this.tabStripInset_ : 0}px">
      <cr-icon-button id="compactButton" iron-icon="webui-browser:sidebar"
          title="Toggle sidebar" @click="${this.onToggleCompactClick_}">
      </cr-icon-button>
      <cr-icon-button id="backButton" iron-icon="cr:arrow-back" title="Back"
          ?disabled="${this.backButtonDisabled_}" @click="${this.onBackClick_}"
          @contextmenu="${this.onBackContextmenu_}">
      </cr-icon-button>
      <cr-icon-button id="forwardButton" iron-icon="cr:arrow-forward"
          title="Forward"
          ?disabled="${this.forwardButtonDisabled_}"
          @click="${this.onForwardClick_}"
          @contextmenu="${this.onForwardContextmenu_}">
      </cr-icon-button>
      <cr-icon-button class="${this.reloadOrStopIcon_}"
          title="${this.reloadOrStopTooltip_()}"
          @click="${this.onReloadOrStopClick_}">
      </cr-icon-button>
      <div class="spacer"></div>
<if expr="not is_macosx">
      <div class="captionButtonsDiv">
        <cr-button id="minimizeButton" type="button" class="caption-button"
            title="Minimize"
            aria-label="Minimize" @click="${this.onMinimizeClick_}">
          <cr-icon icon="webui-browser:chrome-minimize"></cr-icon>
        </cr-button>
        <cr-button id="maximizeButton" type="button" class="caption-button"
            title="${this.maximized_ ? 'Restore' : 'Maximize'}"
            aria-label="${this.maximized_ ? 'Restore' : 'Maximize'}"
            @click="${this.onMaximizeClick_}">
          <cr-icon icon="webui-browser:${
      this.maximized_ ? 'chrome-restore' : 'chrome-maximize'}"></cr-icon>
        </cr-button>
        <cr-button id="closeButton" type="button" class="caption-button"
            title="Close"
            aria-label="Close" @click="${this.onCloseClick_}">
          <cr-icon icon="webui-browser:close"></cr-icon>
        </cr-button>
      </div>
</if>
    </div>
    <div id="addressSlot">
    <div id="addressBox" @focusout="${this.onAddressFocusout_}"
        @keydown="${this.onAddressKeydown_}">
      <webui-browser-searchbox id="address"
          @url-reverted="${this.onUrlReverted_}"></webui-browser-searchbox>
      <cr-button id="locationIconButton" type="button" title="Site information"
          aria-label="Site information"
          ?hidden="${!this.showLocationIconButton_}"
          @click="${this.onLocationIconClick_}">
        <cr-icon id="locationIcon" icon="webui-browser:${this.locationIcon_}">
        </cr-icon>
      </cr-button>
      <button id="zoomChip" type="button"
          title="Zoom ${this.zoomPercent_}%. Reset to default"
          aria-label="Zoom ${this.zoomPercent_}%. Reset to default"
          ?hidden="${this.zoomChipHidden_}" @click="${this.onZoomChipClick_}">
        ${this.zoomPercent_}%
      </button>
      <button id="starButton" type="button"
          title="${this.starred_ ? 'Edit bookmark' : 'Bookmark this page'}"
          aria-label="${this.starred_ ? 'Edit bookmark' : 'Bookmark this page'}"
          aria-pressed="${this.starred_}"
          ?hidden="${!this.showLocationIconButton_}"
          @click="${this.onStarClick_}">
        <cr-icon icon="${this.starred_ ? 'cr:star-filled' : 'koan:star-outline'}">
        </cr-icon>
      </button>
    </div>
    </div>
    <div id="sidebarViews">
      <div class="tabstripDiv" @mousedown="${this.onTabDragMousedown_}"
          ?inert="${this.bookmarksShown_}">
        <webui-browser-tab-strip id="tabstrip"
            ?inactive-frame="${this.inactive_}" @tab-added="${this.onTabAdded_}"
            @tab-closed="${this.onTabClosed_}"
            @tab-updated="${this.onTabUpdated_}"
            @splits-changed="${this.onSplitsChanged_}">
        </webui-browser-tab-strip>
      </div>
      ${this.bookmarksCreated_ ? html`
        <koan-bookmarks-panel id="bookmarksPanel"
            ?inert="${!this.bookmarksShown_}"
            @close="${this.onBookmarksPanelClose_}">
        </koan-bookmarks-panel>
      ` : html``}
    </div>
    <div id="sidebarFooter">
      <webui-browser-extensions-bar id="extensionsBar">
      </webui-browser-extensions-bar>
      <div class="spacer"></div>
      <koan-downloads-button id="downloadsButton"
          .downloads="${this.downloads_}">
      </koan-downloads-button>
      <cr-icon-button id="bookmarksButton"
          iron-icon="webui-browser:bookmark-filled" title="Bookmarks"
          aria-pressed="${this.bookmarksShown_}"
          @click="${this.onBookmarksClick_}">
      </cr-icon-button>
      ${this.remote_.remote ? html`
        <koan-remote-dot id="remoteDot" .state="${this.remote_}">
        </koan-remote-dot>
      ` : html``}
      ${this.incognito_ ? html`
        <button id="avatarButton" class="incognito-chip" type="button"
            title="Incognito" @click="${this.onAvatarClick_}">
          <cr-icon icon="koan:incognito"></cr-icon>
          <span>Incognito</span>
        </button>
      ` : html`
        <cr-icon-button id="avatarButton" iron-icon="cr:person-filled"
            title="Profile" aria-haspopup="menu"
            @pointerdown="${this.onAvatarPointerdown_}"
            @click="${this.onAvatarClick_}">
        </cr-icon-button>
        <div id="profileMenu" class="footerMenu" popover="auto" role="menu"
            aria-label="Profile" @toggle="${this.onProfileMenuToggle_}"
            @keydown="${this.onProfileMenuKeydown_}">
          <button class="menuItem" type="button" role="menuitem"
              @click="${this.onProfilesClick_}">Profiles…</button>
          <button class="menuItem" type="button" role="menuitem"
              @click="${this.onConnectSshClick_}">
            ${this.remote_.remote ? 'Connect to another host…' :
                                    'Connect over SSH…'}
          </button>
        </div>
      `}
      <cr-icon-button id="appMenuButton" iron-icon="cr:more-vert"
          title="$i18n{appMenuTooltip}" @click="${this.onAppMenuClick_}">
      </cr-icon-button>
    </div>
  </div>
  <div id="main">
    <content-region id="contentRegion"
        ?showing-side-panel="${this.showingSidePanel_}"
        @koan-pane-focus="${this.onKoanPaneFocus_}"
        @koan-page-attach="${this.onKoanPageAttach_}">
    </content-region>
    <side-panel id="sidePanel" @side-panel-closed="${this.onSidePanelClosed_}">
    </side-panel>
    <div id="toast" role="status" ?shown="${this.toastShown_}">
      <cr-icon icon="koan:check"></cr-icon>
      <span aria-hidden="true">${this.toastText_}</span>
      <span class="announce">${this.toastShown_ ? this.toastText_ : ''}</span>
    </div>
  </div>
</div>

<koan-bookmark-editor id="bookmarkEditor"
    @editor-closed="${this.onBookmarkEditorClosed_}">
</koan-bookmark-editor>
${this.remote_.remote ? html`
  <div id="remoteEdge" aria-hidden="true"></div>
` : html``}
${this.connectCreated_ ? html`
  <koan-ssh-connect-dialog></koan-ssh-connect-dialog>
` : html``}
${this.promptsCreated_ ? html`
  <koan-ssh-prompt-dialog .prompts="${this.sshPrompts_}"
      @ssh-prompt-closed="${this.onSshPromptClosed_}"
      @ssh-backdrop-pointer="${this.onSshBackdropPointer_}">
  </koan-ssh-prompt-dialog>
` : html``}
<!--_html_template_end_-->`;
}
