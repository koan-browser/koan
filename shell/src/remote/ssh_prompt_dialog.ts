// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// ssh's questions for a remote profile (#445), modal in each window of the
// profile: a password, key passphrase or one-time code in one masked field
// (always masked: ssh doesn't say whether an answer may echo), a host key
// with its fingerprint in full and Trust / Don't Trust (never accepted for
// the user: Don't Trust is the default button and has focus, so Enter
// refuses, and Trust ignores clicks for a moment after it shows), a yes/no
// question from ssh, or a notice ("touch your security key"). The core keeps
// the prompts ("koan-ssh-prompts", oldest first) and sends them again to a
// shell that reloads; this shows the first. With real ssh the list holds one
// prompt at most: ssh asks one question at a time and the tunnel cancels an
// unanswered prompt when a newer one comes (SshTunnel::OnPrompt()), so the
// newer one replaces it here too. The queue line below shows only with the
// development stand-in.
// When ssh asks again for a secret right after this window answered it (a
// wrong password or passphrase), the dialog says the answer didn't work;
// ssh doesn't say why, so nor does Koan.
// The dialog is modal, which makes the window's own caption buttons inert;
// a click on the scrim where one of them is goes to the window
// ("ssh-backdrop-pointer"), so closing the window still works.
// An answer goes to the core at once and the dialog moves on without waiting;
// if the core refuses it (an answer too long for ssh), the prompt comes back
// with why. The secret is read from the field when sent and the field is
// emptied, so the shell keeps no copy. Escape cancels the prompt shown, once
// per press. ssh's text is untrusted: plain text, quoted.
// Note: .agents/notes/features/remote-profiles.md

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {answerTooLong, remoteCore, replyRefusalText} from './remote_core.js';
import type {SshPrompt, SshReplyAction} from './remote_core.js';
import {getCss} from './ssh_prompt_dialog.css.js';
import {getHtml} from './ssh_prompt_dialog.html.js';

// How long Trust (and Yes) ignore clicks after a prompt shows, so a click
// meant for the page or the previous prompt can't land on it.
export const YES_DELAY_MS = 600;

// How soon after an answer the same question counts as ssh asking again.
export const RETRY_WINDOW_MS = 30000;

export function isSecretPrompt(prompt: SshPrompt): boolean {
  return prompt.kind === 'passphrase' || prompt.kind === 'password' ||
      prompt.kind === 'code';
}

