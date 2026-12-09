// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// The shell's interface to the core for SSH remote profiles (#445): the
// window's profile's remote state ("koan-remote") and ssh's prompts waiting
// for an answer ("koan-ssh-prompts"), and the commands. The core owns all of
// it (src/browser/remote/koan_remote_shell.h): this keeps only the last
// values it sent. Text from ssh (prompts, error lines) and extension names
// are untrusted: they are rendered as Lit text, never markup.
// Note: .agents/notes/features/remote-profiles.md

// TODO(koan): shell events and commands move to Mojo with the core API
// (shell/AGENTS.md); today they ride WebUIMessageHandler.
// eslint-disable-next-line no-restricted-imports
import {addWebUiListener, sendWithPromise} from '//resources/js/cr.js';

export type RemoteStateName = 'stopped'|'connecting'|'connected'|
    'reconnecting'|'failed'|'overridden'|'unavailable';

export interface RemoteState {
  // The profile has an ssh host.
  remote: boolean;
  // Koan can run tunnels here (not inside a Flatpak whose sandbox lacks the
  // ssh-auth socket).
  available: boolean;
  // Inside Koan's Flatpak: some words differ there (only keys an SSH agent
  // holds can be used, and the sandbox sees only ~/.ssh/config and
  // ~/.ssh/known_hosts).
  sandboxed?: boolean;
  // This window can make its profile remote (not Incognito, and available).
  canConnect: boolean;
  // While remote:
  host?: string;
  state?: RemoteStateName;
  // ssh waits for the user's answer.
  waiting?: boolean;
  // While reconnecting or failed: why (koan_remote_shell.cc's names), and
  // ssh's last line.
  failure?: string;
  detail?: string;
  // For 'host-key-changed': which known_hosts holds the old key. 'koan' is
  // Koan's own (in the Flatpak), which forgetHostKey() can clear; 'user' is
  // one of the user's files (savedKeyFile), which Koan never changes.
  savedKey?: ''|'koan'|'user';
  savedKeyFile?: string;
  // 'policy' | 'extension' | 'command line' | 'override rules' | ''.
  overriddenBy?: string;
  // Extensions whose control of the proxy Koan removed.
  removedExtensions?: string[];
}

export type SshPromptKind =
    'passphrase'|'password'|'code'|'hostKey'|'confirm'|'notice';

export interface SshPrompt {
  id: number;
  kind: SshPromptKind;
  // The destination as the user typed it.
  host: string;
  // ssh's question, sanitized in the core but untrusted.
  text: string;
  // hostKey: "SHA256:..." if ssh printed it.
  fingerprint: string;
}

export type SshReplyAction = 'answer'|'cancel'|'yes'|'no';

// The longest answer ssh takes (kMaxSshAnswerBytes in koan_ssh_askpass.h),
// in bytes of UTF-8.
export const MAX_SSH_ANSWER_BYTES = 1023;

export const DIRECT: RemoteState =
    {remote: false, available: true, canConnect: false};

export interface RemoteCore {
  // Runs `onState` and `onPrompts` with every value the core sends.
  listen(
      onState: (state: RemoteState) => void,
      onPrompts: (prompts: SshPrompt[]) => void): void;
  // '' when the profile is now remote with `destination`, else why not
  // (connectRefusalText()).
  connect(destination: string): Promise<string>;
  disconnect(): void;
  reconnect(): void;
  // "Forget the saved key for <host>": the core removes the host from its
  // own known_hosts (only while savedKey is 'koan') and reconnects.
  forgetHostKey(): void;
  // '' when ssh got the answer, else why not (replyRefusalText()).
  reply(id: number, action: SshReplyAction, answer?: string): Promise<string>;
  // The Host aliases of the user's ssh config.
  hosts(): Promise<string[]>;
}

/* eslint-disable no-restricted-properties */
class WebUiRemoteCore implements RemoteCore {
  listen(
      onState: (state: RemoteState) => void,
      onPrompts: (prompts: SshPrompt[]) => void) {
    addWebUiListener('koan-remote', onState);
    addWebUiListener('koan-ssh-prompts', onPrompts);
  }

  connect(destination: string): Promise<string> {
    return sendWithPromise<string>('koanRemoteConnect', destination);
  }

  disconnect() {
    chrome.send('koanRemoteDisconnect');
  }

  reconnect() {
    chrome.send('koanRemoteReconnect');
  }

  forgetHostKey() {
    chrome.send('koanRemoteForgetHostKey');
  }

  reply(id: number, action: SshReplyAction, answer?: string):
      Promise<string> {
    // The answer goes straight to the core, which hands it to ssh and keeps
    // nothing; the shell doesn't keep it either.
    return answer === undefined ?
        sendWithPromise<string>('koanSshReply', id, action) :
        sendWithPromise<string>('koanSshReply', id, action, answer);
  }

