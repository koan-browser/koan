// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {WebuiBrowserAppElement} from './app.js';

export function getHtml(this: WebuiBrowserAppElement) {
  return html`<!--_html_template_start_-->
<div id="rootContainer">
  <div id="hotZone" @mouseenter="${this.onHotZoneMouseenter_}"
      @mouseleave="${this.onHotZoneMouseleave_}"></div>
  <div id="sidebar"
      style="--koan-tl-inset: ${this.trafficLights_ ? this.tabStripInset_ : 0}px"
      @contextmenu="${this.onSidebarContextmenu_}"
      @mouseenter="${this.onSidebarMouseenter_}"
      @mouseleave="${this.onSidebarMouseleave_}">
    <div id="sidebarHeader" @mousedown="${this.onToolbarMousedown_}">
      <cr-icon-button id="compactButton"
          iron-icon="${
              this.sidebarRight_ ? 'webui-browser:sidebar-right' :
                                   'webui-browser:sidebar'}"
          aria-label="${this.compact_ ? 'Show sidebar' : 'Hide sidebar'}"
          @click="${this.onToggleCompactClick_}">
      </cr-icon-button>
      <div class="spacer" id="navSpacer"></div>
      <div id="navButtons">
        <cr-icon-button id="backButton" iron-icon="cr:arrow-back"
            aria-label="Back"
            ?disabled="${this.backButtonDisabled_}" @click="${this.onBackClick_}"
            @contextmenu="${this.onBackContextmenu_}">
        </cr-icon-button>
        <cr-icon-button id="forwardButton" iron-icon="cr:arrow-forward"
            aria-label="Forward"
            ?disabled="${this.forwardButtonDisabled_}"
            @click="${this.onForwardClick_}"
            @contextmenu="${this.onForwardContextmenu_}">
        </cr-icon-button>
        <cr-icon-button class="${this.reloadOrStopIcon_}"
            aria-label="${this.reloadOrStopTooltip_()}"
            @click="${this.onReloadOrStopClick_}">
        </cr-icon-button>
      </div>
<if expr="not is_macosx">
      <div class="spacer" id="captionSpacer"></div>
      <div class="captionButtonsDiv">
        <cr-button id="minimizeButton" type="button" class="caption-button"
            aria-label="Minimize" @click="${this.onMinimizeClick_}">
          <cr-icon icon="webui-browser:chrome-minimize"></cr-icon>
        </cr-button>
        <cr-button id="maximizeButton" type="button" class="caption-button"
            aria-label="${this.maximized_ ? 'Restore' : 'Maximize'}"
            @click="${this.onMaximizeClick_}">
          <cr-icon icon="webui-browser:${
      this.maximized_ ? 'chrome-restore' : 'chrome-maximize'}"></cr-icon>
        </cr-button>
        <cr-button id="closeButton" type="button" class="caption-button"
            aria-label="Close" @click="${this.onCloseClick_}">
          <cr-icon icon="webui-browser:close"></cr-icon>
        </cr-button>
      </div>
</if>
    </div>
    <div id="addressSlot" @pointerdown="${this.onAddressSlotPointerdown_}">
    <div id="addressBox" @focusin="${this.onAddressFocusin_}"
        @focusout="${this.onAddressFocusout_}"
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
            ?compact="${this.compact_}"
            ?inactive-frame="${this.inactive_}" @tab-added="${this.onTabAdded_}"
            @tab-closed="${this.onTabClosed_}"
            @tab-updated="${this.onTabUpdated_}"
            @splits-changed="${this.onSplitsChanged_}"
            @koan-popover-closed="${this.onKoanPopoverClosed_}"
            @koan-drag-ended="${this.onKoanDragEnded_}">
        </webui-browser-tab-strip>
      </div>
      ${this.bookmarksCreated_ ? html`
        <koan-bookmarks-panel id="bookmarksPanel"
            ?inert="${!this.bookmarksShown_}"
            @focusout="${this.onBookmarksFocusout_}"
            @koan-popover-closed="${this.onKoanPopoverClosed_}"
            @close="${this.onBookmarksPanelClose_}">
        </koan-bookmarks-panel>
      ` : html``}
    </div>
    <koan-update-banner .state="${this.update_}"
        ?hidden="${this.update_.kind === 'none'}">
    </koan-update-banner>
    <div id="sidebarFooter" @mousedown="${this.onToolbarMousedown_}">
      <webui-browser-extensions-bar id="extensionsBar">
      </webui-browser-extensions-bar>
      <div class="spacer"></div>
      <koan-downloads-button id="downloadsButton"
          .downloads="${this.downloads_}"
          .pulse="${this.downloadPulse_}"
          @koan-downloads-open-changed="${this.onKoanDownloadsOpenChanged_}"
          @koan-popover-closed="${this.onKoanPopoverClosed_}">
      </koan-downloads-button>
      <cr-icon-button id="bookmarksButton"
          iron-icon="webui-browser:bookmark-filled" aria-label="Bookmarks"
          aria-pressed="${this.bookmarksShown_}"
          @click="${this.onBookmarksClick_}">
      </cr-icon-button>
      ${this.remote_.remote ? html`
        <koan-remote-dot id="remoteDot" .state="${this.remote_}"
            @koan-popover-closed="${this.onKoanPopoverClosed_}">
        </koan-remote-dot>
      ` : html``}
      ${this.incognito_ ? html`
        <button id="avatarButton" class="incognito-chip" type="button"
            aria-label="Incognito" @click="${this.onAvatarClick_}">
          <cr-icon icon="koan:incognito"></cr-icon>
          <span>Incognito</span>
        </button>
      ` : html`
        <cr-icon-button id="avatarButton" iron-icon="cr:person-filled"
            aria-label="Profile" aria-haspopup="menu"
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
          aria-label="$i18n{appMenuTooltip}" @click="${this.onAppMenuClick_}">
      </cr-icon-button>
    </div>
    <div id="sidebarResizer" role="separator" tabindex="0"
        aria-orientation="vertical" aria-label="Resize sidebar"
        aria-valuemin="212" aria-valuemax="480"
        aria-valuenow="${this.sidebarWidth_ || 248}"
        @pointerdown="${this.onSidebarResizerPointerdown_}"
        @pointermove="${this.onSidebarResizerPointermove_}"
        @pointerup="${this.onSidebarResizerPointerup_}"
        @pointercancel="${this.onSidebarResizerPointercancel_}"
        @dblclick="${this.onSidebarResizerDblclick_}"
        @keydown="${this.onSidebarResizerKeydown_}">
      <div class="grip"></div>
    </div>
  </div>
  <div id="main">
    <div
        id="topHotZone"
        @mouseenter="${this.onTopHotZoneMouseenter_}"
        @mouseleave="${this.onTopHotZoneMouseleave_}"></div>
    <div
        id="topLightsBar"
        @mouseenter="${this.onTopLightsBarMouseenter_}"
        @mouseleave="${this.onTopLightsBarMouseleave_}"></div>
    <content-region id="contentRegion"
        @koan-pane-focus="${this.onKoanPaneFocus_}"
        @koan-page-attach="${this.onKoanPageAttach_}">
    </content-region>
    <side-panel id="sidePanel"></side-panel>
    <div id="toast" role="status" ?shown="${this.toastShown_}">
      <cr-icon icon="koan:check"></cr-icon>
      <span aria-hidden="true">${this.toastText_}</span>
      <span class="announce">${this.toastShown_ ? this.toastText_ : ''}</span>
    </div>
  </div>
  <koan-download-indicator id="downloadIndicator"
      .state="${this.downloadIndicator_}"
      ?floating="${this.compact_ && !this.peek_}"
      @mouseenter="${this.onDownloadIndicatorMouseenter_}"
      @mouseleave="${this.onDownloadIndicatorMouseleave_}"
      @koan-download-dismiss="${this.onKoanDownloadDismiss_}"
      @koan-download-open-list="${this.onKoanDownloadOpenList_}"
      @koan-download-action="${this.onKoanDownloadAction_}"
      @koan-download-review="${this.onKoanDownloadReview_}">
  </koan-download-indicator>
</div>

<koan-bookmark-editor id="bookmarkEditor"
    @editor-closed="${this.onBookmarkEditorClosed_}">
</koan-bookmark-editor>
<div id="sidebarMenu" class="sidebarMenu" popover="auto" role="menu"
    aria-label="Sidebar" @toggle="${this.onSidebarMenuToggle_}"
    @keydown="${this.onSidebarMenuKeydown_}">
  ${this.sidebarMenuItems_().map(item => html`${
      item.type === 'separator' ? html`<hr>` : html`
    <button class="menuItem" type="button" role="menuitem"
        data-action="${item.id}" ?disabled="${item.disabled}"
        @click="${this.onSidebarMenuItemClick_}">
      <span>${item.label}</span>
      ${item.shortcut ? html`<span class="menuShortcut">${item.shortcut}</span>` :
                        nothing}
    </button>`}`)}
</div>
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
