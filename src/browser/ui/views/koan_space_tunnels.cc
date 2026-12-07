// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/ui/views/koan_space_tunnels.h"

#include <unistd.h>

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/timer/timer.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/dialogs/browser_dialogs.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/page_type.h"
#include "koan/browser/containers/koan_container_partition.h"
#include "koan/browser/containers/koan_container_proxies.h"
#include "koan/browser/containers/koan_container_proxy.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_profile_proxy.h"
#include "koan/browser/profiles/koan_real_profiles.h"
#include "koan/browser/remote/koan_ssh_askpass.h"
#include "koan/browser/remote/koan_ssh_command.h"
#include "koan/browser/remote/koan_ssh_failure.h"
#include "koan/browser/remote/koan_ssh_tunnel.h"
#include "koan/browser/remote/koan_ssh_tunnel_platform_posix.h"
#include "koan/browser/remote/koan_ssh_tunnel_system_events.h"
#include "koan/browser/ui/views/koan_space_profile_menu.h"
#include "koan/browser/ui/views/koan_spaces.h"
#include "koan/browser/ui/views/koan_workspaces.h"
#include "ui/base/base_window.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/views/widget/widget.h"

namespace koan {

namespace {

const char kUserDataKey[] = "koan-space-tunnels";

DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kSshSecretFieldId);
DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kSshRefuseButtonId);
DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kSshHostFieldId);

bool HasSpaceProfiles(Profile* profile) {
  return profile && !profile->IsOffTheRecord() && profile->IsRegularProfile();
}

// Whether `profile`'s tunnels include its real profiles' (#795): it is the
// host of Koan's windows, with kKoanRealProfiles on. Their tabs are in its
// windows, and its windows ask ssh's questions.
bool HostsRealProfiles(Profile* profile) {
  return real_profiles::IsEnabled() && real_profiles::DirOf(profile).empty();
}

// Runs `visit` for each window whose tabs `profile`'s tunnels count: its
// own, and with real profiles each loaded Koan profile's (its popups and app
// windows, #751; its other tabs are in the host's windows).
template <typename Visit>
void ForEachTunnelWindow(Profile* profile, Visit visit) {
  std::vector<Profile*> profiles = {profile};
  if (HostsRealProfiles(profile)) {
    for (const real_profiles::KoanProfile& listed :
         real_profiles::GetProfiles()) {
      if (Profile* loaded = real_profiles::GetLoadedProfile(listed.dir)) {
        profiles.push_back(loaded);
      }
    }
  }
  for (Profile* each : profiles) {
    ProfileBrowserCollection::GetForProfile(each)->ForEach(visit);
  }
}

// The tunnel `contents` uses, by KoanSpaceTunnels' key: its user
// container's (Serialize()d), else its real profile's folder; empty for
// none.
std::string TunnelKeyOf(content::WebContents* contents) {
  if (std::optional<containers::ContainerId> container =
          containers::ContainerOf(contents)) {
    return containers::Serialize(*container);
  }
  return real_profiles::IsEnabled()
             ? real_profiles::DirOf(
                   Profile::FromBrowserContext(contents->GetBrowserContext()))
             : std::string();
}

