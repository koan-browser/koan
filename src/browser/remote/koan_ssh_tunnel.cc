// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_ssh_tunnel.h"

#include <algorithm>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "koan/browser/remote/koan_ssh_command.h"

namespace koan::remote {

SshFailure SshTunnelPlatform::Process::RefineFailure(
    SshFailure failure,
    const std::vector<std::string>& lines) const {
  return failure;
}

bool SshTunnelPlatform::Process::IsRetryable(SshFailure failure) const {
  return IsRetryableSshFailure(failure);
}

SshSavedHostKey SshTunnelPlatform::Process::SavedHostKey() const {
  return SshSavedHostKey();
}

SshTunnelPlatform::ProcessCallbacks::ProcessCallbacks() = default;
SshTunnelPlatform::ProcessCallbacks::ProcessCallbacks(ProcessCallbacks&&) =
    default;
SshTunnelPlatform::ProcessCallbacks&
SshTunnelPlatform::ProcessCallbacks::operator=(ProcessCallbacks&&) = default;
SshTunnelPlatform::ProcessCallbacks::~ProcessCallbacks() = default;

SshTunnelStatus::SshTunnelStatus() = default;
SshTunnelStatus::SshTunnelStatus(const SshTunnelStatus&) = default;
SshTunnelStatus& SshTunnelStatus::operator=(const SshTunnelStatus&) = default;
SshTunnelStatus::~SshTunnelStatus() = default;

SshTunnel::SshTunnel(SshDestination destination,
                     SshTunnelPlatform* platform,
                     SshPromptDelegate* prompts)
    : destination_(std::move(destination)),
      destination_text_(SshDestinationToString(destination_)),
      platform_(platform),
      prompts_(prompts) {
  CHECK(IsValidSshHost(destination_.host));
  CHECK(platform_);
  CHECK(prompts_);
}

SshTunnel::~SshTunnel() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CancelPrompts();
}

void SshTunnel::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void SshTunnel::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

void SshTunnel::Start() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (status_.state != SshTunnelState::kStopped &&
      status_.state != SshTunnelState::kFailed) {
    return;
  }
  ResetBackoff();
  BeginAttempt();
}

void SshTunnel::Stop() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  ++attempt_;
  process_.reset();
  retry_timer_.Stop();
  probe_timer_.Stop();
  confirm_timer_.Stop();
  CancelPrompts();
  ResetBackoff();
  status_ = SshTunnelStatus();
  Notify();
}

void SshTunnel::Reconnect() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (status_.state == SshTunnelState::kStopped) {
    return;
  }
  ResetBackoff();
  BeginAttempt();
}

void SshTunnel::OnSuspend() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  suspended_ = true;
  // A retry waits for the resume, and the time asleep doesn't count against
  // a connecting attempt.
  retry_timer_.Stop();
  confirm_timer_.Stop();
}

void SshTunnel::OnResume() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  suspended_ = false;
  if (status_.state == SshTunnelState::kRetrying) {
    ResetBackoff();
    BeginAttempt();
    return;
  }
  if (WatchdogRuns()) {
    StartConfirmTimer();
  }
  RestartIfStale();
}

void SshTunnel::OnNetworkChanged() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (suspended_) {
    return;
  }
  if (status_.state == SshTunnelState::kRetrying) {
    ResetBackoff();
    BeginAttempt();
    return;
  }
  RestartIfStale();
}

void SshTunnel::ResetBackoff() {
  backoff_failures_ = 0;
  immediate_port_retries_ = 0;
  status_.failed_attempts = 0;
}

void SshTunnel::RestartIfStale() {
  if (status_.state == SshTunnelState::kConnected && !needed_input_) {
    BeginAttempt();
  }
}

void SshTunnel::SetState(SshTunnelState state) {
  status_.state = state;
  if (state != SshTunnelState::kConnected) {
    status_.port = 0;
  }
  if (state != SshTunnelState::kRetrying) {
    status_.next_attempt = base::TimeTicks();
  }
  if (state != SshTunnelState::kRetrying && state != SshTunnelState::kFailed) {
    status_.failure = SshFailure::kNone;
    status_.detail.clear();
  }
  if (state != SshTunnelState::kNeedsInput) {
    status_.prompt.reset();
  }
}

