// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "koan/browser/agent/koan_agent_forwarder.h"

#include <algorithm>
#include <set>
#include <utility>
#include <vector>

#include "base/base64.h"
#include "base/functional/bind.h"
#include "base/rand_util.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "base/time/default_tick_clock.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "components/embedder_support/user_agent_utils.h"
#include "components/prefs/pref_service.h"
#include "components/security_interstitials/content/security_interstitial_tab_helper.h"
#include "components/tabs/public/tab_interface.h"
#include "components/version_info/version_info.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/browser/render_widget_host_observer.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "koan/browser/agent/koan_agent_autofill.h"
#include "koan/browser/agent/koan_agent_devtools_client.h"
#include "koan/browser/agent/koan_agent_facade.h"
#include "koan/browser/agent/koan_agent_lease.h"
#include "koan/browser/agent/koan_agent_page_surfaces.h"
#include "koan/browser/agent/koan_agent_pause_watch.h"
#include "koan/browser/agent/koan_agent_reach_content.h"
#include "koan/browser/agent/koan_agent_screenshot_mask.h"
#include "koan/browser/agent/koan_agent_secrets.h"
#include "koan/browser/agent/koan_agent_service.h"
#include "koan/browser/agent/koan_agent_surface_capture.h"
#include "koan/browser/agent/koan_agent_tab_hooks.h"
#include "koan/browser/agent/koan_agent_upload_logic.h"
#include "koan/browser/containers/koan_agent_access.h"
#include "koan/browser/containers/koan_agent_containers.h"
#include "koan/browser/koan_prefs.h"
#include "net/base/schemeful_site.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkCanvas.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPaint.h"
#include "ui/gfx/codec/jpeg_codec.h"
#include "ui/gfx/codec/png_codec.h"
#include "ui/gfx/codec/webp_codec.h"
#include "url/origin.h"

namespace koan::agent {

namespace {

AuditLog::ChainKey NewChainKey() {
  // Per launch. Binding it to the Keychain (design section 6.3) comes with
  // the Keychain-bound client store; until then a launch's chain shows an edit
  // within that launch only.
  AuditLog::ChainKey key;
  base::RandBytes(key);
  return key;
}

std::string TargetIdFor(content::WebContents* contents) {
  scoped_refptr<content::DevToolsAgentHost> host =
      content::DevToolsAgentHost::GetOrCreateFor(contents);
  return host ? host->GetId() : std::string();
}

// How long the user has to answer a take-over before it is a no.
constexpr base::TimeDelta kTakeOverTimeout = base::Seconds(60);

// Input the user made, not the agent: every event CDP injects carries
// kFromDebugger.
bool IsUsersInput(const blink::WebInputEvent& event) {
  return !(event.GetModifiers() & blink::WebInputEvent::kFromDebugger);
}

// Settings > Agent Control, "When you stop using a tab, the agent continues
// after [5] s", as it is now.
AutoResumeSettings AutoResumeSettingsNow() {
  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  return ReadAutoResumeSettings(
      local_state ? &local_state->GetValue(prefs::kAgentControlAutoResume)
                  : nullptr,
      local_state
          ? &local_state->GetValue(prefs::kAgentControlAutoResumeSeconds)
          : nullptr);
}

// Design section 4.5: paints the mask's boxes over a screenshot (base64 PNG)
// with a solid fill, and encodes it as `format`.
std::optional<std::string> PaintMask(const std::string& png_base64,
                                     const ScreenshotMask& mask,
                                     std::string_view format,
                                     std::optional<int> quality) {
  std::string png;
  if (!base::Base64Decode(png_base64, &png)) {
    return std::nullopt;
  }
  SkBitmap bitmap = gfx::PNGCodec::Decode(base::as_byte_span(png));
  if (bitmap.isNull()) {
    return std::nullopt;
  }
  {
    SkCanvas canvas(bitmap);
    SkPaint paint;
    // Image data, not UI: a plain dark fill reads as "hidden" on any page.
    paint.setColor(SkColorSetRGB(0x3c, 0x3c, 0x3c));
    for (const PixelRect& rect :
         MaskRects(mask, bitmap.width(), bitmap.height())) {
      canvas.drawIRect(
          SkIRect::MakeXYWH(rect.x, rect.y, rect.width, rect.height), paint);
    }
  }
  const int level = std::clamp(quality.value_or(80), 0, 100);
  std::optional<std::vector<uint8_t>> encoded;
  if (format == "jpeg") {
    encoded = gfx::JPEGCodec::Encode(bitmap, level);
  } else if (format == "webp") {
    encoded = gfx::WebpCodec::Encode(bitmap, level);
  } else {
    encoded = gfx::PNGCodec::EncodeBGRASkBitmap(bitmap,
                                                /*discard_transparency=*/false);
  }
  if (!encoded) {
    return std::nullopt;
  }
  return base::Base64Encode(*encoded);
}

}  // namespace

std::string SiteFor(const GURL& url) {
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return std::string();
  }
  return net::SchemefulSite(url).Serialize();
}