export class SshPromptDialogElement extends CrLitElement {
  static get is() {
    return 'koan-ssh-prompt-dialog';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      prompts: {type: Array},
      current_: {state: true, type: Object},
      empty_: {state: true, type: Boolean},
      error_: {state: true, type: String},
      retry_: {state: true, type: Boolean},
    };
  }

  // From the core, oldest first.
  accessor prompts: SshPrompt[] = [];
  protected accessor current_: SshPrompt|null = null;
  // The secret field is empty (Continue is off). Not the secret itself.
  protected accessor empty_: boolean = true;
  // Why the last answer to the prompt shown didn't reach ssh.
  protected accessor error_: string = '';
  // ssh asks again for the secret this window just answered.
  protected accessor retry_: boolean = false;

  // Prompts answered here, or notices hidden, that the core still lists:
  // they don't show again. Shell state.
  private done_ = new Set<number>();
  // Why an answer to a prompt was refused, by prompt id. Shell state.
  private errors_ = new Map<number, string>();
  // Where focus was before the first prompt showed.
  private returnTo_: Element|null = null;
  // When the prompt shown appeared (performance.now()).
  private shownAt_ = 0;
  // The last secret prompt answered in this window, and when. Shell state.
  private lastAnswered_: {prompt: SshPrompt, at: number}|null = null;

  override willUpdate(changed: PropertyValues<this>) {
    super.willUpdate(changed);
    if (changed.has('prompts')) {
      const ids = new Set(this.prompts.map(prompt => prompt.id));
      for (const id of this.done_) {
        if (!ids.has(id)) {
          this.done_.delete(id);
        }
      }
      for (const id of this.errors_.keys()) {
        if (!ids.has(id)) {
          this.errors_.delete(id);
        }
      }
      this.pickCurrent_();
    }
  }

  // The prompt to show. The same prompt keeps its object, so a list that
  // only changed behind it (a prompt added or gone) doesn't move focus or
  // empty the field.
  private pickCurrent_() {
    const next = this.prompts.find(prompt => !this.done_.has(prompt.id)) ?? null;
    if (next?.id === this.current_?.id) {
      return;
    }
    this.clearSecret_();
    this.empty_ = true;
    this.error_ = next ? this.errors_.get(next.id) ?? '' : '';
    this.retry_ = !!next && this.asksAgain_(next);
    if (next && next.id !== this.lastAnswered_?.prompt.id) {
      // Any other question in between ends "ssh asks again".
      this.lastAnswered_ = null;
    }
    this.current_ = next;
  }

  // The rule for "That didn't work": a new secret prompt (another id) with
  // the same kind, host and text as the one answered in this window, within
  // RETRY_WINDOW_MS of the answer and with no other question in between.
  private asksAgain_(next: SshPrompt): boolean {
    const last = this.lastAnswered_;
    return !!last && isSecretPrompt(next) && next.id !== last.prompt.id &&
        next.kind === last.prompt.kind && next.host === last.prompt.host &&
        next.text === last.prompt.text &&
        performance.now() - last.at < RETRY_WINDOW_MS;
  }

  override updated(changed: PropertyValues<this>) {
    super.updated(changed);
    // A protected property: not in the public key set.
    if (!(changed as Map<PropertyKey, unknown>).has('current_')) {
      return;
    }
    const dialog = this.dialog_;
    if (!this.current_) {
      if (dialog.open) {
        dialog.close();
      }
      return;
    }
    if (!dialog.open) {
      this.returnTo_ = deepActiveElement();
      dialog.showModal();
    }
    this.shownAt_ = performance.now();
    this.focusDefault_();
  }

  // The secret field, or the button that refuses (Don't Trust, No), or Hide
  // for a notice.
  private focusDefault_() {
    this.shadowRoot.querySelector<HTMLElement>('[autofocus]')?.focus();
  }

  private get dialog_(): HTMLDialogElement {
    return this.shadowRoot.querySelector<HTMLDialogElement>('dialog')!;
  }

  private get field_(): HTMLInputElement|null {
    return this.shadowRoot.querySelector<HTMLInputElement>('#secret');
  }

  private clearSecret_() {
    const field = this.field_;
    if (field) {
      field.value = '';
    }
  }

  protected kind_(): string {
    return this.current_?.kind ?? '';
  }

  // ssh's words (untrusted: Lit text bindings only).
  protected text_(): string {
    return this.current_?.text ?? '';
  }

  protected fingerprint_(): string {
    return this.current_?.kind === 'hostKey' ? this.current_.fingerprint : '';
  }

  protected isSecret_(): boolean {
    return !!this.current_ && isSecretPrompt(this.current_);
  }

  protected title_(): string {
    const prompt = this.current_;
    if (!prompt) {
      return '';
    }
    switch (prompt.kind) {
      case 'passphrase':
        return `Unlock your key for ${prompt.host}`;
      case 'password':
      case 'code':
        return `Sign in to ${prompt.host}`;
      case 'hostKey':
        // Neutral: with a ProxyJump in the user's config the key may be a
        // jump host's, which ssh's own text names.
        return 'Trust this host key?';
      case 'confirm':
        return `${prompt.host} asks`;
      case 'notice':
        return `Connecting to ${prompt.host}`;
    }
  }

  protected lead_(): string {
    switch (this.current_?.kind) {
      case 'passphrase':
      case 'password':
      case 'code':
        return 'ssh asks for this to connect this profile. Koan gives it to ' +
            'ssh and keeps nothing.';
      case 'hostKey':
        return 'ssh doesn’t know this key yet. Trust it only if the ' +
            'fingerprint matches the key of the host ssh names below (on ' +
            'that host: ssh-keygen -lf /etc/ssh/ssh_host_ed25519_key.pub).';
      default:
        return '';
    }
  }

  // What the profile connects to, for a host key: the destination as typed.
  protected destinationLine_(): string {
    return this.current_?.kind === 'hostKey' ?
        `This profile connects to ${this.current_.host}.` :
        '';
  }

  protected fieldLabel_(): string {
    switch (this.current_?.kind) {
      case 'passphrase':
        return 'Passphrase';
      case 'password':
        return 'Password';
      default:
        return 'Answer';
    }
  }

  // On the Mac the tunnel's ssh saves a key passphrase that works in the
  // login Keychain (koan_ssh_command.cc, UseKeychain).
  protected keychainNote_(): string {
    // <if expr="is_macosx">
    if (this.current_?.kind === 'passphrase') {
      return 'macOS saves the passphrase in your login Keychain once it ' +
          'works, so you shouldn’t be asked again.';
    }
    // </if>
    return '';
  }

  // Only with the development stand-in: real ssh never has two prompts
  // waiting (see the top of this file).
  protected queuedText_(): string {
    const waiting =
        this.prompts.filter(prompt => !this.done_.has(prompt.id)).length - 1;
    return waiting > 0 ?
        `${waiting} more question${waiting === 1 ? '' : 's'} after this one` :
        '';
  }

  protected onSecretInput_(e: Event) {
    this.empty_ = !(e.target as HTMLInputElement).value;
    this.error_ = '';
  }

  protected onSecretKeydown_(e: KeyboardEvent) {
    if (e.key === 'Enter' && !e.isComposing) {
      e.preventDefault();
      this.onContinueClick_();
    }
  }

  protected onContinueClick_() {
    const field = this.field_;
    if (!this.current_ || !field?.value) {
      return;
    }
    if (answerTooLong(field.value)) {
      // ssh can't take it: said at once, and the field keeps it to fix.
      this.error_ = replyRefusalText('too-long');
      field.focus();
      return;
    }
    const answer = field.value;
    field.value = '';
    this.lastAnswered_ = {prompt: this.current_, at: performance.now()};
    this.answer_('answer', answer);
  }

  // Trust or Yes: ignored for a moment after the prompt shows.
  protected onYesClick_() {
    if (performance.now() - this.shownAt_ < YES_DELAY_MS) {
      return;
    }
    this.answer_('yes');
  }

  protected onNoClick_() {
    this.answer_('no');
  }

  protected onCancelClick_() {
    this.answer_('cancel');
  }

  protected onHideClick_() {
    this.hideCurrent_();
  }

  // Escape, handled here so the dialog's own close never runs for it: it
  // cancels the prompt shown, once per press (a held key doesn't go through
  // the queue), and the dialog stays open if more prompts wait.
  protected onDialogKeydown_(e: KeyboardEvent) {
    if (e.key !== 'Escape' || e.isComposing) {
      return;
    }
    e.preventDefault();
    if (!e.repeat) {
      this.escape_();
    }
  }

  // A click or move on the scrim, outside the card: the window decides
  // whether a caption button is there (it is inert while this is modal).
  // Any other click on the scrim puts focus back where it belongs.
  // Chromium's WebUI lint wants one listener per event, named after it
  // (on<Context>Click_, on<Context>Pointermove_), so both share this body.
  protected onDialogClick_(e: MouseEvent) {
    this.dialogPointer_(e);
  }

  protected onDialogPointermove_(e: PointerEvent) {
    this.dialogPointer_(e);
  }

  private dialogPointer_(e: PointerEvent|MouseEvent) {
    const dialog = this.dialog_;
    if (e.target !== dialog) {
      return;
    }
    const box = dialog.getBoundingClientRect();
    const outside = e.clientX < box.left || e.clientX >= box.right ||
        e.clientY < box.top || e.clientY >= box.bottom;
    const click = e.type === 'click';
    if (outside) {
      this.fire('ssh-backdrop-pointer', {x: e.clientX, y: e.clientY, click});
    }
    if (click) {
      this.focusDefault_();
    }
  }

  protected onDialogPointerleave_() {
    this.fire('ssh-backdrop-pointer', {x: -1, y: -1, click: false});
  }

  // Any other close request (the cancel event). If the browser closes the
  // dialog anyway (a cancel event that can't be cancelled), onClose_()
  // opens it again for the next prompt.
  protected onCancel_(e: Event) {
    e.preventDefault();
    this.escape_();
  }

  // Cancel for a secret, No for a question, Hide for a notice.
  private escape_() {
    if (this.current_?.kind === 'notice') {
      this.hideCurrent_();
    } else {
      this.answer_('cancel');
    }
  }

  protected onClose_() {
    if (this.current_) {
      // Closed by the browser while a prompt still waits: back at once,
      // focused, and the closed event isn't sent (focus stays here).
      if (!this.dialog_.open) {
        this.dialog_.showModal();
      }
      this.shownAt_ = performance.now();
      this.focusDefault_();
      return;
    }
    this.clearSecret_();
    const back = this.returnTo_;
    this.returnTo_ = null;
    this.fire('ssh-prompt-closed', {returnTo: back});
  }

  // The dialog moves on at once; if the core refuses the answer, the prompt
  // comes back with why (shell/AGENTS.md: a rejected command rolls back).
  private answer_(action: SshReplyAction, answer?: string) {
    const prompt = this.current_;
    if (!prompt) {
      return;
    }
    const id = prompt.id;
    remoteCore().reply(id, action, answer).then(refusal => {
      if (refusal) {
        this.onRefused_(id, refusal);
      }
    }, () => this.onRefused_(id, 'gone'));
    this.hideCurrent_();
  }

  private onRefused_(id: number, refusal: string) {
    // Gone from the core's list: ssh moved on, nothing to show.
    if (!this.prompts.some(prompt => prompt.id === id)) {
      return;
    }
    this.errors_.set(id, replyRefusalText(refusal));
    this.done_.delete(id);
    this.pickCurrent_();
  }

  private hideCurrent_() {
    if (!this.current_) {
      return;
    }
    this.done_.add(this.current_.id);
    this.pickCurrent_();
  }
}

// The focused element, through shadow roots.
function deepActiveElement(): Element|null {
  let active = document.activeElement;
  while (active?.shadowRoot?.activeElement) {
    active = active.shadowRoot.activeElement;
  }
  return active;
}

declare global {
  interface HTMLElementTagNameMap {
    'koan-ssh-prompt-dialog': SshPromptDialogElement;
  }
}

customElements.define(SshPromptDialogElement.is, SshPromptDialogElement);