void SshTunnel::Notify() {
  // A copy: an observer may change the tunnel.
  const SshTunnelStatus status = status_;
  for (Observer& observer : observers_) {
    observer.OnSshTunnelStatusChanged(status);
  }
}

void SshTunnel::BeginAttempt() {
  ++attempt_;
  process_.reset();
  retry_timer_.Stop();
  probe_timer_.Stop();
  confirm_timer_.Stop();
  CancelPrompts();
  stderr_lines_.clear();
  status_.saved_key = SshSavedHostKey();
  forward_ = ForwardState::kWaiting;
  needed_input_ = false;
  cancelled_ = false;
  connected_at_ = base::TimeTicks();
  port_ = 0;
  ready_token_.clear();
  if (suspended_) {
    // Wait for OnResume().
    SetState(SshTunnelState::kRetrying);
    Notify();
    return;
  }
  const int attempt = attempt_;
  SetState(SshTunnelState::kConnecting);
  Notify();
  if (attempt != attempt_) {
    return;  // An observer stopped or restarted the tunnel.
  }
  platform_->PickPort(last_port_,
                      base::BindOnce(&SshTunnel::OnPortPicked,
                                     weak_factory_.GetWeakPtr(), attempt));
}

void SshTunnel::OnPortPicked(int attempt, std::optional<uint16_t> port) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (attempt != attempt_) {
    return;
  }
  if (!port) {
    EndAttempt(SshFailure::kPortInUse, std::string());
    return;
  }
  port_ = *port;
  ready_token_ = NewSshReadyToken();
  SshTunnelPlatform::ProcessCallbacks callbacks;
  callbacks.on_stderr_line = base::BindRepeating(
      &SshTunnel::OnStderrLine, weak_factory_.GetWeakPtr(), attempt);
  callbacks.on_prompt = base::BindRepeating(
      &SshTunnel::OnPrompt, weak_factory_.GetWeakPtr(), attempt);
  callbacks.on_exit =
      base::BindOnce(&SshTunnel::OnExit, weak_factory_.GetWeakPtr(), attempt);
  process_ = platform_->Launch(destination_, port_, ready_token_,
                               std::move(callbacks));
  if (attempt == attempt_ && process_ &&
      status_.state == SshTunnelState::kConnecting) {
    StartConfirmTimer();
  }
}

bool SshTunnel::WatchdogRuns() const {
  if (!process_) {
    return false;
  }
  // A notice ("touch your key") waits for nothing Koan could answer: if ssh
  // stalls after it, nothing would end the attempt.
  return status_.state == SshTunnelState::kConnecting ||
         (status_.state == SshTunnelState::kNeedsInput && status_.prompt &&
          status_.prompt->kind == SshPromptKind::kNotice);
}

void SshTunnel::StartConfirmTimer() {
  if (suspended_) {
    return;
  }
  confirm_timer_.Start(
      FROM_HERE, kConfirmTimeout,
      base::BindOnce(&SshTunnel::OnConfirmTimeout, base::Unretained(this)));
}

void SshTunnel::OnConfirmTimeout() {
  if (!WatchdogRuns()) {
    return;
  }
  EndAttempt(SshFailure::kNotConfirmed, SshFailureDetail(stderr_lines_));
}

void SshTunnel::OnStderrLine(int attempt, std::string line) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (attempt != attempt_) {
    return;
  }
  AddSshStderrLine(stderr_lines_, line);
  OnForwardLine(ReadSshForwardLine(line, port_, ready_token_));
}