// What a failure means to the user, for a tunnel that is `retrying` or has
// failed. ssh's own line is DescribeDetail().
std::u16string DescribeFailure(remote::SshFailure failure, bool retrying) {
  using remote::SshFailure;
  switch (failure) {
    case SshFailure::kNone:
      return u"Not connected";
    case SshFailure::kSshNotFound:
      return u"ssh isn't installed (Koan runs /usr/bin/ssh)";
    case SshFailure::kLaunchFailed:
      return u"Koan couldn't start ssh (is the disk full?)";
    case SshFailure::kNoHelperDir:
      return u"Koan can't ask for passwords here: its temporary folder is "
             u"mounted noexec, so ssh isn't started (it would send an empty "
             u"password)";
    case SshFailure::kSshTooOld:
      return u"ssh is too old (OpenSSH 8.7 or later is needed)";
    case SshFailure::kBadConfig:
      return u"ssh doesn't accept the host or your ssh config";
    case SshFailure::kHostNotFound:
      return u"The host name wasn't found";
    case SshFailure::kHostUnreachable:
      return u"The host doesn't answer";
    case SshFailure::kAuthFailed:
      return u"The host refused the sign-in";
    case SshFailure::kHostKeyChanged:
      return u"The host's key has changed: it may not be your host. "
             u"Check it in a terminal before you connect again";
    case SshFailure::kHostKeyNotVerified:
      return u"The host's key wasn't trusted";
    case SshFailure::kPortInUse:
      return u"Another program took the tunnel's local port";
    case SshFailure::kIpv6Only:
      return u"Your ssh config limits this host to IPv6 (AddressFamily "
             u"inet6); the tunnel needs 127.0.0.1";
    case SshFailure::kConnectionLost:
      return u"The connection was lost";
    case SshFailure::kCancelled:
      return u"Sign-in cancelled";
    case SshFailure::kNotConfirmed: {
      const std::u16string seconds = base::NumberToString16(
          remote::SshTunnel::kConfirmTimeout.InSeconds());
      // Retried only before ssh signed in (SshTunnel::kConfirmTimeout).
      if (retrying) {
        return base::StrCat({u"The host or the network didn't answer within ",
                             seconds, u" seconds"});
      }
      return base::StrCat(
          {u"Koan couldn't confirm the tunnel: ssh signed in "
           u"but didn't open it within ",
           seconds, u" seconds"});
    }
    case SshFailure::kUnknown:
      return u"ssh stopped";
  }
  return u"ssh stopped";
}

// "Connect over SSH…" (ShowSpaceRemoteDialog()).
class RemoteDialogDelegate : public ui::DialogModelDelegate {
 public:
  // For `container`, or with kKoanRealProfiles for the real profile
  // `profile_dir` (#795).
  RemoteDialogDelegate(base::WeakPtr<KoanWorkspaceController> controller,
                       tab_groups::TabGroupId space,
                       std::optional<containers::ContainerId> container,
                       std::string profile_dir)
      : controller_(std::move(controller)),
        space_(space),
        container_(std::move(container)),
        profile_dir_(std::move(profile_dir)) {}

  void OnSave() {
    if (!controller_) {
      return;
    }
    const std::u16string typed =
        dialog_model()->GetTextfieldByUniqueId(kSshHostFieldId)->text();
    const std::string text = base::UTF16ToUTF8(typed);
    std::optional<containers::ProxySetting> setting;
    if (text.find_first_not_of(" \t") != std::string::npos) {
      std::optional<std::string> host = containers::CanonicalSshHost(text);
      if (!host) {
        // Asked again, after this dialog has closed.
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE,
            base::BindOnce(
                [](base::WeakPtr<KoanWorkspaceController> controller,
                   tab_groups::TabGroupId space, std::u16string typed) {
                  if (controller) {
                    ShowSpaceRemoteDialog(controller.get(), space, typed,
                                          /*invalid=*/true);
                  }
                },
                controller_, space_, typed));
        return;
      }
      setting = containers::ProxySetting{.ssh = std::move(*host)};
    }
    if (!profile_dir_.empty()) {
      real_profiles::ProfileProxy::SetProxySetting(profile_dir_, setting);
      return;
    }
    if (container_) {
      Profile* profile = controller_->browser_view()->GetProfile();
      containers::ContainerProxies::For(profile)->SetProxySetting(*container_,
                                                                  setting);
    }
  }

 private:
  base::WeakPtr<KoanWorkspaceController> controller_;
  const tab_groups::TabGroupId space_;
  const std::optional<containers::ContainerId> container_;
  const std::string profile_dir_;
};

}  // namespace

