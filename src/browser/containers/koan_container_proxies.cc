// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/containers/koan_container_proxies.h"

#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "koan/browser/containers/koan_container_proxy_hook.h"
#include "koan/browser/containers/koan_proxy_relay.h"
#include "koan/browser/containers/koan_user_containers.h"
#include "koan/browser/koan_prefs.h"
#include "koan/browser/koan_switches.h"
#include "koan/browser/profiles/koan_profile_proxy.h"
#include "services/network/public/mojom/network_context.mojom.h"

namespace koan::containers {

namespace {

const char kUserDataKey[] = "koan.container_proxies";

}  // namespace

// static
ContainerProxies* ContainerProxies::For(Profile* profile) {
  auto* proxies =
      static_cast<ContainerProxies*>(profile->GetUserData(kUserDataKey));
  if (!proxies) {
    auto owned = std::make_unique<ContainerProxies>(profile);
    proxies = owned.get();
    profile->SetUserData(kUserDataKey, std::move(owned));
  }
  return proxies;
}

ContainerProxies* ContainerProxies::Find(Profile* profile) {
  return static_cast<ContainerProxies*>(profile->GetUserData(kUserDataKey));
}

ContainerProxies::ContainerProxies(Profile* profile) : profile_(profile) {
  ApplySwitch();
  registrar_.Init(profile_->GetPrefs());
  registrar_.Add(
      prefs::kUserContainers,
      base::BindRepeating(&ContainerProxies::Update, base::Unretained(this)));
  profile_observation_.Observe(profile_);
}

ContainerProxies::~ContainerProxies() = default;

bool ContainerProxies::SetProxySetting(
    const ContainerId& container,
    const std::optional<ProxySetting>& setting) {
  if (!profile_) {
    return false;
  }
  // The pref observer sends the change.
  ScopedListPrefUpdate update(profile_->GetPrefs(), prefs::kUserContainers);
  return SetUserContainerProxy(update.Get(), container, setting);
}

void ContainerProxies::SetRuntimeProxy(const ContainerId& container,
                                       std::optional<RuntimeProxy> proxy) {
  if (proxy) {
    runtime_.insert_or_assign(container.id, std::move(*proxy));
  } else {
    runtime_.erase(container.id);
  }
  Update();
}

std::optional<RuntimeProxy> ContainerProxies::ProxyFor(
    const ContainerId& container) const {
  if (!profile_ || container.kind != ContainerKind::kUser) {
    return std::nullopt;
  }
  std::optional<ProxySetting> saved;
  for (const UserContainer& user_container : ParseUserContainers(
           profile_->GetPrefs()->GetList(prefs::kUserContainers))) {
    if (user_container.id == container) {
      saved = user_container.proxy;
      break;
    }
  }
  std::optional<RuntimeProxy> runtime;
  if (auto it = runtime_.find(container.id); it != runtime_.end()) {
    runtime = it->second;
  }
  return EffectiveProxy(saved, runtime,
                        disconnected_for_run_.contains(container.id));
}

void ContainerProxies::FlushForTesting() {
  for (const Relay& relay : relays_) {
    relay.relay->FlushForTesting();
  }
}

void ContainerProxies::Interpose(const ContainerId& container,
                                 network::mojom::NetworkContextParams* params) {
  auto relay = std::make_unique<ProxyRelay>(params, ProxyFor(container));
  ProxyRelay* raw = relay.get();
  relays_.push_back({container, std::move(relay)});
  // The context is gone (its partition's network service restarted, or the
  // profile is going away): so is its relay. Unretained: the relay owns the
  // remote whose handler this is, and this owns the relay.
  raw->SetDisconnectHandler(base::BindOnce(
      &ContainerProxies::OnRelayDisconnected, base::Unretained(this), raw));
}

void ContainerProxies::ApplySwitch() {
  const base::CommandLine& command_line =
      *base::CommandLine::ForCurrentProcess();
  if (!command_line.HasSwitch(switches::kContainerProxy)) {
    return;
  }
  const std::string value =
      command_line.GetSwitchValueUTF8(switches::kContainerProxy);
  const std::optional<ProxySwitch> parsed = ParseProxySwitch(value);
  if (!parsed) {
    LOG(ERROR) << "--" << switches::kContainerProxy << "=" << value
               << ": expected <container name>=<socks5://host:port, "
                  "http(s)://host:port, ssh:<destination>, none or "
                  "disconnected>";
    return;
  }
  for (const UserContainer& container : ParseUserContainers(
           profile_->GetPrefs()->GetList(prefs::kUserContainers))) {
    if (container.name != parsed->container_name) {
      continue;
    }
    switch (parsed->action) {
      case ProxySwitch::Action::kSave:
        SetProxySetting(container.id, parsed->setting);
        break;
      case ProxySwitch::Action::kRemove:
        SetProxySetting(container.id, std::nullopt);
        break;
      case ProxySwitch::Action::kDisconnect:
        // With or without a saved proxy: the switch promises a failing
        // container for this run.
        disconnected_for_run_.insert(container.id.id);
        break;
    }
    return;
  }
  LOG(ERROR) << "--" << switches::kContainerProxy << ": no container named "
             << parsed->container_name;
}

void ContainerProxies::Update() {
  for (const Relay& relay : relays_) {
    relay.relay->SetProxy(ProxyFor(relay.container));
  }
}

void ContainerProxies::OnRelayDisconnected(ProxyRelay* relay) {
  std::erase_if(relays_, [relay](const Relay& entry) {
    return entry.relay.get() == relay;
  });
}

void ContainerProxies::OnProfileWillBeDestroyed(Profile* profile) {
  // The prefs go before the profile's user data.
  registrar_.RemoveAll();
  profile_observation_.Reset();
  relays_.clear();
  profile_ = nullptr;
}

void InterposeContainerProxy(Profile* profile,
                             const base::FilePath& relative_partition_path,
                             network::mojom::NetworkContextParams* params) {
  if (!profile || !params) {
    return;
  }
  // A real profile's every partition goes through its own proxy (#795,
  // koan_profile_proxy.h); only the host has user containers.
  if (real_profiles::ProfileProxy* proxy =
          real_profiles::ProfileProxy::For(profile)) {
    proxy->Interpose(params);
    return;
  }
  if (std::optional<ContainerId> container =
          UserContainerFromPartitionPath(relative_partition_path)) {
    ContainerProxies::For(profile)->Interpose(*container, params);
  }
}

}  // namespace koan::containers