// Watches a tab in the registry: its end, the changes the facades announce,
// the user's own input in it (which pauses the agent, design section 9.2), and
// a user tab leaving the site the user allowed.
class AgentForwarder::TabWatcher final
    : public content::WebContentsObserver,
      public content::RenderWidgetHost::InputEventObserver,
      public content::RenderWidgetHostObserver {
 public:
  TabWatcher(AgentForwarder* forwarder,
             content::WebContents* contents,
             std::string target_id)
      : content::WebContentsObserver(contents),
        forwarder_(forwarder),
        target_id_(std::move(target_id)),
        pause_watch_(contents,
                     base::BindRepeating(&AgentForwarder::OnPauseTick,
                                         base::Unretained(forwarder),
                                         target_id_),
                     base::BindRepeating(&AgentForwarder::OnSecretFieldFocused,
                                         base::Unretained(forwarder),
                                         target_id_)),
        autofill_(contents,
                  base::BindRepeating(&AgentForwarder::OnSecretFilled,
                                      base::Unretained(forwarder),
                                      target_id_)) {
    // A wheel scroll is not a "user interaction" upstream, and an observer on
    // the root widget alone would miss a cross-origin frame's (a payment
    // widget's), so every frame's widget is watched for it.
    contents->ForEachRenderFrameHost(
        [this](content::RenderFrameHost* frame) { Watch(frame); });
  }

  ~TabWatcher() override {
    for (content::RenderWidgetHost* widget : widgets_) {
      widget->RemoveInputEventObserver(this);
      widget->RemoveObserver(this);
    }
  }

  // content::WebContentsObserver:
  void WebContentsDestroyed() override {
    // Destroys this.
    forwarder_->OnTabDestroyed(std::string(target_id_));
  }
  void DidFinishNavigation(content::NavigationHandle* handle) override {
    if (handle->IsInPrimaryMainFrame() && handle->HasCommitted()) {
      pause_watch_.OnNavigated();
      forwarder_->OnTabNavigated(target_id_, handle->GetURL());
      forwarder_->OnTabChanged(target_id_);
    }
  }
  void TitleWasSetForMainFrame(content::RenderFrameHost*) override {
    forwarder_->OnTabChanged(target_id_);
  }
  void RenderFrameCreated(content::RenderFrameHost* frame) override {
    Watch(frame);
    pause_watch_.OnFrameCreated();
  }
  // Mouse down, key down, a touch: in any frame of the tab. Switching to the
  // tab is not input; the omnibox and the tab strip never reach here.
  void DidGetUserInteraction(const blink::WebInputEvent& event) override {
    // The start of a scroll is not the user's by itself: the wheel's
    // MouseWheelEventQueue builds it with no modifiers, so an agent's CDP
    // mouseWheel (kFromDebugger) would pause its own tab. The user's own
    // wheel and trackpad scrolls are caught as kMouseWheel in OnInputEvent(),
    // which keeps the flag; a touch scroll starts with a touch.
    if (event.GetType() == blink::WebInputEvent::Type::kGestureScrollBegin) {
      return;
    }
    if (IsUsersInput(event)) {
      forwarder_->OnUserInput(target_id_);
    }
  }

  // content::RenderWidgetHost::InputEventObserver:
  void OnInputEvent(const content::RenderWidgetHost& widget,
                    const blink::WebInputEvent& event,
                    InputEventSource source) override {
    if (!IsUsersInput(event)) {
      return;
    }
    if (event.GetType() == blink::WebInputEvent::Type::kMouseWheel) {
      forwarder_->OnUserInput(target_id_);
    } else if (event.GetType() == blink::WebInputEvent::Type::kMouseMove &&
               pause_watch_.policy().paused()) {
      // The user is still there: a paused tab waits longer. Never a pause by
      // itself.
      forwarder_->OnUserMouseMove(target_id_);
    }
  }

  // content::RenderWidgetHostObserver:
  void RenderWidgetHostDestroyed(content::RenderWidgetHost* widget) override {
    widget->RemoveInputEventObserver(this);
    widget->RemoveObserver(this);
    widgets_.erase(widget);
  }

  PauseWatch& pause_watch() { return pause_watch_; }
  AgentAutofill& autofill() { return autofill_; }

 private:
  void Watch(content::RenderFrameHost* frame) {
    content::RenderWidgetHost* widget = frame->GetRenderWidgetHost();
    if (widget && widgets_.insert(widget).second) {
      widget->AddInputEventObserver(this);
      widget->AddObserver(this);
    }
  }

  const raw_ptr<AgentForwarder> forwarder_;
  const std::string target_id_;
  std::set<raw_ptr<content::RenderWidgetHost>> widgets_;
  // The tab's pause, if any, and what auto-resume needs to know about it.
  PauseWatch pause_watch_;
  // `koan autofill`, and the secrets Koan filled in the tab.
  AgentAutofill autofill_;
};

// One authenticated connection: its facade, and the DevTools client the facade
// has on each tab it attached.
class AgentForwarder::Connection final : public FacadeBackend {
 public:
  Connection(AgentForwarder* forwarder,
             uint64_t connection_id,
             std::string client_id)
      : forwarder_(forwarder), client_id_(client_id) {
    facade_ = std::make_unique<CdpFacade>(
        connection_id, std::move(client_id), &forwarder->registry_, this,
        base::DefaultTickClock::GetInstance(),
        base::BindRepeating(forwarder->send_, connection_id));
  }

  ~Connection() override {
    // The facade detaches its tabs through this backend.
    facade_.reset();
    clients_.clear();
  }

  CdpFacade& facade() { return *facade_; }
  const std::string& client_id() const { return client_id_; }

  // FacadeBackend:
  std::optional<TabFacts> DescribeTab(std::string_view target_id) override {
    content::WebContents* contents = forwarder_->ContentsFor(target_id);
    if (!contents) {
      return std::nullopt;
    }
    TabFacts facts{base::UTF16ToUTF8(contents->GetTitle()),
                   contents->GetLastCommittedURL()};
    if (auto* interstitials = security_interstitials::
            SecurityInterstitialTabHelper::FromWebContents(contents)) {
      facts.interstitial = interstitials->IsDisplayingInterstitial();
    }
    return facts;
  }

  bool AttachTab(const std::string& target_id) override {
    content::WebContents* contents = forwarder_->ContentsFor(target_id);
    if (!contents) {
      return false;
    }
    auto client = std::make_unique<AgentDevToolsClient>(
        contents,
        base::BindRepeating(&Connection::OnTabMessage,
                            weak_factory_.GetWeakPtr(), target_id),
        base::BindOnce(&Connection::OnTabClosed, weak_factory_.GetWeakPtr(),
                       target_id));
    if (!client->Attach()) {
      return false;
    }
    clients_[target_id] = std::move(client);
    return true;
  }

  void DetachTab(const std::string& target_id) override {
    clients_.erase(target_id);
  }

  void SendToTab(const std::string& target_id,
                 int command_id,
                 std::string json) override {
    if (auto it = clients_.find(target_id); it != clients_.end()) {
      it->second->Send(std::move(json),
                       base::BindOnce(
                           [](base::WeakPtr<Connection> connection, int id) {
                             return connection && connection->MayDispatch(id);
                           },
                           weak_factory_.GetWeakPtr(), command_id),
                       base::BindOnce(&Connection::OnDropped,
                                      weak_factory_.GetWeakPtr(), command_id));
    }
  }

  void CommandAnswered(const std::string& target_id) override {
    if (auto it = clients_.find(target_id); it != clients_.end()) {
      it->second->Answered();
    }
  }

  void HoldTab(const std::string& target_id, bool hold) override {
    // On the tab's client, so that it ends with the client whatever happens.
    auto it = clients_.find(target_id);
    if (it == clients_.end()) {
      return;
    }
    if (hold) {
      it->second->Hold();
    } else {
      it->second->Release();
    }
  }

  std::optional<LowPowerLimits> KeepTabAlive(
      const std::string& target_id,
      const std::string& key,
      base::TimeDelta duration) override {
    // The lease ends the keep-alive with the tab's attachment; the facade
    // ends it with the connection.
    content::WebContents* contents = forwarder_->ContentsFor(target_id);
    if (!contents) {
      return std::nullopt;
    }
    std::optional<LeaseScheduler::LowPowerRefusal> refused =
        AgentLeaseManager::Get().KeepAlive(contents, key, duration);
    if (!refused) {
      return std::nullopt;
    }
    return LowPowerLimits{
        .max_leases = refused->max_leases,
        .max_keep_alive_seconds = refused->max_keep_alive_seconds};
  }

  void OpenTab(const std::string& task,
               const std::string& saved_container,
               const GURL& url,
               OpenTabCallback done) override {
    AgentTabOpener* opener = GetAgentTabOpener();
    if (!opener) {
      std::move(done).Run(std::nullopt, "Koan.unavailable",
                          "agent tabs need the agent containers, which this "
                          "build does not have yet");
      return;
    }
    // A task's container is chosen when its first tab opens: a later tab
    // that asks for another one would silently land in the first.
    if (!forwarder_->NoteTask(client_id_, task, saved_container)) {
      std::move(done).Run(
          std::nullopt, "Koan.notGranted",
          "the task \"" + task +
              "\" is already open in another container; end it or use "
              "another task name");
      return;
    }
    // The containers open a saved container only if the user granted it to
    // this client (koan_container_grants.h); otherwise nothing opens.
    AgentTabRequest request;
    request.client_id = client_id_;
    request.task = task;
    request.saved_container = saved_container;
    request.url = url;
    opener->OpenAgentTab(request,
                         base::BindOnce(&AgentForwarder::Connection::OnOpened,
                                        weak_factory_.GetWeakPtr(), task,
                                        saved_container, std::move(done)));
  }