void ShowSpaceRemoteDialog(KoanWorkspaceController* controller,
                           const tab_groups::TabGroupId& space,
                           const std::u16string& typed,
                           bool invalid) {
  BrowserView* browser_view = controller->browser_view();
  if (!browser_view->GetWidget()) {
    return;
  }
  Profile* profile = browser_view->GetProfile();
  const std::optional<containers::ContainerId> container =
      containers::SpaceContainerFromString(
          controller->GetSpaceContainer(space));
  // What it connects: the Space's real profile (#795), else its user
  // container; its name and proxy.
  std::string profile_dir;
  std::string name;
  std::optional<containers::ProxySetting> proxy;
  if (real_profiles::IsEnabled()) {
    if (std::optional<real_profiles::KoanProfile> listed =
            real_profiles::FindProfile(controller->GetSpaceProfile(space))) {
      profile_dir = listed->dir;
      name = listed->name;
      proxy = real_profiles::ProfileProxy::ProxySettingOf(profile_dir);
    }
  }
  bool found = !profile_dir.empty();
  if (!found && container) {
    for (containers::UserContainer& candidate : GetUserContainers(profile)) {
      if (candidate.id == *container) {
        name = candidate.name;
        proxy = candidate.proxy;
        found = true;
      }
    }
  }
  if (!found) {
    ui::DialogModel::Builder builder;
    builder.SetTitle(u"Give this Space a profile first")
        .AddParagraph(ui::DialogModelLabel(
            u"A Space connects over SSH through its profile, so that its "
            u"cookies and its connection stay apart from the other Spaces'. "
            u"Choose Set Profile in the Space's menu, then Connect over SSH "
            u"again."))
        .AddOkButton(base::DoNothing());
    chrome::ShowBrowserModal(browser_view->browser(), builder.Build());
    return;
  }
  const std::u16string current = proxy && proxy->is_ssh()
                                     ? base::UTF8ToUTF16(proxy->ssh)
                                     : std::u16string();
  auto delegate = std::make_unique<RemoteDialogDelegate>(
      controller->GetWeakPtr(), space,
      profile_dir.empty() ? container : std::nullopt, profile_dir);
  RemoteDialogDelegate* raw = delegate.get();
  ui::DialogModel::Builder builder(std::move(delegate));
  builder
      .SetTitle(
          base::StrCat({u"Connect “", base::UTF8ToUTF16(name), u"” over SSH"}))
      .AddParagraph(ui::DialogModelLabel(
          u"The profile's tabs go through an SSH tunnel to this host, so "
          u"localhost is the host's. Give it as you would to ssh: box, "
          u"me@203.0.113.5, or a Host from your ~/.ssh/config; your own keys, "
          u"agent and config apply. While the tunnel is down, nothing in the "
          u"profile loads. Leave it empty to connect directly."));
  if (proxy && !proxy->is_ssh()) {
    builder.AddParagraph(ui::DialogModelLabel(
        base::StrCat({u"It goes through ", base::UTF8ToUTF16(proxy->server),
                      u" now; a host replaces that."})));
  }
  if (KoanSpaceTunnels::IsSandboxed()) {
    builder.AddParagraph(ui::DialogModelLabel(
        u"In the Flatpak, Koan can't run the tunnel: the sandbox can't use "
        u"your ssh config, keys or agent. The profile stays disconnected."));
  }
  if (invalid) {
    builder.AddParagraph(ui::DialogModelLabel(
        u"That isn't a host ssh can connect to. Use host, user@host or "
        u"user@host:port, without spaces or options."));
  }
  builder
      .AddTextfield(
          kSshHostFieldId, u"SSH host", invalid ? typed : current,
          ui::DialogModelTextfield::Params().SetAccessibleName(u"SSH host"))
      .AddOkButton(
          base::BindOnce(&RemoteDialogDelegate::OnSave, base::Unretained(raw)),
          ui::DialogModel::Button::Params().SetLabel(u"Save"))
      .AddCancelButton(base::DoNothing())
      .SetInitiallyFocusedField(kSshHostFieldId);
  chrome::ShowBrowserModal(browser_view->browser(), builder.Build());
}

KoanSpaceTunnels::Status::Status() = default;
KoanSpaceTunnels::Status::Status(const Status&) = default;
KoanSpaceTunnels::Status& KoanSpaceTunnels::Status::operator=(const Status&) =
    default;
KoanSpaceTunnels::Status::~Status() = default;

