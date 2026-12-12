// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// DEVELOPMENT ONLY. A stand-in for the core's SSH remote messages, for
// looking at the shell's remote UI on a Koan binary built before the core
// had them (#445 slice 2 was written against slice 1's binary). It loads
// only when the binary doesn't declare the core (no "koanRemoteCore" in
// loadTimeData, which every binary with the real core sets) and the shell's
// own localStorage has "koan-dev-remote-mock" = "1" (set from the shell's
// DevTools). It changes nothing of the profile and never talks to ssh.
// States and prompts are driven from DevTools through
// globalThis.koanRemoteMock.

import type {RemoteCore, RemoteState, SshPrompt, SshReplyAction} from './remote_core.js';

const HOSTS = ['devbox', 'gpu-box', 'staging-db', 'me@203.0.113.5:2222'];

class MockRemoteCore implements RemoteCore {
  private onState_: (state: RemoteState) => void = () => {};
  private onPrompts_: (prompts: SshPrompt[]) => void = () => {};
  private state_: RemoteState =
      {remote: false, available: true, canConnect: true};
  private prompts_: SshPrompt[] = [];
  private nextId_ = 1;

  listen(
      onState: (state: RemoteState) => void,
      onPrompts: (prompts: SshPrompt[]) => void) {
    this.onState_ = onState;
    this.onPrompts_ = onPrompts;
    setTimeout(() => {
      onState(this.state_);
      onPrompts(this.prompts_);
    });
  }

  setState(patch: Partial<RemoteState>) {
    this.state_ = {...this.state_, ...patch};
    this.onState_(this.state_);
  }

  addPrompt(prompt: Omit<SshPrompt, 'id'>) {
    this.prompts_ = [...this.prompts_, {...prompt, id: this.nextId_++}];
    this.onPrompts_(this.prompts_);
  }

  connect(destination: string): Promise<string> {
    this.setState({
      remote: true,
      host: destination,
      state: 'connecting',
      failure: '',
      detail: '',
      overriddenBy: '',
      removedExtensions: [],
    });
    setTimeout(() => this.setState({state: 'connected'}), 1200);
    return Promise.resolve('');
  }

  disconnect() {
    this.setState({remote: false});
  }

  reconnect() {
    this.setState({state: 'connecting', failure: '', detail: ''});
    setTimeout(() => this.setState({state: 'connected'}), 1200);
  }

  forgetHostKey() {
    console.info('mock forget host key');
    this.setState({savedKey: '', savedKeyFile: ''});
    this.reconnect();
  }

  reply(id: number, action: SshReplyAction, answer?: string):
      Promise<string> {
    console.info(`mock reply ${id} ${action}${answer ? ' (an answer)' : ''}`);
    if (!this.prompts_.some(prompt => prompt.id === id)) {
      return Promise.resolve('gone');
    }
    this.prompts_ = this.prompts_.filter(prompt => prompt.id !== id);
    this.onPrompts_(this.prompts_);
    return Promise.resolve('');
  }

  hosts(): Promise<string[]> {
    return Promise.resolve(HOSTS);
  }
}

export function createMockRemoteCore(): RemoteCore {
  const mock = new MockRemoteCore();
  (globalThis as unknown as {koanRemoteMock: MockRemoteCore}).koanRemoteMock =
      mock;
  return mock;
}