  void EndTask(const std::string& task) override {
    forwarder_->EndTask(client_id_, task);
  }

  bool CloseTab(const std::string& target_id) override {
    content::WebContents* contents = forwarder_->ContentsFor(target_id);
    if (!contents) {
      return false;
    }
    // WebContents::Close() goes to the tab's delegate directly: no beforeunload
    // dialog is shown for an agent's tab.
    contents->Close();
    return true;
  }

  void TakeOver(const std::optional<std::string>& target_id,
                OpenTabCallback done) override {
    forwarder_->RequestTakeOver(client_id_, target_id, std::move(done));
  }

  bool ReleaseUserTab(const std::string& target_id) override {
    return forwarder_->ReleaseUserTab(target_id);
  }

  bool IsInGrantedSite(const std::string& target_id, const GURL& url) override {
    return forwarder_->registry_.MayReachSite(target_id, SiteFor(url));
  }

  void AskToResume(const std::string& target_id) override {
    forwarder_->AskToResume(target_id);
  }

  std::optional<SurfaceGeometry> DescribeSurface(
      const std::string& target_id) override {
    return SurfaceGeometryOf(forwarder_->ContentsFor(target_id));
  }

  void CopySurface(const std::string& target_id,
                   SurfaceCaptureJob job,
                   SurfaceCaptureCallback done) override {
    CaptureSurface(forwarder_->ContentsFor(target_id), std::move(job),
                   std::move(done));
  }

  base::DictValue BrowserVersion() override {
    base::DictValue version;
    version.Set("protocolVersion",
                content::DevToolsAgentHost::GetProtocolVersion());
    version.Set("product",
                "Koan/" + std::string(version_info::GetVersionNumber()));
    version.Set("revision", "");
    version.Set("userAgent", embedder_support::GetUserAgent());
    version.Set("jsVersion", "");
    return version;
  }

  void Audit(AuditRecord record) override {
    forwarder_->Audit(std::move(record));
  }

  void UserNeeded(const std::string& target_id,
                  std::string_view reason) override {
    // The interstitial is on screen in the tab: the user decides there. The
    // prompt in the indicator for page-initiated surfaces comes with them.
    AuditRecord record;
    record.time = base::Time::Now();
    record.event = "user-needed";
    record.client_id = client_id_;
    record.tab_id = target_id;
    record.summary = std::string(reason);
    record.outcome = AuditOutcome::kPaused;
    forwarder_->Audit(std::move(record));
  }

  SecretFacts SecretsIn(const std::string& target_id,
                        const std::string& frame_id) override {
    AgentAutofill* autofill = forwarder_->AutofillFor(target_id);
    content::RenderFrameHost* frame =
        autofill ? forwarder_->FrameFor(target_id, frame_id) : nullptr;
    return frame ? autofill->SecretsIn(frame) : SecretFacts();
  }

  bool SecretsCurrent(const std::string& target_id,
                      const std::string& frame_id) override {
    AgentAutofill* autofill = forwarder_->AutofillFor(target_id);
    content::RenderFrameHost* frame =
        autofill ? forwarder_->FrameFor(target_id, frame_id) : nullptr;
    return !frame || autofill->SecretsCurrent(frame);
  }

  void RefreshSecrets(const std::string& target_id,
                      const std::string& frame_id,
                      base::OnceClosure done) override {
    if (AgentAutofill* autofill = forwarder_->AutofillFor(target_id)) {
      autofill->RefreshSecrets(std::move(done));
      return;
    }
    std::move(done).Run();
  }

  void SecretsMayHaveChanged(const std::string& target_id) override {
    if (AgentAutofill* autofill = forwarder_->AutofillFor(target_id)) {
      autofill->InvalidateSecrets(/*soon=*/true);
    }
  }

  CardFields CardFieldsOf(const std::string& target_id) override {
    AgentAutofill* autofill = forwarder_->AutofillFor(target_id);
    return autofill ? autofill->CardFields() : CardFields();
  }

  std::optional<std::string> MaskScreenshot(
      const std::string& png,
      const ScreenshotMask& mask,
      std::string_view format,
      std::optional<int> quality) override {
    return PaintMask(png, mask, format, quality);
  }

  void Autofill(const std::string& target_id,
                const std::string& frame_id,
                const AutofillRequest& request,
                AutofillCallback done) override {
    AgentAutofill* autofill = forwarder_->AutofillFor(target_id);
    content::RenderFrameHost* frame =
        autofill ? forwarder_->FrameFor(target_id, frame_id) : nullptr;
    if (!frame) {
      AutofillResult result;
      result.error_code = "Koan.targetClosed";
      result.error_message = "the tab or frame went away";
      std::move(done).Run(std::move(result));
      return;
    }
    auto label = forwarder_->labels_.find(client_id_);
    autofill->Run(
        frame, request,
        label == forwarder_->labels_.end() ? std::string() : label->second,
        std::move(done));
  }

  const SecretScrubber* Secrets() override {
    return forwarder_->ScrubberFor(client_id_);
  }

  void Upload(const std::string& target_id,
              const UploadRequest& request,
              UploadCallback done) override {
    forwarder_->Upload(client_id_, target_id, request, std::move(done));
  }

 private:
  bool MayDispatch(int command_id) { return facade_->MayDispatch(command_id); }
  void OnDropped(int command_id) { facade_->OnCommandDropped(command_id); }

  void OnTabMessage(const std::string& target_id, std::string_view json) {
    facade_->OnTabMessage(target_id, json);
  }

  void OnTabClosed(const std::string& target_id) {
    // Content detached the client (a navigation the agent may not follow, or
    // the host went away). The tab stays in the registry if it is open: the
    // agent can attach again once it is somewhere it may reach.
    facade_->OnTabDetached(target_id);
    clients_.erase(target_id);
  }

  void OnOpened(std::string task,
                std::string saved_container,
                OpenTabCallback done,
                content::WebContents* contents) {
    if (!contents && !saved_container.empty()) {
      // Never a silent throwaway tab instead (#219).
      forwarder_->ForgetTaskIfEmpty(client_id_, task);
      std::move(done).Run(
          std::nullopt, "Koan.notGranted",
          "the saved container or profile \"" + saved_container +
              "\" was not opened: the user has not let this agent use it, "
              "it does not exist, or another task has it open (Settings > "
              "Agent Control; a profile also needs Your logins on and "
              "Strict off)");
      return;
    }
    if (!contents) {
      // The containers open agent tabs only in a normal window with Spaces.
      std::move(done).Run(std::nullopt, "Koan.noWindow",
                          "no Koan window with Spaces is open to put the "
                          "agent's tab in; open one and try again");
      return;
    }
    const std::string target_id =
        forwarder_->AddAgentTab(contents, client_id_, task);
    if (target_id.empty()) {
      std::move(done).Run(std::nullopt, "Koan.unavailable",
                          "the tab could not be given to the agent");
      return;
    }
    std::move(done).Run(target_id, std::string(), std::string());
  }

