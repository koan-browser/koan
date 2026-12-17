// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// The downloads button at the foot of the sidebar and the list it opens, in
// place of Chrome's toolbar download bubble (a Views bubble the Webium window
// has no toolbar for). The core sends the bubble's own model
// ("koan-downloads", src/browser/koan_downloads.h): which downloads (the last
// 24 hours), their status and the actions each row offers. The button shows
// only while there is something to show, rings with progress while anything
// downloads, and never opens the list by itself. Everything older, and every
// warning that needs a decision, is Chrome's chrome://downloads.
// Note: .agents/notes/features/library.md

import '//resources/cr_elements/cr_icon/cr_icon.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {placePopover, readDurationMs} from '../popover_place.js';

import {NO_DOWNLOAD_PULSE, NO_DOWNLOADS} from './download_activity.js';
import type {DownloadAction, DownloadPulse, DownloadPulseKind, DownloadRow, Downloads} from './download_activity.js';
import {getCss} from './downloads_button.css.js';
import {getHtml} from './downloads_button.html.js';

const ICONS: {[command: string]: string} = {
  cancel: 'cr:close',
  open: 'cr:open-in-new',
  pause: 'koan:pause',
  resume: 'koan:play',
  show: 'webui-browser:folder',
};

export class DownloadsButtonElement extends CrLitElement {
  static get is() {
    return 'koan-downloads-button';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      downloads: {type: Object},
      pulse: {type: Object},
      open_: {state: true, type: Boolean},
      // Reflected for the CSS: the button's look follows the downloads.
      shown: {type: Boolean, reflect: true},
      active: {type: Boolean, reflect: true},
      done: {type: Boolean, reflect: true},
      uncertain: {type: Boolean, reflect: true},
      warning: {type: Boolean, reflect: true},
    };
  }

  accessor downloads: Downloads = NO_DOWNLOADS;
  accessor pulse: DownloadPulse = NO_DOWNLOAD_PULSE;
  protected accessor open_: boolean = false;
  accessor shown: boolean = false;
  accessor active: boolean = false;
  accessor done: boolean = false;
  accessor uncertain: boolean = false;
  accessor warning: boolean = false;

  // Commands sent and not yet confirmed: the row shows the result meanwhile
  // (a cancelled row stops its bar at once) and the core's next list
  // confirms it. Shell state, lost with the shell.
  private pending_ = new Map<string, string>();
  // The list was open when the press on the button began.
  private wasOpen_: boolean = false;
  // Whether the button was activated by pointer (so we don't force a focus
  // ring onto the first row or back onto the button on mouse click).
  private pointerClick_: boolean = false;
  // Set when a pointer press is closing the card so light-dismiss doesn't
  // push focus back onto #button while keyboard Escape still restores focus.
  private pointerClosing_: boolean = false;
  // Captured in `beforetoggle` (while focus is still inside #card) so `toggle`
  // can restore focus to #button on keyboard Escape dismissal.
  private hadFocusOnClose_: boolean = false;
  private lastPulseSeq_: number = 0;
  private doneTimer_: number = 0;
  private glyphAnim_: Animation|null = null;
  private haloAnim_: Animation|null = null;

  override disconnectedCallback() {
    super.disconnectedCallback();
    this.clearDone_();
    this.glyphAnim_?.cancel();
    this.glyphAnim_ = null;
    this.haloAnim_?.cancel();
    this.haloAnim_ = null;
  }

  override willUpdate(changed: PropertyValues<this>) {
    super.willUpdate(changed);
    if (changed.has('downloads')) {
      const now = this.downloads;
      this.pending_.clear();
      this.shown = now.items.length > 0;
      this.active = now.count > 0;
      this.uncertain = now.count > 0 && !now.certain;
      this.warning = now.warning;
      if (this.active) {
        this.clearDone_();
      }
      if (!this.shown && this.open_) {
        this.close_();
      }
    }
    if (changed.has('pulse') && this.pulse &&
        this.pulse.seq !== this.lastPulseSeq_) {
      this.lastPulseSeq_ = this.pulse.seq;
      const kind = this.pulse.kind;
      if (kind !== 'none') {
        if (kind === 'completed' && !this.active) {
          this.showDone_();
        } else if (kind === 'started') {
          this.clearDone_();
        }
        this.playPulse_(kind);
      }
    }
  }

  // The ring's stroke-dashoffset, 1 (empty) to 0 (full).
  protected ringOffset_(): number {
    if (this.done) {
      return 0;
    }
    if (!this.active || !this.downloads.certain) {
      return 1;
    }
    const fraction = Math.max(0.04, Math.min(1, this.downloads.percent / 100));
    return 1 - fraction;
  }

  protected buttonLabel_(): string {
    if (this.warning) {
      return 'Downloads, one needs your decision';
    }
    if (this.active) {
      return this.downloads.certain ?
          `Downloads, ${this.downloads.count} in progress, ${
              this.downloads.percent}%` :
          `Downloads, ${this.downloads.count} in progress`;
    }
    return 'Downloads';
  }

  private showDone_() {
    clearTimeout(this.doneTimer_);
    this.done = true;
    this.doneTimer_ = window.setTimeout(() => {
      this.doneTimer_ = 0;
      this.done = false;
    }, 2600);
  }

  private clearDone_() {
    clearTimeout(this.doneTimer_);
    this.doneTimer_ = 0;
    this.done = false;
  }

  private async playPulse_(kind: DownloadPulseKind) {
    await this.updateComplete;
    if (!this.isConnected) {
      return;
    }
    const slow = readDurationMs(this, '--koan-dur-slow');
    if (!slow) {
      return;
    }
    const style = getComputedStyle(this);
    const easeOut = style.getPropertyValue('--koan-ease-out').trim() ||
        'cubic-bezier(0.22, 1, 0.36, 1)';
    const glyph = this.shadowRoot.querySelector<HTMLElement>('#glyph');
    const halo = this.shadowRoot.querySelector<HTMLElement>('#halo');

    if (kind === 'started') {
      if (glyph) {
        this.glyphAnim_?.cancel();
        this.glyphAnim_ = glyph.animate(
            [
              {transform: 'translateY(-5px) scale(0.84)'},
              {transform: 'translateY(1.5px) scale(1.04)', offset: 0.65},
              {transform: 'none'},
            ],
            {duration: 300, easing: easeOut});
      }
      if (halo) {
        halo.dataset['tone'] = 'accent';
        this.haloAnim_?.cancel();
        this.haloAnim_ = halo.animate(
            [
              {opacity: 0.45, transform: 'scale(0.75)'},
              {opacity: 0, transform: 'scale(1.45)'},
            ],
            {duration: 480, easing: easeOut});
      }
    } else if (kind === 'completed') {
      if (halo) {
        halo.dataset['tone'] = 'success';
        this.haloAnim_?.cancel();
        this.haloAnim_ = halo.animate(
            [
              {opacity: 0.42, transform: 'scale(0.78)'},
              {opacity: 0, transform: 'scale(1.48)'},
            ],
            {duration: 500, easing: easeOut});
      }
    } else if (kind === 'warning' || kind === 'failed') {
      if (halo) {
        halo.dataset['tone'] = 'warn';
        this.haloAnim_?.cancel();
        this.haloAnim_ = halo.animate(
            [
              {opacity: 0.45, transform: 'scale(0.78)'},
              {opacity: 0, transform: 'scale(1.45)'},
            ],
            {duration: 460, easing: easeOut});
      }
    }
  }

  openPopover(focusFirstRow: boolean = false) {
    if (!this.shown) {
      return;
    }
    this.clearDone_();
    this.openList_(focusFirstRow);
  }

  private setOpen_(open: boolean) {
    if (this.open_ === open) {
      return;
    }
    this.open_ = open;
    this.fire('koan-downloads-open-changed', {open});
  }

  private get card_(): HTMLElement {
    return this.shadowRoot.querySelector<HTMLElement>('#card')!;
  }

  protected onButtonMousedown_(e: MouseEvent) {
    if (e.button === 0) {
      e.preventDefault();
    }
  }

  protected onButtonPointerdown_(e: PointerEvent) {
    this.pointerClick_ = e.pointerType !== '';
    this.wasOpen_ = this.open_ || this.card_.matches(':popover-open');
    this.pointerClosing_ = this.pointerClick_ && this.wasOpen_;
  }

  protected onButtonClick_(e: MouseEvent) {
    this.clearDone_();
    const byPointer = this.pointerClick_ || e.detail > 0;
    this.pointerClick_ = false;
    const wasOpen = byPointer && this.wasOpen_;
    this.wasOpen_ = false;
    if (this.open_ || wasOpen || this.card_.matches(':popover-open')) {
      this.pointerClosing_ = byPointer && this.card_.matches(':popover-open');
      this.close_();
      return;
    }
    this.openList_(/*focusFirstRow=*/ !byPointer);
  }

  // Opens the list above the button; focuses its first row for keyboard users.
  private async openList_(focusFirstRow: boolean) {
    this.pointerClosing_ = false;
    this.setOpen_(true);
    await this.updateComplete;
    // Over the sidebar, its left edge on the sidebar's gutter, just above
    // the footer.
    const button = this.shadowRoot.querySelector<HTMLElement>('#button')!;
    const rect = button.getBoundingClientRect();
    const sidebar = this.closest('#sidebarFooter')?.getBoundingClientRect();
    const card = this.card_;
    if (!card.matches(':popover-open')) {
      card.showPopover();
    }
    const onRight = !!sidebar && sidebar.left > window.innerWidth / 2;
    const edge =
        onRight ? sidebar.right - 6 : (sidebar?.left ?? rect.left) + 6;
    placePopover(
        card, {left: edge, top: rect.top, right: edge, bottom: rect.bottom},
        {prefer: 'above', align: onRight ? 'end' : 'start', gap: 6});
    if (focusFirstRow) {
      this.rows_()[0]?.focus();
    }
  }

  private close_() {
    const card = this.shadowRoot.querySelector<HTMLElement>('#card');
    if (card?.matches(':popover-open')) {
      card.hidePopover();
    }
    this.setOpen_(false);
  }

  protected onBeforetoggle_(e: ToggleEvent) {
    if (e.newState === 'closed') {
      this.hadFocusOnClose_ = this.card_.matches(':focus-within');
    }
  }

  protected onToggle_(e: ToggleEvent) {
    if (e.newState !== 'closed') {
      return;
    }
    const pointerClosing = this.pointerClosing_;
    this.pointerClosing_ = false;
    const hadFocus = this.hadFocusOnClose_ || this.card_.matches(':focus-within');
    this.hadFocusOnClose_ = false;
    this.setOpen_(false);
    if (hadFocus && !pointerClosing) {
      this.shadowRoot.querySelector<HTMLElement>('#button')?.focus();
    }
    this.fire('koan-popover-closed');
  }

  private rows_(): HTMLElement[] {
    return [...this.shadowRoot.querySelectorAll<HTMLElement>('.row')];
  }

  // Up and Down move along the rows, Home and End to the ends; Tab walks
  // a row's buttons as usual.
  protected onListKeydown_(e: KeyboardEvent) {
    const rows = this.rows_();
    const at = rows.findIndex(row => row.contains(this.shadowRoot.activeElement));
    let next = -1;
    if (e.key === 'ArrowDown') {
      next = Math.min(rows.length - 1, at + 1);
    } else if (e.key === 'ArrowUp') {
      next = Math.max(0, at - 1);
    } else if (e.key === 'Home') {
      next = 0;
    } else if (e.key === 'End') {
      next = rows.length - 1;
    }
    if (next < 0) {
      return;
    }
    e.preventDefault();
    rows[next]?.focus();
  }

  protected onRowClick_(e: Event) {
    const row = this.rowFor_(e);
    if (!row) {
      return;
    }
    if (row.review) {
      this.showAll_();
    } else if (row.open) {
      this.run_(row, 'open');
      this.close_();
    }
  }

  protected onRowKeydown_(e: KeyboardEvent) {
    if ((e.key === 'Enter' || e.key === ' ') && e.target === e.currentTarget) {
      e.preventDefault();
      this.onRowClick_(e);
    }
  }

  protected onActionClick_(e: Event) {
    e.stopPropagation();
    const row = this.rowFor_(e);
    const command = (e.currentTarget as HTMLElement).dataset['command'];
    if (!row || !command) {
      return;
    }
    if (command === 'review') {
      this.showAll_();
      return;
    }
    this.run_(row, command);
    if (command === 'open' || command === 'show') {
      this.close_();
    }
  }

  protected onShowAllClick_() {
    this.showAll_();
  }

  private showAll_() {
    this.close_();
    // eslint-disable-next-line no-restricted-properties
    chrome.send('koanRunCommand', ['downloads']);
  }

  private run_(row: DownloadRow, command: string) {
    this.pending_.set(row.id, command);
    this.requestUpdate();
    // eslint-disable-next-line no-restricted-properties
    chrome.send('koanDownloadCommand', [row.id, command]);
  }

  private rowFor_(e: Event): DownloadRow|undefined {
    const el = (e.currentTarget as HTMLElement).closest<HTMLElement>('.row');
    const id = el?.dataset['id'];
    return this.downloads.items.find(item => item.id === id);
  }

  // What a row shows, with a command in flight applied.
  protected stateOf_(row: DownloadRow): string {
    const pending = this.pending_.get(row.id);
    if (pending === 'cancel' || pending === 'discard') {
      return 'cancelled';
    }
    return row.state;
  }

  protected pausedOf_(row: DownloadRow): boolean {
    const pending = this.pending_.get(row.id);
    return pending === 'pause' ? true :
        pending === 'resume'   ? false :
                                 row.paused;
  }

  protected iconOf_(row: DownloadRow): string {
    if (row.warning) {
      return 'cr:warning-filled';
    }
    switch (this.stateOf_(row)) {
      case 'complete':
        return 'cr:draft-filled';
      case 'failed':
        return 'cr:error';
      case 'cancelled':
        return 'cr:cancel-filled';
      default:
        return 'koan:download';
    }
  }

  protected actionIcon_(action: DownloadAction): string {
    return ICONS[action.command] ?? 'cr:more-vert';
  }

  // The visible quick actions: pausing shows as resume at once.
  protected actionsOf_(row: DownloadRow): DownloadAction[] {
    if (this.stateOf_(row) === 'cancelled') {
      return [];
    }
    const paused = this.pausedOf_(row);
    return row.actions.map(action => {
      if (action.command === 'pause' && paused) {
        return {command: 'resume', label: 'Resume'};
      }
      if (action.command === 'resume' && !paused) {
        return {command: 'pause', label: 'Pause'};
      }
      return action;
    });
  }

  protected barStyle_(row: DownloadRow): string {
    return `transform: scaleX(${Math.max(0, row.percent) / 100})`;
  }

  protected showBar_(row: DownloadRow): boolean {
    return row.progress && this.stateOf_(row) === 'progress';
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'koan-downloads-button': DownloadsButtonElement;
  }
}

customElements.define(DownloadsButtonElement.is, DownloadsButtonElement);
