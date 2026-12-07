// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/profiles/koan_profile_proxy.h"

#include <utility>

#include "base/functional/bind.h"
#include "chrome/browser/browser_process.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "koan/browser/containers/koan_proxy_relay.h"
#include "koan/browser/koan_features.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/profiles/koan_profile_list.h"
#include "koan/browser/profiles/koan_profile_proxy_setting.h"

namespace koan::real_profiles {

namespace {

const char kUserDataKey[] = "koan.profile_proxy";

PrefService* LocalState() {
  return g_browser_process ? g_browser_process->local_state() : nullptr;
}

}  // namespace

// static
ProfileProxy* ProfileProxy::For(Profile* profile) {
  if (!profile || !features::IsRealProfilesEnabled() || !LocalState()) {
    return nullptr;
  }
  Profile* original = profile->GetOriginalProfile();
  // Not the host, nor Chromium's system or guest profile.
  if (!IsProfileDir(original->GetBaseName().AsUTF8Unsafe()) ||
      !original->IsRegularProfile()) {
    return nullptr;
  }
  if (ProfileProxy* proxy = Find(original)) {
    return proxy;
  }
  auto owned = std::make_unique<ProfileProxy>(original);
  ProfileProxy* proxy = owned.get();
  original->SetUserData(kUserDataKey, std::move(owned));
  return proxy;
}

// static
ProfileProxy* ProfileProxy::Find(Profile* profile) {
  return profile ? static_cast<ProfileProxy*>(
                       profile->GetOriginalProfile()->GetUserData(kUserDataKey))
                 : nullptr;
}

// static
bool ProfileProxy::SetProxySetting(
    std::string_view dir,
    const std::optional<containers::ProxySetting>& setting) {
  if (!features::IsRealProfilesEnabled() || !LocalState()) {
    return false;
  }
  // The local state observer of each ProfileProxy sends the change.
  ScopedListPrefUpdate update(LocalState(), prefs::kRealProfiles);
  return SetProfileProxySetting(update.Get(), dir, setting);
}

// static
std::optional<containers::ProxySetting> ProfileProxy::ProxySettingOf(
    std::string_view dir) {
  if (!features::IsRealProfilesEnabled() || !LocalState()) {
    return std::nullopt;
  }
  return ProfileProxySetting(LocalState()->GetList(prefs::kRealProfiles), dir);
}

ProfileProxy::ProfileProxy(Profile* profile)
    : profile_(profile), dir_(profile->GetBaseName().AsUTF8Unsafe()) {
  local_state_registrar_.Init(LocalState());
  local_state_registrar_.Add(
      prefs::kRealProfiles,
      base::BindRepeating(&ProfileProxy::Update, base::Unretained(this)));
  profile_observation_.Observe(profile_);
  Refresh();
}

ProfileProxy::~ProfileProxy() = default;

void ProfileProxy::SetRuntimeProxy(
    std::optional<containers::RuntimeProxy> proxy) {
  runtime_ = std::move(proxy);
  Update();
}

std::optional<containers::RuntimeProxy> ProfileProxy::Current() const {
  return current_;
}

void ProfileProxy::FlushForTesting() {
  for (const std::unique_ptr<containers::ProxyRelay>& relay : relays_) {
    relay->FlushForTesting();
  }
}

void ProfileProxy::Interpose(network::mojom::NetworkContextParams* params) {
  auto relay = std::make_unique<containers::ProxyRelay>(params, current_);
  containers::ProxyRelay* raw = relay.get();
  relays_.push_back(std::move(relay));
  // The context is gone (the network service restarted, or the profile is
  // going away): so is its relay. Unretained: the relay owns the remote
  // whose handler this is, and this owns the relay.
  raw->SetDisconnectHandler(base::BindOnce(&ProfileProxy::OnRelayDisconnected,
                                           base::Unretained(this), raw));
}

void ProfileProxy::Refresh() {
  if (!profile_) {
    return;
  }
  const base::ListValue& list = LocalState()->GetList(prefs::kRealProfiles);
  if (!FindProfile(list, dir_)) {
    // Not listed yet: upstream's settings, as for any profile. Gone from the
    // list (deleted: the profile goes next): if it had a proxy, nothing, so
    // that nothing of it goes direct, nor to a tunnel's port that ssh left,
    // in between.
    if (!listed_) {
      current_ = std::nullopt;
    } else if (current_) {
      current_ = containers::RuntimeProxy::Disconnected();
    }
    return;
  }
  listed_ = true;
  current_ =
      containers::EffectiveProxy(ProfileProxySetting(list, dir_), runtime_,
                                 /*disconnected_for_run=*/false);
}

void ProfileProxy::Update() {
  Refresh();
  for (const std::unique_ptr<containers::ProxyRelay>& relay : relays_) {
    relay->SetProxy(current_);
  }
}

void ProfileProxy::OnRelayDisconnected(containers::ProxyRelay* relay) {
  std::erase_if(relays_,
                [relay](const std::unique_ptr<containers::ProxyRelay>& entry) {
                  return entry.get() == relay;
                });
}

void ProfileProxy::OnProfileWillBeDestroyed(Profile* profile) {
  local_state_registrar_.RemoveAll();
  profile_observation_.Reset();
  relays_.clear();
  profile_ = nullptr;
}

}  // namespace koan::real_profiles
