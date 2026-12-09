// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_REMOTE_KOAN_REMOTE_SHELL_H_
#define KOAN_BROWSER_REMOTE_KOAN_REMOTE_SHELL_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "koan/browser/remote/koan_remote_profile_controller.h"
#include "koan/browser/remote/koan_ssh_askpass.h"

// What the shell sees of a remote profile (#445 slice 2), without Profile or
// WebUI, so it is unit tested: the "koan-remote" and "koan-ssh-prompts"
// events' values, the checks of the shell's commands' arguments (the shell is
// a renderer: nothing it sends is trusted), and the prompt delegate whose
// questions the shell answers. The glue is koan_remote_profiles.cc and
// koan_shell_events.cc. Note: .agents/notes/features/remote-profiles.md
namespace koan::remote {

// The state the shell's dot shows ("koan-remote" {state}).
enum class RemoteShellState {
  // Remote, no tunnel running (no tab yet, or the last one closed).
  kStopped,
  // ssh starts, signs in, or waits for the user's answer.
  kConnecting,
  kConnected,
  // ssh ended and the tunnel tries again by itself.
  kReconnecting,
  // ssh ended for a reason retrying can't fix; Reconnect tries again. Also a
  // host Koan can't use.
  kFailed,
  // A policy, a proxy switch, override rules or an extension Koan could not
  // remove holds the profile's proxy (RemoteProfileStatus::overridden_by).
  kOverridden,
  // Koan can't run a tunnel here (inside a Flatpak without the ssh-auth
  // socket).
  kUnavailable,
};

RemoteShellState RemoteShellStateOf(const RemoteProfileStatus& status);
// "stopped", "connecting", "connected", "reconnecting", "failed",
// "overridden", "unavailable".
std::string_view RemoteShellStateName(RemoteShellState state);
// The shell's name for a failure ("host-key-not-verified"); empty for kNone.
// The shell turns it into a sentence.
std::string_view SshFailureShellName(SshFailure failure);

// The shell's name for where a changed host key's old key is saved: "koan",
// "user", or "" for kUnknown.
std::string_view SavedHostKeyShellName(SshSavedHostKey::Where where);

// "koan-remote" for a window of a profile: {remote, available, canConnect}
// (koan_remote_profiles.cc adds {sandboxed}: inside the Flatpak),
// and while remote {host, state, waiting, failure, detail, savedKey,
// savedKeyFile, overriddenBy, removedExtensions: [name]}. `savedKey` is, for
// a changed host key, which known_hosts holds the old key: "koan" (Koan's
// own, which the dot can forget), "user" (`savedKeyFile`, one of the user's
// files), or "". `status` is null when the profile isn't remote.
// `available` is whether Koan can run tunnels here; `off_the_record` whether
// the window is Incognito (which can't make its profile remote). Every
// string that came from ssh or an extension is sanitized again here
// (SanitizeSshText()); the shell renders it as text.
base::DictValue RemoteShellValue(const RemoteProfileStatus* status,
                                 bool available,
                                 bool off_the_record);

// What the shell calls a prompt ("koan-ssh-prompts" [{kind}]): "passphrase"
// (ssh's own question for a key), "password", "code" (a keyboard-interactive
// question that doesn't say password: a one-time code or anything else the
// server asks), "hostKey", "confirm", "notice". Every secret is masked
// whatever the kind; the kind only picks the words around the field.
std::string_view SshPromptShellKind(const SshPrompt& prompt);

// Why the core refused "Connect over SSH"; the shell writes the sentence.
enum class RemoteConnectRefusal {
  kNone,
  // Nothing typed (or only spaces).
  kEmpty,
  // Longer than the core takes.
  kTooLong,
  // Starts with '-': ssh would read it as an option.
  kOption,
  // Not something ParseSshDestination() accepts (a space, a character a
  // host can't have, a bad port), or not a string.
  kInvalid,
  // From an Incognito window, which can't make its profile remote.
  kIncognito,
  // Koan can't run tunnels here (a Flatpak without the ssh-auth socket).
  kUnavailable,
  // The profile already uses this host and something else holds its proxy,
  // so reconnecting can't change anything.
  kOverridden,
};
// "" for kNone, else "empty", "too-long", "option", "invalid", "incognito",
// "unavailable", "overridden".
std::string_view RemoteConnectRefusalName(RemoteConnectRefusal refusal);

// "koanRemoteConnect" [callbackId, destination]: the destination, trimmed,
// if it is a string ParseSshDestination() accepts; else why not.
base::expected<std::string, RemoteConnectRefusal> ParseRemoteConnectArgs(
    const base::ListValue& args);

// Why the core didn't give a reply from the shell to ssh.
enum class SshReplyRefusal {
  kNone,
  // Malformed: a bad id or action, an empty answer or one with a line break.
  kInvalid,
  // An answer longer than ssh takes (kMaxSshAnswerBytes).
  kTooLong,
  // No such prompt waits (answered elsewhere, or ssh moved on), or the
  // action doesn't fit its kind.
  kGone,
};
// "" for kNone, else "invalid", "too-long", "gone".
std::string_view SshReplyRefusalName(SshReplyRefusal refusal);

// "koanSshReply" [callbackId, id, action, answer?]. `action` is "answer"
// (with the secret), "cancel", "yes" or "no".
struct ShellSshReply {
  enum class Action { kAnswer, kCancel, kYes, kNo };