// One profile's tunnel, its prompts and its stop timer.
class KoanSpaceTunnels::Entry : public remote::SshTunnel::Observer,
                                public remote::SshPromptDelegate {
 public:
  // `platform` null: no tunnels here (the Flatpak), the entry is failed.
  // `key`: whose tunnel it is (KoanSpaceTunnels' key).
  Entry(KoanSpaceTunnels* owner,
        std::string key,
        std::string host,
        remote::SshTunnelPlatform* platform)
      : owner_(owner), key_(std::move(key)), host_(host) {
    std::optional<remote::SshDestination> destination =
        remote::ParseSshDestination(host_);
    // The setting was read canonical, so it parses.
    if (platform && destination) {
      tunnel_ = std::make_unique<remote::SshTunnel>(std::move(*destination),
                                                    platform, this);
      tunnel_->AddObserver(this);
      events_ = std::make_unique<remote::SshTunnelSystemEvents>(tunnel_.get());
    }
  }
  Entry(const Entry&) = delete;
  Entry& operator=(const Entry&) = delete;
  ~Entry() override {
    stop_timer_.Stop();
    // The system events point at the tunnel; the tunnel (stopping ssh) may
    // still cancel its prompts here, so it goes while the entry is whole.
    events_.reset();
    if (tunnel_) {
      tunnel_->RemoveObserver(this);
    }
    tunnel_.reset();
    CloseAllPrompts();
  }

  const std::string& key() const { return key_; }
  const std::string& host() const { return host_; }

  Status GetStatus() const {
    Status status;
    status.host = host_;
    if (tunnel_) {
      status.tunnel = tunnel_->status();
    } else {
      status.available = false;
      status.tunnel.state = remote::SshTunnelState::kFailed;
    }
    return status;
  }

  bool connected() const {
    return tunnel_ &&
           tunnel_->status().state == remote::SshTunnelState::kConnected;
  }
  uint16_t port() const { return tunnel_ ? tunnel_->status().port : 0; }

  void SetHasTabs(bool has_tabs) {
    if (!tunnel_) {
      return;
    }
    if (has_tabs) {
      stop_timer_.Stop();
      // A failed tunnel waits for the user's Reconnect (a changed host key,
      // a cancelled sign-in): it doesn't start again by itself.
      if (tunnel_->status().state == remote::SshTunnelState::kStopped) {
        tunnel_->Start();
      }
      return;
    }
    if (tunnel_->status().state != remote::SshTunnelState::kStopped &&
        !stop_timer_.IsRunning()) {
      stop_timer_.Start(FROM_HERE, kStopAfterLastTab,
                        base::BindOnce(&remote::SshTunnel::Stop,
                                       base::Unretained(tunnel_.get())));
    }
  }

  void Reconnect() {
    if (!tunnel_) {
      return;
    }
    if (tunnel_->status().state == remote::SshTunnelState::kStopped ||
        tunnel_->status().state == remote::SshTunnelState::kFailed) {
      tunnel_->Start();
    } else {
      tunnel_->Reconnect();
    }
  }

  // remote::SshTunnel::Observer:
  void OnSshTunnelStatusChanged(
      const remote::SshTunnelStatus& status) override {
    const bool connected_now =
        status.state == remote::SshTunnelState::kConnected;
    const bool newly = connected_now && !was_connected_;
    was_connected_ = connected_now;
    owner_->OnEntryChanged(this, newly);
  }

  // remote::SshPromptDelegate:
  void ShowSshPrompt(int id,
                     std::string_view destination,
                     const remote::SshPrompt& prompt,
                     remote::SshPromptReplyCallback reply) override {
    Profile* profile = owner_->profile_;
    BrowserWindowInterface* browser =
        profile ? ProfileBrowserCollection::GetForProfile(profile)
                      ->GetLastActiveBrowser()
                : nullptr;
    if (!browser) {
      // No window to ask in: no, or for a secret, a cancel (which ends the
      // attempt without an answer).
      if (reply) {
        std::move(reply).Run(remote::SshPromptReply::Cancel());
      }
      return;
    }
    const std::u16string host = base::UTF8ToUTF16(destination);
    // ssh's text is sanitized but untrusted (a server's keyboard-interactive
    // prompt): plain text, in quotes.
    const std::u16string text =
        base::StrCat({u"“", base::UTF8ToUTF16(prompt.text), u"”"});
    ui::DialogModel::Builder builder;
    const auto answer = [](base::WeakPtr<Entry> entry, int id, bool accepted) {
      if (entry) {
        entry->Answer(id, accepted);
      }
    };
    switch (prompt.kind) {
      case remote::SshPromptKind::kSecret:
        builder.SetTitle(base::StrCat({u"Sign in to ", host}))
            .AddParagraph(ui::DialogModelLabel(
                u"ssh asks for this to connect the Space's profile. Koan "
                u"passes it to ssh and doesn't keep it."))
            .AddParagraph(ui::DialogModelLabel(text));
#if BUILDFLAG(IS_MAC)
        // The tunnel runs ssh with UseKeychain=yes (BuildSshTunnelArgv()),
        // so Apple's ssh saves a passphrase that works in the login Keychain.
        if (remote::IsSshKeyPassphrasePrompt(prompt)) {
          builder.AddParagraph(ui::DialogModelLabel(
              u"macOS saves the passphrase in your login Keychain once it "
              u"works, so you shouldn’t be asked again."));
        }
#endif
        builder.AddPasswordField(kSshSecretFieldId, u"", u"Answer", u"")
            .AddOkButton(
                base::BindOnce(answer, weak_factory_.GetWeakPtr(), id, true),
                ui::DialogModel::Button::Params().SetLabel(u"Sign In"))
            .AddCancelButton(
                base::BindOnce(answer, weak_factory_.GetWeakPtr(), id, false))
            .SetInitiallyFocusedField(kSshSecretFieldId);
        break;
      case remote::SshPromptKind::kHostKey:
        builder.SetTitle(base::StrCat({u"Trust ", host, u"?"}))
            .AddParagraph(ui::DialogModelLabel(
                u"Koan hasn't connected to this host before. Connect only if "
                u"this is the fingerprint of your host's key (on the host: "
                u"ssh-keygen -lf /etc/ssh/ssh_host_ed25519_key.pub)."));
        if (!prompt.fingerprint.empty()) {
          builder.AddParagraph(
              ui::DialogModelLabel(base::UTF8ToUTF16(prompt.fingerprint)));
        }
        builder.AddParagraph(ui::DialogModelLabel(text))
            .AddOkButton(
                base::BindOnce(answer, weak_factory_.GetWeakPtr(), id, true),
                ui::DialogModel::Button::Params().SetLabel(
                    u"Trust and Connect"))
            .AddCancelButton(
                base::BindOnce(answer, weak_factory_.GetWeakPtr(), id, false),
                ui::DialogModel::Button::Params()
                    .SetLabel(u"Don’t Connect")
                    .SetId(kSshRefuseButtonId))
            .SetInitiallyFocusedField(kSshRefuseButtonId)
            .OverrideDefaultButton(ui::mojom::DialogButton::kNone);
        break;
      case remote::SshPromptKind::kConfirm:
        builder.SetTitle(base::StrCat({host, u" asks"}))
            .AddParagraph(ui::DialogModelLabel(text))
            .AddOkButton(
                base::BindOnce(answer, weak_factory_.GetWeakPtr(), id, true),
                ui::DialogModel::Button::Params().SetLabel(u"Yes"))
            .AddCancelButton(
                base::BindOnce(answer, weak_factory_.GetWeakPtr(), id, false),
                ui::DialogModel::Button::Params().SetLabel(u"No").SetId(
                    kSshRefuseButtonId))
            .SetInitiallyFocusedField(kSshRefuseButtonId)
            .OverrideDefaultButton(ui::mojom::DialogButton::kNone);
        break;
      case remote::SshPromptKind::kNotice:
        // No answer: it closes when ssh moves on.
        builder.SetTitle(base::StrCat({u"Connecting to ", host}))
            .AddParagraph(ui::DialogModelLabel(text))
            .AddCancelButton(
                base::BindOnce(answer, weak_factory_.GetWeakPtr(), id, false),
                ui::DialogModel::Button::Params().SetLabel(u"Hide"));
        break;
    }
    builder.SetCloseActionCallback(
        base::BindOnce(answer, weak_factory_.GetWeakPtr(), id, false));
    std::unique_ptr<ui::DialogModel> model = builder.Build();
    OpenPrompt& open = prompts_[id];
    open.kind = prompt.kind;
    open.model = model.get();
    open.reply = std::move(reply);
    views::Widget* widget = chrome::ShowBrowserModal(browser, std::move(model));
    auto it = prompts_.find(id);
    if (it != prompts_.end() && widget) {
      it->second.widget = widget->GetWeakPtr();
    }
    if (ui::BaseWindow* window = browser->GetWindow()) {
      window->FlashFrame(true);
    }
  }

  void CancelSshPrompt(int id) override {
    auto it = prompts_.find(id);
    if (it == prompts_.end()) {
      return;
    }
    OpenPrompt open = std::move(it->second);
    prompts_.erase(it);
    open.reply.Reset();
    Close(open);
  }

 private:
  struct OpenPrompt {
    remote::SshPromptKind kind = remote::SshPromptKind::kNotice;
    raw_ptr<ui::DialogModel> model = nullptr;
    base::WeakPtr<views::Widget> widget;
    remote::SshPromptReplyCallback reply;
  };

  void Answer(int id, bool accepted) {
    auto it = prompts_.find(id);
    if (it == prompts_.end()) {
      return;
    }
    OpenPrompt open = std::move(it->second);
    prompts_.erase(it);
    if (open.reply) {
      remote::SshPromptReply reply;
      if (!accepted) {
        reply = remote::SshPromptReply::Cancel();
      } else if (open.kind == remote::SshPromptKind::kSecret) {
        ui::DialogModelPasswordField* field =
            open.model
                ? open.model->GetPasswordFieldByUniqueId(kSshSecretFieldId)
                : nullptr;
        reply = remote::SshPromptReply::WithSecret(remote::SshSecret(
            field ? base::UTF16ToUTF8(field->text()) : std::string()));
      } else {
        reply = remote::SshPromptReply::Yes();
      }
      std::move(open.reply).Run(std::move(reply));
    }
    Close(open);
  }

  static void Close(OpenPrompt& open) {
    open.model = nullptr;
    if (open.widget && !open.widget->IsClosed()) {
      open.widget->Close();
    }
  }

  void CloseAllPrompts() {
    std::map<int, OpenPrompt> prompts = std::move(prompts_);
    prompts_.clear();
    for (auto& [id, open] : prompts) {
      open.reply.Reset();
      Close(open);
    }
  }

  const raw_ptr<KoanSpaceTunnels> owner_;
  const std::string key_;
  const std::string host_;
  bool was_connected_ = false;
  std::map<int, OpenPrompt> prompts_;
  base::OneShotTimer stop_timer_;
  // The tunnel calls this entry (prompts) until it goes, so it goes first;
  // the system events point at the tunnel, so they go before it.
  std::unique_ptr<remote::SshTunnel> tunnel_;
  std::unique_ptr<remote::SshTunnelSystemEvents> events_;
  base::WeakPtrFactory<Entry> weak_factory_{this};
};