  const raw_ptr<AgentForwarder> forwarder_;
  const std::string client_id_;
  std::map<std::string, std::unique_ptr<AgentDevToolsClient>, std::less<>>
      clients_;
  std::unique_ptr<CdpFacade> facade_;
  base::WeakPtrFactory<Connection> weak_factory_{this};
};

AgentForwarder::AgentForwarder(SendCallback send,
                               base::FilePath log_dir,
                               base::RepeatingClosure on_changed)
    : send_(std::move(send)),
      on_changed_(std::move(on_changed)),
      audit_(base::ThreadPool::CreateSequencedTaskRunner(
                 {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
                  base::TaskShutdownBehavior::BLOCK_SHUTDOWN}),
             std::move(log_dir),
             NewChainKey(),
             AuditLog::Limits()) {
  AgentLeaseManager::Get().SetOpenedTabHandler(base::BindRepeating(
      &AgentForwarder::OnOpenedFromAgentTab, weak_factory_.GetWeakPtr()));
  AgentPageSurfaces::Get().Install(
      base::BindRepeating(&AgentForwarder::OnPageSurface,
                          weak_factory_.GetWeakPtr()),
      base::BindRepeating(&AgentForwarder::NotifyChanged,
                          weak_factory_.GetWeakPtr()));
  SetAutofillHooksDelegate(this);
}

AgentForwarder::~AgentForwarder() {
  SetAutofillHooksDelegate(nullptr);
  AgentLeaseManager::Get().SetOpenedTabHandler({});
  // The app is quitting: throwaway containers are in memory and go with it.
  Reset(/*end_tasks=*/false);
  AgentPageSurfaces::Get().Uninstall();
}

AgentForwarder::Connection* AgentForwarder::ConnectionFor(
    uint64_t connection_id,
    const std::string& client_id) {
  auto it = connections_.find(connection_id);
  if (it != connections_.end()) {
    // A connection speaks for one client for its whole life.
    return it->second->client_id() == client_id ? it->second.get() : nullptr;
  }
  if (client_id.empty()) {
    return nullptr;
  }
  auto connection =
      std::make_unique<Connection>(this, connection_id, client_id);
  Connection* raw = connection.get();
  connections_[connection_id] = std::move(connection);
  return raw;
}

void AgentForwarder::OnClientConnected(uint64_t connection_id,
                                       const std::string& client_id,
                                       const std::string& label) {
  labels_[client_id] = label;
  ConnectionFor(connection_id, client_id);
}

void AgentForwarder::OnClientMessage(uint64_t connection_id,
                                     AgentMessage message) {
  if (Connection* connection =
          ConnectionFor(connection_id, message.client_id)) {
    // Every message carries what the user allows the client now.
    AgentLeaseManager::Get().SetKeepAwake(message.client_id,
                                          message.capabilities.keep_awake);
    connection->facade().OnClientMessage(std::move(message));
  }
}

void AgentForwarder::OnClientDisconnected(uint64_t connection_id) {
  auto it = connections_.find(connection_id);
  if (it == connections_.end()) {
    return;
  }
  const std::string client_id = it->second->client_id();
  connections_.erase(it);
  // The client's last connection went: its tasks end, and their throwaway
  // containers are cleared (an agent that reconnects starts new ones).
  for (const auto& [id, connection] : connections_) {
    if (connection->client_id() == client_id) {
      return;
    }
  }
  EndClient(client_id);
}

void AgentForwarder::Reset(bool end_tasks) {
  for (auto& [id, request] : take_overs_) {
    CancelTakeOverDialog(request->dialog_id);
  }
  take_overs_.clear();
  connections_.clear();
  std::vector<std::string> targets;
  for (const auto& [target_id, watcher] : tabs_) {
    targets.push_back(target_id);
  }
  for (const std::string& target_id : targets) {
    RemoveTab(target_id, /*destroyed=*/false);
  }
  for (const auto& [client_id, label] : labels_) {
    AgentLeaseManager::Get().ForgetClient(client_id);
  }
  labels_.clear();
  std::map<std::string, std::map<std::string, std::string>, std::less<>> tasks =
      std::move(tasks_);
  tasks_.clear();
  if (end_tasks) {
    for (const auto& [client_id, names] : tasks) {
      for (const auto& [task, saved] : names) {
        containers::EndAgentTask(client_id, task);
      }
    }
  }
  resume_asked_.clear();
  NotifyChanged();
}

bool AgentForwarder::NoteTask(const std::string& client_id,
                              const std::string& task,
                              const std::string& saved_container) {
  auto [it, added] = tasks_[client_id].try_emplace(task, saved_container);
  return added || it->second == saved_container;
}

void AgentForwarder::ForgetTaskIfEmpty(const std::string& client_id,
                                       const std::string& task) {
  auto it = tasks_.find(client_id);
  if (it == tasks_.end()) {
    return;
  }
  for (const std::string& target_id : registry_.TargetsFor(client_id)) {
    const TargetEntry* entry = registry_.Find(target_id);
    if (entry && entry->agent_owned && entry->task == task) {
      return;
    }
  }
  it->second.erase(task);
  if (it->second.empty()) {
    tasks_.erase(it);
  }
}

void AgentForwarder::EndTask(const std::string& client_id,
                             const std::string& task) {
  // Out of the registry first (the facades say the tabs are gone), then the
  // containers close the tabs and clear the container.
  for (const std::string& target_id : registry_.TargetsFor(client_id)) {
    const TargetEntry* entry = registry_.Find(target_id);
    if (entry && entry->agent_owned && entry->task == task) {
      RemoveTab(target_id, /*destroyed=*/false);
    }
  }
  if (auto it = tasks_.find(client_id); it != tasks_.end()) {
    it->second.erase(task);
    if (it->second.empty()) {
      tasks_.erase(it);
    }
  }
  containers::EndAgentTask(client_id, task);
}

void AgentForwarder::EndClient(const std::string& client_id) {
  AgentLeaseManager::Get().ForgetClient(client_id);
  for (const std::string& target_id : registry_.TargetsFor(client_id)) {
    RemoveTab(target_id, /*destroyed=*/false);
  }
  auto it = tasks_.find(client_id);
  if (it == tasks_.end()) {
    return;
  }
  const std::map<std::string, std::string> names = std::move(it->second);
  tasks_.erase(it);
  for (const auto& [task, saved] : names) {
    containers::EndAgentTask(client_id, task);
  }
}

content::WebContents* AgentForwarder::ContentsFor(
    std::string_view target_id) const {
  auto it = tabs_.find(target_id);
  return it == tabs_.end() ? nullptr : it->second->web_contents();
}

