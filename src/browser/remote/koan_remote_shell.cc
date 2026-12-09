// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_remote_shell.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/strings/string_util.h"
#include "koan/browser/remote/koan_ssh_command.h"
#include "koan/browser/remote/koan_ssh_text.h"

namespace koan::remote {

namespace {

// Caps for what goes to the shell: one line of ssh's (as AddSshStderrLine()
// keeps them), an extension's name, a host as typed.
constexpr size_t kMaxDetailBytes = 512;
constexpr size_t kMaxNameBytes = 256;
// The longest destination the shell may send; ParseSshDestination() decides
// the rest.
constexpr size_t kMaxDestinationBytes = 1024;

// The tunnel's prompt text as ssh built it for a password
// (sshconnect2.c userauth_passwd(): "%.30s@%.128s's password: "). A server's
// keyboard-interactive prompt starts with "(user@host) " instead, so this
// suffix on a text that doesn't start with '(' is ssh's own.
constexpr std::string_view kPasswordSuffix = "'s password:";

// The shell's prompt ids, for the whole browser process (the UI thread's):
// a new delegate (a new connection) never reuses one. They stay below what
// ParseShellSshReply() takes back.
int NextShellPromptId() {
  static int next_id = 0;
  if (next_id >= 1'000'000'000) {
    next_id = 0;
  }
  return ++next_id;
}

}  // namespace

RemoteShellState RemoteShellStateOf(const RemoteProfileStatus& status) {
  if (!status.available) {
    return RemoteShellState::kUnavailable;
  }
  if (status.overridden()) {
    return RemoteShellState::kOverridden;
  }
  if (!status.valid) {
    return RemoteShellState::kFailed;
  }
  switch (status.tunnel.state) {
    case SshTunnelState::kStopped:
      return RemoteShellState::kStopped;
    case SshTunnelState::kConnecting:
    case SshTunnelState::kNeedsInput:
      return RemoteShellState::kConnecting;
    case SshTunnelState::kConnected:
      // connected() also asks that nothing overrides; checked above.
      return RemoteShellState::kConnected;
    case SshTunnelState::kRetrying:
      return RemoteShellState::kReconnecting;
    case SshTunnelState::kFailed:
      return RemoteShellState::kFailed;
  }
  return RemoteShellState::kFailed;
}

std::string_view RemoteShellStateName(RemoteShellState state) {
  switch (state) {
    case RemoteShellState::kStopped:
      return "stopped";
    case RemoteShellState::kConnecting:
      return "connecting";
    case RemoteShellState::kConnected:
      return "connected";
    case RemoteShellState::kReconnecting:
      return "reconnecting";
    case RemoteShellState::kFailed:
      return "failed";
    case RemoteShellState::kOverridden:
      return "overridden";
    case RemoteShellState::kUnavailable:
      return "unavailable";
  }
  return "failed";
}

std::string_view SshFailureShellName(SshFailure failure) {
  switch (failure) {
    case SshFailure::kNone:
      return "";
    case SshFailure::kSshNotFound:
      return "ssh-not-found";
    case SshFailure::kLaunchFailed:
      return "launch-failed";
    case SshFailure::kNoHelperDir:
      return "no-helper-dir";
    case SshFailure::kSshTooOld:
      return "ssh-too-old";
    case SshFailure::kBadConfig:
      return "bad-config";
    case SshFailure::kHostNotFound:
      return "host-not-found";
    case SshFailure::kHostUnreachable:
      return "host-unreachable";
    case SshFailure::kAuthFailed:
      return "auth-failed";
    case SshFailure::kHostKeyChanged:
      return "host-key-changed";
    case SshFailure::kHostKeyNotVerified:
      return "host-key-not-verified";
    case SshFailure::kPortInUse:
      return "port-in-use";
    case SshFailure::kIpv6Only:
      return "ipv6-only";
    case SshFailure::kConnectionLost:
      return "connection-lost";
    case SshFailure::kCancelled:
      return "cancelled";
    case SshFailure::kNotConfirmed:
      return "not-confirmed";
    case SshFailure::kProxyCommandNotFound:
      return "proxy-command-not-found";
    case SshFailure::kNoSshAgent:
      return "no-ssh-agent";
    case SshFailure::kSshAgentEmpty:
      return "ssh-agent-empty";
    case SshFailure::kKeyFileUnreadable:
      return "key-file-unreadable";
    case SshFailure::kSshAgentKeysRefused:
      return "ssh-agent-keys-refused";
    case SshFailure::kSshFilesReplaced:
      return "ssh-files-replaced";
    case SshFailure::kUnknown:
      return "unknown";
  }
  return "unknown";
}

std::string_view SavedHostKeyShellName(SshSavedHostKey::Where where) {
  switch (where) {
    case SshSavedHostKey::Where::kKoanFile:
      return "koan";
    case SshSavedHostKey::Where::kUserFile:
      return "user";
    case SshSavedHostKey::Where::kUnknown:
      return "";
  }
  return "";
}

base::DictValue RemoteShellValue(const RemoteProfileStatus* status,
                                 bool available,
                                 bool off_the_record) {
  base::DictValue value;
  value.Set("remote", !!status);
  value.Set("available", available);
  // Incognito can't make its profile remote: that would change the regular
  // profile for good from a window meant to leave nothing behind.
  value.Set("canConnect", available && !off_the_record);
  if (!status) {
    return value;
  }
  const RemoteShellState state = RemoteShellStateOf(*status);
  value.Set("host", SanitizeSshText(status->host, kMaxDetailBytes,
                                    /*keep_newlines=*/false));
  value.Set("state", RemoteShellStateName(state));
  value.Set("waiting", status->tunnel.state == SshTunnelState::kNeedsInput &&
                           state == RemoteShellState::kConnecting);
  value.Set("valid", status->valid);
  const bool ended = state == RemoteShellState::kReconnecting ||
                     state == RemoteShellState::kFailed;
  value.Set("failure",
            ended ? SshFailureShellName(status->tunnel.failure) : "");
  value.Set("detail",
            ended ? SanitizeSshText(status->tunnel.detail, kMaxDetailBytes,
                                    /*keep_newlines=*/false)
                  : std::string());
  // A changed host key: which file holds the old key. "koan" (Koan's own
  // known_hosts, in the Flatpak: the dot offers to forget it), "user" (one
  // of the user's files, savedKeyFile, which Koan never changes), or "".
  const bool key_changed =
      ended && status->tunnel.failure == SshFailure::kHostKeyChanged;
  const SshSavedHostKey::Where where = key_changed
                                           ? status->tunnel.saved_key.where
                                           : SshSavedHostKey::Where::kUnknown;
  value.Set("savedKey", SavedHostKeyShellName(where));
  value.Set("savedKeyFile",
            where == SshSavedHostKey::Where::kUserFile
                ? SanitizeSshText(status->tunnel.saved_key.file,
                                  kMaxDetailBytes, /*keep_newlines=*/false)
                : std::string());
  value.Set("overriddenBy", ProxyOverrideName(status->overridden_by));
  base::ListValue removed;
  for (const RemovedExtension& extension : status->removed_extensions) {
    removed.Append(SanitizeSshText(
        extension.name.empty() ? extension.id : extension.name, kMaxNameBytes,
        /*keep_newlines=*/false));
  }
  value.Set("removedExtensions", std::move(removed));
  return value;
}

std::string_view SshPromptShellKind(const SshPrompt& prompt) {
  switch (prompt.kind) {
    case SshPromptKind::kHostKey:
      return "hostKey";
    case SshPromptKind::kConfirm:
      return "confirm";
    case SshPromptKind::kNotice:
      return "notice";
    case SshPromptKind::kSecret:
      break;
  }
  if (IsSshKeyPassphrasePrompt(prompt)) {
    return "passphrase";
  }
  const std::string_view text =
      base::TrimWhitespaceASCII(prompt.text, base::TRIM_ALL);
  if (!text.starts_with('(') && text.ends_with(kPasswordSuffix)) {
    return "password";
  }
  // A keyboard-interactive question: the server's words. "Password:" is the
  // usual PAM one; anything else (a verification code, a PIN) is a code.
  if (base::ToLowerASCII(text).find("password") != std::string::npos) {
    return "password";
  }
  return "code";
}

std::string_view RemoteConnectRefusalName(RemoteConnectRefusal refusal) {
  switch (refusal) {
    case RemoteConnectRefusal::kNone:
      return "";
    case RemoteConnectRefusal::kEmpty:
      return "empty";
    case RemoteConnectRefusal::kTooLong:
      return "too-long";
    case RemoteConnectRefusal::kOption:
      return "option";
    case RemoteConnectRefusal::kInvalid:
      return "invalid";
    case RemoteConnectRefusal::kIncognito:
      return "incognito";
    case RemoteConnectRefusal::kUnavailable:
      return "unavailable";
    case RemoteConnectRefusal::kOverridden:
      return "overridden";
  }
  return "invalid";
}

base::expected<std::string, RemoteConnectRefusal> ParseRemoteConnectArgs(
    const base::ListValue& args) {
  if (args.size() < 2 || !args[1].is_string()) {
    return base::unexpected(RemoteConnectRefusal::kInvalid);
  }
  if (args[1].GetString().size() > kMaxDestinationBytes) {
    return base::unexpected(RemoteConnectRefusal::kTooLong);
  }
  const std::string_view typed =
      base::TrimWhitespaceASCII(args[1].GetString(), base::TRIM_ALL);
  if (typed.empty()) {
    return base::unexpected(RemoteConnectRefusal::kEmpty);
  }
  if (typed.starts_with('-')) {
    return base::unexpected(RemoteConnectRefusal::kOption);
  }
  if (!ParseSshDestination(typed)) {
    return base::unexpected(RemoteConnectRefusal::kInvalid);
  }
  return std::string(typed);
}

std::string_view SshReplyRefusalName(SshReplyRefusal refusal) {
  switch (refusal) {
    case SshReplyRefusal::kNone:
      return "";
    case SshReplyRefusal::kInvalid:
      return "invalid";
    case SshReplyRefusal::kTooLong:
      return "too-long";
    case SshReplyRefusal::kGone:
      return "gone";
  }
  return "invalid";
}

ShellSshReply::ShellSshReply() = default;
ShellSshReply::ShellSshReply(ShellSshReply&&) = default;
ShellSshReply& ShellSshReply::operator=(ShellSshReply&&) = default;
ShellSshReply::~ShellSshReply() = default;

base::expected<ShellSshReply, SshReplyRefusal> ParseShellSshReply(
    const base::ListValue& args) {
  // [callbackId, id, action, answer?]
  if (args.size() < 3 || !args[2].is_string()) {
    return base::unexpected(SshReplyRefusal::kInvalid);
  }
  ShellSshReply reply;
  // JavaScript numbers reach here as an int when they fit, else a double.
  if (args[1].is_int()) {
    reply.id = args[1].GetInt();
  } else if (const std::optional<double> id = args[1].GetIfDouble();
             id && std::isfinite(*id) && *id == std::trunc(*id) && *id >= 1 &&
             *id <= 1e9) {
    reply.id = static_cast<int>(*id);
  } else {
    return base::unexpected(SshReplyRefusal::kInvalid);
  }
  if (reply.id < 1) {
    return base::unexpected(SshReplyRefusal::kInvalid);
  }
  const std::string& action = args[2].GetString();
  if (action == "answer") {
    if (args.size() < 4 || !args[3].is_string()) {
      return base::unexpected(SshReplyRefusal::kInvalid);
    }
    const std::string& answer = args[3].GetString();
    if (answer.size() > kMaxSshAnswerBytes) {
      return base::unexpected(SshReplyRefusal::kTooLong);
    }
    if (!IsValidSshSecret(answer)) {
      return base::unexpected(SshReplyRefusal::kInvalid);
    }
    reply.action = ShellSshReply::Action::kAnswer;
    reply.secret = SshSecret(answer);
  } else if (action == "cancel") {
    reply.action = ShellSshReply::Action::kCancel;
  } else if (action == "yes") {
    reply.action = ShellSshReply::Action::kYes;
  } else if (action == "no") {
    reply.action = ShellSshReply::Action::kNo;
  } else {
    return base::unexpected(SshReplyRefusal::kInvalid);
  }
  return reply;
}

ShellSshPromptDelegate::Waiting::Waiting() = default;
ShellSshPromptDelegate::Waiting::Waiting(Waiting&&) = default;
ShellSshPromptDelegate::Waiting& ShellSshPromptDelegate::Waiting::operator=(
    Waiting&&) = default;
ShellSshPromptDelegate::Waiting::~Waiting() = default;

ShellSshPromptDelegate::ShellSshPromptDelegate(
    base::RepeatingClosure on_changed)
    : on_changed_(std::move(on_changed)) {}

ShellSshPromptDelegate::~ShellSshPromptDelegate() = default;

void ShellSshPromptDelegate::ShowSshPrompt(int id,
                                           std::string_view destination,
                                           const SshPrompt& prompt,
                                           SshPromptReplyCallback reply) {
  Waiting waiting;
  waiting.id = NextShellPromptId();
  waiting.tunnel_id = id;
  waiting.destination = std::string(destination);
  waiting.prompt = prompt;
  waiting.reply = std::move(reply);
  prompts_.push_back(std::move(waiting));
  UpdateTimer();
  on_changed_.Run();
}

void ShellSshPromptDelegate::CancelSshPrompt(int id) {
  auto it = std::ranges::find(prompts_, id, &Waiting::tunnel_id);
  if (it == prompts_.end()) {
    return;
  }
  // Its reply is dropped unrun, as the interface asks.
  prompts_.erase(it);
  UpdateTimer();
  on_changed_.Run();
}

void ShellSshPromptDelegate::SetShellCount(int count) {
  shells_ = std::max(0, count);
  UpdateTimer();
}

bool ShellSshPromptDelegate::Reply(ShellSshReply reply) {
  auto it = std::ranges::find(prompts_, reply.id, &Waiting::id);
  if (it == prompts_.end() || !it->reply) {
    return false;  // Unknown, already answered, or a notice.
  }
  const SshPromptKind kind = it->prompt.kind;
  const bool secret = kind == SshPromptKind::kSecret;
  SshPromptReply answer;
  switch (reply.action) {
    case ShellSshReply::Action::kAnswer:
      if (!secret || !IsValidSshSecret(reply.secret.value())) {
        return false;
      }
      answer = SshPromptReply::WithSecret(std::move(reply.secret));
      break;
    case ShellSshReply::Action::kYes:
      if (secret) {
        return false;
      }
      answer = SshPromptReply::Yes();
      break;
    case ShellSshReply::Action::kNo:
      if (secret) {
        return false;
      }
      answer = SshPromptReply::No();
      break;
    case ShellSshReply::Action::kCancel:
      answer = secret ? SshPromptReply::Cancel() : SshPromptReply::No();
      break;
  }
  // Out of the queue before ssh hears the answer: the tunnel may ask the
  // next question or cancel others from inside the reply.
  SshPromptReplyCallback callback = std::move(it->reply);
  prompts_.erase(it);
  UpdateTimer();
  on_changed_.Run();
  std::move(callback).Run(std::move(answer));
  return true;
}

base::ListValue ShellSshPromptDelegate::Prompts() const {
  base::ListValue list;
  for (const Waiting& waiting : prompts_) {
    list.Append(
        base::DictValue()
            .Set("id", waiting.id)
            .Set("kind", SshPromptShellKind(waiting.prompt))
            .Set("host", SanitizeSshText(waiting.destination, kMaxDetailBytes,
                                         /*keep_newlines=*/false))
            // Already sanitized by the askpass server; again here,
            // with ssh's own cap, since it goes to the shell.
            .Set("text",
                 SanitizeSshText(waiting.prompt.text, kMaxSshPromptBytes,
                                 /*keep_newlines=*/true))
            .Set("fingerprint",
                 SanitizeSshText(waiting.prompt.fingerprint, kMaxDetailBytes,
                                 /*keep_newlines=*/false)));
  }
  return list;
}

void ShellSshPromptDelegate::UpdateTimer() {
  const bool needs_answer = std::ranges::any_of(
      prompts_, [](const Waiting& waiting) { return !!waiting.reply; });
  if (shells_ > 0 || !needs_answer) {
    no_shell_timer_.Stop();
    return;
  }
  if (!no_shell_timer_.IsRunning()) {
    no_shell_timer_.Start(FROM_HERE, kNoShellTimeout,
                          base::BindOnce(&ShellSshPromptDelegate::OnNoShell,
                                         base::Unretained(this)));
  }
}

void ShellSshPromptDelegate::OnNoShell() {
  if (shells_ > 0) {
    return;
  }
  // Every prompt that waits for an answer is refused at once: a secret is
  // cancelled (the tunnel kills ssh, which never sends an empty answer), a
  // question gets "no". Notices stay until ssh moves on.
  // Each with whether it is a secret.
  std::vector<std::pair<bool, SshPromptReplyCallback>> refused;
  for (auto it = prompts_.begin(); it != prompts_.end();) {
    if (!it->reply) {
      ++it;
      continue;
    }
    refused.emplace_back(it->prompt.kind == SshPromptKind::kSecret,
                         std::move(it->reply));
    it = prompts_.erase(it);
  }
  if (refused.empty()) {
    return;
  }
  on_changed_.Run();
  for (auto& [is_secret, reply] : refused) {
    std::move(reply).Run(is_secret ? SshPromptReply::Cancel()
                                   : SshPromptReply::No());
  }
}

}  // namespace koan::remote
