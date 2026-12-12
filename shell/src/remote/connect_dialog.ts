// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// "Connect over SSH…" (#445): one field for the host as you would type it to
// ssh, with the Host aliases of ~/.ssh/config offered as you type, a line
// that says what will happen, Connect and Cancel. Enter connects (the
// highlighted alias, if one is), Escape cancels, and focus goes back where it
// was. The dialog closes at once on Connect; the core checks the host again
// and, if it refuses it, the dialog comes back with the reason (the core
// sends a code, connectRefusalText() writes the sentence). Loaded the first
// time it opens.
// Note: .agents/notes/features/remote-profiles.md

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {getCss} from './connect_dialog.css.js';
import {getHtml} from './connect_dialog.html.js';
import {connectRefusalText, DIRECT, remoteCore, sshHostProblem, unavailableText} from './remote_core.js';
import type {RemoteState} from './remote_core.js';

// Aliases shown at once under the field.
const MAX_SUGGESTIONS = 6;

// The aliases to offer for `typed`: those that start with it first, then
// those that contain it, in config order; none when the text is one of them
// exactly (nothing left to pick).
export function matchHosts(hosts: string[], typed: string): string[] {
  const query = typed.trim().toLowerCase();
  if (hosts.some(host => host.toLowerCase() === query)) {
    return [];
  }
  const starts = hosts.filter(host => host.toLowerCase().startsWith(query));
  const contains = hosts.filter(
      host => !host.toLowerCase().startsWith(query) &&
          host.toLowerCase().includes(query));
  return [...starts, ...contains].slice(0, MAX_SUGGESTIONS);
}

export class ConnectDialogElement extends CrLitElement {
  static get is() {
    return 'koan-ssh-connect-dialog';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      state_: {state: true, type: Object},
      typed_: {state: true, type: String},
      hosts_: {state: true, type: Array},
      active_: {state: true, type: Number},
      error_: {state: true, type: String},
      listOpen_: {state: true, type: Boolean},
    };
  }

  protected accessor state_: RemoteState = DIRECT;
  protected accessor typed_: string = '';
  protected accessor hosts_: string[] = [];
  // The highlighted alias in the list, or -1.
  protected accessor active_: number = -1;
  protected accessor error_: string = '';
  protected accessor listOpen_: boolean = false;

  private returnFocus_: (() => void)|null = null;

  // Opens for the window's profile in `state`. `returnFocus` runs when it
  // closes, whichever way.
  async show(
      state: RemoteState, returnFocus: () => void, typed?: string,
      error = '') {
    this.state_ = state;
    this.returnFocus_ = returnFocus;
    this.typed_ = typed ?? (state.remote ? state.host ?? '' : '');
    this.error_ = error;
    this.active_ = -1;
    this.listOpen_ = !this.typed_;
    await this.updateComplete;
    const dialog = this.dialog_;
    if (!dialog.open) {
      dialog.showModal();
    }
    const field = this.field_;
    field?.focus();
    field?.select();
    if (state.available) {
      remoteCore().hosts().then(hosts => {
        this.hosts_ = hosts;
      }, () => {});
    }
  }

  private get dialog_(): HTMLDialogElement {
    return this.shadowRoot.querySelector<HTMLDialogElement>('dialog')!;
  }

  private get field_(): HTMLInputElement|null {
    return this.shadowRoot.querySelector<HTMLInputElement>('#host');
  }

  protected matches_(): string[] {
    return this.listOpen_ ? matchHosts(this.hosts_, this.typed_) : [];
  }

  // The host the line names: the highlighted alias, else what is typed.
  protected target_(): string {
    const matches = this.matches_();
    const picked = this.active_ >= 0 ? matches[this.active_] : undefined;
    return (picked ?? this.typed_).trim();
  }

  protected whatText_(): string {
    const host = this.target_() || 'the host';
    return `Every page in this profile will load through ${host}. ` +
        `localhost will be ${host}’s.`;
  }

  protected replacesText_(): string {
    return this.state_.remote && this.state_.host ?
        `It goes through ${this.state_.host} now; a new host replaces it.` :
        '';
  }

  // What ssh signs in with. Inside the Flatpak the sandbox shows ssh only
  // ~/.ssh/config, ~/.ssh/known_hosts and the SSH agent, never key files.
  protected keysText_(): string {
    return this.state_.sandboxed ?
        'ssh uses your ssh config and the keys your SSH agent holds: in the ' +
            'Flatpak it can’t read key files, so add yours with ssh-add.' :
        'ssh uses your own config, keys and agent.';
  }

  protected unavailableText_(): string {
    return unavailableText(this.state_);
  }

  protected canConnect_(): boolean {
    return this.state_.available && !!this.target_();
  }

  protected optionId_(index: number): string {
    return `option${index}`;
  }

  protected activeId_(): string {
    return this.active_ >= 0 ? this.optionId_(this.active_) : '';
  }

  protected onInput_(e: Event) {
    this.typed_ = (e.target as HTMLInputElement).value;
    this.active_ = -1;
    this.error_ = '';
    this.listOpen_ = true;
  }

  protected onFieldKeydown_(e: KeyboardEvent) {
    const matches = this.matches_();
    if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
      if (!this.listOpen_) {
        this.listOpen_ = true;
        e.preventDefault();
        return;
      }
      if (!matches.length) {
        return;
      }
      e.preventDefault();
      const step = e.key === 'ArrowDown' ? 1 : -1;
      // -1 (the typed text) is part of the cycle, as in the URL bar.
      const next = this.active_ + step;
      this.active_ = next < -1 ? matches.length - 1 :
          next >= matches.length ? -1 :
                                   next;
      return;
    }
    if (e.key === 'Enter') {
      e.preventDefault();
      this.connect_();
    }
  }

  // A click on an alias: it goes into the field, ready to connect.
  protected onOptionMousedown_(e: MouseEvent) {
    // Keeps focus in the field.
    e.preventDefault();
  }

  protected onOptionClick_(e: Event) {
    const host = (e.currentTarget as HTMLElement).dataset['host'] ?? '';
    this.typed_ = host;
    this.active_ = -1;
    this.listOpen_ = false;
    this.error_ = '';
    this.field_?.focus();
  }

  protected onConnectClick_() {
    this.connect_();
  }

  protected onCancelClick_() {
    this.dialog_.close();
  }

  // Escape: the dialog's own cancel closes it.
  protected onClose_() {
    const back = this.returnFocus_;
    this.returnFocus_ = null;
    this.hosts_ = [];
    back?.();
  }

  private connect_() {
    if (!this.state_.available) {
      return;
    }
    const host = this.target_();
    if (!host) {
      return;
    }
    const problem = sshHostProblem(host);
    if (problem) {
      this.typed_ = host;
      this.active_ = -1;
      this.error_ = connectRefusalText(problem, this.state_);
      return;
    }
    // Closes at once: the dot shows the connection from here. The core
    // checks the host again; if it says no, the dialog comes back with why.
    const state = this.state_;
    const back = this.returnFocus_;
    this.dialog_.close();
    remoteCore().connect(host).then(refusal => {
      if (refusal && back) {
        this.show(state, back, host, connectRefusalText(refusal, state));
      }
    }, () => {});
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'koan-ssh-connect-dialog': ConnectDialogElement;
  }
}

customElements.define(ConnectDialogElement.is, ConnectDialogElement);