std::string AgentForwarder::AddAgentTab(content::WebContents* contents,
                                        const std::string& client_id,
                                        const std::string& task) {
  // Never Incognito, Guest or a system profile (design section 13), whatever
  // opened it.
  Profile* profile = Profile::FromBrowserContext(contents->GetBrowserContext());
  if (!profile || profile->IsOffTheRecord() || profile->IsSystemProfile() ||
      profile->IsGuestSession()) {
    return std::string();
  }
  std::string target_id = TargetIdFor(contents);
  if (target_id.empty() || registry_.AddAgentTab(target_id, client_id, task) !=
                               TargetRegistry::AddResult::kOk) {
    return std::string();
  }
  tabs_[target_id] = std::make_unique<TabWatcher>(this, contents, target_id);
  AgentLeaseManager::Get().Attach(contents, client_id, task,
                                  /*agent_owned=*/true);
  for (const auto& [id, connection] : connections_) {
    if (connection->client_id() == client_id) {
      connection->facade().OnTargetAdded(target_id);
    }
  }
  // The indicator marks the agent's tabs.
  NotifyChanged();
  return target_id;
}

void AgentForwarder::RemoveTab(const std::string& target_id, bool destroyed) {
  const TargetEntry* entry = registry_.Find(target_id);
  const std::string client_id = entry ? entry->client_id : std::string();
  for (const auto& [id, connection] : connections_) {
    if (connection->client_id() == client_id) {
      connection->facade().OnTargetRemoved(target_id);
    }
  }
  registry_.Remove(target_id);
  auto it = tabs_.find(target_id);
  if (it == tabs_.end()) {
    return;
  }
  std::unique_ptr<TabWatcher> watcher = std::move(it->second);
  tabs_.erase(it);
  resume_asked_.erase(target_id);
  attached_.erase(target_id);
  // The secrets Koan filled in it, and those found in its fields, go with it.
  if (!watcher->autofill().secret_values().empty() ||
      !watcher->autofill().found_values().empty()) {
    RebuildScrubber(client_id);
  }
  NotifyChanged();
  // A tab being destroyed ends its own lease.
  if (content::WebContents* contents = watcher->web_contents();
      contents && !destroyed) {
    AgentLeaseManager::Get().Detach(contents);
    // What a page held for the user is shown as Chrome would now.
    AgentPageSurfaces::Get().ReleaseTab(contents);
  }
}

void AgentForwarder::OnTabDestroyed(const std::string& target_id) {
  RemoveTab(target_id, /*destroyed=*/true);
}

void AgentForwarder::OnTabChanged(const std::string& target_id) {
  const TargetEntry* entry = registry_.Find(target_id);
  if (!entry) {
    return;
  }
  for (const auto& [id, connection] : connections_) {
    if (connection->client_id() == entry->client_id) {
      connection->facade().OnTargetChanged(target_id);
    }
  }
}

void AgentForwarder::OnOpenedFromAgentTab(content::WebContents* source,
                                          content::WebContents* opened) {
  const std::string source_id = TargetIdFor(source);
  const TargetEntry* entry = registry_.Find(source_id);
  if (!entry) {
    return;
  }
  // The same agent and task. Over the open-tab budgets it is an ordinary
  // background tab: it was opened, and closing what a page opened would be a
  // surprise, but the agent does not get it.
  AddAgentTab(opened, std::string(entry->client_id), std::string(entry->task));
}

void AgentForwarder::OnPageSurface(content::WebContents* contents,
                                   PageSurface surface,
                                   bool held) {
  if (surface == PageSurface::kFilePicker && held) {
    uploads_.OnFileChooserHeld(contents);
  }
  const std::string target_id = TargetIdFor(contents);
  const TargetEntry* entry = registry_.Find(target_id);
  if (!entry) {
    return;
  }
  const std::string client_id = entry->client_id;
  if (held) {
    AuditRecord record;
    record.time = base::Time::Now();
    record.event = "user-needed";
    record.client_id = client_id;
    record.tab_id = target_id;
    record.summary = std::string(ReasonFor(surface));
    record.outcome = AuditOutcome::kPaused;
    Audit(std::move(record));
  }
  ForEachFacadeOf(client_id, [&](CdpFacade& facade) {
    facade.OnUserNeeded(target_id, ReasonFor(surface), held);
  });
  // The page asks the user: a pause now waits for them.
  if (held) {
    HoldPause(target_id, PauseHold::kUserNeeded);
  }
}

void AgentForwarder::ForEachFacadeOf(std::string_view client_id,
                                     base::FunctionRef<void(CdpFacade&)> run) {
  for (const auto& [id, connection] : connections_) {
    if (connection->client_id() == client_id) {
      run(connection->facade());
    }
  }
}

void AgentForwarder::AuditEvent(std::string_view event,
                                const std::string& target_id,
                                const std::string& client_id) {
  AuditRecord record;
  record.time = base::Time::Now();
  record.event = std::string(event);
  record.client_id = client_id;
  record.tab_id = target_id;
  if (content::WebContents* contents = ContentsFor(target_id)) {
    const GURL& url = contents->GetLastCommittedURL();
    if (url.is_valid()) {
      record.tab_origin = url::Origin::Create(url).Serialize();
    }
  }
  Audit(std::move(record));
}

void AgentForwarder::RequestTakeOver(
    const std::string& client_id,
    const std::optional<std::string>& target_id,
    FacadeBackend::OpenTabCallback done) {
  content::WebContents* contents = nullptr;
  if (target_id) {
    if (scoped_refptr<content::DevToolsAgentHost> host =
            content::DevToolsAgentHost::GetForId(*target_id)) {
      contents = host->GetWebContents();
    }
  } else if (BrowserWindowInterface* browser =
                 GetLastActiveBrowserWindowInterfaceWithAnyProfile()) {
    // "The tab the user is looking at": the active tab of their last active
    // window (design section 9.3).
    if (tabs::TabInterface* tab = browser->GetActiveTabInterface()) {
      contents = tab->GetContents();
    }
  }
  // Only a tab in a window, of the original profile, on a page the agent may
  // reach at all, and on http(s): the grant is a site.
  tabs::TabInterface* tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  Profile* profile =
      contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
               : nullptr;
  if (!tab || !profile || profile->IsOffTheRecord() ||
      profile->IsSystemProfile() || profile->IsGuestSession() ||
      !MayReachRenderFrameHost(contents->GetPrimaryMainFrame())) {
    std::move(done).Run(std::nullopt, "Koan.notPermitted",
                        "that tab cannot be given to an agent");
    return;
  }
  const std::string site = SiteFor(contents->GetLastCommittedURL());
  const std::string id = TargetIdFor(contents);
  if (site.empty() || id.empty()) {
    std::move(done).Run(std::nullopt, "Koan.notPermitted",
                        "only a tab showing a web page can be given to an "
                        "agent");
    return;
  }
  if (const TargetEntry* entry = registry_.Find(id)) {
    if (entry->client_id != client_id || entry->agent_owned) {
      std::move(done).Run(std::nullopt, "Koan.notPermitted",
                          "that tab is not the user's to give");
      return;
    }
    if (entry->state == TabState::kDriven) {
      std::move(done).Run(id, std::string(), std::string());
      return;
    }
  }
  if (take_overs_.contains(id)) {
    std::move(done).Run(std::nullopt, "Koan.busy",
                        "the user is already being asked about that tab");
    return;
  }
  const uint64_t request_id = next_take_over_id_++;
  auto owned = std::make_unique<TakeOverRequest>();
  TakeOverRequest& request = *owned;
  take_overs_[id] = std::move(owned);
  request.request_id = request_id;
  request.client_id = client_id;
  request.site = site;
  request.any_site =
      !containers::LimitsTakeOverToSite(contents->GetBrowserContext());
  request.contents = contents->GetWeakPtr();
  request.done = std::move(done);
  request.timer.Start(
      FROM_HERE, kTakeOverTimeout,
      base::BindOnce(&AgentForwarder::OnTakeOverAnswer,
                     weak_factory_.GetWeakPtr(), id, request_id, false));
  auto label = labels_.find(client_id);
  AuditEvent("take-over-asked", id, client_id);
  const uint64_t dialog_id = ShowTakeOverDialog(
      contents, label == labels_.end() ? std::string() : label->second, site,
      request.any_site,
      base::BindOnce(&AgentForwarder::OnTakeOverAnswer,
                     weak_factory_.GetWeakPtr(), id, request_id));
  // With no window to ask in, the answer (a no) has come already.
  if (auto it = take_overs_.find(id);
      it != take_overs_.end() && it->second->request_id == request_id) {
    it->second->dialog_id = dialog_id;
  }
}

