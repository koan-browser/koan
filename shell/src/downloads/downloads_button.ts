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

import {getCss} from './downloads_button.css.js';
import {getHtml} from './downloads_button.html.js';

export interface DownloadAction {
  command: string;
  label: string;
}

export interface DownloadRow {
  id: string;
  name: string;
  status: string;
  // 'progress' | 'complete' | 'failed' | 'cancelled'
  state: string;
  // -1 while the size is unknown.
  percent: number;
  progress: boolean;
  paused: boolean;
  warning: boolean;
  // Chrome's bubble would open a page about it: chrome://downloads here.
  review: boolean;
  // A click opens the file.
  open: boolean;
  actions: DownloadAction[];
  primary: DownloadAction|null;
}

export interface Downloads {
  // Downloads in progress, their combined percent, and whether every size is
  // known.
  count: number;
  percent: number;
  certain: boolean;
  // A download is held back until someone decides.
  warning: boolean;
  items: DownloadRow[];
}

export const NO_DOWNLOADS: Downloads =
    {count: 0, percent: 0, certain: true, warning: false, items: []};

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
      open_: {state: true, type: Boolean},
      // Reflected for the CSS: the button's look follows the downloads.
      shown: {type: Boolean, reflect: true},
      active: {type: Boolean, reflect: true},
      uncertain: {type: Boolean, reflect: true},
      warning: {type: Boolean, reflect: true},
    };
  }

  accessor downloads: Downloads = NO_DOWNLOADS;
  protected accessor open_: boolean = false;
  accessor shown: boolean = false;
  accessor active: boolean = false;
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

  override willUpdate(changed: PropertyValues<this>) {
    super.willUpdate(changed);
    if (!changed.has('downloads')) {
      return;
    }
    const before = changed.get('downloads');
    const now = this.downloads;
    this.pending_.clear();
    this.shown = now.items.length > 0;
    this.active = now.count > 0;
    this.uncertain = now.count > 0 && !now.certain;
    this.warning = now.warning;
    if (!this.shown && this.open_) {
      this.close_();
    }
    // A download started, or the last one finished: one small nudge, so the
    // change is seen without anything opening over the page.
    if (before && (now.count > before.count ||
                   (before.count > 0 && now.count === 0))) {
      this.nudge_();
    }
  }

  // The ring's fill, 0 to 1.
  protected fraction_(): number {
    return this.active && this.downloads.certain ?
        Math.max(0.04, this.downloads.percent / 100) :
        0;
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

  private async nudge_() {
    await this.updateComplete;
    const icon = this.shadowRoot.querySelector<HTMLElement>('#glyph');
    if (!icon) {
      return;
    }
    const duration = readDurationMs(this, '--koan-dur-slow');
    if (!duration) {
      return;
    }
    const style = getComputedStyle(this);
    const easing = style.getPropertyValue('--koan-ease-spring').trim() ||
        'cubic-bezier(0.34, 1.35, 0.64, 1)';
    icon.animate(
        [{transform: 'translateY(-3px) scale(0.9)'}, {transform: 'none'}],
        {duration, easing});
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
    this.open_ = true;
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
    this.open_ = false;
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
    this.open_ = false;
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