// static
KoanSpaceTunnels* KoanSpaceTunnels::For(Profile* profile) {
  if (!HasSpaceProfiles(profile)) {
    return nullptr;
  }
  if (KoanSpaceTunnels* tunnels = Find(profile)) {
    return tunnels;
  }
  auto tunnels = std::make_unique<KoanSpaceTunnels>(profile);
  KoanSpaceTunnels* raw = tunnels.get();
  profile->SetUserData(kUserDataKey, std::move(tunnels));
  raw->ScheduleRecount();
  return raw;
}

// static
KoanSpaceTunnels* KoanSpaceTunnels::Find(Profile* profile) {
  return HasSpaceProfiles(profile) ? static_cast<KoanSpaceTunnels*>(
                                         profile->GetUserData(kUserDataKey))
                                   : nullptr;
}

// static
void KoanSpaceTunnels::TabsChanged(Profile* profile) {
  if (KoanSpaceTunnels* tunnels = For(profile)) {
    tunnels->ScheduleRecount();
  }
}

// static
bool KoanSpaceTunnels::IsSandboxed() {
  // Flatpak puts /.flatpak-info in every sandbox. (access(), not
  // base::PathExists(): this runs on the UI thread, once.)
  static const bool sandboxed = access("/.flatpak-info", F_OK) == 0;
  return sandboxed;
}