void AgentForwarder::OnTakeOverAnswer(std::string target_id,
                                      uint64_t request_id,
                                      bool allowed) {
  auto it = take_overs_.find(target_id);
  if (it == take_overs_.end() || it->second->request_id != request_id) {
    return;
  }
  std::unique_ptr<TakeOverRequest> owned = std::move(it->second);
  take_overs_.erase(it);
  TakeOverRequest& request = *owned;
  request.timer.Stop();
  if (!allowed) {
    // The timeout: the dialog goes too.
    CancelTakeOverDialog(request.dialog_id);
  }
  content::WebContents* contents = request.contents.get();
  // The client must still be connected: a grant to an agent that went away
  // would outlive the task it was for.
  bool connected = false;
  for (const auto& [connection_id, connection] : connections_) {
    connected = connected || connection->client_id() == request.client_id;
  }
  allowed = allowed && connected;
  // The user approved the site they saw: if the tab left it meanwhile, no.
  if (allowed &&
      (!contents || SiteFor(contents->GetLastCommittedURL()) != request.site)) {
    allowed = false;
  }
  if (!allowed) {
    AuditEvent("take-over-denied", target_id, request.client_id);
    std::move(request.done)
        .Run(std::nullopt, "Koan.denied",
             "the user did not give the agent that tab");
    return;
  }
  if (registry_.GrantUserTab(target_id, request.client_id, TabState::kDriven,
                             request.site, request.any_site) !=
      TargetRegistry::AddResult::kOk) {
    std::move(request.done)
        .Run(std::nullopt, "Koan.notPermitted",
             "another agent controls that tab");
    return;
  }
  if (!tabs_.contains(target_id)) {
    tabs_[target_id] = std::make_unique<TabWatcher>(this, contents, target_id);
  }
  // A user tab driven in place: kept awake, its <select>s render in the page,
  // and it is not muted (AgentTabLease mutes only the agent's own tabs).
  AgentLeaseManager::Get().Attach(contents, request.client_id, std::string(),
                                  /*agent_owned=*/false);
  AuditEvent("take-over", target_id, request.client_id);
  ForEachFacadeOf(request.client_id,
                  [&](CdpFacade& facade) { facade.OnTargetAdded(target_id); });
  NotifyChanged();
  std::move(request.done).Run(target_id, std::string(), std::string());
}

bool AgentForwarder::ReleaseUserTab(const std::string& target_id) {
  const TargetEntry* entry = registry_.Find(target_id);
  if (!entry || entry->agent_owned) {
    return false;
  }
  AuditEvent("release", target_id, entry->client_id);
  RemoveTab(target_id, /*destroyed=*/false);
  return true;
}

void AgentForwarder::OnUserInput(const std::string& target_id) {
  const TargetEntry* entry = registry_.Find(target_id);
  PauseWatch* watch = PauseWatchFor(target_id);
  if (entry && entry->state == TabState::kPaused && watch) {
    // Still using it: the wait for auto-resume starts again, and a countdown
    // or a resume being made ends.
    const bool showing =
        watch->policy().phase() == AutoResumePolicy::Phase::kCountdown ||
        watch->resuming();
    watch->CancelResume();
    watch->policy().OnInput(base::TimeTicks::Now());
    watch->Rearm();
    if (showing) {
      SyncPause(target_id, std::string_view());
      NotifyChanged();
    }
    return;
  }
  // Detect after delivery: this input already reached the page; what the
  // agent queued behind it is not sent (CdpFacade::MayDispatch()).
  Pause(target_id, "user-input");
}

void AgentForwarder::OnUserMouseMove(const std::string& target_id) {
  const TargetEntry* entry = registry_.Find(target_id);
  PauseWatch* watch = PauseWatchFor(target_id);
  if (!entry || entry->state != TabState::kPaused || !watch) {
    return;
  }
  const bool showing =
      watch->policy().phase() == AutoResumePolicy::Phase::kCountdown ||
      watch->resuming();
  watch->policy().OnMouseMove(base::TimeTicks::Now());
  // The timer runs on; its next check finds the later activity. Only a
  // countdown on screen, or a resume being made, needs ending now.
  if (showing) {
    watch->CancelResume();
    watch->Rearm();
    SyncPause(target_id, std::string_view());
    NotifyChanged();
  }
}

void AgentForwarder::OnSecretFieldFocused(const std::string& target_id) {
  HoldPause(target_id, PauseHold::kSecretField);
}

void AgentForwarder::HoldPause(const std::string& target_id, PauseHold hold) {
  const TargetEntry* entry = registry_.Find(target_id);
  PauseWatch* watch = PauseWatchFor(target_id);
  if (!entry || entry->state != TabState::kPaused || !watch ||
      !watch->policy().paused()) {
    return;
  }
  watch->CancelResume();
  watch->policy().Hold(hold);
  watch->Rearm();
  if (SyncPause(target_id, std::string_view())) {
    const std::string client_id = entry->client_id;
    const std::string reason = entry->pause ? entry->pause->reason : "";
    ForEachFacadeOf(client_id, [&](CdpFacade& facade) {
      facade.OnTargetStateChanged(target_id, "Koan.paused", reason);
    });
  }
  NotifyChanged();
}

void AgentForwarder::OnPauseTick(const std::string& target_id) {
  PauseWatch* watch = PauseWatchFor(target_id);
  if (!watch) {
    return;
  }
  const TargetEntry* entry = registry_.Find(target_id);
  if (!entry || entry->state != TabState::kPaused) {
    // Left the registry's pause another way (the tab became readable).
    watch->End();
    return;
  }
  AutoResumePolicy& policy = watch->policy();
  const AutoResumePolicy::Phase before = policy.phase();
  const base::TimeTicks now = base::TimeTicks::Now();
  policy.SetSettings(AutoResumeSettingsNow());
  // Checked before every step, so that no resume goes past a password field
  // or a question the page asks.
  policy.Hold(watch->CurrentHold());
  policy.SetUserOnTab(watch->IsUserOnTab(), now);
  if (policy.Advance(now)) {
    BeginResume(target_id, "user-idle");
    return;
  }
  if (SyncPause(target_id, std::string_view())) {
    const std::string client_id = entry->client_id;
    const std::string reason = entry->pause ? entry->pause->reason : "";
    ForEachFacadeOf(client_id, [&](CdpFacade& facade) {
      facade.OnTargetStateChanged(target_id, "Koan.paused", reason);
    });
  }
  watch->Rearm();
  // The pill: the countdown's seconds, or its end.
  if (policy.phase() != before ||
      policy.phase() == AutoResumePolicy::Phase::kCountdown) {
    NotifyChanged();
  }
}

