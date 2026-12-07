// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef KOAN_BROWSER_CONTAINERS_KOAN_PROXY_RELAY_H_
#define KOAN_BROWSER_CONTAINERS_KOAN_PROXY_RELAY_H_

#include <optional>

#include "base/functional/callback_forward.h"
#include "koan/browser/containers/koan_container_proxy.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/proxy_resolution/proxy_config_with_annotation.h"
#include "services/network/public/mojom/proxy_config_with_annotation.mojom.h"

namespace network::mojom {
class NetworkContextParams;
}  // namespace network::mojom

namespace koan::containers {

// Between upstream's ProxyConfigMonitor and one network context, for a proxy
// of Koan's own (a user container's, #445, koan_container_proxies.h; a real
// profile's, #795, koan_profile_proxy.h): it takes the monitor's updates and
// passes them on while there is no proxy of Koan's, and sends Koan's proxy
// (ContainerProxyConfig()) while there is one. So while Koan's proxy is set,
// nothing upstream (system settings, the proxy policy, an extension's
// chrome.proxy) reaches the context.
class ProxyRelay : public network::mojom::ProxyConfigClient {
 public:
  // Takes the monitor's ends out of `params` (as AddToNetworkContextParams()
  // left them) and gives the context a pipe from the relay instead, with
  // `proxy` (nullopt: upstream's config) as its initial config.
  ProxyRelay(network::mojom::NetworkContextParams* params,
             std::optional<RuntimeProxy> proxy);
  ProxyRelay(const ProxyRelay&) = delete;
  ProxyRelay& operator=(const ProxyRelay&) = delete;
  ~ProxyRelay() override;

  // Runs `handler` once the network context is gone.
  void SetDisconnectHandler(base::OnceClosure handler);

  // The proxy is now `proxy` (nullopt: upstream's config).
  void SetProxy(const std::optional<RuntimeProxy>& proxy);

  void FlushForTesting();

  // network::mojom::ProxyConfigClient, from upstream:
  void OnProxyConfigUpdated(
      const net::ProxyConfigWithAnnotation& proxy_config) override;
  void FlushProxyConfig(FlushProxyConfigCallback callback) override;

 private:
  mojo::Receiver<network::mojom::ProxyConfigClient> upstream_{this};
  // Upstream's latest, nullopt while it has none (CONFIG_PENDING).
  std::optional<net::ProxyConfigWithAnnotation> upstream_config_;
  mojo::Remote<network::mojom::ProxyConfigClient> network_;
  // What the context has now: Koan's proxy, or upstream's (nullopt).
  std::optional<RuntimeProxy> proxy_;
};

}  // namespace koan::containers

#endif  // KOAN_BROWSER_CONTAINERS_KOAN_PROXY_RELAY_H_
