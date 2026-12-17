// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// Calm spatial download pill: docks above the sidebar footer when the sidebar
// is visible, and floats in the bottom corner on the sidebar's side when the
// sidebar is hidden in compact mode. Compositor-only entrance/exit, zero idle
// work once dismissed, and pause-on-hover/focus auto-dismiss.

import '//resources/cr_elements/cr_icon/cr_icon.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {readDurationMs} from '../popover_place.js';

import {IDLE_DOWNLOAD_INDICATOR} from './download_activity.js';
import type {DownloadAction, DownloadIndicatorState} from './download_activity.js';
import {getCss} from './download_indicator.css.js';
import {getHtml} from './download_indicator.html.js';

export class DownloadIndicatorElement extends CrLitElement {
  static get is() {
    return 'koan-download-indicator';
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
      floating: {type: Boolean, reflect: true},
      shown: {type: Boolean, reflect: true},
      rendered_: {state: true, type: Object},
    };
  }

  accessor state: DownloadIndicatorState = IDLE_DOWNLOAD_INDICATOR;
  accessor floating: boolean = false;
  accessor shown: boolean = false;
  protected accessor rendered_: DownloadIndicatorState =
      IDLE_DOWNLOAD_INDICATOR;

  private dismissTimer_: number = 0;
  private clearTimer_: number = 0;
  private hovered_: boolean = false;
  private focused_: boolean = false;

  override disconnectedCallback() {
    super.disconnectedCallback();
    this.clearDismissTimer_();
    this.clearExitTimer_();
  }

  override willUpdate(changed: PropertyValues<this>) {
    super.willUpdate(changed);
    if (!changed.has('state')) {
      return;
    }
    const prev = changed.get('state');
    const next = this.state ?? IDLE_DOWNLOAD_INDICATOR;
    const visible = next.phase !== 'idle';
    this.shown = visible;

    if (visible) {
      this.clearExitTimer_();
      this.rendered_ = next;
      if (next.autoDismissMs > 0) {
        const changedEvent = !prev || prev.phase !== next.phase ||
            prev.item?.id !== next.item?.id ||
            prev.completedCount !== next.completedCount ||
            prev.autoDismissMs !== next.autoDismissMs;
        if (changedEvent) {
          this.scheduleDismiss_(next.autoDismissMs);
        }
      } else {
        this.clearDismissTimer_();
      }
      return;
    }

    this.clearDismissTimer_();
    this.hovered_ = false;
    this.focused_ = false;
    if (this.rendered_.phase !== 'idle') {
      this.clearExitTimer_();
      const exitMs = this.isConnected ?
          readDurationMs(this, '--koan-dur-base') :
          0;
      if (exitMs > 0) {
        this.clearTimer_ = window.setTimeout(() => {
          this.clearTimer_ = 0;
          if (!this.shown) {
            this.rendered_ = IDLE_DOWNLOAD_INDICATOR;
          }
        }, exitMs + 50);
      } else {
        this.rendered_ = IDLE_DOWNLOAD_INDICATOR;
      }
    }
  }

  private clearDismissTimer_() {
    clearTimeout(this.dismissTimer_);
    this.dismissTimer_ = 0;
  }

  private clearExitTimer_() {
    clearTimeout(this.clearTimer_);
    this.clearTimer_ = 0;
  }

  private scheduleDismiss_(ms: number) {
    this.clearDismissTimer_();
    if (ms <= 0 || this.hovered_ || this.focused_ || !this.shown) {
      return;
    }
    this.dismissTimer_ = window.setTimeout(() => {
      this.dismissTimer_ = 0;
      this.fire('koan-download-dismiss');
    }, ms);
  }

  private resumeDismiss_() {
    const ms = this.state?.autoDismissMs ?? 0;
    if (!this.hovered_ && !this.focused_ && this.shown && ms > 0) {
      this.scheduleDismiss_(Math.min(1400, ms));
    }
  }

  protected title_(): string {
    const {phase, item, completedCount} = this.rendered_;
    if (phase === 'completed' && completedCount > 1) {
      return `${completedCount} files downloaded`;
    }
    return item?.name || 'Download';
  }

  protected subtitle_(): string {
    const {phase, item, activeCount, completedCount, percent, certain, paused} =
        this.rendered_;
    switch (phase) {
      case 'downloading':
        if (activeCount > 1) {
          const detail = certain ? `${percent}%` : (item?.status || 'Active');
          return `${activeCount} downloads · ${detail}`;
        }
        return item?.status || (paused ? 'Paused' : 'Downloading…');
      case 'completed':
        return completedCount > 1 ? (item?.name || 'Completed') : 'Downloaded';
      case 'warning':
        return item?.status || 'Needs review';
      case 'failed':
        return item?.status || 'Download failed';
      default:
        return '';
    }
  }

  protected cardLabel_(): string {
    const title = this.title_();
    const subtitle = this.subtitle_();
    return subtitle ? `${title}, ${subtitle}` : title;
  }

  protected announcement_(): string {
    if (!this.shown) {
      return '';
    }
    const {phase, item, completedCount} = this.rendered_;
    const name = item?.name || 'file';
    switch (phase) {
      case 'downloading':
        return `Downloading ${name}`;
      case 'completed':
        return completedCount > 1 ? `${completedCount} files downloaded` :
                                    `Downloaded ${name}`;
      case 'warning':
        return `Download needs review: ${name}`;
      case 'failed':
        return `Download failed: ${name}`;
      default:
        return '';
    }
  }

  protected wellIcon_(): string {
    switch (this.rendered_.phase) {
      case 'completed':
        return 'koan:check';
      case 'warning':
        return 'cr:warning-filled';
      case 'failed':
        return 'cr:error';
      default:
        return 'koan:download';
    }
  }

  protected ringOffset_(): number {
    if (this.rendered_.phase !== 'downloading' || !this.rendered_.certain) {
      return 1;
    }
    const fraction = Math.max(0.04, Math.min(1, this.rendered_.percent / 100));
    return 1 - fraction;
  }

  protected barStyle_(): string {
    const fraction = Math.max(0, Math.min(100, this.rendered_.percent)) / 100;
    return `transform: scaleX(${fraction})`;
  }

  protected canCancel_(): boolean {
    const item = this.rendered_.item;
    return !!item && item.actions.some(action => action.command === 'cancel');
  }

  protected canShowInFolder_(): boolean {
    const item = this.rendered_.item;
    return !!item && item.actions.some(action => action.command === 'show');
  }

  protected recoveryAction_(): DownloadAction|null {
    const item = this.rendered_.item;
    if (!item) {
      return null;
    }
    if (item.primary &&
        (item.primary.command === 'retry' ||
         item.primary.command === 'resume')) {
      return item.primary;
    }
    return item.actions.find(
               action => action.command === 'retry' ||
                   action.command === 'resume') ??
        null;
  }

  protected onCardMousedown_(e: MouseEvent) {
    if (e.button === 0) {
      e.preventDefault();
    }
  }

  protected onCardMouseenter_() {
    this.hovered_ = true;
    this.clearDismissTimer_();
  }

  protected onCardMouseleave_() {
    this.hovered_ = false;
    this.resumeDismiss_();
  }

  protected onCardFocusin_() {
    this.focused_ = true;
    this.clearDismissTimer_();
  }

  protected onCardFocusout_(e: FocusEvent) {
    const next = e.relatedTarget as Node | null;
    if (next && this.shadowRoot.contains(next)) {
      return;
    }
    this.focused_ = false;
    this.resumeDismiss_();
  }

  protected onCardClick_() {
    const {phase, item, completedCount} = this.rendered_;
    if (phase === 'idle') {
      return;
    }
    if (phase === 'completed' && item && item.open && completedCount === 1) {
      this.fire('koan-download-action', {id: item.id, command: 'open'});
      this.fire('koan-download-dismiss');
      return;
    }
    if (phase === 'warning') {
      this.fire('koan-download-review');
      this.fire('koan-download-dismiss');
      return;
    }
    this.fire('koan-download-open-list');
    this.fire('koan-download-dismiss');
  }

  protected onCardKeydown_(e: KeyboardEvent) {
    if (e.key === 'Escape') {
      e.preventDefault();
      e.stopPropagation();
      this.fire('koan-download-dismiss');
      return;
    }
    if ((e.key === 'Enter' || e.key === ' ') && e.target === e.currentTarget) {
      e.preventDefault();
      this.onCardClick_();
    }
  }

  protected onActionClick_(e: Event) {
    e.stopPropagation();
    const command = (e.currentTarget as HTMLElement).dataset['command'];
    const id = this.rendered_.item?.id;
    if (!command || !id) {
      return;
    }
    this.fire('koan-download-action', {id, command});
    if (command === 'show' || command === 'open' || command === 'retry' ||
        command === 'resume') {
      this.fire('koan-download-dismiss');
    }
  }

  protected onReviewClick_(e: Event) {
    e.stopPropagation();
    this.fire('koan-download-review');
    this.fire('koan-download-dismiss');
  }

  protected onDismissClick_(e: Event) {
    e.stopPropagation();
    this.fire('koan-download-dismiss');
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'koan-download-indicator': DownloadIndicatorElement;
  }
}

customElements.define(DownloadIndicatorElement.is, DownloadIndicatorElement);