KoanSpaceTunnels::KoanSpaceTunnels(Profile* profile) : profile_(profile) {
  profile_observation_.Observe(profile);
  registrar_.Init(profile->GetPrefs());
  registrar_.Add(prefs::kUserContainers,
                 base::BindRepeating(&KoanSpaceTunnels::ScheduleRecount,
                                     base::Unretained(this)));
  if (HostsRealProfiles(profile)) {
    // The real profiles' proxy settings (#795).
    local_state_registrar_.Init(g_browser_process->local_state());
    local_state_registrar_.Add(
        prefs::kRealProfiles,
        base::BindRepeating(&KoanSpaceTunnels::ScheduleRecount,
                            base::Unretained(this)));
  }
}

KoanSpaceTunnels::~KoanSpaceTunnels() {
  // The tunnels stop (ssh is killed) before the platform goes.
  entries_.clear();
}

std::optional<KoanSpaceTunnels::Status> KoanSpaceTunnels::StatusFor(
    const std::string& key) const {
  auto it = entries_.find(key);
  if (it == entries_.end()) {
    return std::nullopt;
  }
  return it->second->GetStatus();
}

void KoanSpaceTunnels::Reconnect(const std::string& key) {
  auto it = entries_.find(key);
  if (it != entries_.end()) {
    it->second->Reconnect();
  }
}