void SshTunnel::OnForwardLine(SshForwardLine line) {
  if (!process_ || line == SshForwardLine::kOther) {
    return;
  }
  if (line == SshForwardLine::kAuthenticated) {
    // ssh's own line comes after the server's banner and prompts, and after
    // a ProxyJump's: whatever looked like a forward line before it wasn't
    // ssh's. Once the port is ssh's, nothing undoes that.
    if (forward_ != ForwardState::kListening) {
      forward_ = ForwardState::kAuthenticated;
    }
    return;
  }
  if (forward_ == ForwardState::kWaiting) {
    return;  // The server's (or a ProxyCommand's) text, not ssh's.
  }
  switch (line) {
    case SshForwardLine::kOther:
    case SshForwardLine::kAuthenticated:
      return;
    case SshForwardLine::kBinding:
      if (forward_ == ForwardState::kAuthenticated) {
        forward_ = ForwardState::kBinding;
      }
      return;
    case SshForwardLine::kFailed:
      // ssh would carry on without the forward (ExitOnForwardFailure=no, so
      // that the user's own forwards can fail harmlessly). Even after the
      // ready line: the port isn't ssh's.
      EndAttempt(SshFailure::kPortInUse, SshFailureDetail(stderr_lines_));
      return;
    case SshForwardLine::kUnsupported:
      // "AddressFamily inet6": no port would do, and the only fix is the
      // user's config.
      EndAttempt(SshFailure::kIpv6Only, SshFailureDetail(stderr_lines_));
      return;
    case SshForwardLine::kReady:
      // Without kBinding first, Koan's -D wasn't set up (the watchdog ends
      // the attempt).
      if (forward_ == ForwardState::kBinding) {
        forward_ = ForwardState::kListening;
        Probe();
      }
      return;
  }
}

void SshTunnel::OnPrompt(int attempt,
                         SshPrompt prompt,
                         SshPromptReplyCallback reply) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (attempt != attempt_ || !process_) {
    return;  // Dropping `reply` answers nothing; the helper is killed.
  }
  // ssh asks one question at a time: a new one ends any notice.
  CancelPrompts();
  const SshPromptKind kind = prompt.kind;
  if (kind == SshPromptKind::kNotice) {
    // The watchdog keeps running through a notice, which has no answer that
    // could restart it, with a fresh kConfirmTimeout for the touch and for
    // what ssh does after it.
    StartConfirmTimer();
  } else {
    // The user's time doesn't count; the watchdog starts again once they
    // answer.
    confirm_timer_.Stop();
  }
  needed_input_ = true;
  const int id = next_prompt_id_++;
  shown_prompts_.push_back(id);
  SetState(SshTunnelState::kNeedsInput);
  status_.prompt = prompt;
  Notify();
  if (attempt != attempt_) {
    return;  // An observer stopped or restarted the tunnel.
  }
  if (kind == SshPromptKind::kNotice) {
    prompts_->ShowSshPrompt(id, destination_text_, prompt,
                            SshPromptReplyCallback());
    return;
  }
  prompts_->ShowSshPrompt(
      id, destination_text_, prompt,
      base::BindOnce(&SshTunnel::OnPromptReply, weak_factory_.GetWeakPtr(),
                     attempt, id, kind, std::move(reply)));
}

void SshTunnel::OnPromptReply(int attempt,
                              int prompt_id,
                              SshPromptKind kind,
                              SshPromptReplyCallback reply,
                              SshPromptReply answer) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  std::erase(shown_prompts_, prompt_id);
  if (attempt != attempt_ || !process_) {
    return;  // `answer` is wiped when dropped.
  }
  if (kind == SshPromptKind::kSecret &&
      (!answer.accepted || !IsValidSshSecret(answer.secret.value()))) {
    // The user meant stop. `reply` is dropped unanswered: any answer that
    // isn't the secret (even the helper failing) makes ssh send an empty one,
    // a failed login for the server's lockout count. Ending the attempt kills
    // ssh (and the helper) instead, before it can.
    cancelled_ = true;
    EndAttempt(SshFailure::kCancelled, std::string());
    return;
  }
  // A rejected host key makes ssh exit with "Host key verification failed."
  // before it authenticates (sshconnect.c confirm(), check_host_key()).
  std::move(reply).Run(std::move(answer));
  if (status_.state == SshTunnelState::kNeedsInput) {
    SetState(SshTunnelState::kConnecting);
    StartConfirmTimer();
    Notify();
  }
}

