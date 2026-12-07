// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_PROFILES_KOAN_PROFILE_PROXY_H_
#define KOAN_BROWSER_PROFILES_KOAN_PROFILE_PROXY_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/supports_user_data.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "koan/browser/containers/koan_container_proxy.h"

namespace network::mojom {
class NetworkContextParams;
}  // namespace network::mojom

namespace koan::containers {
class ProxyRelay;
}  // namespace koan::containers

// A proxy per real profile (#795, tracker #742,
// .agent/notes/upstream/real-profiles.md "A proxy per profile"), with
// features::kKoanRealProfiles on: a Koan profile can go through a proxy of its
// own, with a container's rules (#445, koan_container_proxy.h): every request
// of every partition of the profile (its tabs, service workers, extensions,
// prefetches and preconnects) goes through it, loopback too, with no DIRECT
// fallback; a proxy whose server is only known at runtime (an SSH tunnel,
// #470, koan_space_tunnels.h) is disconnected until it is up, and
// disconnected fails every request instead of going direct.
//
// The setting is kept in Koan's list (koan_profile_proxy_setting.h); this is
// the browser side. It lives on the profile (user data) and sits between
// upstream's ProxyConfigMonitor and each of the profile's network contexts
// (containers::InterposeContainerProxy() calls Interpose()), as
// containers::ContainerProxies does for a user container's.
namespace koan::real_profiles {

class ProfileProxy : public base::SupportsUserData::Data,
                     public ProfileObserver {
 public:
  // `profile`'s (its original profile's), made on first use. Null with the
  // flag off, and for the host (Default), the system and the guest profile:
  // only Koan's profiles have a proxy of their own. Every other profile gets
  // one, listed or not yet, so that a proxy set later reaches its open
  // network contexts.
  static ProfileProxy* For(Profile* profile);
  // `profile`'s if it was made (its first network context makes it), else
  // null.
  static ProfileProxy* Find(Profile* profile);

  // Saves `setting` (nullopt: none) as the proxy of the listed profile
  // `dir`; its tabs switch at once. False with the flag off or for a profile
  // that isn't listed.
  static bool SetProxySetting(
      std::string_view dir,
      const std::optional<containers::ProxySetting>& setting);
  // The proxy setting of the listed profile `dir`, if it has one.
  static std::optional<containers::ProxySetting> ProxySettingOf(
      std::string_view dir);

  explicit ProfileProxy(Profile* profile);
  ProfileProxy(const ProfileProxy&) = delete;
  ProfileProxy& operator=(const ProfileProxy&) = delete;
  ~ProfileProxy() override;

  // The runtime state of the profile's proxy (nullopt: none, so the saved
  // server is used), as ContainerProxies::SetRuntimeProxy(): the SSH tunnel
  // manager sets RuntimeProxy::LocalSocks5(port) once its tunnel is up and
  // RuntimeProxy::Disconnected() while it is down. Not saved; it only counts
  // while the profile has a proxy setting. Its tabs switch at once.
  void SetRuntimeProxy(std::optional<containers::RuntimeProxy> proxy);

  // The proxy the profile's requests go through now
  // (containers::EffectiveProxy()), nullopt for upstream's proxy settings.
  // A profile with a proxy that leaves the list (deleted) is disconnected
  // until it goes.
  std::optional<containers::RuntimeProxy> Current() const;

  // Waits until every network context has taken the proxy it was last sent.
  void FlushForTesting();

  // containers::InterposeContainerProxy() for any of the profile's
  // partitions.
  void Interpose(network::mojom::NetworkContextParams* params);

 private:
  // Works out `current_` from the setting and the runtime state.
  void Refresh();
  // Refresh(), and sends every network context the profile's proxy, where it
  // changed.
  void Update();
  void OnRelayDisconnected(containers::ProxyRelay* relay);

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;

  raw_ptr<Profile> profile_;
  // Its folder, its id in Koan's list.
  const std::string dir_;
  // Koan's list, in local state.
  PrefChangeRegistrar local_state_registrar_;
  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
  std::optional<containers::RuntimeProxy> runtime_;
  // What its network contexts go through (Current()).
  std::optional<containers::RuntimeProxy> current_;
  // Whether Koan's list has had it: once it leaves the list (deleted), a
  // proxy it had is disconnected until it goes.
  bool listed_ = false;
  // One per network context of the profile (each partition's; a partition
  // gets a new one when the network service restarts).
  std::vector<std::unique_ptr<containers::ProxyRelay>> relays_;
};

}  // namespace koan::real_profiles

#endif  // KOAN_BROWSER_PROFILES_KOAN_PROFILE_PROXY_H_