void KoanSpaceTunnels::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void KoanSpaceTunnels::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

// static
std::u16string KoanSpaceTunnels::DescribeState(const Status& status) {
  if (!status.available) {
    return u"SSH tunnels aren't available in the Flatpak: the sandbox can't "
           u"use your ssh config, keys or agent. Run ssh -D 1080 <host> in a "
           u"terminal and give the profile the proxy socks5://127.0.0.1:1080 "
           u"instead. Nothing loads in this profile until then.";
  }
  using remote::SshTunnelState;
  switch (status.tunnel.state) {
    case SshTunnelState::kStopped:
      return u"Not connected (it connects when a tab opens)";
    case SshTunnelState::kConnecting:
      return u"Connecting…";
    case SshTunnelState::kNeedsInput:
      return u"Waiting for you to sign in";
    case SshTunnelState::kConnected:
      return u"Connected";
    case SshTunnelState::kRetrying:
      return base::StrCat(
          {u"Reconnecting: ", DescribeFailure(status.tunnel.failure,
                                              /*retrying=*/true)});
    case SshTunnelState::kFailed:
      return base::StrCat(
          {u"Can’t connect: ", DescribeFailure(status.tunnel.failure,
                                               /*retrying=*/false)});
  }
  return std::u16string();
}

// static
std::u16string KoanSpaceTunnels::DescribeDetail(const Status& status) {
  return base::UTF8ToUTF16(status.tunnel.detail);
}

void KoanSpaceTunnels::ScheduleRecount() {
  if (recount_pending_ || !profile_) {
    return;
  }
  recount_pending_ = true;
  // Posted: tab strip notifications can't change tabs (a reload), and one
  // window closing removes many tabs.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&KoanSpaceTunnels::Recount, weak_factory_.GetWeakPtr()));
}

void KoanSpaceTunnels::Recount() {
  recount_pending_ = false;
  if (!profile_) {
    return;
  }
  // Each profile's tabs, in every window (not a Space's hidden empty tab).
  std::map<std::string, int> counts;
  ForEachTunnelWindow(profile_, [&](BrowserWindowInterface* browser) {
    TabStripModel* tab_strip = browser->GetTabStripModel();
    if (!tab_strip) {
      return true;
    }
    // One pass (by index it was quadratic in the tabs, #674).
    for (const tabs::TabInterface* tab : *tab_strip) {
      if (IsEmptyTab(tab)) {
        continue;
      }
      const std::string key = TunnelKeyOf(tab->GetContents());
      if (!key.empty()) {
        ++counts[key];
      }
    }
    return true;
  });
  // The SSH hosts, by key: the user containers', and the host's real
  // profiles' (#795).
  std::map<std::string, std::string> hosts;
  for (const containers::UserContainer& container :
       GetUserContainers(profile_)) {
    if (container.proxy && container.proxy->is_ssh()) {
      hosts[containers::Serialize(container.id)] = container.proxy->ssh;
    }
  }
  if (HostsRealProfiles(profile_)) {
    for (const real_profiles::KoanProfile& listed :
         real_profiles::GetProfiles()) {
      const std::optional<containers::ProxySetting> proxy =
          real_profiles::ProfileProxy::ProxySettingOf(listed.dir);
      if (proxy && proxy->is_ssh()) {
        hosts[listed.dir] = proxy->ssh;
      }
    }
  }
  bool changed = false;
  std::set<std::string> wanted;
  for (const auto& [key, host] : hosts) {
    wanted.insert(key);
    std::unique_ptr<Entry>& entry = entries_[key];
    if (!entry || entry->host() != host) {
      // A new host is a new tunnel. Until it is up, nothing: not the old
      // tunnel's port, which another program could take once ssh is gone.
      entry.reset();
      SetRuntimeProxy(key, containers::RuntimeProxy::Disconnected());
      entry = std::make_unique<Entry>(this, key, host,
                                      IsSandboxed() ? nullptr : platform());
      changed = true;
    }
    entry->SetHasTabs(counts[key] > 0);
  }
  for (auto it = entries_.begin(); it != entries_.end();) {
    if (wanted.contains(it->first)) {
      ++it;
      continue;
    }
    // The setting is gone (or no longer SSH): so is the runtime state.
    SetRuntimeProxy(it->first, std::nullopt);
    it = entries_.erase(it);
    changed = true;
  }
  if (changed) {
    NotifyObservers();
  }
}