void SshTunnel::OnExit(int attempt, int exit_code) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (attempt != attempt_) {
    return;
  }
  const bool was_connected = status_.state == SshTunnelState::kConnected;
  SshFailure failure =
      cancelled_ ? SshFailure::kCancelled
                 : ClassifySshExit(stderr_lines_, exit_code, was_connected);
  std::optional<bool> retryable;
  if (process_ && !cancelled_) {
    failure = process_->RefineFailure(failure, stderr_lines_);
    retryable = process_->IsRetryable(failure);
    if (failure == SshFailure::kHostKeyChanged) {
      status_.saved_key = process_->SavedHostKey();
    }
  }
  EndAttempt(failure, SshFailureDetail(stderr_lines_), retryable);
}

void SshTunnel::ScheduleProbe() {
  probe_timer_.Start(FROM_HERE, kProbeInterval,
                     base::BindOnce(&SshTunnel::Probe, base::Unretained(this)));
}

void SshTunnel::Probe() {
  if (!process_ || forward_ != ForwardState::kListening ||
      status_.state == SshTunnelState::kConnected) {
    return;
  }
  platform_->ProbeSocks(port_,
                        base::BindOnce(&SshTunnel::OnProbeResult,
                                       weak_factory_.GetWeakPtr(), attempt_));
}

void SshTunnel::OnProbeResult(int attempt, bool ready) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (attempt != attempt_ || !process_) {
    return;
  }
  if (!ready) {
    ScheduleProbe();
    return;
  }
  CancelPrompts();  // A notice ("touch your key") is over.
  confirm_timer_.Stop();
  last_port_ = port_;
  connected_at_ = base::TimeTicks::Now();
  immediate_port_retries_ = 0;
  // backoff_failures_ stays until the connection proves stable (EndAttempt()):
  // a tunnel that drops right after connecting keeps backing off.
  SetState(SshTunnelState::kConnected);
  status_.port = port_;
  status_.failed_attempts = 0;
  Notify();
}

void SshTunnel::EndAttempt(SshFailure failure,
                           std::string detail,
                           std::optional<bool> retryable_override) {
  ++attempt_;
  process_.reset();
  probe_timer_.Stop();
  confirm_timer_.Stop();
  CancelPrompts();
  if (!connected_at_.is_null() &&
      base::TimeTicks::Now() - connected_at_ >= kStableConnection) {
    backoff_failures_ = 0;
  }
  connected_at_ = base::TimeTicks();
  // A watchdog timeout before ssh authenticated is the network's or the
  // server's (DNS after a network change, a captive portal, a slow ProxyJump):
  // retried, like an unreachable host. After it, ssh never printed the ready
  // line, which retrying won't fix.
  const bool retryable =
      retryable_override.value_or(IsRetryableSshFailure(failure)) ||
      (failure == SshFailure::kNotConfirmed &&
       forward_ == ForwardState::kWaiting);
  if (!retryable) {
    SetState(SshTunnelState::kFailed);
    status_.failure = failure;
    status_.detail = std::move(detail);
    Notify();
    return;
  }
  ++backoff_failures_;
  ++status_.failed_attempts;
  base::TimeDelta delay = RetryDelay();
  if (failure == SshFailure::kPortInUse) {
    last_port_.reset();  // Someone else has it now.
    if (immediate_port_retries_ < kMaxImmediatePortRetries) {
      ++immediate_port_retries_;
      delay = base::TimeDelta();
    }
  }
  SetState(SshTunnelState::kRetrying);
  status_.failure = failure;
  status_.detail = std::move(detail);
  status_.next_attempt = base::TimeTicks::Now() + delay;
  // Before Notify(): an observer may Stop() the tunnel, which stops the timer.
  if (!suspended_) {
    retry_timer_.Start(
        FROM_HERE, delay,
        base::BindOnce(&SshTunnel::BeginAttempt, base::Unretained(this)));
  }
  Notify();
}

void SshTunnel::CancelPrompts() {
  std::vector<int> shown = std::move(shown_prompts_);
  shown_prompts_.clear();
  for (int id : shown) {
    prompts_->CancelSshPrompt(id);
  }
}

base::TimeDelta SshTunnel::RetryDelay() const {
  base::TimeDelta delay = kFirstRetryDelay;
  for (int i = 1; i < backoff_failures_ && delay < kMaxRetryDelay; ++i) {
    delay *= 2;
  }
  return std::min(delay, kMaxRetryDelay);
}

}  // namespace koan::remote
