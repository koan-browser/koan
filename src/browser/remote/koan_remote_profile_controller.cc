// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/remote/koan_remote_profile_controller.h"

#include <utility>

#include "base/auto_reset.h"
#include "base/check.h"
#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/proxy_config/proxy_config_pref_names.h"
#include "koan/browser/remote/koan_ssh_askpass.h"
#include "koan/browser/remote/koan_ssh_command.h"
#include "koan/browser/remote/koan_ssh_tunnel_system_events.h"

namespace koan::remote {

namespace {

const char* StateName(SshTunnelState state) {
  switch (state) {
    case SshTunnelState::kStopped:
      return "stopped";
    case SshTunnelState::kConnecting:
      return "connecting";
    case SshTunnelState::kNeedsInput:
      return "needs input";
    case SshTunnelState::kConnected:
      return "connected";
    case SshTunnelState::kRetrying:
      return "retrying";
    case SshTunnelState::kFailed:
      return "failed";
  }
  return "unknown";
}

// The status of a profile with no tunnel: failed, nothing to retry.
SshTunnelStatus NoTunnelStatus() {
  SshTunnelStatus status;
  status.state = SshTunnelState::kFailed;
  return status;
}

// Watches the prefs that decide whether Koan's proxy is the effective one.
void WatchProxyPrefs(PrefChangeRegistrar& registrar,
                     const PrefService& prefs,
                     const base::RepeatingClosure& on_change) {
  registrar.Add(proxy_config::prefs::kProxy, on_change);
  registrar.Add(::prefs::kWebRTCIPHandlingPolicy, on_change);
  if (prefs.FindPreference(proxy_config::prefs::kProxyOverrideRules)) {
    registrar.Add(proxy_config::prefs::kProxyOverrideRules, on_change);
  }
}

}  // namespace

RemoteProfileStatus::RemoteProfileStatus() = default;
RemoteProfileStatus::RemoteProfileStatus(const RemoteProfileStatus&) = default;
RemoteProfileStatus& RemoteProfileStatus::operator=(
    const RemoteProfileStatus&) = default;
RemoteProfileStatus::~RemoteProfileStatus() = default;

bool RemoteProfileStatus::connected() const {
  return tunnel.state == SshTunnelState::kConnected &&
         overridden_by == ProxyOverride::kNone;
}

RemoteProfileController::Params::Params() = default;
RemoteProfileController::Params::Params(Params&&) = default;
RemoteProfileController::Params& RemoteProfileController::Params::operator=(
    Params&&) = default;
RemoteProfileController::Params::~Params() = default;

RemoteProfileController::RemoteProfileController(Params params)
    : prefs_(*params.prefs),
      platform_(params.platform),
      prompts_(std::move(params.prompts)),
      reload_failed_tabs_(std::move(params.reload_failed_tabs)),
      command_line_(params.command_line
                        ? *params.command_line
                        : *base::CommandLine::ForCurrentProcess()),
      system_events_(params.system_events) {
  CHECK(prompts_);
  status_.available = platform_ != nullptr;
  registrar_.Init(&prefs_.get());
  registrar_.Add(kRemotePref,
                 base::BindRepeating(&RemoteProfileController::OnSettingChanged,
                                     base::Unretained(this)));
  WatchProxyPrefs(registrar_, prefs_.get(),
                  base::BindRepeating(&RemoteProfileController::Update,
                                      base::Unretained(this)));
  ResetTunnel();
  Update();
}

RemoteProfileController::~RemoteProfileController() {
  stop_timer_.Stop();
  events_.reset();
  if (tunnel_) {
    tunnel_->RemoveObserver(this);
    // Stops ssh; its open prompts are cancelled through prompts_.
    tunnel_.reset();
  }
  registrar_.RemoveAll();
  otr_registrars_.clear();
  // At rest the prefs never name a live port.
  if (IsRemote(prefs_.get())) {
    WriteRemoteProxy(prefs_.get(), std::nullopt);
  } else {
    RestoreProxyPrefs(prefs_.get());
  }
}

base::CallbackListSubscription
RemoteProfileController::AddStatusChangedCallback(
    base::RepeatingClosure callback) {
  return status_callbacks_.Add(std::move(callback));
}

void RemoteProfileController::SetHasTabs(bool has_tabs) {
  has_tabs_ = has_tabs;
  if (!tunnel_) {
    return;
  }
  if (has_tabs) {
    stop_timer_.Stop();
    // A failed tunnel waits for the user's Reconnect (a changed host key, a
    // cancelled sign-in): it doesn't start again by itself.
    if (tunnel_->status().state == SshTunnelState::kStopped) {
      tunnel_->Start();
    }
    return;
  }
  if (tunnel_->status().state != SshTunnelState::kStopped &&
      !stop_timer_.IsRunning()) {
    stop_timer_.Start(FROM_HERE, kStopAfterLastTab,
                      base::BindOnce(&RemoteProfileController::StopTunnel,
                                     weak_factory_.GetWeakPtr()));
  }
}

void RemoteProfileController::Reconnect() {
  if (!tunnel_) {
    return;
  }
  if (tunnel_->status().state == SshTunnelState::kStopped ||
      tunnel_->status().state == SshTunnelState::kFailed) {
    tunnel_->Start();
  } else {
    tunnel_->Reconnect();
  }
}

void RemoteProfileController::AddOffTheRecordPrefs(PrefService* prefs) {
  CHECK(prefs);
  auto registrar = std::make_unique<PrefChangeRegistrar>();
  registrar->Init(prefs);
  WatchProxyPrefs(*registrar, *prefs,
                  base::BindRepeating(&RemoteProfileController::Update,
                                      base::Unretained(this)));
  otr_registrars_[prefs] = std::move(registrar);
  Update();
}

void RemoteProfileController::RemoveOffTheRecordPrefs(PrefService* prefs) {
  if (otr_registrars_.erase(prefs)) {
    Update();
  }
}

void RemoteProfileController::OnSshTunnelStatusChanged(
    const SshTunnelStatus& status) {
  const bool connected = status.state == SshTunnelState::kConnected;
  const bool connected_now = connected && !was_connected_;
  was_connected_ = connected;
  Update();
  if (connected_now && status_.connected() && reload_failed_tabs_) {
    // Posted: after the profile's network contexts took the new port.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, reload_failed_tabs_);
  }
}

void RemoteProfileController::OnSettingChanged() {
  // A profile that is no longer remote loses its controller (the owner
  // destroys it, and the destructor restores the prefs).
  if (!IsRemote(prefs_.get()) ||
      GetRemoteSshText(prefs_.get()) == status_.host) {
    return;
  }
  // A new host is a new tunnel. Until it is up the profile is on the DOWN
  // port, not the old tunnel's, which another program could take once ssh
  // is gone.
  ResetTunnel();
  Update();
  SetHasTabs(has_tabs_);
}

void RemoteProfileController::ResetTunnel() {
  stop_timer_.Stop();
  events_.reset();
  if (tunnel_) {
    tunnel_->RemoveObserver(this);
    tunnel_.reset();
  }
  was_connected_ = false;
  status_.host = GetRemoteSshText(prefs_.get());
  std::optional<SshDestination> destination = ParseSshDestination(status_.host);
  status_.valid = destination.has_value();
  if (!destination || !platform_) {
    status_.tunnel = NoTunnelStatus();
    if (!destination) {
      LOG(WARNING) << "Remote profile: \"" << status_.host
                   << "\" isn't an ssh destination; the profile stays "
                      "disconnected";
    } else {
      LOG(WARNING) << "Remote profile: no SSH tunnels here (Flatpak); the "
                      "profile stays disconnected";
    }
    return;
  }
  status_.tunnel = SshTunnelStatus();
  tunnel_ = std::make_unique<SshTunnel>(std::move(*destination), platform_,
                                        prompts_.get());
  tunnel_->AddObserver(this);
  if (system_events_) {
    events_ = std::make_unique<SshTunnelSystemEvents>(tunnel_.get());
  }
}

void RemoteProfileController::Update() {
  if (updating_) {
    return;  // Notified of Koan's own write.
  }
  base::AutoReset<bool> updating(&updating_, true);
  const SshTunnelState old_state = status_.tunnel.state;
  if (tunnel_) {
    status_.tunnel = tunnel_->status();
  }
  // Fail closed: any state but connected is the DOWN port.
  std::optional<uint16_t> live_port;
  if (tunnel_ && status_.tunnel.state == SshTunnelState::kConnected &&
      status_.tunnel.port != 0) {
    live_port = status_.tunnel.port;
  }
  WriteRemoteProxy(prefs_.get(), live_port);
  status_.pref_port = live_port.value_or(kDownPort);

  ProxyOverride overridden_by =
      FindProxyOverride(prefs_.get(), command_line_.get());
  for (const auto& [otr_prefs, registrar] : otr_registrars_) {
    if (overridden_by != ProxyOverride::kNone) {
      break;
    }
    overridden_by = FindProxyOverride(*otr_prefs, command_line_.get());
  }
  if (overridden_by != status_.overridden_by &&
      overridden_by != ProxyOverride::kNone) {
    LOG(WARNING) << "Remote profile " << status_.host
                 << ": its proxy is overridden by "
                 << ProxyOverrideName(overridden_by)
                 << "; its traffic may not go through the tunnel";
  }
  status_.overridden_by = overridden_by;

  if (status_.tunnel.state != old_state) {
    if (status_.tunnel.state == SshTunnelState::kFailed ||
        status_.tunnel.state == SshTunnelState::kRetrying) {
      LOG(WARNING) << "Remote profile " << status_.host << ": "
                   << StateName(status_.tunnel.state) << " ("
                   << static_cast<int>(status_.tunnel.failure) << ") "
                   << status_.tunnel.detail;
    } else {
      VLOG(1) << "Remote profile " << status_.host << ": "
              << StateName(status_.tunnel.state);
    }
  }
  Notify();
}

void RemoteProfileController::StopTunnel() {
  if (tunnel_) {
    tunnel_->Stop();
  }
}

void RemoteProfileController::Notify() {
  status_callbacks_.Notify();
}

CancellingSshPromptDelegate::CancellingSshPromptDelegate() = default;
CancellingSshPromptDelegate::~CancellingSshPromptDelegate() = default;

void CancellingSshPromptDelegate::ShowSshPrompt(int id,
                                                std::string_view destination,
                                                const SshPrompt& prompt,
                                                SshPromptReplyCallback reply) {
  if (!reply) {
    return;  // A notice has no answer.
  }
  LOG(WARNING) << "Remote profile " << destination
               << ": ssh asked a question and Koan has no prompt UI yet "
                  "(#445 slice 2); cancelled. Use a key in your ssh agent "
                  "and a known host key.";
  // A cancelled secret makes the tunnel kill ssh, so ssh never sends an
  // empty answer; a question gets "no". Posted: never inside the tunnel's
  // own call.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(std::move(reply), prompt.kind == SshPromptKind::kSecret
                                           ? SshPromptReply::Cancel()
                                           : SshPromptReply::No()));
}

void CancellingSshPromptDelegate::CancelSshPrompt(int id) {}

}  // namespace koan::remote
