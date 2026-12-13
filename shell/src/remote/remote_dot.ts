// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// The state dot of an SSH remote profile (#445), next to the profile button
// in the sidebar's footer: green connected, yellow connecting or
// reconnecting, red failed or overridden, grey stopped or not available. Its
// tooltip gives the host and the reason; a click opens a small menu with the
// host and state, ssh's last error line, Reconnect, "Forget the saved key
// for <host>" (a changed host key whose old key Koan saved, in the Flatpak),
// "Stop using <host>", and a line for an extension whose proxy control Koan
// removed. Shown only while
// the profile is remote (the app hides it otherwise). Everything here comes
// from the core ("koan-remote"); the menu is shell state.
// Note: .agents/notes/features/remote-profiles.md

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {placePopover} from '../popover_place.js';

import {canForgetHostKey, DIRECT, overrideText, remoteCore, stateFailureText, stateText} from './remote_core.js';
import type {RemoteState} from './remote_core.js';
import {getCss} from './remote_dot.css.js';
import {getHtml} from './remote_dot.html.js';

// The dot's colour for a state.
export function dotColor(state: RemoteState): 'green'|'yellow'|'red'|'grey' {
  switch (state.state) {
    case 'connected':
      return 'green';
    case 'connecting':
    case 'reconnecting':
      return 'yellow';
    case 'failed':
    case 'overridden':
      return 'red';
    default:
      return 'grey';
  }
}

export class RemoteDotElement extends CrLitElement {
  static get is() {
    return 'koan-remote-dot';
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
      color: {type: String, reflect: true},
      open_: {state: true, type: Boolean},
    };
  }

  accessor state: RemoteState = DIRECT;
  // Reflected for the CSS.
  accessor color: string = 'grey';
  protected accessor open_: boolean = false;
  private wasOpen_: boolean = false;

  override willUpdate(changed: PropertyValues<this>) {
    super.willUpdate(changed);
    if (changed.has('state')) {
      this.color = dotColor(this.state);
      if (!this.state.remote && this.open_) {
        this.menu_.hidePopover();
      }
    }
  }

  protected host_(): string {
    return this.state.host ?? '';
  }

  protected tooltip_(): string {
    return `SSH: ${this.host_()} — ${stateText(this.state)}`;
  }

  protected stateLine_(): string {
    return stateText(this.state);
  }

  // ssh's last line, for a failure (untrusted: plain text).
  protected detail_(): string {
    const ended =
        this.state.state === 'failed' || this.state.state === 'reconnecting';
    return ended ? this.state.detail ?? '' : '';
  }

  protected reason_(): string {
    return stateFailureText(this.state);
  }

  protected canForgetHostKey_(): boolean {
    return canForgetHostKey(this.state);
  }

  protected overrideLine_(): string {
    if (this.state.state !== 'overridden') {
      return '';
    }
    return `Koan doesn’t run the tunnel while ${
        overrideText(this.state.overriddenBy ?? '')}. Pages in this profile ` +
        'may load directly.';
  }

  protected removedLine_(): string {
    const names = this.state.removedExtensions ?? [];
    if (!names.length) {
      return '';
    }
    const list = names.join(', ');
    return names.length === 1 ?
        `Koan removed ${list}’s control of this profile’s proxy.` :
        `Koan removed the control of this profile’s proxy from: ${list}.`;
  }

  protected canReconnect_(): boolean {
    return this.state.state !== 'overridden' &&
        this.state.state !== 'unavailable' && this.state.state !== 'connecting';
  }

  private get menu_(): HTMLElement {
    return this.shadowRoot.querySelector<HTMLElement>('#menu')!;
  }

  private get button_(): HTMLElement {
    return this.shadowRoot.querySelector<HTMLElement>('#dot')!;
  }

  // A press on the dot: whether its menu was open then. The press's light
  // dismiss closes the menu before the click, which must not open it again.
  protected onDotPointerdown_() {
    this.wasOpen_ = this.menu_.matches(':popover-open');
  }

  protected onDotClick_() {
    const menu = this.menu_;
    if (menu.matches(':popover-open') || this.wasOpen_) {
      this.wasOpen_ = false;
      menu.hidePopover();
      return;
    }
    menu.showPopover();
    // The footer is at the window's bottom: the menu opens above the dot.
    const rect = this.button_.getBoundingClientRect();
    const onRight = rect.left > window.innerWidth / 2;
    placePopover(
        menu, rect, {prefer: 'above', align: onRight ? 'end' : 'start', gap: 6});
    this.items_()[0]?.focus();
  }

  protected onToggle_(e: ToggleEvent) {
    this.open_ = e.newState === 'open';
    if (!this.open_) {
      if (this.menu_.matches(':focus-within')) {
        this.button_.focus();
      }
      this.fire('koan-popover-closed');
    }
  }

  private items_(): HTMLElement[] {
    return [...this.shadowRoot.querySelectorAll<HTMLButtonElement>(
                '#menu button:not(:disabled)')];
  }

  // Up and down move between the menu's buttons, as in a native menu.
  protected onMenuKeydown_(e: KeyboardEvent) {
    if (e.key !== 'ArrowDown' && e.key !== 'ArrowUp') {
      return;
    }
    e.preventDefault();
    const items = this.items_();
    if (!items.length) {
      return;
    }
    const at = items.indexOf(this.shadowRoot.activeElement as HTMLElement);
    const step = e.key === 'ArrowDown' ? 1 : -1;
    items[(at + step + items.length) % items.length]!.focus();
  }

  protected onReconnectClick_() {
    this.menu_.hidePopover();
    remoteCore().reconnect();
  }

  // The core removes the host from its own known_hosts and reconnects; ssh
  // then asks about the new key in the usual dialog.
  protected onForgetHostKeyClick_() {
    this.menu_.hidePopover();
    remoteCore().forgetHostKey();
  }

  // The profile is direct again at once; the core confirms (the dot goes).
  protected onStopClick_() {
    this.menu_.hidePopover();
    this.fire('remote-stop');
    remoteCore().disconnect();
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'koan-remote-dot': RemoteDotElement;
  }
}

customElements.define(RemoteDotElement.is, RemoteDotElement);