void AgentForwarder::BeginResume(const std::string& target_id,
                                 std::string_view reason) {
  PauseWatch* watch = PauseWatchFor(target_id);
  if (!watch) {
    return;
  }
  const uint64_t id = watch->BeginResume();
  watch->QueryChanged(base::BindOnce(&AgentForwarder::FinishResume,
                                     weak_factory_.GetWeakPtr(), target_id,
                                     std::string(reason), id));
}

void AgentForwarder::FinishResume(const std::string& target_id,
                                  const std::string& reason,
                                  uint64_t resume_id,
                                  bool changed) {
  PauseWatch* watch = PauseWatchFor(target_id);
  const TargetEntry* entry = registry_.Find(target_id);
  if (!watch || !entry) {
    return;
  }
  // The user came back meanwhile (input, the mouse, a hold): no user-idle
  // resume. Hand back is the user's own choice and goes on.
  if (reason != "handed-back" && !watch->IsResuming(resume_id)) {
    watch->Rearm();
    return;
  }
  const base::TimeDelta paused_for =
      base::TimeTicks::Now() - watch->policy().paused_since();
  const bool navigated = watch->navigated();
  watch->End();
  if (!registry_.Resume(target_id)) {
    return;
  }
  resume_asked_.erase(target_id);
  // The user may have typed or shown a password during the pause: the
  // fields are read again before the agent's next script read, and soon
  // for the scrubber.
  if (AgentAutofill* autofill = AutofillFor(target_id)) {
    autofill->InvalidateSecrets(/*soon=*/true);
  }
  const std::string client_id = entry->client_id;
  AuditEvent(reason == "handed-back" ? "hand-back" : "auto-resume", target_id,
             client_id);
  const CdpFacade::Resumed resumed{.reason = reason,
                                   .paused_for = paused_for,
                                   .navigated = navigated,
                                   .changed = changed};
  ForEachFacadeOf(client_id, [&](CdpFacade& facade) {
    facade.OnTargetResumed(target_id, resumed);
  });
  NotifyChanged();
}

bool AgentForwarder::SyncPause(const std::string& target_id,
                               std::string_view reason) {
  const TargetEntry* entry = registry_.Find(target_id);
  PauseWatch* watch = PauseWatchFor(target_id);
  if (!entry || entry->state != TabState::kPaused || !watch) {
    return false;
  }
  TargetEntry::Pause pause;
  pause.reason = !reason.empty() ? std::string(reason)
                 : entry->pause  ? entry->pause->reason
                                 : std::string();
  pause.sticky = std::string(PauseHoldName(watch->policy().hold()));
  if (std::optional<base::TimeTicks> at = watch->policy().ResumesAt()) {
    pause.resumes_at = base::Time::Now() + (*at - base::TimeTicks::Now());
  }
  const bool sticky_changed =
      entry->pause && entry->pause->sticky != pause.sticky;
  registry_.SetPause(target_id, std::move(pause));
  return sticky_changed;
}

PauseWatch* AgentForwarder::PauseWatchFor(std::string_view target_id) const {
  auto it = tabs_.find(target_id);
  return it == tabs_.end() ? nullptr : &it->second->pause_watch();
}

AgentAutofill* AgentForwarder::AutofillFor(std::string_view target_id) const {
  auto it = tabs_.find(target_id);
  return it == tabs_.end() ? nullptr : &it->second->autofill();
}

AgentAutofill* AgentForwarder::AutofillFor(
    content::WebContents* contents) const {
  // Never a DevTools host made for a tab of the user's: the registry's tabs
  // are few.
  for (const auto& [id, watcher] : tabs_) {
    if (watcher->web_contents() == contents) {
      return &watcher->autofill();
    }
  }
  return nullptr;
}

content::RenderFrameHost* AgentForwarder::FrameFor(
    std::string_view target_id,
    std::string_view frame_id) const {
  content::WebContents* contents = ContentsFor(target_id);
  if (!contents) {
    return nullptr;
  }
  if (frame_id.empty()) {
    return contents->GetPrimaryMainFrame();
  }
  content::RenderFrameHost* found = nullptr;
  contents->ForEachRenderFrameHost([&](content::RenderFrameHost* frame) {
    if (!found && base::EqualsCaseInsensitiveASCII(
                      frame->GetDevToolsFrameToken().ToString(), frame_id)) {
      found = frame;
    }
  });
  return found;
}

void AgentForwarder::OnSecretFilled(const std::string& target_id,
                                    const std::string& value) {
  const TargetEntry* entry = registry_.Find(target_id);
  if (!entry) {
    return;
  }
  std::unique_ptr<SecretScrubber>& scrubber = scrubbers_[entry->client_id];
  if (!scrubber) {
    scrubber = std::make_unique<SecretScrubber>();
  }
  scrubber->Add(value);
}

void AgentForwarder::RebuildScrubber(const std::string& client_id) {
  auto scrubber = std::make_unique<SecretScrubber>();
  for (const auto& [id, watcher] : tabs_) {
    const TargetEntry* entry = registry_.Find(id);
    if (!entry || entry->client_id != client_id) {
      continue;
    }
    for (const std::string& value : watcher->autofill().secret_values()) {
      scrubber->Add(value);
    }
    for (const std::string& value : watcher->autofill().found_values()) {
      scrubber->Add(value);
    }
  }
  if (scrubber->empty()) {
    scrubbers_.erase(client_id);
  } else {
    scrubbers_[client_id] = std::move(scrubber);
  }
}

const SecretScrubber* AgentForwarder::ScrubberFor(
    std::string_view client_id) const {
  auto it = scrubbers_.find(client_id);
  return it == scrubbers_.end() ? nullptr : it->second.get();
}

bool AgentForwarder::TakeSuggestions(
    content::WebContents* contents,
    const autofill::AutofillClient::PopupOpenArgs& open_args,
    base::WeakPtr<autofill::AutofillSuggestionDelegate> delegate) {
  AgentAutofill* autofill = AutofillFor(contents);
  return autofill && autofill->TakeSuggestions(open_args, std::move(delegate));
}

bool AgentForwarder::RefusesCrossDomainFill(content::WebContents* contents) {
  AgentAutofill* autofill = AutofillFor(contents);
  return autofill && autofill->RefusesCrossDomainFill();
}

void AgentForwarder::TakeOver(const std::string& target_id) {
  Pause(target_id, "user");
}

void AgentForwarder::Pause(const std::string& target_id,
                           std::string_view reason) {
  const TargetEntry* entry = registry_.Find(target_id);
  if (!entry || entry->state != TabState::kDriven) {
    return;
  }
  registry_.Pause(target_id);
  const std::string client_id = entry->client_id;
  AuditEvent("pause", target_id, client_id);
  if (PauseWatch* watch = PauseWatchFor(target_id)) {
    watch->Begin(reason, AutoResumeSettingsNow());
    // What already holds it (a password field the user clicked into, a
    // question the page asks).
    watch->policy().Hold(watch->CurrentHold());
    watch->Rearm();
  }
  SyncPause(target_id, reason);
  ForEachFacadeOf(client_id, [&](CdpFacade& facade) {
    facade.OnTargetStateChanged(target_id, "Koan.paused", reason);
  });
  NotifyChanged();
}

