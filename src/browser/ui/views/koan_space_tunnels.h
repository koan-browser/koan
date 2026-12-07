// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_TUNNELS_H_
#define KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_TUNNELS_H_

#include <map>
#include <memory>
#include <optional>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/scoped_observation.h"
#include "base/supports_user_data.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/tab_groups/tab_group_id.h"
#include "koan/browser/containers/koan_container_proxy.h"
#include "koan/browser/remote/koan_ssh_tunnel.h"

namespace koan::remote {
class SshTunnelPlatform;
}  // namespace koan::remote

// The SSH tunnels of a profile's Spaces (#445, #470): a Space's profile (a
// user container, or with kKoanRealProfiles a real profile, #795) whose proxy
// setting is an SSH host ("proxy": {"ssh": ...}, koan_container_proxy.h,
// koan_profile_proxy_setting.h) gets a tunnel Koan runs itself
// (koan/browser/remote/koan_ssh_tunnel.h), and its tabs go through the
// tunnel's SOCKS port while it is up, and nowhere while it isn't
// (ContainerProxies::SetRuntimeProxy(), ProfileProxy::SetRuntimeProxy()).
//
// - On demand: a tunnel starts when the profile has a tab (not a Space's
//   hidden empty tab) and stops kStopAfterLastTab after its last tab closes,
//   and when Koan quits (the profile goes, and the tunnel with it).
// - When it connects, the profile's tabs that show an error page (they were
//   opened before it was up) reload.
// - ssh's questions (password, 2FA code, an unknown host key) are asked in a
//   dialog in the profile's last active window (koan_ssh_prompt_dialog.h).
// - Its state shows in the Space's header (koan_space_header.h), with
//   Reconnect, and in Settings > Profiles.
// - Inside the Flatpak there is no tunnel: the sandbox has no access to the
//   user's ssh config, keys or agent, and the runtime's ssh isn't one Koan
//   can trust (koan_ssh_tunnel_platform_posix.cc). The Space shows that, and
//   its tabs stay disconnected.
namespace koan {

class KoanWorkspaceController;

// The Space menu's "Connect over SSH…": sets the SSH host of `space`'s
// profile (its proxy setting; empty removes it). A Space without a profile is
// asked to get one first: the default profile has no proxy of its own.
void ShowSpaceRemoteDialog(KoanWorkspaceController* controller,
                           const tab_groups::TabGroupId& space,
                           const std::u16string& typed = std::u16string(),
                           bool invalid = false);

class KoanSpaceTunnels : public base::SupportsUserData::Data,
                         public ProfileObserver {
 public:
  class Observer : public base::CheckedObserver {
   public:
    // A tunnel's state changed, or one came or went.
    virtual void OnSpaceTunnelsChanged() = 0;
  };

  struct Status {
    Status();
    Status(const Status&);
    Status& operator=(const Status&);
    ~Status();

    // The SSH destination, as the user gave it.
    std::string host;
    remote::SshTunnelStatus tunnel;
    // False inside the Flatpak (no tunnels there): `tunnel` is kFailed.
    bool available = true;
  };

  // How long a tunnel stays up after its profile's last tab closed, so that
  // closing one tab and opening another doesn't log in again.
  static constexpr base::TimeDelta kStopAfterLastTab = base::Seconds(30);

  // `profile`'s, made on first use; null for a profile without Spaces'
  // profiles (Incognito, guest).
  static KoanSpaceTunnels* For(Profile* profile);
  // `profile`'s if it was made, else null.
  static KoanSpaceTunnels* Find(Profile* profile);
  // A window's tabs changed: count the profiles' tabs again (posted).
  static void TabsChanged(Profile* profile);
  // Whether Koan runs inside the Flatpak, where it can't run tunnels.
  static bool IsSandboxed();

  explicit KoanSpaceTunnels(Profile* profile);
  KoanSpaceTunnels(const KoanSpaceTunnels&) = delete;
  KoanSpaceTunnels& operator=(const KoanSpaceTunnels&) = delete;
  ~KoanSpaceTunnels() override;

  // The tunnel of the profile `key`, or nullopt if its proxy isn't an SSH
  // host. A stopped one too (no tabs). `key` is a user container's
  // Serialize()d id, or with kKoanRealProfiles a real profile's folder
  // (#795), whose tabs are in this (the host's) windows.
  std::optional<Status> StatusFor(const std::string& key) const;
  // The user's Reconnect: starts a stopped or failed tunnel, or a fresh
  // attempt now.
  void Reconnect(const std::string& key);

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  // One line for the header's tooltip and Settings: "Connected",
  // "Reconnecting in 8 s", "Can't connect: …".
  static std::u16string DescribeState(const Status& status);
  // ssh's own line about the last failure (untrusted text), or empty.
  static std::u16string DescribeDetail(const Status& status);

  void set_platform_for_testing(remote::SshTunnelPlatform* platform) {
    platform_for_testing_ = platform;
  }
  void RecountForTesting() { Recount(); }

 private:
  class Entry;

  void ScheduleRecount();
  // Makes, starts, stops and removes tunnels for the profiles' settings and
  // tabs.
  void Recount();
  void OnEntryChanged(Entry* entry, bool connected_now);
  // Sets the runtime proxy of the profile `key`: a user container's
  // (ContainerProxies) or a real profile's (ProfileProxy).
  void SetRuntimeProxy(const std::string& key,
                       std::optional<containers::RuntimeProxy> proxy);
  void ReloadFailedTabs(const std::string& key);
  void NotifyObservers();
  remote::SshTunnelPlatform* platform();

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;

  raw_ptr<Profile> profile_;
  PrefChangeRegistrar registrar_;
  // Koan's real profiles (#795), in local state.
  PrefChangeRegistrar local_state_registrar_;
  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
  base::ObserverList<Observer> observers_;
  bool recount_pending_ = false;

  raw_ptr<remote::SshTunnelPlatform> platform_for_testing_ = nullptr;
  std::unique_ptr<remote::SshTunnelPlatform> platform_;
  // By key (StatusFor()). After platform_: a tunnel goes before its
  // platform.
  std::map<std::string, std::unique_ptr<Entry>> entries_;

  base::WeakPtrFactory<KoanSpaceTunnels> weak_factory_{this};
};

}  // namespace koan

#endif  // KOAN_BROWSER_UI_VIEWS_KOAN_SPACE_TUNNELS_H_