  hosts(): Promise<string[]> {
    return sendWithPromise<string[]>('koanSshHosts');
  }
}
/* eslint-enable no-restricted-properties */

let core: RemoteCore = new WebUiRemoteCore();

export function remoteCore(): RemoteCore {
  return core;
}

// Development only (remote_mock.ts): a stand-in core for looking at the
// shell's remote UI on a binary built without it.
export function setRemoteCoreForDevelopment(mock: RemoteCore) {
  core = mock;
}

// What the Flatpak's failures have in common.
const AGENT_ONLY = 'Koan in the Flatpak can only use keys your SSH agent holds';

// The words for a failure (the core's names), after the old build's
// (DescribeFailure() in koan_space_tunnels.cc at old-build-final).
// `sandboxed`: inside Koan's Flatpak. `savedKey` and `savedKeyFile`: for a
// changed host key, which file holds the old one (RemoteState).
export function failureText(
    failure: string, state: RemoteStateName|undefined, sandboxed = false,
    savedKey = '', savedKeyFile = ''): string {
  switch (failure) {
    case 'ssh-not-found':
      return sandboxed ? 'Koan can’t use the Flatpak runtime’s ssh' :
                         'ssh isn’t installed (Koan runs /usr/bin/ssh)';
    case 'launch-failed':
      return 'Koan couldn’t start ssh';
    case 'no-helper-dir':
      return 'Koan can’t ask for passwords here: its temporary folder is ' +
          'mounted noexec, so ssh isn’t started';
    case 'ssh-too-old':
      return 'ssh is too old (OpenSSH 8.7 or later is needed)';
    case 'bad-config':
      return 'ssh doesn’t accept the host or your ssh config';
    case 'host-not-found':
      return sandboxed ?
          'The host name wasn’t found. In the Flatpak ssh sees ' +
              '~/.ssh/config but not the files it Includes' :
          'The host name wasn’t found';
    case 'host-unreachable':
      return 'The host doesn’t answer';
    case 'auth-failed':
      return sandboxed ? `The host refused the sign-in. ${AGENT_ONLY}` :
                         'The host refused the sign-in';
    case 'no-ssh-agent':
      return `${AGENT_ONLY}, and none is reachable. ` +
          'Start your agent, add your key with ssh-add, then restart Koan';
    case 'ssh-agent-empty':
      return `${AGENT_ONLY}, and it holds none: add yours with ssh-add, ` +
          'then reconnect';
    case 'key-file-unreadable':
      return 'Your ssh config names a key file the Flatpak can’t read. ' +
          `${AGENT_ONLY}: add that key with ssh-add, then reconnect`;
    case 'ssh-agent-keys-refused':
      return 'The host refused the keys your SSH agent holds. ' +
          `${AGENT_ONLY}: add the right one with ssh-add, then reconnect`;
    case 'ssh-files-replaced':
      return 'Your ~/.ssh/config or known_hosts was replaced after Koan ' +
          'started, and the Flatpak still shows Koan the old copy. Restart ' +
          'Koan so it reads your current ssh files';
    case 'proxy-command-not-found':
      return sandboxed ?
          'Your ssh config’s ProxyCommand runs a program that Koan’s ' +
              'Flatpak doesn’t have' :
          'Your ssh config’s ProxyCommand runs a program that isn’t ' +
              'installed';
    case 'host-key-changed':
      if (savedKey === 'koan') {
        return 'The host’s key has changed: it may not be your host. ' +
            'The old key is the one you trusted in Koan. If you know the ' +
            'host was reinstalled, forget the saved key and connect again';
      }
      if (savedKey === 'user' && savedKeyFile) {
        return 'The host’s key has changed: it may not be your host. ' +
            `The old key is in your file ${savedKeyFile}, which Koan ` +
            'doesn’t change. Check the host, then remove the old key from ' +
            'that file in a terminal (ssh-keygen -R)';
      }
      return 'The host’s key has changed: it may not be your host. ' +
          'Check it in a terminal before you connect again';
    case 'host-key-not-verified':
      return 'The host’s key wasn’t trusted';
    case 'port-in-use':
      return 'Another program took the tunnel’s local port';
    case 'ipv6-only':
      return 'Your ssh config limits this host to IPv6; the tunnel needs ' +
          '127.0.0.1';
    case 'connection-lost':
      return 'The connection was lost';
    case 'cancelled':
      return 'Sign-in cancelled';
    case 'not-confirmed':
      return state === 'reconnecting' ?
          'The host or the network didn’t answer in time' :
          'ssh signed in but didn’t open the tunnel in time';
    case '':
      return '';
    default:
      return 'ssh stopped';
  }
}

