// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// ssh's questions for a remote profile (#445), modal in each window of the
// profile: a password, key passphrase or one-time code in one masked field
// (always masked: ssh doesn't say whether an answer may echo), a host key
// with its fingerprint in full and Trust / Don't Trust (never accepted for
// the user: the refusing button has focus, so Enter refuses), a yes/no
// question from ssh, or a notice ("touch your security key"). The core keeps
// the prompts ("koan-ssh-prompts", oldest first) and sends them again to a
// shell that reloads; this shows the first and the rest queue behind it.
// An answer goes to the core at once and the dialog moves on without waiting;
// the secret is read from the field when sent and the field is emptied, so
// the shell keeps no copy. ssh's text is untrusted: plain text, quoted.
// Note: .agents/notes/features/remote-profiles.md

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {remoteCore} from './remote_core.js';
import type {SshPrompt, SshReplyAction} from './remote_core.js';
import {getCss} from './ssh_prompt_dialog.css.js';
import {getHtml} from './ssh_prompt_dialog.html.js';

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
    };
  }

  // From the core, oldest first.
  accessor prompts: SshPrompt[] = [];
  protected accessor current_: SshPrompt|null = null;
  // The secret field is empty (Continue is off). Not the secret itself.
  protected accessor empty_: boolean = true;

  // Prompts answered here, or notices hidden, that the core still lists:
  // they don't show again. Shell state.
  private done_ = new Set<number>();
  // Where focus was before the first prompt showed.
  private returnTo_: Element|null = null;

  override willUpdate(changed: PropertyValues<this>) {
    super.willUpdate(changed);
    if (changed.has('prompts')) {
      const ids = new Set(this.prompts.map(prompt => prompt.id));
      for (const id of this.done_) {
        if (!ids.has(id)) {
          this.done_.delete(id);
        }
      }
      this.pickCurrent_();
    }
  }

  private pickCurrent_() {
    const next = this.prompts.find(prompt => !this.done_.has(prompt.id)) ?? null;
    if (next?.id !== this.current_?.id) {
      this.clearSecret_();
      this.empty_ = true;
    }
    this.current_ = next;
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
    // The secret field, or the button that refuses (Don't Trust, No), or
    // Hide for a notice.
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
        return `Trust ${prompt.host}?`;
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
        return 'Koan hasn’t connected to this host before. Trust it ' +
            'only if this is the fingerprint of your host’s key (on the ' +
            'host: ssh-keygen -lf /etc/ssh/ssh_host_ed25519_key.pub).';
      default:
        return '';
    }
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

  protected queuedText_(): string {
    const waiting =
        this.prompts.filter(prompt => !this.done_.has(prompt.id)).length - 1;
    return waiting > 0 ?
        `${waiting} more question${waiting === 1 ? '' : 's'} after this one` :
        '';
  }

  protected onSecretInput_(e: Event) {
    this.empty_ = !(e.target as HTMLInputElement).value;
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
    const answer = field.value;
    field.value = '';
    this.answer_('answer', answer);
  }

  protected onYesClick_() {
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

  // Escape: Cancel for a secret, No for a question, Hide for a notice. The
  // dialog stays open if more prompts wait.
  protected onCancel_(e: Event) {
    e.preventDefault();
    if (this.current_?.kind === 'notice') {
      this.hideCurrent_();
    } else {
      this.answer_('cancel');
    }
  }

  protected onClose_() {
    this.clearSecret_();
    const back = this.returnTo_;
    this.returnTo_ = null;
    this.fire('ssh-prompt-closed', {returnTo: back});
  }

  private answer_(action: SshReplyAction, answer?: string) {
    const prompt = this.current_;
    if (!prompt) {
      return;
    }
    remoteCore().reply(prompt.id, action, answer);
    this.hideCurrent_();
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
