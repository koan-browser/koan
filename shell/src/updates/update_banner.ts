// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// The update banner above the sidebar's footer (.agents/notes/features/
// updates.md): what the core's 6-hour updater is doing, never more. The core
// owns every state and pushes it ("koan-update"); each button is one command
// back ("koanUpdateAction", src/browser/koan_shell_events.cc). Nothing here
// polls or times anything, and "none" hides the banner whole (the app sets
// [hidden]: no DOM height, no idle cost). "Update & Restart" never restarts
// on its own: while an agent is active in a tab it asks first, inline, never
// a browser dialog.
// Note: .agents/notes/features/updates.md

import '//resources/cr_elements/cr_icon/cr_icon.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {getCss} from './update_banner.css.js';
import {getHtml} from './update_banner.html.js';

export type KoanUpdateKind =
    'none' | 'available' | 'downloading' | 'preparing' | 'ready' | 'updated';

export type KoanUpdateChannel = 'release' | 'nightly';

// What the shell asks the core to do. The core owns what each action means
// per platform (src/browser/koan_shell_events.cc).
export type KoanUpdateAction =
    'install' | 'restart' | 'restart-force' | 'dismiss' | 'open-notes' |
    'open-download' | 'check';

// The core's last word on the update, pushed as the "koan-update" event.
export interface KoanUpdateState {
  kind: KoanUpdateKind;
  channel: KoanUpdateChannel;
  version: string;
  notesUrl: string;
  downloadUrl: string;
  // The Flatpak command Koan copies on Download, when it can't install
  // itself; empty otherwise.
  flatpakCommand: string;
  // -1 while the size or stage is unknown.
  percent: number;
  canInstall: boolean;
  agentActive: boolean;
  error: string;
}

export const NO_UPDATE: KoanUpdateState = {
  kind: 'none',
  channel: 'release',
  version: '',
  notesUrl: '',
  downloadUrl: '',
  flatpakCommand: '',
  percent: -1,
  canInstall: false,
  agentActive: false,
  error: '',
};

export class KoanUpdateBannerElement extends CrLitElement {
  static get is() {
    return 'koan-update-banner';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      state: {type: Object},
      // "Update & Restart" while an agent is active: the inline confirmation
      // it opens. Shell state, like an open menu.
      confirmRestart_: {state: true, type: Boolean},
    };
  }

  accessor state: KoanUpdateState = NO_UPDATE;
  protected accessor confirmRestart_: boolean = false;
  // User clicked Restart and core stopped it because an agent attached in the
  // race window: open the inline confirmation immediately without a 2nd click.
  private pendingRestart_: boolean = false;

  override willUpdate(changed: PropertyValues<this>) {
    super.willUpdate(changed);
    if (!changed.has('state')) {
      return;
    }
    const before = changed.get('state');
    if (this.pendingRestart_ && this.state.kind === 'ready' &&
        this.state.agentActive) {
      this.pendingRestart_ = false;
      this.confirmRestart_ = true;
      return;
    }
    // A new state, or the agent state changing, ends any confirmation.
    if (before &&
        (before.kind !== this.state.kind ||
         before.agentActive !== this.state.agentActive)) {
      this.confirmRestart_ = false;
      this.pendingRestart_ = false;
    }
  }

  private send_(action: KoanUpdateAction) {
    // eslint-disable-next-line no-restricted-properties
    chrome.send('koanUpdateAction', [action]);
  }

  protected onDismissClick_(_: Event) {
    this.send_('dismiss');
  }

  protected onNotesClick_() {
    this.send_('open-notes');
  }

  // The primary button: what it is and does follows the state. While an
  // agent is active in a tab it never restarts at once: it asks, inline.
  protected onPrimaryClick_() {
    switch (this.state.kind) {
      case 'available':
        this.send_(this.state.canInstall ? 'install' : 'open-download');
        return;
      case 'ready':
        if (this.state.agentActive) {
          this.confirmRestart_ = true;
        } else {
          this.pendingRestart_ = true;
          this.send_('restart');
        }
        return;
      default:
        return;
    }
  }

  protected onRestartAnywayClick_() {
    this.confirmRestart_ = false;
    this.send_('restart-force');
  }

  protected onCancelRestartClick_() {
    this.confirmRestart_ = false;
  }

  protected titleOf_(): string {
    const nightly = this.state.channel === 'nightly';
    switch (this.state.kind) {
      case 'available':
        return nightly ? 'Nightly update available' : 'Update available';
      case 'downloading':
      case 'preparing':
        return nightly ? 'Updating to nightly' : 'Updating Koan';
      case 'ready':
        return nightly ? 'Nightly update ready' : 'Update ready';
      case 'updated':
        return nightly ? 'Updated to Koan Nightly' :
                         `Updated to Koan ${this.state.version}`;
      default:
        return '';
    }
  }

  protected metaOf_(): string {
    switch (this.state.kind) {
      case 'available':
      case 'ready':
        return `Koan ${this.state.version}`;
      case 'downloading':
        return this.state.percent >= 0 ?
            `${this.state.version} · ${this.state.percent}%` :
            `Preparing ${this.state.version}…`;
      case 'preparing':
        return `Preparing ${this.state.version}…`;
      case 'updated':
        return this.state.channel === 'nightly' ? this.state.version : '';
      default:
        return '';
    }
  }

  protected iconOf_(): string {
    switch (this.state.kind) {
      case 'downloading':
      case 'preparing':
      case 'ready':
        return 'koan:refresh';
      case 'updated':
        return 'koan:check';
      default:
        return 'webui-browser:info';
    }
  }

  protected primaryLabel_(): string {
    if (this.state.kind === 'available') {
      return this.state.canInstall ? 'Update & Restart' : 'Download';
    }
    return this.state.kind === 'ready' ? 'Update & Restart' : '';
  }

  // Koan can't install itself (Linux outside Flatpak): Download opens the
  // release page and copies the Flatpak command, when there is one.
  protected primaryTitle_(): string {
    return this.state.kind === 'available' && !this.state.canInstall &&
            this.state.flatpakCommand ?
        'Flatpak command copied on Download' :
        '';
  }

  // The ready state's button is the accent one: restarting is the point.
  protected primaryClass_(): string {
    return this.state.kind === 'ready' ? 'accent' : 'chip';
  }

  protected showProgress_(): boolean {
    return this.state.kind === 'downloading' ||
        this.state.kind === 'preparing';
  }

  protected showNotes_(): boolean {
    return !!this.state.notesUrl &&
        (this.state.kind === 'available' || this.state.kind === 'ready' ||
         this.state.kind === 'updated');
  }

  protected showActions_(): boolean {
    return !this.confirmRestart_ &&
        (!!this.primaryLabel_() || this.showNotes_());
  }

  protected barStyle_(): string {
    const clamped = Math.min(100, Math.max(0, this.state.percent));
    return `transform: scaleX(${clamped / 100})`;
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'koan-update-banner': KoanUpdateBannerElement;
  }
}

customElements.define(KoanUpdateBannerElement.is, KoanUpdateBannerElement);
