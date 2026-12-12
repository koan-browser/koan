// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_REMOTE_KOAN_REMOTE_PROFILE_SHELL_H_
#define KOAN_BROWSER_REMOTE_KOAN_REMOTE_PROFILE_SHELL_H_

#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/values.h"
#include "koan/browser/remote/koan_remote_shell.h"

class Profile;

// A window's shell and its profile's SSH remote (#445 slice 2): the state
// the dot shows, ssh's prompts, and the shell's commands. Defined in
// koan_remote_profiles.cc, which owns the profiles' controllers; the WebUI
// side is koan_shell_events.cc. The values' shapes are koan_remote_shell.h's.
// Note: .agents/notes/features/remote-profiles.md
namespace koan {

class RemoteProfileShell {
 public:
  virtual ~RemoteProfileShell() = default;

  // "koan-remote" (RemoteShellValue()).
  virtual base::Value State() const = 0;
  // "koan-ssh-prompts" (ShellSshPromptDelegate::Prompts()): every prompt
  // that waits, for a shell that has just connected too.
  virtual base::Value Prompts() const = 0;

  // "Connect over SSH": makes the profile remote with `destination` (already
  // checked, ParseRemoteConnectArgs()), or reconnects when it already is, to
  // that host. Else why not, and nothing changes: from an Incognito window,
  // where Koan can't run tunnels, for a destination the setting refuses, or
  // for the profile's own host while something else holds its proxy.
  virtual remote::RemoteConnectRefusal Connect(
      const std::string& destination) = 0;
  // "Stop using <host>": the profile is direct again, with the proxy and
  // WebRTC values it had before, at once.
  virtual void Disconnect() = 0;
  virtual void Reconnect() = 0;
  // "Forget the saved key for <host>": only while the tunnel failed because
  // the host's key changed and the old key is in Koan's own known_hosts
  // (inside the Flatpak; RemoteShellValue()'s savedKey "koan"). Removes that
  // host from Koan's file, never from the user's, then reconnects, so ssh
  // asks about the new key in the usual dialog. Nothing otherwise.
  virtual void ForgetHostKey() = 0;
  // An answer to a prompt ("koanSshReply"'s arguments). kNone when ssh got
  // it; else why not (ParseShellSshReply(), or kGone when no such prompt
  // waits).
  virtual remote::SshReplyRefusal Reply(const base::ListValue& args) = 0;
};

// The link for a window of `profile` (its Incognito's included) while the
// shell listens. `on_state` and `on_prompts` run when State() or Prompts()
// change. Destroying the link stops them; while no link of the profile
// exists, waiting prompts are refused after a while
// (ShellSshPromptDelegate::kNoShellTimeout).
std::unique_ptr<RemoteProfileShell> ConnectRemoteProfileShell(
    Profile* profile,
    base::RepeatingClosure on_state,
    base::RepeatingClosure on_prompts);

// The Host aliases of the user's ssh config for the "Connect over SSH"
// picker (ReadSshConfigHosts(), or the file --koan-ssh-config names), read
// off the UI thread; none where Koan can't run tunnels. Calls made while a
// read is under way share its result, so a shell can't start more than one
// read at a time. On the UI thread.
void ListSshConfigHosts(
    base::OnceCallback<void(std::vector<std::string>)> callback);

}  // namespace koan

#endif  // KOAN_BROWSER_REMOTE_KOAN_REMOTE_PROFILE_SHELL_H_