// failureText() for a state's failure.
export function stateFailureText(state: RemoteState): string {
  return failureText(
      state.failure ?? '', state.state, state.sandboxed, state.savedKey,
      state.savedKeyFile);
}

// Whether the dot offers "Forget the saved key for <host>": the host's key
// changed and the old one is in Koan's own known_hosts.
export function canForgetHostKey(state: RemoteState): boolean {
  return state.state === 'failed' && state.failure === 'host-key-changed' &&
      state.savedKey === 'koan';
}

// One line for the dot's tooltip and the menu: what the state means now.
export function stateText(state: RemoteState): string {
  switch (state.state) {
    case 'connected':
      return 'Connected';
    case 'connecting':
      return state.waiting ? 'Waiting for you to sign in' : 'Connecting…';
    case 'stopped':
      return 'Not connected (it connects when a tab opens)';
    case 'reconnecting':
      return `Reconnecting: ${stateFailureText(state)}`;
    case 'failed':
      return state.failure ?
          `Can’t connect: ${stateFailureText(state)}` :
          'Can’t connect: that isn’t a host ssh can use';
    case 'overridden':
      return `Not used: ${overrideText(state.overriddenBy ?? '')}`;
    case 'unavailable':
      return state.sandboxed ?
          'Not connected: the Flatpak can’t reach your SSH agent' :
          'SSH isn’t available for this profile';
    default:
      return '';
  }
}

export function overrideText(by: string): string {
  switch (by) {
    case 'policy':
      return 'a policy sets this profile’s proxy';
    case 'extension':
      return 'an extension Koan couldn’t stop sets this profile’s proxy';
    case 'command line':
      return 'a proxy switch on Koan’s command line sets the proxy';
    case 'override rules':
      return 'proxy override rules set this profile’s proxy';
    default:
      return 'something else sets this profile’s proxy';
  }
}

// A quick check before the core's: what ssh can never take as a host, by
// the core's names for it ('' when it may be one). The core decides
// (ParseRemoteConnectArgs()); this only gives the message at once.
export function sshHostProblem(text: string): string {
  const host = text.trim();
  if (!host) {
    return 'empty';
  }
  if (new TextEncoder().encode(text).length > 1024) {
    return 'too-long';
  }
  if (host.startsWith('-')) {
    return 'option';
  }
  return /\s/.test(host) ? 'invalid' : '';
}

// Why Connect was refused (the core's names, koan_remote_shell.h's
// RemoteConnectRefusal), as a sentence. `state` is the window's profile's.
export function connectRefusalText(refusal: string, state: RemoteState):
    string {
  switch (refusal) {
    case 'empty':
      return 'Type a host to connect to.';
    case 'too-long':
      return 'That host is too long for ssh.';
    case 'option':
      return 'A host can’t start with “-”: ssh would read it as an option.';
    case 'incognito':
      return 'An Incognito window can’t connect its profile. Use a ' +
          'window of the profile instead.';
    case 'unavailable':
      return unavailableText(state);
    case 'overridden':
      return `This profile already uses this host, but ${
          overrideText(state.overriddenBy ?? '')}.`;
    default:
      return 'That isn’t a host ssh can connect to. Use host, user@host ' +
          'or user@host:port, without spaces.';
  }
}

// Why Koan can't run a tunnel for this window's profile, as a sentence: in
// the Flatpak, the sandbox lacks the SSH agent socket (the manifest's
// --socket=ssh-auth, or an override took it away).
export function unavailableText(state: RemoteState): string {
  return state.sandboxed ?
      'SSH isn’t available: this Flatpak can’t reach your SSH agent, ' +
          'because its ssh-auth permission is off. Turn it on with ' +
          '“flatpak override --user --socket=ssh-auth dev.koan.Koan” ' +
          'and restart Koan.' :
      'SSH isn’t available for this profile.';
}

// Why an answer didn't reach ssh (the core's names, SshReplyRefusal), as a
// sentence; the prompt shows again with it.
export function replyRefusalText(refusal: string): string {
  switch (refusal) {
    case 'too-long':
      return `That answer is too long: ssh takes at most ${
          MAX_SSH_ANSWER_BYTES} bytes.`;
    case 'invalid':
      return 'ssh can’t take that answer. Try again.';
    default:
      return 'Koan couldn’t give that answer to ssh. Try again.';
  }
}

// Whether ssh can take `answer` whole.
export function answerTooLong(answer: string): boolean {
  return new TextEncoder().encode(answer).length > MAX_SSH_ANSWER_BYTES;
}