void AgentForwarder::OnTabNavigated(const std::string& target_id,
                                    const GURL& url) {
  // With "Limit a taken-over tab to its site" on, the user allowed one site;
  // leaving it (a link, a redirect, the user typing in the omnibox) ends
  // write access. The agent may still read it.
  if (!registry_.LeftGrantedSite(target_id, SiteFor(url))) {
    return;
  }
  const std::string client_id = registry_.Find(target_id)->client_id;
  AuditEvent("site-left", target_id, client_id);
  ForEachFacadeOf(client_id, [&](CdpFacade& facade) {
    facade.OnTargetStateChanged(target_id, "Koan.siteLeft", "navigation");
  });
  NotifyChanged();
}

void AgentForwarder::AskToResume(const std::string& target_id) {
  resume_asked_.insert(target_id);
  NotifyChanged();
}

void AgentForwarder::HandBack(const std::string& target_id) {
  const TargetEntry* entry = registry_.Find(target_id);
  if (!entry || entry->state != TabState::kPaused) {
    return;
  }
  BeginResume(target_id, "handed-back");
}

void AgentForwarder::KeepPaused(const std::string& target_id) {
  const TargetEntry* entry = registry_.Find(target_id);
  if (!entry || entry->state != TabState::kPaused) {
    return;
  }
  AuditEvent("keep-paused", target_id, std::string(entry->client_id));
  HoldPause(target_id, PauseHold::kKeepPaused);
}

void AgentForwarder::TakeBack(const std::string& target_id) {
  const TargetEntry* entry = registry_.Find(target_id);
  if (!entry) {
    return;
  }
  if (entry->agent_owned) {
    // The agent's own tab stays the agent's; taking it back from a pause is
    // keeping it paused, which it already is.
    return;
  }
  const std::string client_id = entry->client_id;
  ForEachFacadeOf(client_id, [&](CdpFacade& facade) {
    facade.OnTargetStateChanged(target_id, "Koan.released", "user");
  });
  AuditEvent("take-back", target_id, client_id);
  RemoveTab(target_id, /*destroyed=*/false);
}

std::vector<ControlledTab> AgentForwarder::ControlledTabs() const {
  std::vector<ControlledTab> tabs;
  for (const auto& [target_id, watcher] : tabs_) {
    const TargetEntry* entry = registry_.Find(target_id);
    if (!entry) {
      continue;
    }
    ControlledTab tab;
    tab.target_id = target_id;
    auto label = labels_.find(entry->client_id);
    tab.label = label == labels_.end() ? std::string() : label->second;
    tab.state = entry->state;
    tab.agent_owned = entry->agent_owned;
    tab.resume_asked = resume_asked_.contains(target_id);
    const PauseWatch& pause = watcher->pause_watch();
    tab.auto_resumes = entry->state == TabState::kPaused &&
                       pause.policy().paused() && !pause.resuming() &&
                       pause.policy().hold() == PauseHold::kNone;
    tab.countdown_ends =
        tab.auto_resumes ? pause.policy().CountdownEnds() : std::nullopt;
    if (auto attached = attached_.find(target_id);
        attached != attached_.end() &&
        attached->second.until > base::TimeTicks::Now()) {
      tab.attached = attached->second.text;
      tab.attached_seq = attached->second.seq;
    }
    tab.contents = watcher->web_contents();
    tabs.push_back(std::move(tab));
  }
  return tabs;
}

void AgentForwarder::Upload(const std::string& client_id,
                            const std::string& target_id,
                            const FacadeBackend::UploadRequest& request,
                            FacadeBackend::UploadCallback done) {
  content::WebContents* contents = ContentsFor(target_id);
  if (!contents) {
    FacadeBackend::UploadResult result;
    result.error_code = "Koan.targetClosed";
    result.error_message = "the tab closed";
    std::move(done).Run(std::move(result));
    return;
  }
  // Asked again just before the answer: the user may take the tab meanwhile.
  auto may_answer = base::BindRepeating(
      [](base::WeakPtr<AgentForwarder> forwarder, std::string client_id,
         std::string target_id) -> std::string {
        const TargetEntry* entry =
            forwarder ? forwarder->registry_.Find(target_id) : nullptr;
        if (entry && entry->client_id == client_id &&
            entry->state == TabState::kPaused) {
          return "Koan.paused";
        }
        return forwarder && forwarder->registry_.MaySend(client_id, target_id,
                                                         "Koan.upload")
                   ? std::string()
                   : "Koan.notPermitted";
      },
      weak_factory_.GetWeakPtr(), client_id, target_id);
  uploads_.Upload(
      contents, request, std::move(may_answer),
      base::BindOnce(&AgentForwarder::OnUploaded, weak_factory_.GetWeakPtr(),
                     target_id, std::move(done)));
}

void AgentForwarder::OnUploaded(const std::string& target_id,
                                FacadeBackend::UploadCallback done,
                                FacadeBackend::UploadResult result) {
  if (result.error_code.empty()) {
    // The indicator says what was attached, for a few seconds: the pill on
    // the tab, and a toast in its window.
    std::vector<std::string> names;
    if (const base::ListValue* files = result.result.FindList("files")) {
      for (const base::Value& file : *files) {
        if (const std::string* name =
                file.is_dict() ? file.GetDict().FindString("name") : nullptr) {
          names.push_back(*name);
        }
      }
    }
    constexpr base::TimeDelta kShown = base::Seconds(6);
    attached_[target_id] = {AttachedText(names), next_attached_seq_++,
                            base::TimeTicks::Now() + kShown};
    // One that ends sooner is due first; this one's turn comes after.
    if (!attached_timer_.IsRunning()) {
      attached_timer_.Start(FROM_HERE, kShown,
                            base::BindOnce(&AgentForwarder::OnAttachedShown,
                                           base::Unretained(this)));
    }
    NotifyChanged();
  }
  std::move(done).Run(std::move(result));
}

void AgentForwarder::OnAttachedShown() {
  const base::TimeTicks now = base::TimeTicks::Now();
  std::erase_if(attached_, [now](const auto& attached) {
    return attached.second.until <= now;
  });
  if (!attached_.empty()) {
    base::TimeTicks next = base::TimeTicks::Max();
    for (const auto& [target_id, attached] : attached_) {
      next = std::min(next, attached.until);
    }
    attached_timer_.Start(FROM_HERE, next - now,
                          base::BindOnce(&AgentForwarder::OnAttachedShown,
                                         base::Unretained(this)));
  }
  NotifyChanged();
}

void AgentForwarder::NotifyChanged() {
  if (on_changed_) {
    on_changed_.Run();
  }
}

void AgentForwarder::Audit(AuditRecord record) {
  if (auto it = labels_.find(record.client_id); it != labels_.end()) {
    record.client_label = it->second;
  }
  audit_.AsyncCall(base::IgnoreResult(&AuditLog::Append))
      .WithArgs(std::move(record));
}

}  // namespace koan::agent