void KoanSpaceTunnels::OnEntryChanged(Entry* entry, bool connected_now) {
  if (!profile_) {
    return;
  }
  // Fail closed: any state but connected is no connection at all.
  SetRuntimeProxy(entry->key(),
                  entry->connected()
                      ? containers::RuntimeProxy::LocalSocks5(entry->port())
                      : containers::RuntimeProxy::Disconnected());
  if (connected_now) {
    // Posted: after the network contexts took the new proxy.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&KoanSpaceTunnels::ReloadFailedTabs,
                                  weak_factory_.GetWeakPtr(), entry->key()));
  }
  NotifyObservers();
}

void KoanSpaceTunnels::SetRuntimeProxy(
    const std::string& key,
    std::optional<containers::RuntimeProxy> proxy) {
  if (std::optional<containers::ContainerId> container =
          containers::Parse(key)) {
    containers::ContainerProxies::For(profile_)->SetRuntimeProxy(
        *container, std::move(proxy));
    return;
  }
  // A real profile's folder (#795): it is loaded while it is listed.
  real_profiles::ProfileProxy* profile_proxy =
      real_profiles::ProfileProxy::For(real_profiles::GetLoadedProfile(key));
  if (profile_proxy) {
    profile_proxy->SetRuntimeProxy(std::move(proxy));
  }
}

void KoanSpaceTunnels::ReloadFailedTabs(const std::string& key) {
  if (!profile_) {
    return;
  }
  // Tabs opened before the tunnel was up show an error page: load them now.
  ForEachTunnelWindow(profile_, [&](BrowserWindowInterface* browser) {
    TabStripModel* tab_strip = browser->GetTabStripModel();
    if (!tab_strip) {
      return true;
    }
    for (const tabs::TabInterface* tab : *tab_strip) {
      content::WebContents* contents = tab->GetContents();
      if (TunnelKeyOf(contents) != key) {
        continue;
      }
      content::NavigationEntry* last =
          contents->GetController().GetLastCommittedEntry();
      if (last && last->GetPageType() == content::PAGE_TYPE_ERROR) {
        contents->GetController().Reload(content::ReloadType::NORMAL,
                                         /*check_for_repost=*/true);
      }
    }
    return true;
  });
}

void KoanSpaceTunnels::NotifyObservers() {
  for (Observer& observer : observers_) {
    observer.OnSpaceTunnelsChanged();
  }
}

remote::SshTunnelPlatform* KoanSpaceTunnels::platform() {
  if (platform_for_testing_) {
    return platform_for_testing_;
  }
  if (!platform_) {
    // Where the askpass helper goes if the temporary folder is noexec.
    platform_ = std::make_unique<remote::SshTunnelPlatformPosix>(
        profile_ ? profile_->GetPath().AppendASCII("KoanSsh")
                 : base::FilePath());
  }
  return platform_.get();
}

void KoanSpaceTunnels::OnProfileWillBeDestroyed(Profile* profile) {
  // ssh stops with its tunnel; the prefs go after this.
  entries_.clear();
  registrar_.RemoveAll();
  local_state_registrar_.RemoveAll();
  profile_observation_.Reset();
  profile_ = nullptr;
  NotifyObservers();
}

}  // namespace koan