  ShellSshReply();
  ShellSshReply(ShellSshReply&&);
  ShellSshReply& operator=(ShellSshReply&&);
  ~ShellSshReply();

  int id = 0;
  Action action = Action::kCancel;
  // kAnswer only: IsValidSshSecret().
  SshSecret secret;
};
// kInvalid for anything else (a missing or non-integer id, an unknown
// action, an answer that is empty or has a line break), kTooLong for an
// answer ssh can't take whole. The caller can't wipe the WebUI message's own
// copy of the answer; this copy is wiped when it goes (SshSecret).
base::expected<ShellSshReply, SshReplyRefusal> ParseShellSshReply(
    const base::ListValue& args);

// The prompt delegate of a remote profile whose questions the shell answers
// (it replaces slice 1's CancellingSshPromptDelegate). A prompt waits here,
// in the core, until the shell answers it, ssh moves on, or no shell listens
// for kNoShellTimeout: then a secret is cancelled (the tunnel kills ssh, so
// ssh never sends an empty answer) and a question gets "no". A shell that
// connects (a new window, or the shell reloaded after a crash) gets every
// waiting prompt again (Prompts()). Prompts queue in the order ssh asked;
// the shell shows the first. Secrets pass through and are never kept,
// logged or copied but into ssh's askpass answer.
class ShellSshPromptDelegate : public SshPromptDelegate {
 public:
  // How long a prompt waits with no shell listening: long enough for a
  // shell to reload, short enough that a window that is gone doesn't hold
  // ssh for good.
  static constexpr base::TimeDelta kNoShellTimeout = base::Seconds(15);

  // `on_changed` runs after every change of Prompts(). It may run inside the
  // tunnel's own call into this delegate, so it must only send the value
  // on, never call back into the tunnel or destroy this delegate.
  explicit ShellSshPromptDelegate(base::RepeatingClosure on_changed);
  ShellSshPromptDelegate(const ShellSshPromptDelegate&) = delete;
  ShellSshPromptDelegate& operator=(const ShellSshPromptDelegate&) = delete;
  ~ShellSshPromptDelegate() override;

  // SshPromptDelegate:
  void ShowSshPrompt(int id,
                     std::string_view destination,
                     const SshPrompt& prompt,
                     SshPromptReplyCallback reply) override;
  void CancelSshPrompt(int id) override;

  // How many shells listen (windows of the profile, Incognito's included).
  // Zero starts the kNoShellTimeout clock for prompts that need an answer;
  // more than zero stops it.
  void SetShellCount(int count);

  // The shell's answer. False, and nothing happens, when no prompt has that
  // id or the action doesn't fit its kind (an answer to a question, yes to a
  // secret, anything to a notice). Cancel is "no" for a question.
  bool Reply(ShellSshReply reply);

  // "koan-ssh-prompts": [{id, kind, host, text, fingerprint}], oldest first.
  // `host` is the destination as the user typed it; `text` and
  // `fingerprint` are ssh's (sanitized, untrusted).
  base::ListValue Prompts() const;
  size_t size() const { return prompts_.size(); }

 private:
  struct Waiting {
    Waiting();
    Waiting(Waiting&&);
    Waiting& operator=(Waiting&&);
    ~Waiting();

    // Koan's id for the shell (unique in the browser process, so a reply
    // that crosses "Stop using" and a new connection can't name a new
    // prompt), the tunnel's.
    int id = 0;
    int tunnel_id = 0;
    std::string destination;
    SshPrompt prompt;
    // Null for a notice.
    SshPromptReplyCallback reply;
  };

  void UpdateTimer();
  void OnNoShell();

  const base::RepeatingClosure on_changed_;
  std::vector<Waiting> prompts_;
  int shells_ = 0;
  base::OneShotTimer no_shell_timer_;
};

}  // namespace koan::remote

#endif  // KOAN_BROWSER_REMOTE_KOAN_REMOTE_SHELL_H_
