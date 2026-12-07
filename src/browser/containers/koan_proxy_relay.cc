// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/containers/koan_proxy_relay.h"

#include <utility>

#include "base/functional/callback.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "services/network/public/mojom/network_context.mojom.h"

namespace koan::containers {

ProxyRelay::ProxyRelay(network::mojom::NetworkContextParams* params,
                       std::optional<RuntimeProxy> proxy)
    : upstream_config_(std::move(params->initial_proxy_config)),
      proxy_(std::move(proxy)) {
  // Upstream's ends go to the relay; the context gets a pipe from the relay.
  // The monitor may not have given one (it always does in 158); then the
  // context just never hears from upstream.
  if (params->proxy_config_client_receiver) {
    upstream_.Bind(std::move(params->proxy_config_client_receiver));
  }
  params->proxy_config_client_receiver = network_.BindNewPipeAndPassReceiver();
  params->initial_proxy_config =
      proxy_ ? std::make_optional(ContainerProxyConfig(*proxy_))
             : upstream_config_;
}

ProxyRelay::~ProxyRelay() = default;

void ProxyRelay::SetDisconnectHandler(base::OnceClosure handler) {
  network_.set_disconnect_handler(std::move(handler));
}

void ProxyRelay::SetProxy(const std::optional<RuntimeProxy>& proxy) {
  if (proxy == proxy_) {
    return;
  }
  proxy_ = proxy;
  if (proxy_) {
    network_->OnProxyConfigUpdated(ContainerProxyConfig(*proxy_));
  } else if (upstream_config_) {
    network_->OnProxyConfigUpdated(*upstream_config_);
  }
  // Else upstream's config is still pending: the context keeps Koan's last
  // proxy (never direct) until upstream's first update.
}

void ProxyRelay::FlushForTesting() {
  network_.FlushForTesting();
}

void ProxyRelay::OnProxyConfigUpdated(
    const net::ProxyConfigWithAnnotation& proxy_config) {
  upstream_config_ = proxy_config;
  if (!proxy_) {
    network_->OnProxyConfigUpdated(proxy_config);
  }
}

void ProxyRelay::FlushProxyConfig(FlushProxyConfigCallback callback) {
  network_->FlushProxyConfig(std::move(callback));
}

}  // namespace koan::containers
